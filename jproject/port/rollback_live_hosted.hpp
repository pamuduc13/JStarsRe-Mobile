// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_live_frame_capture.hpp"
#include "rollback_command_hooks.hpp"
#include "rollback_live_output.hpp"

namespace JStarsRollback::LiveHosted {
class Battle {
    using Clock=JStarsGameplay::Clock;
    using Driver=NativeSceneDispatch::NativeDriver;
    LiveFrameCapture::CommandEpoch epoch_{};
    uintptr_t scene_{};
    uint32_t bootstrap_tick_{};
    uint64_t input_ticket_{};
    Clock::time_point waiting_since_{};
    std::optional<HostedBattleRoom> room_;
    std::unique_ptr<LiveFrameCapture::LiveCheckpointBinding> checkpoint_;
    std::unique_ptr<GameplayPeer> peer_;
    std::unique_ptr<LiveOutput::Journal> output_;
    std::optional<uint32_t> input_frame_;
    Driver original_{};
    Frame boundary_{};
    bool failed_{};
    bool error_reported_{};

    void Refresh() noexcept {
        const auto now=LiveFrameCapture::Epoch();
        if(now==epoch_)return;
        if(input_ticket_)NativeCommands::live_input.End(input_ticket_);
        *this=Battle{};
        epoch_=now;
    }

    bool FinishFailure() noexcept {
        if(error_reported_)return true;
        if(checkpoint_&&checkpoint_->RecoveryPending()){
            try {
                const auto recovered=checkpoint_->Settle();
                if(recovered==RestoreResult::Waiting)return true;
                if(recovered!=RestoreResult::Restored)
                    std::fprintf(stderr,"JRE_LIVE_ROLLBACK_RECOVERY unavailable\n");
            }catch(...){std::fprintf(stderr,"JRE_LIVE_ROLLBACK_RECOVERY failed\n");}
        }
        checkpoint_.reset();
        error_reported_=true;
        NativeBattleInput::AbortLiveBattle(reinterpret_cast<const void*>(scene_));
        return true;
    }

    bool Fail(const char* reason) noexcept {
        if(failed_)return FinishFailure();
        failed_=true;
        const auto* session=peer_?peer_->Simulation():nullptr;
        std::fprintf(stderr,"JRE_LIVE_ROLLBACK_STOP frame=%llu reason=%s session=%s mismatch=%llu\n",
                     static_cast<unsigned long long>(boundary_),reason,session?session->Error().c_str():"",
                     static_cast<unsigned long long>(peer_?peer_->Mismatch():0));
        if(input_ticket_)NativeCommands::live_input.End(input_ticket_);
        input_ticket_=0;
        peer_.reset();
        output_.reset();
        return FinishFailure();
    }

    bool Park(const char* reason) noexcept {
        if(Clock::now()-waiting_since_>std::chrono::seconds(12))return Fail(reason);
        return true;
    }

    Backend BindBackend() {
        Backend backend;
        backend.capture_checkpoint=[this]{return checkpoint_->Capture(boundary_);};
        backend.restore_checkpoint=[this](const Checkpoint& state){
            return checkpoint_->Restore(state,boundary_);
        };
        backend.try_step=[this](Frame frame,unsigned rate,const Inputs& input,bool replay,
                               const std::shared_ptr<const Checkpoint>& state){
            if(frame!=boundary_||rate!=room_->Rate())return StepResult::Failed;
            auto outputs=output_->Begin(frame,replay);
            if(!outputs)return StepResult::Failed;
            const auto result=checkpoint_->Step(frame,input,replay,original_,state);
            if(result!=StepResult::Advanced)return result;
            ++boundary_;
            return outputs.Finish()?StepResult::Advanced:StepResult::Failed;
        };
        backend.commit=[this](Frame frame,const Inputs&){
            if(!output_->Commit(frame))throw std::runtime_error("failed to commit native frame output");
        };
        backend.settle_step=[this]{return checkpoint_->Settle();};
        return backend;
    }

public:
    void Observe(uint32_t frame,const void* scene) noexcept {
        Refresh();
        if(!scene_){
            scene_=reinterpret_cast<uintptr_t>(scene);
            bootstrap_tick_=frame;
        }
    }

    bool Drive(void* driver,Driver original) {
        Refresh();
        if(!epoch_.room||!epoch_.battle)return false;
        if(failed_)return FinishFailure();
        if(!JStarsNetworkInput::enabled.load()||!JStarsOnline::duel_room_confirmed.load())
            return peer_?Fail("native room retired"):false;
        if(!scene_)return false; // Run the first confirmed native battle frame.
        if(bootstrap_tick_!=0)return Fail("missing bootstrap frame");
        original_=original;
        if(!input_ticket_){
            input_ticket_=NativeCommands::live_input.Reset();
            if(!input_ticket_)return Fail("local input unavailable");
            waiting_since_=Clock::now();
        }
        if(!peer_){
            const auto& completed=LiveFrameCapture::latest;
            if(!completed||completed->epoch!=epoch_||completed->scene!=scene_||completed->tick!=0||
               completed->driver!=reinterpret_cast<uintptr_t>(driver))return Fail("bootstrap scene unavailable");
            if(!room_)room_=HostedBattleRoom::Current(true);
            if(!room_)return Park("peer route timed out");
            auto identity=room_->ProfileIdentity();
            // Checkpoint identities are local to this bound battle. The
            // input channel separately negotiates its fresh peer nonce.
            std::copy_n(identity.content.begin(),identity.session.size(),identity.session.begin());
            identity.session[0]|=1;
            const auto bound=LiveFrameCapture::LiveCheckpointBinding::Bind(*completed,identity,room_->LocalSlot(),checkpoint_);
            if(bound==RestoreResult::Waiting)return Park("checkpoint lease timed out");
            if(bound!=RestoreResult::Restored||!checkpoint_)return Fail("unsupported live checkpoint");
            output_=std::make_unique<LiveOutput::Journal>();
            peer_=room_->Connect(BindBackend());
            if(!peer_)return Fail("peer route retired");
            auto& gallery=JStarsGalleryReplay::timeline;
            if(gallery.Current()==JStarsGalleryReplay::Status::Recording)
                gallery.Fail("live rollback requires a confirmed-frame tape");
        }
        if(!room_->Active()||!checkpoint_->Current(reinterpret_cast<uintptr_t>(driver)))
            return Fail("battle binding retired");
        const auto drained=NativeBattleInput::DrainLiveTransport(reinterpret_cast<void*>(scene_));
        if(drained==NativeBattleInput::DrainResult::Retired)return Fail("native transport retired");
        auto& queue=NativeCommands::live_input;
        if(queue.Failed(input_ticket_))return Fail("local input queue failed");
        const auto input=queue.Peek(input_ticket_);
        if(!input){
            if(peer_->Poll()==Reconciliation::Failed)return Fail("peer polling failed");
            return Park("local input timed out");
        }
        if(input_frame_&&*input_frame_!=input->frame)return Fail("local input discontinuity");
        const auto advanced=peer_->Tick(input->pad);
        if(advanced==Advance::Failed)return Fail("native frame failed");
        if(advanced==Advance::Waiting)return Park("peer frame timed out");
        if(!queue.Consume(input_ticket_,input->frame))return Fail("local input retired");
        input_frame_=input->frame+uint32_t{1};
        waiting_since_=Clock::now();
        if(boundary_==1||boundary_%120==0){
            const auto& session=*peer_->Simulation();
            std::fprintf(stderr,"JRE_LIVE_ROLLBACK hz=%u role=%u frame=%llu replayed=%llu verified=%llu\n",
                         room_->Rate(),room_->LocalSlot(),static_cast<unsigned long long>(boundary_),
                         static_cast<unsigned long long>(session.ReplayedFrames()),
                         static_cast<unsigned long long>(peer_->VerifiedThrough()));
        }
        return true;
    }

    bool Run(void* driver,Driver original) noexcept {
        try{return Drive(driver,original);}catch(...){return Fail("live driver exception");}
    }
};

inline thread_local Battle battle;

inline void ConfigureDriver() {
    if(!LiveFrameCapture::live_requested||!LiveFrameCapture::image)return;
    JStarsMods::Require(!JStarsTraining::Live::around_native_battle_driver,"live rollback driver is already configured");
    JStarsTraining::Live::around_native_battle_driver=[](void* driver,NativeSceneDispatch::NativeDriver original) noexcept {
        return battle.Run(driver,original);
    };
}
}
