// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_justaway.hpp"
#include "replus_motion_probe.hpp"

namespace JStarsVoltage {
inline constexpr size_t GainRva=0x8f2d0;
inline constexpr size_t BeginRva=0x8f8d0;
inline constexpr size_t CombatAwardReturnRva=0x7b089;
inline constexpr size_t ExternalAppearanceScanReturnRva=0x93fd7;
inline constexpr char GainBytes[]=
    "83bf50010000007429837f080075234863c631c903948740010000780e81fa4c1d0000b94c1d00000f4eca898c8740010000c3";
inline uintptr_t image{};
inline JStarsTraining::EntryHook gain_hook, begin_hook;
inline bool (*retained_appearance)(const void*){};

inline int __attribute__((noinline,sysv_abi)) ExternalAppearance(const void* appearance) {
    const bool external=JStarsBurstTypes::Read<int>(appearance,0x3f4)>99;
    // Native Burst cleanup treats an external model as an active cut-in.
    // A depowered Yusuke keeps that model, with the gameplay form at zero.
    // Ignore that precise retained appearance only in the cinematic scan.
    if(external && retained_appearance &&
       reinterpret_cast<uintptr_t>(__builtin_return_address(0))==image+ExternalAppearanceScanReturnRva &&
       JStarsBurstTypes::Read<int>(appearance,0x3f0)==0 &&
       retained_appearance(appearance))return 0;
    return external;
}

struct Transformation {
    const void* pose{};
    float frame{}, held_seconds{};
};
struct Activation {
    const void* gauge{};
    uint64_t round{}, started{};
    std::array<const void*, JStarsBurstTypes::ActorSlots> knocked_out{};
    std::array<Transformation, JStarsBurstTypes::ActorSlots> transformations{};
};
inline Activation activation;

inline bool HoldTransformation(const void* gauge) {
    using JStarsBurstTypes::Read;
    const int team=Read<int>(gauge,0x10);
    const float step=Read<float>(gauge,0x34);
    if(gauge!=JStarsBurstTypes::Voltage() || Read<int>(gauge,8)!=3 || static_cast<unsigned>(team)>=2 ||
       !(step>0.f) || !std::isfinite(step))return false;
    using Clock=float (__attribute__((sysv_abi)) *)(const void*);
    const auto frame_at=JStarsGuest::Cast<Clock>(image+0x4c100);
    const auto frame_count=JStarsGuest::Cast<Clock>(image+0x4c140);
    const auto tags=JStarsTraining::Live::tag_active_pair.load(std::memory_order_relaxed);
    // Every native transform phase fits within this budget, including
    // Yusuke's 30+128+40 frames and the blend between phases. Its owner is
    // the actor's Burst activation, so swapping pose/model objects cannot
    // create a new pause allowance while the same gauge is running.
    constexpr float TransformationBudget=8.f;
    for(const int id:JStarsTraining::Live::TeamFighters(team)) {
        if(static_cast<unsigned>(id)>=activation.transformations.size() ||
           JStarsJustaway::ActiveTagFighter(id,tags)!=id)continue;
        const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
        if(Read<int>(fighter,0xac)<=0 || (Read<uint8_t>(fighter,0x80)&0x20))continue;
        const auto* model=static_cast<const unsigned char*>(JStarsMotionProbe::LandingComponent(id,3,0x7b1340));
        if(!model)continue;
        const auto* runner=model+0x7c0;
        const auto* context=Read<const void*>(runner,0xd0);
        const auto* resource=runner+0x10;
        if(Read<uintptr_t>(runner,0)!=image+0x7aeea0 || Read<uintptr_t>(context,0)!=image+0x7aef10 ||
           Read<int>(context,8)!=id || Read<const void*>(context,0x30)!=resource || Read<int>(context,0x18)!=1)
            continue;
        const auto* action=Read<const void*>(resource,0x50);
        const auto* group=Read<const void*>(context,0x38);
        const auto* pose=Read<const void*>(context,0x50);
        const auto* poses=Read<const unsigned char*>(resource,0x60);
        const auto index=Read<uint16_t>(group,2);
        const int clip=Read<int16_t>(pose,0);
        if(clip<16 || clip>18 || !action || Read<int>(action,0)!=Read<int>(model,0x594) ||
           Read<uint16_t>(group,0)!=2 || !poses || index>=Read<unsigned>(resource,0x68)/2 || pose!=poses+60*index)
            continue;
        const float frame=frame_at(context);
        const float end=frame_count(context);
        if(!std::isfinite(frame) || !std::isfinite(end) || frame<0.f || frame>=end)continue;
        auto& motion=activation.transformations[id];
        if(motion.held_seconds>=TransformationBudget || (motion.pose==pose && frame<=motion.frame))continue;
        motion.pose=pose;
        motion.frame=frame;
        motion.held_seconds+=step;
        return true;
    }
    return false;
}

inline bool KnockedOut(const void* fighter) {
    using JStarsBurstTypes::Read;
    return fighter && (Read<int>(fighter,0xac)<=0 || (Read<uint8_t>(fighter,0x80)&0x20));
}

inline void CaptureKnockouts() {
    using namespace JStarsTraining::Live;
    const auto tags=tag_active_pair.load(std::memory_order_relaxed);
    for(int team:{0,1}) {
        for(int id:TeamFighters(team)) {
            const auto slot=static_cast<unsigned>(id);
            if(slot>=activation.knocked_out.size() || JStarsJustaway::ActiveTagFighter(id,tags)!=id)
                continue;
            const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
            if(KnockedOut(fighter))activation.knocked_out[slot]=fighter;
        }
    }
}

inline void CaptureActivationEndOfTick() {
    std::lock_guard lock(JStarsTraining::Live::gate);
    if(activation.gauge && activation.round==JStarsBurstTypes::round_generation.load(std::memory_order_relaxed) &&
       activation.started==JStarsBurstTypes::battle_time.load(std::memory_order_relaxed))
        CaptureKnockouts();
}

inline bool HoldDuringActivation(const void* gauge) {
    const auto round=JStarsBurstTypes::round_generation.load(std::memory_order_relaxed);
    if(activation.gauge!=gauge || activation.round!=round)return false;
    if(HoldTransformation(gauge))return true;
    bool hold=false;
    for(size_t id=0;id<activation.knocked_out.size();++id) {
        auto& candidate=activation.knocked_out[id];
        if(!candidate)continue;
        const auto* fighter=JStarsMotionProbe::FindFighterComponent(static_cast<int>(id));
        if(candidate!=fighter ||
           (JStarsBurstTypes::Read<int>(fighter,0xac)>0 &&
            !(JStarsBurstTypes::Read<uint8_t>(fighter,0x80)&0x30)))candidate=nullptr;
        else hold=true;
    }
    return hold;
}

inline void __attribute__((sysv_abi)) Begin(void* gauge,int team) {
    using Native=void(__attribute__((sysv_abi))*)(void*,int);
    std::lock_guard lock(JStarsTraining::Live::gate);
    activation={};
    if(static_cast<unsigned>(team)<2 && gauge==JStarsBurstTypes::Voltage()) {
        activation.gauge=gauge;
        activation.round=JStarsBurstTypes::round_generation.load(std::memory_order_relaxed);
        activation.started=JStarsBurstTypes::battle_time.load(std::memory_order_relaxed);
        CaptureKnockouts();
    }
    JStarsGuest::Cast<Native>(begin_hook.Original())(gauge,team);
    if(activation.gauge==gauge)CaptureKnockouts();
}

inline void __attribute__((noinline,sysv_abi)) Gain(void* gauge,unsigned team,int amount){
    // This caller owns native battle awards. Direct Training refill and
    // signed meter adjustments retain their explicitly selected team.
    if(amount>0 && team<2 && reinterpret_cast<uintptr_t>(__builtin_return_address(0))==image+CombatAwardReturnRva)
        team^=1;
    using Native=void(__attribute__((sysv_abi))*)(void*,unsigned,int);
    JStarsGuest::Cast<Native>(gain_hook.Original())(gauge,team,amount);
}

inline void Prepare(uintptr_t base,size_t size){
    if(!JStarsMotionProbe::fast_r2_animations)return;
    const auto call=JStarsMods::Hex("e847420100");
    constexpr auto CallRva=CombatAwardReturnRva-5;
    JStarsMods::Require(size>=CombatAwardReturnRva &&
        std::memcmp(reinterpret_cast<const void*>(base+CallRva),call.data(),call.size())==0,
        "unexpected native combat voltage publisher");
    constexpr size_t ScanCallRva=ExternalAppearanceScanReturnRva-6;
    const auto scan=JStarsMods::Hex("ff9000010000");
    JStarsMods::Require(size>=ExternalAppearanceScanReturnRva &&
        std::memcmp(reinterpret_cast<const void*>(base+ScanCallRva),scan.data(),scan.size())==0,
        "unexpected native Burst cinematic scan");
    image=base;
    auto appearance=JStarsMods::Hex("ff25000000000000000000000000");
    const auto callback=JStarsGuest::Address(&ExternalAppearance);
    std::memcpy(appearance.data()+6,&callback,sizeof(callback));
    JStarsMods::plan.patches.push_back({"replus:burst-cleanup-retained-appearance",0x13620,
        JStarsMods::Hex("83bff4030000630f9fc00fb6c0c3"),std::move(appearance)});
    auto patch=gain_hook.Prepare(base,size,GainRva,JStarsMods::Hex(GainBytes),JStarsGuest::Address(&Gain));
    patch.owner="replus:comeback-voltage";
    JStarsMods::plan.patches.push_back(std::move(patch));
    auto begin=begin_hook.Prepare(base,size,BeginRva,JStarsMods::Hex("554889e541574156534883ec284189f6"),
        JStarsGuest::Address(&Begin));
    begin.owner="replus:voltage-respawn-hold";
    JStarsMods::plan.patches.push_back(std::move(begin));
    JStarsTraining::Live::hold_burst_timer=&HoldDuringActivation;
}
}
