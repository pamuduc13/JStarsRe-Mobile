// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_motion_probe.hpp"
#include "frame_rate.hpp"
#include "death_beam_repeat_data.hpp"
namespace JStarsDeathBeam {
inline uintptr_t base{};
inline bool (*extra_repeat_clock)(const void*){};
inline void __attribute__((sysv_abi)) Remember(void* projectile,int target){
    const auto* record=Read<const unsigned char*>(projectile,0x38);
    if(!record)return;
    using Add=void(__attribute__((sysv_abi))*)(void*,int,int);
    auto* list=static_cast<unsigned char*>(projectile)+0x150;
    // Preserve the original insertion, duplicate-ID and negative-duration rules.
    JStarsGuest::Cast<Add>(base+0x33a90)(list,target,Read<int16_t>(record,0x94));
    if(Read<int16_t>(record,0x94)!=0)return;
    if(extra_repeat_clock && extra_repeat_clock(projectile)){
        ArmRepeat(list,target);
        return;
    }
    const int owner=Read<int>(projectile,8);
    if(owner<0 || owner>=JStarsMotionProbe::battle_entity_slots)return;
    using Character=int(__attribute__((sysv_abi))*)(int);
    const int character=JStarsGuest::Cast<Character>(base+0x3cd40)(owner);
    const int action=Read<int>(projectile,0x270);
    if(Eligible(JStarsRate::mode,character,{record,232},action) && ArmRepeat(list,target))
        JStarsLatency::Record(character==8?"frieza_beam_repeat_clock":"ultimate_repeat_clock",owner,target,character);
}
inline void __attribute__((sysv_abi)) RememberMelee(void* attack,int target,int duration){
    using Add=void(__attribute__((sysv_abi))*)(void*,int,int);
    auto* list=static_cast<unsigned char*>(attack)+0x58;
    JStarsGuest::Cast<Add>(base+0x33a90)(list,target,duration);
    if(duration!=0 || Read<int>(attack,0x1a0)!=108)return;
    const auto* record=Read<const unsigned char*>(attack,0x48);
    if(record && TorikoFinisherRepeat(JStarsRate::mode,108,{record,156}))ArmRepeat(list,target);
}
inline void Prepare(uintptr_t address){
    if(JStarsRate::mode!=60)return;
    base=address;
    auto bytes=JStarsMods::Hex("ff250000000000000000000000009090");
    const auto callback=JStarsGuest::Address(&Remember);std::memcpy(bytes.data()+6,&callback,8);
    JStarsMods::plan.patches.push_back({"builtin-fps60:frieza-beam-repeat-clock",0x81560,
        JStarsMods::Hex("488b47384885c074134881c750010000"),std::move(bytes)});
    auto melee=JStarsMods::Hex("ff250000000000000000000000009090");
    const auto melee_callback=JStarsGuest::Address(&RememberMelee);std::memcpy(melee.data()+6,&melee_callback,8);
    JStarsMods::plan.patches.push_back({"builtin-fps60:toriko-ultimate-melee-repeat-clock",0x35960,
        JStarsMods::Hex("4883c758e927e1ffff0f1f8000000000"),std::move(melee)});
}
}
