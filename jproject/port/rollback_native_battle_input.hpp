// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "network_gameplay_input.hpp"
#include "rollback_battle_command_cache.hpp"
#include "rollback_worker_hooks.hpp"
#include "rollback_tag_basis_wire.hpp"
#include <cstdio>
#include <mutex>

namespace JStarsRollback::NativeBattleInput {

// Called only for a complete, successful native online input batch, before
// the fighter simulation consumes it. Retries do not get a new tick number.
inline void (*on_applied)(uint32_t tick,const void* battle) noexcept{};

namespace Detail {
using Battle=int (__attribute__((sysv_abi)) *)(void*);
using Driver=void (__attribute__((sysv_abi)) *)(void*);
using Read=int (__attribute__((sysv_abi)) *)(void*,uint16_t,void*,uint32_t);
using Lookup=void* (__attribute__((sysv_abi)) *)(void*,uint16_t);
using Entry=void* (__attribute__((sysv_abi)) *)(void*,void*);
using Pop=uint32_t (__attribute__((sysv_abi)) *)(void*,uint32_t,void*,uint32_t);
using Service=void* (__attribute__((sysv_abi)) *)();
using Error=void (__attribute__((sysv_abi)) *)(void*,unsigned,unsigned,const char*,unsigned,const char*);
inline Battle original{},native_ready{};
inline Read original_read{};
inline Lookup lookup{};
inline Entry find_entry{};
inline Pop pop{};
inline Service service{};
inline Error native_error{};
inline uintptr_t image{};
inline bool lockstep_driver_installed{};
inline std::atomic<uint64_t> epoch{};

// Same error and message registration as the native 2e9324..2e9347 path.
inline void CommunicationError() noexcept {
    native_error(service(),0x2c,0,reinterpret_cast<const char*>(image+0x583f79),0xa3,
                 reinterpret_cast<const char*>(image+0x583fc2));
}
inline std::mutex gate;

template<class T> inline T Field(const void* object,size_t offset) noexcept {
    T value;
    std::memcpy(&value,static_cast<const uint8_t*>(object)+offset,sizeof(value));
    return value;
}

struct Record {
    uint16_t member{};
    size_t seat{};
    std::array<uint8_t,Wire> data{};
};
struct Batch {
    uint64_t epoch{};
    uintptr_t scene{};
    uint32_t tick{},stalls{};
    std::array<Record,6> held{};
    size_t count{};
    bool closed{},tag_basis{},reported_wait{};
};
inline Batch batch;

struct Replay {
    uint64_t generation;
    uint32_t basis_epoch;
    bool tag_basis;
    const void* scene;
    void (*accepted)(const void*) noexcept;
    bool consumed{},failed{};

    bool Current() const noexcept {
        return generation==epoch.load(std::memory_order_acquire)&&
            basis_epoch==TagBasisWire::Epoch()&&tag_basis==TagBasisWire::Active()&&
            JStarsNetworkInput::enabled.load();
    }
    bool MatchesBatch() const noexcept {
        return Current()&&generation==batch.epoch&&
            reinterpret_cast<uintptr_t>(scene)==batch.scene&&!batch.closed;
    }
};
inline thread_local Replay* replay{};

struct LockstepRead {
    const void* scene{};
    uint64_t epoch{};
    bool waiting{};
};
inline thread_local LockstepRead lockstep_read;
struct Attempt {
    // ab5f0 accesses the scene argument only at +168..+1b7. Keep all
    // native edge calculations private until its entire batch succeeds.
    alignas(16) std::array<uint8_t,Cache+Seats*Stride> scratch{};
    TagBasisWire::Seats directions{};
    size_t cursor{};
    const char* error{};
    bool missing{},tag_basis{};
};
inline thread_local Attempt* current{};

inline int __attribute__((sysv_abi)) ReadyForBattle(void* manager) {
    if(!Field<int>(manager,0x7f0))return 0;
    const int count=native_ready(manager);
    // A ready participant's record may already be held across a retry.
    // The remaining read still checks native publication and peer admission.
    return count ? count : int(current && batch.count);
}

inline int __attribute__((sysv_abi)) ReadParticipant(void* manager,uint16_t member,void* out,uint32_t size) {
    auto* attempt=current;
    if(!attempt)return original_read(manager,member,out,size);
    if(!Field<int>(manager,0) || !Field<int>(manager,0x7f0) || !Field<int>(manager,0x7e8))return 0;
    const auto offset=reinterpret_cast<uintptr_t>(out)-reinterpret_cast<uintptr_t>(attempt->scratch.data()+Cache);
    if(size!=Wire || offset>=Seats*Stride || offset%Stride || attempt->cursor>=batch.held.size()){
        attempt->error="invalid-roster";return 0;
    }
    const auto seat=offset/Stride;
    auto& record=batch.held[attempt->cursor];
    if(attempt->cursor==batch.count){
        // 2e9810/2e8cf0 resolve a room member and call the game's FIFO pop.
        // 2e8cf0 throws away the byte count. Retain it. Nodes are accessed
        // exclusively by the original FIFO implementation inside this call.
        // No borrowed queue, node or participant pointer crosses a retry.
        auto* peer=lookup(Field<void*>(manager,0x28),member);
        auto* entry=peer ? static_cast<uint8_t*>(find_entry(manager,peer)) : nullptr;
        if(!entry){attempt->error="retired-participant";return 0;}
        std::array<uint8_t,Wire+1> bytes;
        const auto count=Field<uint32_t>(entry,0xc);
        const auto copied=pop(entry+8,1,bytes.data(),uint32_t(bytes.size()));
        if(!copied && Field<uint32_t>(entry,0xc)==count){attempt->missing=true;return 0;}
        if(copied!=Wire){attempt->error="invalid-record-length";return 0;}
        record.member=member;
        record.seat=seat;
        std::copy_n(bytes.data(),Wire,record.data.data());
        ++batch.count;
    }else if(record.member!=member || record.seat!=seat){
        attempt->error="roster-changed-mid-batch";return 0;
    }
    std::memcpy(out,record.data.data(),Wire);
    if(attempt->tag_basis)
        attempt->directions[seat]=TagBasisWire::Detach(out);
    ++attempt->cursor;
    return 1;
}

inline constexpr int RetiredTransport=7; // Outside the native Apply status range.
inline int ReadNativeBatch(void* battle,bool publish,bool* retired=nullptr) {
    std::unique_lock lock(gate);
    const auto generation=epoch.load(std::memory_order_acquire);
    const auto scene=reinterpret_cast<uintptr_t>(battle);
    if(batch.epoch!=generation || batch.scene!=scene){batch={};batch.epoch=generation;batch.scene=scene;}
    if(batch.closed){
        if(retired)*retired=true;
        return publish?6:RetiredTransport;
    }
    Attempt attempt;
    const auto basis_epoch=TagBasisWire::Epoch();
    const bool active_basis=TagBasisWire::Active();
    // A tagged record can survive a retry or still be in the native FIFO
    // when the lobby option turns off. Its transport bytes must still be
    // stripped. A fresh native scene starts with a fresh batch.
    batch.tag_basis |= active_basis ||
        TagBasisWire::published_epoch.load(std::memory_order_acquire)==basis_epoch;
    attempt.tag_basis=batch.tag_basis;
    auto* cache=static_cast<uint8_t*>(battle)+Cache;
    std::memcpy(attempt.scratch.data()+Cache,cache,Seats*Stride);
    const int status=[&]{
        struct Scope { ~Scope(){current=nullptr;} } scope;
        current=&attempt;
        return original(attempt.scratch.data());
    }();
    if(generation!=epoch.load(std::memory_order_acquire))return publish?6:RetiredTransport;
    if(status==1 && attempt.cursor!=batch.count)attempt.error="roster-changed-mid-batch";
    if(status==2 || status==4){batch.count=0;batch.stalls=0;return status;}
    if(publish&&(attempt.missing || ((batch.stalls || batch.count) && (status==3 || status==6)))){
        if(++batch.stalls==1 && !batch.reported_wait){
            batch.reported_wait=true;
            std::fprintf(stderr,"JRE_NATIVE_BARRIER tick=%u held=%zu reason=waiting-for-record\n",batch.tick,batch.count);
        }
        // Match the native missing-input budget at 2e931d. Never substitute
        // stale commands when a retired sender cannot supply this frame.
        if(batch.stalls>0x30b)attempt.error="input-timeout";
    }
    if(attempt.error){
        if(!publish)return RetiredTransport;
        if(retired)*retired=true;
        batch.closed=true;
        std::fprintf(stderr,"JRE_NATIVE_BARRIER tick=%u held=%zu reason=%s action=communication-error\n",
                     batch.tick,batch.count,attempt.error);
        lock.unlock();
        CommunicationError();
        return 6;
    }
    if(status!=1)return attempt.missing?3:status;
    batch.count=0;batch.stalls=0;
    if(!publish)return status;
    std::memcpy(cache,attempt.scratch.data()+Cache,Seats*Stride);
    if(attempt.tag_basis)TagBasisWire::Commit(basis_epoch,active_basis?attempt.directions:TagBasisWire::Seats{});
    const auto frame=batch.tick++;
    lock.unlock();
    if(on_applied)on_applied(frame,battle);
    return status;
}

inline int __attribute__((sysv_abi)) Apply(void* battle) {
    if(auto* step=replay){
        // The restored cache already holds this frame. A replay never pops a
        // record, runs a communications timeout, or changes the transport tick.
        std::unique_lock lock(gate);
        if(step->failed||step->consumed||battle!=step->scene||!step->MatchesBatch()){
            step->failed=true;
            return 6;
        }
        step->consumed=true;
        lock.unlock();
        if(step->accepted)step->accepted(battle);
        return 1;
    }
    if(!JStarsNetworkInput::enabled)return original(battle);
    if(!lockstep_driver_installed)return ReadNativeBatch(battle,true);
    const auto generation=epoch.load(std::memory_order_acquire);
    bool retired=false;
    const int status=ReadNativeBatch(battle,true,&retired);
    lockstep_read={battle,generation,(status==3 || status==6) && !retired};
    return status;
}
} // namespace Detail

inline bool RunLockstep(void* driver,Detail::Driver) noexcept {
    using namespace Detail;
    const auto& read=lockstep_read;
    if(!read.waiting || !JStarsNetworkInput::enabled.load() ||
       read.epoch!=epoch.load(std::memory_order_acquire))return false;
    // The native task walker runs the online child at +0x20 before calling
    // its parent's driver at +0x28. Match the child that actually read input.
    const auto* tasks=Field<const void*>(driver,0x90);
    if(!tasks || Field<const void*>(tasks,0x40)!=read.scene)return false;
    lockstep_read={};
    return true;
}

enum class DrainResult {Drained,Waiting,Retired};

// A pending stock sample can keep the original publisher from accepting more
// input. Drain one of its batches outside resimulation and never publish its
// discarded command cache or advance the native accepted-batch counter.
inline DrainResult DrainLiveTransport(void* battle) noexcept {
    using namespace Detail;
    if(!battle||!original||replay||!JStarsNetworkInput::enabled.load())return DrainResult::Retired;
    switch(ReadNativeBatch(battle,false)){
    case 1:return DrainResult::Drained;
    case 3:
    case 5:
    case 6:return DrainResult::Waiting;
    default:return DrainResult::Retired;
    }
}

// Publish under the checkpoint lease, then run the native driver after the
// lease is released. The scope spans that single driver invocation only.
class ReplayCommandBatch {
    Detail::Replay replay_;
public:
    ReplayCommandBatch(const ReplayCommandBatch&)=delete;
    ReplayCommandBatch& operator=(const ReplayCommandBatch&)=delete;
    ReplayCommandBatch(CommandCacheDomain& cache,const std::array<CommandCacheDomain::Command,2>& commands,
                       void (*accepted)(const void*) noexcept=nullptr) noexcept:
        replay_{Detail::epoch.load(std::memory_order_acquire),TagBasisWire::Epoch(),TagBasisWire::Active(),
                cache.Scene(),accepted}{
        if(Detail::replay){
            Detail::replay->failed=true;
            return;
        }
        if(!Detail::original||!replay_.generation)return;
        std::lock_guard lock(Detail::gate);
        if(replay_.MatchesBatch()&&cache.PublishFrame(commands))Detail::replay=&replay_;
    }
    ~ReplayCommandBatch(){if(Detail::replay==&replay_)Detail::replay=nullptr;}
    bool Ready()const noexcept{return Detail::replay==&replay_&&!replay_.failed&&replay_.Current();}
    bool Consumed()const noexcept{return Ready()&&replay_.consumed;}
    static bool Active()noexcept{return Detail::replay!=nullptr;}
    static void RejectCurrent()noexcept{if(Detail::replay)Detail::replay->failed=true;}
};

// Called on the native simulation owner after an unrecoverable rollback
// error. Only the live command batch for this scene may close the match.
inline void AbortLiveBattle(const void* scene) noexcept {
    using namespace Detail;
    if(!scene||!image||!service||!native_error||!JStarsNetworkInput::enabled.load())return;
    const auto generation=epoch.load(std::memory_order_acquire);
    {
        std::lock_guard lock(gate);
        if(generation!=epoch.load(std::memory_order_acquire)||batch.epoch!=generation||
           batch.scene!=reinterpret_cast<uintptr_t>(scene)||batch.closed)return;
        batch.closed=true;
        batch.count=0;
        batch.stalls=0;
    }
    if(generation==epoch.load(std::memory_order_acquire))CommunicationError();
}

inline void Reset() noexcept {
    Detail::epoch.fetch_add(1,std::memory_order_acq_rel);
    TagBasisWire::Reset();
}

inline void Prepare(uintptr_t base,size_t size) {
    using namespace Detail;
    namespace Assembly=JStarsRollbackWorkerHooks::Detail;
    JStarsMods::Require(!original,"native battle command barrier already attached");
    Assembly::RequireCode(base,size,0xab667,JStarsMods::Hex("e814dd2300"));
    Assembly::RequireCode(base,size,0xab6d4,JStarsMods::Hex("e837e12300"));
    Assembly::RequireCode(base,size,0x2e8d2a,JStarsMods::Hex("be010000004889c7e8491dffff4489f0"));
    Assembly::RequireCode(base,size,0x2e9324,JStarsMods::Hex("e82727fdff488d0d49ac29004c8d0d8bac2900be2c00000031d241b8a30000004889c7e874a5fdff"));
    auto [step,bridge]=Assembly::PrepareSubmit(base,size,0xab5f0,
        "554889e54157415641554154534883ec1848897dc8",17,
        JStarsGuest::Address(&Apply),"online:native-applied-command-frame");
    auto [read,reader]=Assembly::PrepareSubmit(base,size,0x2e9810,
        "554889e54157415653504189ce4989d74889fb",16,
        JStarsGuest::Address(&ReadParticipant),"online:native-batch-participant-read");
    auto before=JStarsMods::Hex("83bff0070000007405e972e6ffff31c0c3");
    Assembly::RequireCode(base,size,0x2e9380,before);
    std::vector<uint8_t> after(before.size(),0x90);
    Assembly::WriteJump(after.data(),JStarsGuest::Address(&ReadyForBattle));
    JStarsMods::Patch ready{"online:complete-native-command-batch",0x2e9380,std::move(before),std::move(after)};
    auto& patches=JStarsMods::plan.patches;
    patches.reserve(patches.size()+3);
    original=JStarsGuest::Cast<Battle>(bridge.release());
    original_read=JStarsGuest::Cast<Read>(reader.release());
    image=base;
    lookup=JStarsGuest::Cast<Lookup>(base+0x2e4890);
    find_entry=JStarsGuest::Cast<Entry>(base+0x2e7e60);
    pop=JStarsGuest::Cast<Pop>(base+0x2daa80);
    native_ready=JStarsGuest::Cast<Battle>(base+0x2e7a00);
    service=JStarsGuest::Cast<Service>(base+0x2bba50);
    native_error=JStarsGuest::Cast<Error>(base+0x2c38c0);
    patches.push_back(std::move(step));patches.push_back(std::move(read));patches.push_back(std::move(ready));
}

inline void PrepareLockstep(uintptr_t base,size_t size) {
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&Reset),
                       "native online input barrier reset");
    Prepare(base,size);
    Detail::lockstep_driver_installed=true;
}
}
