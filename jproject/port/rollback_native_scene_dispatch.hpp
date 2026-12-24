// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_battle_boundary.hpp"
#include "rollback_native_battle_presentation.hpp"
#include "rollback_native_battle_scene.hpp"
#include <thread>

namespace JStarsRollback::NativeSceneDispatch {

using NativeDriver=void(__attribute__((sysv_abi)) *)(void*);
using NativeBattleInput::ReplayCommandBatch;
inline uintptr_t title{};
inline constexpr std::array<uintptr_t,4> DriverReturns{0x9131a,0x9136b,0x9139a,0x913cb};

struct Context {
    uintptr_t root{}, flag_scene{}, flags{}, fade{};
    bool operator==(const Context&) const=default;

    static std::optional<Context> Resolve(uintptr_t image,const NativeBattleScenes& scenes) noexcept {
        using JStarsRollbackClockHooks::Detail::Fetch;
        if(!image||image>UINTPTR_MAX-0x7e6f40)return {};
        Context result;
        uintptr_t driver{}, table{}, flag_owner{};
        uint8_t dispatch_flags{};
        if(!Fetch(image,0x7e6f40,result.root)||!Fetch(result.root,0,driver)||driver!=scenes.driver||
           !Fetch(result.root,8,table))return {};
        // The native d3970 getter chooses the override table if present.
        if(!table)table=scenes.table;
        if(!Fetch(table,8,result.flag_scene)||!Fetch(result.flag_scene,0x18,flag_owner)||
           !Fetch(flag_owner,0,result.flags)||!Fetch(result.flags,0,dispatch_flags))return {};
        if(!(dispatch_flags&1)&&(!Fetch(result.root,0x38,result.fade)||
           !NativeBattlePresentation::Fade(image,result.fade)))return {};
        return result;
    }
};

// This scope verifies the original dispatcher and command acknowledgement.
// Its caller owns the checkpoint and every state and output domain needed
// for a corrected tick. Passing the scope alone cannot admit live rollback.
class ReplayStep {
    BattleBoundaryGate boundary_;
    BattleBoundaryGate::Epoch epoch_;
    NativeBattleScenes scenes_;
    Context context_;
    uint32_t active_{};
    bool replay_;
    std::thread::id owner_=std::this_thread::get_id();
    inline static thread_local ReplayStep* current_{};

    bool Abort() noexcept {
        boundary_.Abort();
        ReplayCommandBatch::RejectCurrent();
        return false;
    }
public:
    ReplayStep(unsigned hz,BattleBoundaryGate::Epoch epoch,NativeBattleScenes scenes,Context context,bool replay=true):
        boundary_(hz),epoch_(epoch),scenes_(std::move(scenes)),context_(context),replay_(replay){
        for(unsigned slot=1;slot<scenes_.dispatch.size();++slot)
            if(scenes_.dispatch[slot].address&&!scenes_.dispatch[slot].suspended)
                active_|=uint32_t{1}<<slot;
    }

    bool Run(Frame frame,ReplayCommandBatch& commands,NativeDriver original) {
        using JStarsRollbackClockHooks::Detail::Fetch;
        if(!title||!original||!commands.Ready()||current_||owner_!=std::this_thread::get_id()||
           sort_access.HeldExclusivelyByCaller()||worker_access.HeldExclusivelyByCaller()||
           world_access.HeldExclusivelyByCaller()||
           NativeBattleScenes::Bind(title,scenes_.driver,scenes_.commands,scenes_.combat)!=scenes_||
           Context::Resolve(title,scenes_)!=context_)return false;
        uint32_t before{},after{};
        if(!Fetch(scenes_.combat,NativeBattleScenes::FrameCounter,before)||
           !boundary_.Begin(frame,epoch_,active_,context_.fade!=0))return Abort();
        struct Running {
            ReplayStep*& entry;
            ~Running(){entry=nullptr;}
        } running{current_};
        current_=this;
        original(reinterpret_cast<void*>(scenes_.driver));
        if(!commands.Consumed()||!Fetch(scenes_.combat,NativeBattleScenes::FrameCounter,after)||
           after!=before+uint32_t{1}||
           NativeBattleScenes::Bind(title,scenes_.driver,scenes_.commands,scenes_.combat)!=scenes_||
           Context::Resolve(title,scenes_)!=context_)
            return Abort();
        return boundary_.Finish(frame,epoch_)||Abort();
    }

    static bool SuppressFade()noexcept{return !current_||current_->replay_;}

    static bool Fade(uintptr_t fade)noexcept{
        if(!current_)return true;
        auto& step=*current_;
        if(step.context_.fade!=fade||!step.boundary_.EnterInterposed(step.epoch_)||
           !step.boundary_.LeaveInterposed(step.epoch_))return step.Abort();
        return true;
    }

    template<unsigned Phase>
    static uintptr_t Dispatch(void* object,uintptr_t caller,uintptr_t(__attribute__((sysv_abi))*invoke)(void*)){
        using JStarsRollbackClockHooks::Detail::Fetch;
        if(!current_||caller!=title+DriverReturns[Phase-1])return invoke(object);
        auto& step=*current_;
        if(step.boundary_.Failed())return 0;
        const auto address=reinterpret_cast<uintptr_t>(object);
        const auto& scenes=step.scenes_.dispatch;
        const auto found=std::ranges::find(scenes,address,&NativeBattleScenes::Dispatch::address);
        uintptr_t type{},callback{};
        uint32_t suspended{};
        if(found==scenes.end()||!Fetch(address,0,type)||type!=found->type||
           !Fetch(address,0x14,suspended)||suspended!=found->suspended){
            step.Abort();
            return 0;
        }
        if(suspended)return invoke(object);
        if(!Fetch(type,0x18+Phase*sizeof(uintptr_t),callback)||callback!=found->phases[Phase-1]||
           !step.boundary_.Enter(Phase,unsigned(found-scenes.begin()),step.epoch_)){
            step.Abort();
            return 0;
        }
        const auto result=invoke(object);
        if(!step.boundary_.Leave(step.epoch_))step.Abort();
        return result;
    }
};

template<unsigned Phase>
using Wrapper=WorldWriters::Guard<0x16910+(Phase-1)*0x10,uintptr_t,void*>;

template<unsigned Phase>
inline uintptr_t __attribute__((sysv_abi)) OnScene(void* scene){
    return ReplayStep::Dispatch<Phase>(scene,uintptr_t(__builtin_return_address(0)),Wrapper<Phase>::original);
}

template<unsigned Phase>
inline void PreparePhase(uintptr_t image,size_t size,const char* signature){
    // The exact original wrapper contains an internal branch, return and
    // virtual tail jump. The whole function fits in these pinned 16 bytes.
    Wrapper<Phase>::PrepareRelocated(image,size,signature,"rollback:scene-dispatch",
        JStarsMods::Hex(signature),&OnScene<Phase>);
}

inline void Prepare(uintptr_t image,size_t size){
    title=image;
    PreparePhase<1>(image,size,"837f14007401c3488b07ff60200f1f00");
    PreparePhase<2>(image,size,"837f14007401c3488b07ff60280f1f00");
    PreparePhase<3>(image,size,"837f14007401c3488b07ff60300f1f00");
    PreparePhase<4>(image,size,"837f14007401c3488b07ff60380f1f00");
    NativeBattlePresentation::on_suppressed=&ReplayStep::Fade;
    NativeBattlePresentation::should_suppress=&ReplayStep::SuppressFade;
}
}
