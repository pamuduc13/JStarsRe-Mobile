// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "training_runtime.hpp"
#include "replus_motion_probe.hpp"

namespace JStarsJustaway {
using JStarsMotionProbe::Field;
using ActorQuery=int(__attribute__((sysv_abi))*)(int);
inline constexpr int Character=28;
inline constexpr float TurnDegreesPerSecond=180.f;
inline JStarsTraining::EntryHook ballistic_update;
inline uintptr_t image_base{};

template<class T> auto Native(uintptr_t rva){
    return JStarsGuest::Cast<T>(image_base+rva);
}

inline bool FlyingBomb(const void* record){
    // Effect 12 is Justaway. Planted/detonating versions can use the same
    // effect, but have neither a positive launch speed nor ballistic gravity.
    return record && Field<int16_t>(record,2)==12 && Field<int16_t>(record,4)==-1 &&
        Field<float>(record,0xc)>0.f && Field<float>(record,0x50)>0.f;
}

inline int ActiveTagFighter(int actor,uint64_t roster){
    if(actor<0)return -1;
    const auto id=[roster](unsigned shift){return int((roster>>shift)&0xfff)-1;};
    if(actor==id(12))return id(0);
    if(actor==id(36))return id(24);
    return actor;
}

inline int AimTarget(int owner,int team,int action,int launch_target){
    using namespace JStarsTraining::Live;
    if(static_cast<unsigned>(team)>1)return -1;
    const auto roster=tag_active_pair.load(std::memory_order_relaxed);
    const auto opponent=[&](int candidate){
        const int actor=ActiveTagFighter(candidate,roster);
        const auto target=TagFighterComponent(image_base,actor,6,0x7b1620);
        using Flag=int(__attribute__((sysv_abi))*)(int,int);
        return target && Read<int>(target+0x28)==1-team && Read<int>(target+0xac)>0 &&
            !Native<Flag>(0x40220)(actor,TagExcludeFromTargetListFlag)?actor:-1;
    };

    int caller=ActiveTagFighter(owner,roster);
    // Native Support saves the actor that made the call at component +2c.
    // The reserve's own targeting may still refer to a previous stint on field.
    if(action>=109 && action<=128 && caller==owner){
        const auto support=TagFighterComponent(image_base,owner,14,0x7b1520);
        if(Readable(support,0x30)){
            const int requester=ActiveTagFighter(Read<int>(support+0x2c),roster);
            const auto fighter=TagFighterComponent(image_base,requester,6,0x7b1620);
            if(fighter && Read<int>(fighter+0x28)==team)caller=requester;
        }
    }
    if(caller>=0 && caller!=owner){
        const int target=opponent(Native<ActorQuery>(0x3dd40)(caller));
        if(target>=0)return target;
    }
    return opponent(launch_target);
}

inline void __attribute__((sysv_abi)) Update(void* projectile){
    const auto original=reinterpret_cast<JStarsMotionProbe::Update>(ballistic_update.Original());
    original(projectile);
    const auto* record=Field<const void*>(projectile,0x38);
    const int effect=Field<int>(projectile,0x14);
    if(effect<0 || Field<int>(projectile,0x2c)!=0 ||
       (Field<int>(projectile,0x254)!=-1 && Field<int>(projectile,0x258)!=-1) ||
       !FlyingBomb(record) || !(Field<float>(projectile,0x250)>0.f))return;

    using namespace JStarsTraining::Live;
    const int owner=Field<int>(projectile,8);
    const auto fighter=TagFighterComponent(image_base,owner,6,0x7b1620);
    if(!fighter || Read<int>(fighter+0x3c)!=Character)return;
    const int team=Read<int>(fighter+0x28);
    if(static_cast<unsigned>(team)>1)return;

    const int target=AimTarget(owner,team,Field<int>(projectile,0x270),Field<int>(projectile,0xc));
    alignas(16) std::array<float,4> point{};
    using Position=int(__attribute__((sysv_abi))*)(float*,int);
    const bool tracking=target>=0 && Native<Position>(0x3d1d0)(point.data(),target) &&
        std::ranges::all_of(point,[](float value){return std::isfinite(value);});
    if(tracking){
        point[1]+=Field<float>(record,0x3c);
        using SetPoint=void(__attribute__((sysv_abi))*)(int,const float*);
        Native<SetPoint>(0x2451f0)(effect,point.data());
    }
    // The effect integrates its own bounded 3D turn. This setter divides by
    // live Hz, so the turn per second agrees with both frame-rate modes.
    using Turn=void(__attribute__((sysv_abi))*)(int,float);
    Native<Turn>(0x245190)(effect,tracking?TurnDegreesPerSecond:0.f);
}

inline void Prepare(uintptr_t base,size_t size){
    if(!JStarsMotionProbe::fast_r2_animations)return;
    auto patch=ballistic_update.Prepare(base,size,0x7f5c0,
        JStarsMods::Hex("554889e541574156534881ec88000000"),JStarsGuest::Address(&Update));
    patch.owner="replus:gintoki-justaway-tracking";
    image_base=base;
    JStarsMods::plan.patches.push_back(std::move(patch));
}
}
