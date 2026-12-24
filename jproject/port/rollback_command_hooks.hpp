// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_native_commands.hpp"
#include "rollback_worker_hooks.hpp"
#include "rollback_tag_basis_wire.hpp"

namespace JStarsRollback::NativeCommands {
namespace Assembly = JStarsRollbackWorkerHooks::Detail;
inline LocalInputQueue local;
inline LiveLocalInput live_input;
using Mapped = uint32_t (__attribute__((sysv_abi)) *)(void*, void*, void*, void*, uint32_t);
using Update = uintptr_t (__attribute__((sysv_abi)) *)(void*);
using Flags = uint32_t (__attribute__((sysv_abi)) *)(const void*, void*);
inline Mapped map_original{};
inline Update update_original{};
inline Flags flags_original{};
inline void (*on_mapped)(uint32_t,Word) noexcept{};
inline void (*on_submitted)(uint32_t,Packet) noexcept{};
inline void (*on_read)(int,const void*,Word) noexcept{};

struct Publication {
    inline static thread_local Publication* current{};
    Publication* previous = current;
    const uint64_t epoch = local.Ticket();
    uint32_t frame;
    std::optional<Packet> packet;
    explicit Publication(uint32_t tick) noexcept : frame(tick) { current = this; }
    ~Publication() { current = previous; }
};
template<class T> inline T ReadField(const void* pointer, size_t offset) noexcept {
    T result;
    std::memcpy(&result, static_cast<const uint8_t*>(pointer) + offset, sizeof(result));
    return result;
}
inline uint32_t __attribute__((sysv_abi)) Map(
        void* owner, void* packet, void* arg, void* device, uint32_t frame) {
    Publication sample(frame);
    return map_original(owner, packet, arg, device, frame);
}
inline uintptr_t __attribute__((sysv_abi)) UpdateNetwork(void* manager) {
    const auto live_epoch=live_input.Ticket();
    Publication sample(ReadField<uint32_t>(manager, 0x7d8));
    const auto result=update_original(manager);
    if((live_epoch||on_submitted) && sample.packet &&
       ReadField<uint32_t>(manager,0x7d8)==sample.frame+uint32_t{1} &&
       ReadField<uint32_t>(manager,0x7e8)==1){
        live_input.Publish(live_epoch,sample.frame,*sample.packet);
        if(on_submitted)on_submitted(sample.frame,*sample.packet);
    }
    return result;
}
inline uint32_t __attribute__((sysv_abi)) FinishPacket(const void* flags, void* packet) {
    const auto result = flags_original(flags, packet);
    if (auto* published = Publication::current; published && !TickInputs::Bound()) {
        if(TagBasisWire::Active())TagBasisWire::Attach(packet);
        const auto complete=ReadField<Packet>(packet,0);
        published->packet=complete;
        if(published->epoch) local.Publish(published->epoch, published->frame, complete);
        if(on_mapped) on_mapped(published->frame,complete.word);
    }
    return result;
}
inline uint64_t __attribute__((sysv_abi)) ReadSynchronized(const void* native, const void* input) {
    const auto source=ReadField<int>(input,0x10);
    const auto word=TickInputs::Read(source,native);
    if(on_read&&!TickInputs::Bound())on_read(source,native,word);
    return std::bit_cast<uint64_t>(word);
}
inline void PrepareSynchronizedRead(uintptr_t base,size_t size){
    using JStarsMods::Hex;
    constexpr size_t ReadRva=0x84f74,ContinueRva=0x84fba;
    auto before=Hex("498b848768010000488945c8eb38");
    Assembly::RequireCode(base,size,ReadRva,before);
    // The replay scope substitutes a participant packet before the original
    // native suppression, axis conversion and counter finalization.
    auto body=Hex("498dbc87680100004c89f6ff1502000000eb08");
    const auto target=uintptr_t(&ReadSynchronized);
    const auto pointer=body.size();
    body.resize(pointer+sizeof(target));
    std::memcpy(body.data()+pointer,&target,sizeof(target));
    const auto store=Hex("488945c8");
    body.insert(body.end(),store.begin(),store.end());
    const auto tail=body.size();
    body.resize(tail+Assembly::JumpSize);
    Assembly::WriteJump(body.data()+tail,base+ContinueRva);
    auto code=Assembly::SealCode(body);
    std::vector<uint8_t> patched(before.size(),0x90);
    Assembly::WriteJump(patched.data(),uintptr_t(code.get()));
    JStarsMods::plan.patches.push_back({"rollback:synchronized-command-read",ReadRva,std::move(before),std::move(patched)});
    code.release();
}
inline void PrepareImpl(uintptr_t base, size_t size,bool replay,bool tag_basis=false) {
    using JStarsMods::Hex;
    using JStarsMods::Patch;
    JStarsMods::Require(!flags_original, "rollback command hooks already initialized");
    auto make = [&](size_t rva, const char* name, const char* hex, uintptr_t entry) {
        auto before = Hex(hex);
        Assembly::RequireCode(base, size, rva, before);
        std::vector<uint8_t> after(before.size(), 0x90);
        Assembly::WriteJump(after.data(), entry);
        return Patch{name, rva, std::move(before), std::move(after)};
    };
    auto append = [](std::vector<uint8_t>& bytes, uintptr_t value) {
        const size_t pos = bytes.size();
        bytes.resize(pos + 8);
        std::memcpy(bytes.data() + pos, &value, 8);
    };
    auto resume = [](std::vector<uint8_t>& bytes, uintptr_t address) {
        const size_t pos = bytes.size();
        bytes.resize(pos + Assembly::JumpSize);
        Assembly::WriteJump(bytes.data() + pos, address);
    };
    auto [update, update_code] = Assembly::PrepareSubmit(base, size, 0x2e9200,
        "554889e541574156534883ec184889fb", 16,
        JStarsGuest::Address(&UpdateNetwork), "rollback:local-command-update");
    auto flags = make(0xaac30, "rollback:local-command-complete", "8b07a8017404804e0801a8027404804e0802c3",
                      JStarsGuest::Address(&FinishPacket));
    auto flags_code = Assembly::SealCode(flags.before);
    auto& patches = JStarsMods::plan.patches;
    patches.reserve(patches.size() + (replay ? 4 : tag_basis ? 3 : 2));
    patches.push_back(std::move(update));
    patches.push_back(std::move(flags));
    update_original = JStarsGuest::Cast<Update>(update_code.release());
    flags_original = JStarsGuest::Cast<Flags>(flags_code.release());
    if(!replay && !tag_basis)return;
    // Both native producers must finish a complete input, including prefill.
    // Keep 85ac0 at its native return address for tag/lock mapping.
    auto map = make(0x2e91c0, "rollback:local-command-map", "554889e553504889f3488d158c015200",
                    JStarsGuest::Address(&Map));
    std::vector<uint8_t> relocated(map.before.begin(), map.before.begin() + 9);
    relocated.insert(relocated.end(), {0x48, 0xba});
    append(relocated, base + 0x80935c);
    resume(relocated, base + map.rva + map.before.size());
    auto map_code = Assembly::SealCode(relocated);
    patches.push_back(std::move(map));
    map_original = JStarsGuest::Cast<Mapped>(map_code.release());
    if(!replay)return;
    PrepareSynchronizedRead(base,size);
}
inline void PreparePublication(uintptr_t base,size_t size,bool tag_basis=false) { PrepareImpl(base,size,false,tag_basis); }
inline void Prepare(uintptr_t base,size_t size) { PrepareImpl(base,size,true); }
}
