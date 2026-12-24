// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

// Included inside JStarsTraining::Live after the tagged roster and native accessors.
inline EntryHook tag_cpu_events_hook,tag_cpu_perception_hook,tag_cpu_plan_hook;
using TagAiUpdate=void(__attribute__((sysv_abi))*)(uintptr_t);
inline TagAiUpdate tag_cpu_events_override{};

inline int TagAiActor(uintptr_t ai){
    const auto descriptor=ai?TagNativeField<uintptr_t>(ai+0x38):0;
    return descriptor?TagNativeField<int>(descriptor):-1;
}

inline uintptr_t NativeCpuAi(int source){
    if(unsigned(source)>=6)return 0;
    const auto context=Read<uintptr_t>(base+0x7e4cf8);
    if(!context)return 0;
    // The stock input path passes the manager returned by 0x7310, which
    // loads the pointer at context+8. The field itself is not a list head.
    const auto registry=Read<uintptr_t>(context+8);
    if(!Readable(registry,sizeof(uintptr_t)))return 0;
    using Lookup=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    return Function<Lookup>(0xc570)(registry,source);
}

inline uintptr_t TagCpuAi(int actor){
    const auto input=TrainingInputRole(actor);
    if(input.route!=3)return 0;
    const auto ai=NativeCpuAi(input.source);
    return TagAiActor(ai)==actor?ai:0;
}

inline bool TagAiTargetAvailable(uintptr_t ai){
    const int actor=TagAiActor(ai);
    if(actor<0 || TagReserveSeat(actor))return false;
    const auto descriptor=TagNativeField<uintptr_t>(ai+0x38);
    const auto fighter=TagNativeField<uintptr_t>(descriptor+0x18);
    if(!fighter || TagNativeField<uintptr_t>(fighter)!=base+0x7b1620 ||
       TagNativeField<int>(fighter+JStarsTag::HealthOffset)<=0)return false;
    using Flag=int(__attribute__((sysv_abi))*)(uintptr_t,int);
    const auto flag=TagNativeField<Flag>(base+0x7b1620+0x30);
    return flag && !flag(fighter,5) && !flag(fighter,TagUntargetableFlag) && !flag(fighter,TagExcludeFromTargetListFlag);
}

inline uintptr_t TagAiRelationActor(uintptr_t relation){
    return relation?TagNativeField<uintptr_t>(relation+0x18):0;
}

inline uintptr_t SelectCpuTagRelation(uintptr_t ai,int preferred){
    const int team=TagNativeField<int>(ai+0x2c);
    uintptr_t best{};
    int highest{};
    auto node=TagNativeField<uintptr_t>(ai+0x60);
    for(unsigned count=0;node && count<24;++count,node=TagNativeField<uintptr_t>(node+8)){
        const auto relation=TagNativeField<uintptr_t>(node+0x10);
        const auto candidate=TagAiRelationActor(relation);
        if(!candidate || TagNativeField<int>(candidate+0x2c)==team || !TagAiTargetAvailable(candidate))continue;
        if(TagAiActor(candidate)==preferred)return relation;
        int score=(TagNativeField<int>(relation+0x28)+TagNativeField<int>(relation+0x2c))/2;
        for(size_t offset=0x30;offset<=0x40;offset+=4)score+=TagNativeField<int>(relation+offset);
        if(!best || score>highest){best=relation;highest=score;}
    }
    return best;
}

inline int ActiveTagReplacement(int actor,uint64_t roster){
    if(actor<0)return -1;
    if(actor+1==int((roster>>12)&0xfff))return int(roster&0xfff)-1;
    if(actor+1==int((roster>>36)&0xfff))return int((roster>>24)&0xfff)-1;
    return -1;
}

inline void ReconcileCpuTagRelations(uintptr_t ai,uint64_t roster,bool handoff=false){
    if(!roster || !ai || !(TagNativeField<unsigned>(ai+0x24)&2) || TagReserveSeat(TagAiActor(ai)))return;
    const auto previous=TagNativeField<uintptr_t>(ai+0x78);
    const auto target=TagAiRelationActor(previous);
    const int team=TagNativeField<int>(ai+0x2c);
    if(!TagAiTargetAvailable(target) || TagNativeField<int>(target+0x2c)==team){
        const auto next=SelectCpuTagRelation(ai,ActiveTagReplacement(TagAiActor(target),roster));
        std::memcpy(reinterpret_cast<void*>(ai+0x78),&next,sizeof(next));
        // Retire the observations associated with the previous target. Native
        // aiming and movement will sample the replacement on this update.
        constexpr int no_target_information=0;
        std::memcpy(reinterpret_cast<void*>(ai+0xb4),&no_target_information,sizeof(no_target_information));
        if(handoff && next && next!=previous)
            std::memcpy(reinterpret_cast<void*>(ai+0xa8),&no_target_information,sizeof(no_target_information));
    }
    for(const size_t offset:{0x80,0x88}){
        const auto relation=TagNativeField<uintptr_t>(ai+offset);
        if(!relation || TagAiTargetAvailable(TagAiRelationActor(relation)))continue;
        constexpr uintptr_t none=0;
        std::memcpy(reinterpret_cast<void*>(ai+offset),&none,sizeof(none));
        if(offset==0x80){
            constexpr uint64_t no_distance=0;
            std::memcpy(reinterpret_cast<void*>(ai+0x148),&no_distance,sizeof(no_distance));
        }
    }
}

inline void __attribute__((sysv_abi)) CpuTagAiEvents(uintptr_t ai){
    const auto native=tag_cpu_events_override?tag_cpu_events_override:JStarsGuest::Cast<TagAiUpdate>(tag_cpu_events_hook.Original());
    native(ai);
    ReconcileCpuTagRelations(ai,tag_active_pair.load(std::memory_order_relaxed));
}

inline void __attribute__((sysv_abi)) CpuTagAiPlan(uintptr_t planner){
    const auto native=JStarsGuest::Cast<TagAiUpdate>(tag_cpu_plan_hook.Original());
    if(!tag_active_pair.load(std::memory_order_relaxed)){
        native(planner);
        return;
    }
    const auto ai=TagNativeField<uintptr_t>(planner+0x1778);
    auto* mode=reinterpret_cast<unsigned*>(planner+0x80);
    constexpr unsigned acquire_plan=0,clear_plan=2;
    if(*mode>=clear_plan || (ai && TagNativeField<uintptr_t>(ai+0x78))){
        native(planner);
        return;
    }
    // Native predicates assume a current target. Clear queued input through
    // the native idle path, then let the next target start a fresh plan.
    // Perception and target selection run before this planner update.
    *mode=clear_plan;
    native(planner);
    *mode=acquire_plan;
}

inline int __attribute__((sysv_abi)) CpuTagPerception(uintptr_t observer,uintptr_t other,uintptr_t context){
    // Native 0x8840 skips classifications outside 2 through 7. This leaves
    // relationship and event ownership intact for real hits across a handoff.
    if(tag_active_pair.load(std::memory_order_relaxed) && TagReserveSeat(TagAiActor(other)))return 0;
    using Evaluate=int(__attribute__((sysv_abi))*)(uintptr_t,uintptr_t,uintptr_t);
    return JStarsGuest::Cast<Evaluate>(tag_cpu_perception_hook.Original())(observer,other,context);
}

inline void RefreshCpuTagRoster(){
    const auto roster=tag_active_pair.load(std::memory_order_relaxed);
    for(int shift:{0,24,52}){
        const int actor=int((roster>>shift)&0xfff)-1;
        if(actor>=0)ReconcileCpuTagRelations(TagCpuAi(actor),roster,true);
    }
}

inline int CpuTagTarget(uintptr_t ai){
    const auto relation=TagAiRelationActor(TagNativeField<uintptr_t>(ai+0x78));
    return TagAiTargetAvailable(relation)?TagAiActor(relation):-1;
}
