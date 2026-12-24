// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_limit_burst.hpp"
#include "training_runtime.hpp"

namespace JStarsCharacterCharge {
using JStarsMotionProbe::Field;
inline uintptr_t base{};
struct Track {const void* state{};const void* context{};const void* fighter{};int id=-1;};
inline std::array<Track,JStarsMotionProbe::battle_entity_slots> tracks{};
inline void (*previous_track)(const void*,const void*){};
inline float (*previous_scale)(const void*){};
inline float (*previous_clock)(const void*){};
inline bool (*previous_branch)(void*,const void*){};
inline void (*previous_rates)(const void*,std::array<int,3>&){};
inline void Rates(const void* fighter,std::array<int,3>& rates){
    if(previous_rates)previous_rates(fighter,rates);
    const auto* owner=Field<const void*>(fighter,0x10);
    const int id=owner?Field<int>(owner,8):-1;
    if(unsigned(id)>=tracks.size() || JStarsMotionProbe::FindFighterComponent(id)!=fighter)return;
    if(JStarsLimitBurst::bursts[id].phase!=JStarsLimitBurst::Phase::Idle){
        // ChargeMax's authored resource action runs independently of FEFF.
        // Filter gains at the actual resource tick; retain native costs.
        for(auto& rate:rates)rate=std::min(rate,0);
        return;
    }
    const int character=Field<int>(fighter,0x3c);
    const bool healthy_yamada=character==38 && Field<int>(fighter,0xac)*2>Field<int>(fighter,0xb4);
    using JStarsBurstTypes::StaminaPenalty;
    const auto penalty=JStarsBurstTypes::StaminaBurstPenalty(id,fighter);
    if(!healthy_yamada && penalty==StaminaPenalty::None)return;
    using Action=int(__attribute__((sysv_abi))*)(int);
    const int action=JStarsGuest::Cast<Action>(base+0x3fbe0)(id);
    if(healthy_yamada && action==JStarsLimitBurst::ChargeAction){
        using Stat=const void*(__attribute__((sysv_abi))*)(int,int);
        if(const auto* authored=JStarsGuest::Cast<Stat>(base+0x3f460)(id,action)){
            // Healthy Yamada uses his authored rate. Below half HP keeps
            // his existing trait before any Stamina Burst penalty.
            for(int i=0;i<2;++i){
                const int rate=Field<int>(authored,0x18+i*4);
                if(rate>=0 && rate<=2000)rates[i]=std::min(rates[i],rate*100);
            }
        }
    }
    // Toriko's Eat Meat actions are also active stamina charge.
    const bool charging=action==JStarsLimitBurst::ChargeAction || (character==13 && (action==93 || action==94));
    if(charging && penalty!=StaminaPenalty::None)
        for(int i=0;i<2;++i)if(rates[i]>0)rates[i]/=JStarsBurstTypes::BurstChargeDivisor;
    if(penalty==StaminaPenalty::DelayedPassive){
        // The third rate restores stamina automatically when the gauge is broken.
        rates[2]=std::min(rates[2],0);
        if(!charging)for(int i=0;i<2;++i)rates[i]=std::min(rates[i],0);
    }
}
inline bool ActualCharge(int id,const void* context,int character){
    if(unsigned(id)>=tracks.size() || !context || Field<uintptr_t>(context,0)!=base+0x7aef10 ||
       Field<int>(context,8)!=id || JStarsLimitBurst::bursts[id].phase!=JStarsLimitBurst::Phase::Idle)return false;
    const auto* row=Field<const void*>(context,0x30);
    row=row?Field<const void*>(row,0x50):nullptr;
    if(!row || Field<int>(row,0)!=83)return false;
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
    return fighter && Field<int>(fighter,0xac)>0 && Field<int>(fighter,0x3c)==character;
}
inline float Clock(const void* context){
    const float inherited=previous_clock?previous_clock(context):1.f;
    const int id=Field<int>(context,8);
    return ActualCharge(id,context,4)?inherited*2.f:inherited;
}
struct Fill {
    const void* fighter{};
    const void* context{};
    int start{};
    int scheduled{};
    int penalized_gain{};
};
inline std::array<Fill,JStarsMotionProbe::battle_entity_slots> fills{};
inline void ApplyFill(int id,void* fighter,const void* context,int maximum,float fraction){
    auto& fill=fills[id];
    if(fill.fighter!=fighter || fill.context!=context){
        const int start=Field<int>(fighter,0xb8);
        fill={fighter,context,start,start};
    }
    const int value=fill.start+int((maximum-fill.start)*fraction);
    if(value>fill.scheduled){
        if(JStarsBurstTypes::StaminaBurstPenalty(id,fighter)!=JStarsBurstTypes::StaminaPenalty::None)
            fill.penalized_gain+=value-fill.scheduled;
        fill.scheduled=value;
    }
    // Count only new scripted gain during the penalty. Finishing the pose
    // or waiting for expiry cannot restore previously withheld stamina.
    const int unpenalized=fill.scheduled-fill.penalized_gain;
    const int current=std::min(maximum,std::max(Field<int>(fighter,0xb8),
        unpenalized+fill.penalized_gain/JStarsBurstTypes::BurstChargeDivisor));
    const std::array<int,2> meter{current,std::max(Field<int>(fighter,0xbc),current)};
    std::memcpy(static_cast<unsigned char*>(fighter)+0xb8,meter.data(),sizeof(meter));
}
inline void ChargeFlow(const void* context){
    const int id=Field<int>(context,8);if(unsigned(id)>=fills.size())return;
    auto& fill=fills[id];
    const auto* pose=Field<const void*>(context,0x50);
    if(!ActualCharge(id,context,6) || !pose){fill={};return;}
    const int clip=Field<int16_t>(pose,0);
    auto* fighter=const_cast<void*>(JStarsMotionProbe::FindFighterComponent(id));
    if(JStarsBurstTypes::StaminaLocked(id)){fill={};return;}
    if(clip==13){fill={};return;}
    if(clip!=14 && clip!=15){fill={};return;}
    using Elapsed=float(__attribute__((sysv_abi))*)(const void*);
    const float seconds=JStarsGuest::Cast<Elapsed>(base+0x2f2c50)(static_cast<const unsigned char*>(context)+0x10);
    // Stock action83's looping charge exits after 50 authored frames.
    const float fraction=clip==15?1.f:std::clamp(seconds/(50.f/30.f),0.f,1.f);
    ApplyFill(id,fighter,context,200000,fraction);
}
inline void TrackAnimation(const void* runner,const void* context){
    if(previous_track)previous_track(runner,context);
    ChargeFlow(context);
    const int id=Field<int>(context,8);
    if(unsigned(id)>=tracks.size())return;
    auto& track=tracks[id];track={};
    if(!ActualCharge(id,context,4))return;
    using Lookup=const void*(__attribute__((sysv_abi))*)(int);
    using State=const void*(__attribute__((sysv_abi))*)(const void*);
    const auto* model=JStarsGuest::Cast<Lookup>(base+0x3cec0)(id);
    if(model)track={JStarsGuest::Cast<State>(base+0x321ef0)(model),context,JStarsMotionProbe::FindFighterComponent(id),id};
}
inline float AnimationScale(const void* state){
    const float inherited=previous_scale?previous_scale(state):1.f;
    for(const auto& t:tracks)if(t.state==state && t.context && JStarsMotionProbe::FindFighterComponent(t.id)==t.fighter && ActualCharge(t.id,t.context,4))return inherited*2.f;
    return inherited;
}
inline bool NativeMadaraFinish(const void* context,const void* edge){
    const auto* resource=Field<const void*>(context,0x30);
    const auto* group=Field<const void*>(context,0x38);
    const auto* pose=Field<const void*>(context,0x50);
    if(!resource || !group || !pose || !edge || Field<int16_t>(pose,0)!=15 ||
       Field<uint32_t>(resource,0x18)!=8 || Field<uint32_t>(resource,0x28)!=8 ||
       Field<uint32_t>(resource,0x68)!=6)return false;
    const auto* groups=Field<const unsigned char*>(resource,0x10);
    const auto* edges=Field<const unsigned char*>(resource,0x20);
    const auto* poses=Field<const unsigned char*>(resource,0x60);
    if(!groups || !edges || !poses || group!=groups+2*8 || pose!=poses+60 ||
       Field<uint16_t>(group,0)!=2 || Field<uint16_t>(group,6)!=1)return false;
    const auto first=Field<uint16_t>(group,4);
    // Actual 006 action83 group2 ends with {group=0, selector=1, link=1}.
    // The old selector=0 test could never match this native charge completion.
    return first<4 && edge==edges+first*8 && Field<uint8_t>(edge,0)==0 &&
        Field<uint8_t>(edge,1)==1 && Field<uint16_t>(edge,2)==1;
}
inline bool Complete(void* runner,const void* edge){
    if(previous_branch && previous_branch(runner,edge))return true;
    const auto* context=edge?Field<const void*>(runner,0xd0):nullptr;
    if(!context || Field<uintptr_t>(context,0)!=base+0x7aef10)return false;
    const int id=Field<int>(context,8);
    if(!ActualCharge(id,context,6) || !NativeMadaraFinish(context,edge))return false;
    auto* fighter=const_cast<void*>(JStarsMotionProbe::FindFighterComponent(id));
    using Maximum=int(__attribute__((sysv_abi))*)(const void*);
    const int maximum=JStarsGuest::Cast<Maximum>(base+0x5e1b0)(fighter);
    if(maximum>0 && maximum<=200000 && !JStarsBurstTypes::StaminaLocked(id)){
        ApplyFill(id,fighter,context,maximum,1.f);
        const int current=Field<int>(fighter,0xb8), capacity=Field<int>(fighter,0xbc);
        JStarsLatency::Record("madara_charge_complete",id,current,capacity);
        std::fprintf(stderr,"JSTARS_MADARA_CHARGE complete actor=%d current=%d capacity=%d native_selector=1\n",id,current,capacity);
    }
    return false;
}
inline void Prepare(uintptr_t address){
    if(!JStarsMotionProbe::fast_r2_animations)return;
    base=address;
    previous_track=JStarsMotionProbe::track_extra_animation;JStarsMotionProbe::track_extra_animation=&TrackAnimation;
    previous_scale=JStarsMotionProbe::extra_animation_scale;JStarsMotionProbe::extra_animation_scale=&AnimationScale;
    previous_clock=JStarsMotionProbe::action_clock_scale;JStarsMotionProbe::action_clock_scale=&Clock;
    previous_branch=JStarsEffortAction::additional_branch;JStarsEffortAction::additional_branch=&Complete;
    previous_rates=JStarsTraining::Live::stamina_rate_filter;JStarsTraining::Live::stamina_rate_filter=&Rates;
}
}
