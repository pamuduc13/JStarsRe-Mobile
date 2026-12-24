// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_native_battle_input.hpp"
#include "rollback_world_writers.hpp"

namespace JStarsRollback::NativeBattlePresentation {
using JStarsRollbackClockHooks::Detail::Fetch;
using NativeBattleInput::ReplayCommandBatch;

inline uintptr_t title{};
inline bool (*on_suppressed)(uintptr_t) noexcept{};
inline bool (*should_suppress)() noexcept{};
using Update=WorldWriters::Guard<0x9d380,void,void*,int>;

// This interposed object owns the screen-transition opacity. Its only two
// callbacks change opacity, and the dispatcher changes its transition mode.
// Check the actual wrapper and vtable targets before excluding it from replay.
inline bool Fade(uintptr_t image,uintptr_t wrapper) noexcept{
    uintptr_t type{},transition{},transition_type{};
    std::array<uintptr_t,2> methods{};
    return Fetch(wrapper,0,type)&&type==image+0x7b3b80&&
        Fetch(wrapper,8,transition)&&Fetch(transition,0,transition_type)&&transition_type==image+0x7ccb50&&
        Fetch(transition_type,0,methods)&&methods==std::array{image+0x1ee130,image+0x1ee190};
}

inline void __attribute__((sysv_abi)) Interposed(void* wrapper,int mode){
    if(ReplayCommandBatch::Active()&&uintptr_t(__builtin_return_address(0))==title+0x9134b){
        const auto address=uintptr_t(wrapper);
        if(!Fade(title,address)||(on_suppressed&&!on_suppressed(address))){
            ReplayCommandBatch::RejectCurrent();
            return;
        }
        if(should_suppress&&!should_suppress())Update::original(wrapper,mode);
        return;
    }
    Update::original(wrapper,mode);
}

inline void Prepare(uintptr_t image,size_t size){
    title=image;
    constexpr auto prefix="488b7f08e9b73f15000f1f8000000000";
    Bytes bridge=JStarsMods::Hex("488b7f08");
    WorldWriters::Jump(bridge,image+0x1f1340);
    Update::PrepareRelocated(image,size,prefix,"rollback:battle-interposed-fade",std::move(bridge),&Interposed);
}
}
