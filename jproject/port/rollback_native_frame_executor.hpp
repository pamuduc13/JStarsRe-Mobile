// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_native_scene_dispatch.hpp"

namespace JStarsRollback {

enum class NativeStepResult { Advanced, Waiting, Rejected, Recovering, Failed };

inline StepResult SessionStep(NativeStepResult result) noexcept {
    switch(result){
    case NativeStepResult::Advanced:return StepResult::Advanced;
    case NativeStepResult::Waiting:return StepResult::Waiting;
    case NativeStepResult::Recovering:return StepResult::Recovering;
    case NativeStepResult::Rejected:
    case NativeStepResult::Failed:return StepResult::Failed;
    }
    return StepResult::Failed;
}

inline RestoreResult SessionRecovery(NativeStepResult result) noexcept {
    if(result==NativeStepResult::Recovering)return RestoreResult::Waiting;
    return result==NativeStepResult::Rejected?RestoreResult::Restored:RestoreResult::Failed;
}

// A driver rejection can occur after guest writers have run. Retain the
// pre-frame checkpoint until every mutated domain is restored. The host
// must stop executing and publishing battle frames while recovery is pending.
template<class Checkpoint>
class NativeFrameExecutor {
    std::optional<Checkpoint> recovery_;
public:
    bool RecoveryPending() const noexcept {return recovery_.has_value();}

    template<class WithLease,class Restore>
    NativeStepResult Recover(WithLease&& with_lease,Restore&& restore) {
        if(!recovery_)return NativeStepResult::Rejected;
        const auto result=with_lease([&] {return restore(std::as_const(*recovery_));});
        if(result==RestoreResult::Waiting)return NativeStepResult::Recovering;
        if(result!=RestoreResult::Restored)return NativeStepResult::Failed;
        recovery_.reset();
        return NativeStepResult::Rejected;
    }

    // WithLease invokes its operation once under both native ownership
    // leases. It returns Waiting without running the operation when busy.
    template<class WithLease,class Capture,class Restore>
    NativeStepResult Advance(Frame frame,NativeSceneDispatch::ReplayStep& step,
            NativeSceneDispatch::NativeDriver original,NativeBattleInput::CommandCacheDomain& cache,
            const std::array<NativeBattleInput::CommandCacheDomain::Command,2>& commands,
            WithLease&& with_lease,Capture&& capture,Restore&& restore) {
        return AdvanceWithRecoveryLease(frame,step,original,cache,commands,with_lease,with_lease,
            std::forward<Capture>(capture),std::forward<Restore>(restore));
    }

    // A caller which already owns the pre-tick checkpoint only needs the
    // command lease to start. Rebind the full world only on rejection.
    template<class WithLease,class WithRecoveryLease,class Capture,class Restore>
    NativeStepResult AdvanceWithRecoveryLease(Frame frame,NativeSceneDispatch::ReplayStep& step,
            NativeSceneDispatch::NativeDriver original,NativeBattleInput::CommandCacheDomain& cache,
            const std::array<NativeBattleInput::CommandCacheDomain::Command,2>& commands,
            WithLease&& with_lease,WithRecoveryLease&& with_recovery_lease,Capture&& capture,Restore&& restore) {
        if(RecoveryPending())return NativeStepResult::Recovering;
        if(NativeBattleInput::ReplayCommandBatch::Active())return NativeStepResult::Failed;
        std::optional<NativeBattleInput::ReplayCommandBatch> input;
        const auto prepared=with_lease([&]{
            recovery_=capture();
            if(!recovery_)return false;
            input.emplace(cache,commands);
            return input->Ready();
        });
        if(prepared==RestoreResult::Waiting)return NativeStepResult::Waiting;
        if(!recovery_)return NativeStepResult::Failed;
        bool advanced=false;
        if(prepared==RestoreResult::Restored&&input){
            try{advanced=step.Run(frame,*input,original);}
            catch(...){advanced=false;}
        }
        input.reset();
        if(!advanced)return Recover(with_recovery_lease,restore);
        recovery_.reset();
        return NativeStepResult::Advanced;
    }
};
}
