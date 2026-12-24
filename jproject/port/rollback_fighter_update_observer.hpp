// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_worker_hooks.hpp"
#include "rollback_health_hooks.hpp"
#include "rollback_session.hpp"

namespace JStarsRollbackFighterUpdates {
struct FlagWrite {
    uintptr_t fighter{}, owner{};
    uint32_t actor{}, team{}, bit{}, before{}, after{}, caller{};
};
struct FinalInput {
    uintptr_t controller{}; // Embedded native command component.
    uint32_t actor{}, route{}, current{}, previous{}, pressed{}, released{};
    std::array<uint32_t,4> axes{};
    uint64_t history_hash{};
    uint32_t anchor{}; // One-based index into immutable capture storage.
};
using History=std::array<uint32_t,174>;
inline std::array<History,512> histories{};
inline std::atomic<uint32_t> history_count{};
struct MessageFlags {
    uintptr_t fighter{},owner{};
    uint32_t actor{},team{},message{},before{},after{},setter_xor{};
    bool nested{};
    bool has_operands{};
    std::array<uint32_t,3> operands{};
    std::array<uint32_t,3> stamina_before{}, stamina_after{};
    int32_t spend_field{}, recovery_field{};
};
inline void (*on_flag)(const FlagWrite&) noexcept {};
inline void (*on_input)(const FinalInput&) noexcept {};
inline void (*on_message)(const MessageFlags&) noexcept {};
inline const std::atomic<bool>* armed{};
namespace Detail {
using JStarsRollbackClockHooks::Detail::Fetch;
inline uintptr_t image_base{};
inline size_t image_size{};
inline void* original_setter{};
inline void* original_finalizer{};
inline void* original_message{};
inline void* original_after_status{};
inline bool Enabled() noexcept { return armed && armed->load(std::memory_order_relaxed); }

struct MessageScope {
    inline static thread_local MessageScope* active{};
    MessageScope* parent=active;
    uintptr_t fighter;
    uint32_t code;
    uint32_t setter_xor{};
    bool nested{};
    bool has_operands{};
    std::array<uint32_t,3> operands{};
    uintptr_t envelope{};
    explicit MessageScope(uintptr_t address,uint32_t message=0,uintptr_t header=0) : fighter(address),code(message),envelope(header) {
        if (parent) parent->nested=true;
        active=this;
    }
    ~MessageScope() { active=parent; }
};

// This call site immediately follows the native bit-3 store. The helper takes
// only the fighter and tail-calling preserves its original return registers.
inline uint64_t __attribute__((sysv_abi)) AfterStatus(void* object) {
    using Fn=uint64_t (__attribute__((sysv_abi)) *)(void*);
    const auto original=JStarsGuest::Cast<Fn>(original_after_status);
    auto* scope=MessageScope::active;
    if (scope && scope->code==21 && scope->fighter==uintptr_t(object) &&
        uintptr_t(__builtin_return_address(0))==image_base+0x5ba76) {
        const auto* bytes=static_cast<const uint8_t*>(object);
        std::memcpy(&scope->operands[0],bytes+0x17c,4);
        std::memcpy(&scope->operands[1],bytes+0x160,4);
        scope->operands[2]=(bytes[0x80]>>7)&1;
        scope->has_operands=true;
    }
    [[clang::musttail]] return original(object);
}

inline void __attribute__((sysv_abi)) SetFlag(void* object, int32_t bit, int32_t enabled) {
    using Fn = void (__attribute__((sysv_abi)) *)(void*,int32_t,int32_t);
    const auto original = JStarsGuest::Cast<Fn>(original_setter);
    const auto address = reinterpret_cast<uintptr_t>(object);
    uint32_t before{};
    if (!Enabled() || bit < 0 || bit >= 32 || !Fetch(address,0x80,before) ||
        bool(before & (uint32_t{1} << bit)) == bool(enabled)) {
        original(object,bit,enabled);
        return;
    }
    // Changed bits are infrequent. Check the full roster and binding on these
    // calls only. A rejected observation must never suppress the native call.
    namespace health = JStarsRollbackHealthHooks::Detail;
    health::Sample first{}, last{};
    constexpr auto ok = JStarsRollbackHealthHooks::Failure::None;
    const auto status = health::Capture(image_base,address,first);
    original(object,bit,enabled);
    if (status != ok || first.health[0] != before || health::Capture(image_base,address,last) != ok ||
        first.binding != last.binding || (before ^ last.health[0]) != (uint32_t{1} << bit)) return;
    for (auto* scope=MessageScope::active; scope; scope=scope->parent)
        if (scope->fighter == address) scope->setter_xor ^= before ^ last.health[0];
    const auto ret = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    const auto offset = ret >= image_base ? ret-image_base : image_size;
    on_flag({address,first.binding.owner,first.binding.actor,first.binding.team,uint32_t(bit),
             before,last.health[0],offset < image_size && offset <= UINT32_MAX ? uint32_t(offset) : 0});
}

inline int32_t __attribute__((sysv_abi)) FighterMessage(void* fighter,void* message) {
    using Fn = int32_t (__attribute__((sysv_abi)) *)(void*,void*);
    const auto original=JStarsGuest::Cast<Fn>(original_message);
    if (!Enabled()) return original(fighter,message);
    const auto address=uintptr_t(fighter);
    // The native dispatcher owns these arguments throughout the call. Read
    // only its hot scalar fields here; validate the roster on changed returns.
    const auto word=[](const void* p,size_t offset) {
        uint32_t value;
        std::memcpy(&value,static_cast<const uint8_t*>(p)+offset,sizeof(value));
        return value;
    };
    const uint32_t before=word(fighter,0x80), code=word(message,0x10);
    uintptr_t owner{};
    std::memcpy(&owner,static_cast<const uint8_t*>(fighter)+0x10,sizeof(owner));
    MessageScope scope(address,code,reinterpret_cast<uintptr_t>(message));
    const bool resources = code==21 || code==24;
    std::array<uint32_t,3> stamina_before{}, stamina_after{};
    if (resources) std::memcpy(stamina_before.data(),static_cast<const uint8_t*>(fighter)+0xb8,sizeof(stamina_before));
    if (code==30) {
        uintptr_t payload{};
        std::memcpy(&payload,static_cast<const uint8_t*>(message)+0x20,sizeof(payload));
        scope.has_operands=Fetch(payload,0x3c,scope.operands[0]) &&
            Fetch(address,0x178,scope.operands[1]) && (!owner || Fetch(owner,0xc,scope.operands[2]));
    }
    const auto result=original(fighter,message);
    uint32_t after{};
    int32_t spend_field{}, recovery_field{};
    if (resources) {
        std::array<uint8_t,0x14c-0x80> fields;
        if (!Fetch(address,0x80,fields)) return result;
        std::memcpy(&after,fields.data(),sizeof(after));
        std::memcpy(stamina_after.data(),fields.data()+(0xb8-0x80),sizeof(stamina_after));
        std::memcpy(&spend_field,fields.data()+(0x118-0x80),sizeof(spend_field));
        std::memcpy(&recovery_field,fields.data()+(0x148-0x80),sizeof(recovery_field));
    } else if (!Fetch(address,0x80,after)) return result;
    if (scope.has_operands || stamina_before!=stamina_after || (before ^ after) != scope.setter_xor) {
        namespace health=JStarsRollbackHealthHooks::Detail;
        health::Sample sample{};
        if (health::Capture(image_base,address,sample)==JStarsRollbackHealthHooks::Failure::None &&
            sample.binding.owner==owner && sample.health[0]==after)
            on_message({address,sample.binding.owner,sample.binding.actor,sample.binding.team,code,
                        before,after,scope.setter_xor,scope.nested,scope.has_operands,scope.operands,stamina_before,stamina_after,
                        spend_field,recovery_field});
    }
    return result;
}

inline void __attribute__((sysv_abi)) Finalize(void* object) {
    using Fn = void (__attribute__((sysv_abi)) *)(void*);
    JStarsGuest::Cast<Fn>(original_finalizer)(object);
    if (!Enabled()) return;
    std::array<uint8_t,0x2f8> fields;
    const auto inner = reinterpret_cast<uintptr_t>(object);
    if (!Fetch(inner,0,fields)) return;
    const auto get = [&]<class T>(size_t at,T& value) { std::memcpy(&value,fields.data()+at,sizeof(T)); };
    FinalInput input{inner};
    uintptr_t vtable{};
    get(0,vtable); get(0xc,input.actor); get(0x14,input.route);
    if (vtable != image_base+0x7b2fb0 || input.actor>=24 || input.route<1 || input.route>4) return;
    get(0x1c,input.current); get(0x20,input.previous); get(0x24,input.pressed);
    get(0x28,input.released); get(0x2e8,input.axes);
    auto history=std::span(fields).subspan(0x30,sizeof(History));
    input.history_hash=JStarsRollback::Checksum(history);
    struct Cursor {uintptr_t component{}; uint32_t samples{};};
    static thread_local std::array<Cursor,24> cursors{};
    auto& cursor=cursors[input.actor];
    if(cursor.component!=inner)cursor={inner,0};
    if(cursor.samples++%128==0 && history_count.load(std::memory_order_relaxed)<histories.size()){
        auto index=history_count.fetch_add(1,std::memory_order_relaxed);
        if(index<histories.size()){
            std::memcpy(histories[index].data(),history.data(),history.size());
            input.anchor=index+1;
        }
    }
    on_input(input);
}
}

inline void Prepare(uintptr_t base,size_t size) {
    if (!on_flag && !on_input && !on_message) return;
    using namespace Detail;
    using JStarsRollbackWorkerHooks::Detail::PrepareSubmit;
    JStarsMods::Require(on_flag && on_input && on_message && armed && !original_setter && !original_finalizer && !original_message,
                        "invalid fighter update observer binding");
    // Each prefix ends on an instruction boundary before the first branch or
    // call. The native fixture also checks for branches into displaced bytes.
    auto [flags, flag_code] = PrepareSubmit(base,size,0x52a570,"4088f180e107b801000000d3e089f1",15,
                                             uintptr_t(&SetFlag),"diagnostic:fighter-flag-write");
    auto [input, input_code] = PrepareSubmit(base,size,0x850b0,"554889e553504889fb488dbb00020000",16,
                                             uintptr_t(&Finalize),"diagnostic:fighter-command-finalize");
    auto [message, message_code] = PrepareSubmit(base,size,0x5afb0,"554889e54157415641554154534883ec18",17,
                                                uintptr_t(&FighterMessage),"diagnostic:fighter-message-flags");
    auto [status, status_code] = PrepareSubmit(base,size,0x5ca10,"554889e54157415653504889fb4c8db3c8010000",20,
                                              uintptr_t(&AfterStatus),"diagnostic:fighter-status-inputs");
    auto& patches = JStarsMods::plan.patches;
    patches.reserve(patches.size()+4);
    patches.push_back(std::move(flags)); patches.push_back(std::move(input)); patches.push_back(std::move(message));
    image_base=base; image_size=size;
    original_setter=flag_code.release(); original_finalizer=input_code.release(); original_message=message_code.release();
    patches.push_back(std::move(status));
    original_after_status=status_code.release();
    JStarsRollbackHealthHooks::describe_damage_message=[](uintptr_t fighter, JStarsRollbackHealthHooks::DamageOrigin& origin) noexcept {
        if (auto* scope=MessageScope::active; scope && scope->envelope) {
            origin.has_message=Fetch(scope->envelope,0x10,origin.message_header) && origin.message_header[0]==scope->code;
            origin.same_fighter=origin.has_message && scope->fighter==fighter;
        }
    };
}
}
