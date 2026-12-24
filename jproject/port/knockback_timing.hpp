// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_motion_probe.hpp"
#include <mutex>
#ifdef JSTARS_PRIVATE_ROLLBACK
#include "rollback_sort_access.hpp"
#include <optional>
#endif
namespace JStarsKnockback {
using JStarsMotionProbe::Field;
inline JStarsTraining::EntryHook decay_hook;
struct Tail {const void* actor{};std::array<unsigned char,16> velocity{};float damping{},hold{};bool repeat{},authored_pair{};};
inline thread_local std::array<Tail,24> tails;
// Set once before guest threads start. Offline keeps its accepted TLS path;
// online decay history belongs to the actor, not whichever worker runs a tick.
inline bool networked=false;
inline std::array<Tail,24> network_tails;
inline std::array<std::mutex,24> network_tail_mutexes;
#ifdef JSTARS_PRIVATE_ROLLBACK
inline bool checkpoint_tails=false;
#endif
inline void ResetNetworkTails() {
#ifdef JSTARS_PRIVATE_ROLLBACK
    std::optional<JStarsRollback::ActivityGate::NativeCall> checkpoint;
    if(checkpoint_tails)checkpoint.emplace(JStarsRollback::world_access);
#endif
    for (size_t id=0; id<network_tails.size(); ++id) {
        std::lock_guard lock(network_tail_mutexes[id]);
        network_tails[id]={};
    }
}
using Tick=void(__attribute__((sysv_abi)) *)(void*);
using Character=int(__attribute__((sysv_abi)) *)(int);
inline Character character_for_actor{};
inline bool TsunaChainImpulse(const void* actor) {
    if(Field<int>(actor,0x11c)!=89||Field<int>(actor,0xdc)!=2||!character_for_actor)return false;
    const float speed=Field<float>(actor,0xd4), damping=Field<float>(actor,0xd8);
    if(!((speed==18.f&&damping==18.f)||(speed==17.f&&damping==9.f)))return false;
    const int source=Field<int>(actor,0xd0);
    return static_cast<unsigned>(source)<tails.size()&&character_for_actor(source)==36;
}
inline void AdvanceTail(void* actor,Tick native,Tail& tail) {
    auto* bytes=static_cast<unsigned char*>(actor);
    const float dt=Field<float>(actor,0xbe4),damping=Field<float>(actor,0xad0);
    if(dt==0.f){native(actor);return;}
    const int action=Field<int>(actor,0xb4);
    const bool reaction=(action>=47&&action<=79)||action==130||action==132||action==133;
    const float hold=Field<float>(actor,0xad4);
    const bool same=tail.actor==actor&&tail.damping==damping&&
        std::memcmp(tail.velocity.data(),bytes+0xa80,16)==0;
    if(JStarsRate::mode==60&&std::abs(dt-1.f/60.f)<=.0000001f&&reaction&&TsunaChainImpulse(actor)){
        const bool second=same&&tail.authored_pair&&tail.hold==hold&&tail.repeat;
        // Native displacement was already committed at 60 Hz. Keep both
        // half-steps at the original pre-decay speed, then advance the
        // authored hold and decay with one native 30 Hz update.
        if(second){
            constexpr float stock_step=1.f/30.f;
            std::memcpy(bytes+0xbe4,&stock_step,4);native(actor);
            std::memcpy(bytes+0xbe4,&dt,4);
        }
        tail.actor=actor;tail.damping=damping;tail.hold=Field<float>(actor,0xad4);
        tail.repeat=!second;tail.authored_pair=true;
        std::memcpy(tail.velocity.data(),bytes+0xa80,16);
        return;
    }
    if(tail.authored_pair)tail={};
    if(JStarsRate::mode!=60||std::abs(dt-1.f/60.f)>.0000001f||
       !(damping>0.f&&damping<10000.f)||Field<float>(actor,0xad4)>0.f||(!reaction&&!same)) {
        tail={};native(actor);return;
    }
    if(!same||!tail.actor)tail={};
    if(!tail.repeat) {
        // Two 60 Hz displacement samples share one original 30 Hz decay.
        // Native factor becomes max(0,1-d/30); the intervening sample repeats
        // that velocity. Hold clocks and all other motion remain at live Hz.
        const float authored=damping*2.f;
        std::memcpy(bytes+0xad0,&authored,4);native(actor);
        std::memcpy(bytes+0xad0,&damping,4);
    }
    tail.actor=actor;tail.damping=damping;tail.repeat=!tail.repeat;
    std::memcpy(tail.velocity.data(),bytes+0xa80,16);
}
inline void Advance(void* actor,Tick native) {
    const int id=Field<int>(actor,8);
    if(static_cast<unsigned>(id)>=tails.size()){native(actor);return;}
    if(networked || JStarsGalleryReplayInput::ReplayingOnline()){
#ifdef JSTARS_PRIVATE_ROLLBACK
        std::optional<JStarsRollback::ActivityGate::NativeCall> checkpoint;
        if(checkpoint_tails)checkpoint.emplace(JStarsRollback::world_access);
#endif
        std::lock_guard lock(network_tail_mutexes[id]);
        AdvanceTail(actor,native,network_tails[id]);
    }else AdvanceTail(actor,native,tails[id]);
}
inline void __attribute__((sysv_abi)) Decay(void* actor) {
    Advance(actor,JStarsGuest::Cast<Tick>(decay_hook.Original()));
}
inline void __attribute__((sysv_abi)) EventDecay(void* actor) {
    static std::atomic<bool> reported{};
    if(!reported.load(std::memory_order_relaxed)&&!reported.exchange(true,std::memory_order_relaxed))std::fputs("JSTARS_KNOCKBACK live event decay reached\n",stderr);
    Decay(actor);
}
inline void __attribute__((sysv_abi)) CommitDecay(void* actor) {
    static std::atomic<bool> reported{};
    if(!reported.load(std::memory_order_relaxed)&&!reported.exchange(true,std::memory_order_relaxed))std::fputs("JSTARS_KNOCKBACK live commit decay reached\n",stderr);
    Decay(actor);
}
inline void InlinePatch(size_t begin,size_t end,size_t continuation,const char* expected,uintptr_t callback) {
    const auto before=JStarsMods::Hex(expected);
    JStarsMods::Require(before.size()==end-begin,"knockback inline span mismatch");
    // Both native parent frames are 16-byte aligned at these call sites.
    // RBX owns the actor. The continuation uses only preserved callee-saved
    // registers; its epilogue and stack cookie remain native.
    auto after=JStarsMods::Hex("4889df48b80000000000000000ffd0e900000000");
    std::memcpy(after.data()+5,&callback,8);
    const int32_t relative=static_cast<int32_t>(continuation-begin-after.size());
    std::memcpy(after.data()+after.size()-4,&relative,4);
    after.resize(before.size(),0x90);
    JStarsMods::plan.patches.push_back({"builtin-fps60:live-knockback-decay",begin,before,after});
}
inline void Prepare(uintptr_t base,size_t size) {
    if(JStarsRate::mode!=60)return;
    character_for_actor=JStarsGuest::Cast<Character>(base+0x3cd40);
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&ResetNetworkTails),
        "network knockback battle lifecycle");
    auto patch=decay_hook.Prepare(base,size,0x2e5c0,
        JStarsMods::Hex("c5fa108fd40a0000c5f857c0c5f82ec8"),JStarsGuest::Address(&Decay));
    patch.owner="builtin-fps60:knockback-decay-cadence";JStarsMods::plan.patches.push_back(std::move(patch));
    InlinePatch(0x2d656,0x2d685,0x2d918,"c5fa108bd40a0000c5f857c0c5f82ec80f869d000000c5f25c8be40b0000c5f25fc0c5fa1183d40a0000e993020000",JStarsGuest::Address(&EventDecay));
    InlinePatch(0x2d709,0x2d7a5,0x2d918,"c5fa108bd00a0000c5f82ec10f87fd010000c5f25983e40b0000c5fa100dbd035300c5f25cd0c5fac2c101c5f854c2c5f970c000c4e3790c05a905530008c5f85983800a0000c5f82983800a0000c5f859c0c5f970c855c5f858c9c5f970c0aac5f858c1c5f057c9c5f82ec17616c5fa51c0c5fa100d69035300c5f82ec80f868b010000488d053c645100c5f82800c5f82983800a0000e973010000",JStarsGuest::Address(&EventDecay));
    InlinePatch(0x2dd64,0x2dd8f,0x2de22,"c5fa108bd40a0000c5f857c0c5f82ec87619c5f25c8be40b0000c5f25fc0c5fa1183d40a0000e993000000",JStarsGuest::Address(&CommitDecay));
    InlinePatch(0x2dd8f,0x2de22,0x2de22,"c5fa108bd00a0000c5f82ec10f8781000000c5f25983e40b0000c5fa100d47fd5200c5f25cd0c5fac2c101c5f854c2c5f970c000c4e3790c0543ff520008c5f85983800a0000c5f82983800a0000c5f859c0c5f970c855c5f858c9c5f970c0aac5f858c1c5f057c9c5f82ec17612c5fa51c0c5fa100df3fc5200c5f82ec87613488d05ba5d5100c5f82800c5f82983800a0000",JStarsGuest::Address(&CommitDecay));
}
}
