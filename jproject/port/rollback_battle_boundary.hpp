// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_session.hpp"
#include <atomic>
#include <bit>

namespace JStarsRollback {
// Ordering contract for the audited 912e0 driver. This is a diagnostic gate,
// not a native worker fence. It installs no hooks and cannot authorize live
// restore. A future complete backend must prove actual worker quiescence and
// all gameplay domains independently before exposing a different live API.
class BattleBoundaryGate {
public:
    struct Epoch {
        uint64_t match{},topology{};
        bool operator==(const Epoch&)const=default;
    };
    class FixtureOnlyPermit {
        friend class BattleBoundaryGate;
        const BattleBoundaryGate* owner_;
        uint64_t instance_,serial_;
        Frame frame_;
        Epoch epoch_;
        FixtureOnlyPermit(const BattleBoundaryGate* owner,uint64_t instance,uint64_t serial,Frame frame,Epoch epoch):
            owner_(owner),instance_(instance),serial_(serial),frame_(frame),epoch_(epoch){}
    public:
        FixtureOnlyPermit(const FixtureOnlyPermit&)=default;
        FixtureOnlyPermit& operator=(const FixtureOnlyPermit&)=default;
    };
private:
    unsigned hz_,phase_{1};
    inline static std::atomic<uint64_t> next_instance_{1};
    uint64_t instance_{};
    Epoch epoch_{};
    Frame frame_{};
    uint64_t serial_{};
    uint32_t scenes_{},remaining_{};
    unsigned pending_scene_{};
    bool failed_{},busy_{},inside_{},interposed_inside_{},complete_{};
    bool expect_interposed_{},saw_interposed_{};
    bool Fail()noexcept{failed_=true;complete_=false;return false;}
    bool Matches(Epoch observed)const noexcept{return observed==epoch_;}
public:
    explicit BattleBoundaryGate(unsigned hz):hz_(hz){
        if(hz!=30&&hz!=60)throw std::invalid_argument("native battle boundary rate");
        auto next=next_instance_.load(std::memory_order_relaxed);
        do{
            if(next==std::numeric_limits<uint64_t>::max())throw std::overflow_error("boundary instance identity exhausted");
        }while(!next_instance_.compare_exchange_weak(next,next+1,std::memory_order_relaxed));
        instance_=next;
    }
    BattleBoundaryGate(const BattleBoundaryGate&)=delete;
    BattleBoundaryGate& operator=(const BattleBoundaryGate&)=delete;
    // active_scenes describes dispatchable slots 1..17, excluding native slot0
    // and wrappers suppressed via scene+14. This is a fixed-topology contract,
    // not a claim that a dispatched scheduler body advanced active combat.
    bool Begin(Frame frame,Epoch epoch,uint32_t active_scenes,bool interposed)noexcept{
        if(failed_||busy_||inside_||!epoch.match||!epoch.topology||!active_scenes||
           (active_scenes&~0x3fffeu)||serial_==std::numeric_limits<uint64_t>::max())return Fail();
        ++serial_;frame_=frame;epoch_=epoch;scenes_=remaining_=active_scenes;
        expect_interposed_=interposed;saw_interposed_=false;phase_=1;
        busy_=true;complete_=false;return true;
    }
    bool Enter(unsigned phase,unsigned scene,Epoch observed)noexcept{
        if(failed_||!busy_||inside_||complete_||!Matches(observed)||phase_>4||
           phase!=phase_||!remaining_||scene!=unsigned(std::countr_zero(remaining_))||
           (phase==2&&expect_interposed_&&!saw_interposed_))return Fail();
        pending_scene_=scene;inside_=true;interposed_inside_=false;return true;
    }
    bool Leave(Epoch observed)noexcept{
        if(failed_||!busy_||!inside_||interposed_inside_||!Matches(observed))return Fail();
        inside_=false;remaining_&=~(uint32_t{1}<<pending_scene_);
        if(!remaining_){++phase_;remaining_=phase_<=4?scenes_:0;}
        return true;
    }
    bool EnterInterposed(Epoch observed)noexcept{
        if(failed_||!busy_||inside_||!Matches(observed)||!expect_interposed_||saw_interposed_||
           phase_!=2||remaining_!=scenes_)return Fail();
        inside_=true;interposed_inside_=true;return true;
    }
    bool LeaveInterposed(Epoch observed)noexcept{
        if(failed_||!busy_||!inside_||!interposed_inside_||!Matches(observed))return Fail();
        inside_=false;interposed_inside_=false;saw_interposed_=true;return true;
    }
    bool Finish(Frame frame,Epoch observed)noexcept{
        if(failed_||!busy_||inside_||phase_!=5||remaining_||frame!=frame_||!Matches(observed)||
           expect_interposed_!=saw_interposed_)return Fail();
        busy_=false;complete_=true;return true;
    }
    void Abort()noexcept{Fail();}
    std::optional<FixtureOnlyPermit> AcquireFixtureOnlyPermit()const noexcept{
        if(failed_||busy_||inside_||!complete_)return std::nullopt;
        return FixtureOnlyPermit(this,instance_,serial_,frame_,epoch_);
    }
    // current_window is the observed completed-call window, NOT the target
    // snapshot frame. A rollback target may be older than this local window.
    bool FixtureRestoreReady(const FixtureOnlyPermit& permit,Frame current_window,Epoch observed)const noexcept{
        return !failed_&&!busy_&&!inside_&&complete_&&permit.owner_==this&&permit.instance_==instance_&&
            permit.serial_==serial_&&permit.frame_==frame_&&current_window==frame_&&
            permit.epoch_==epoch_&&Matches(observed);
    }
    // Intentionally impossible to enable with a fixture boolean or permit.
    // Completed call ordering does not prove native worker completion.
    static constexpr bool LiveRestoreReady()noexcept{return false;}
    unsigned Rate()const noexcept{return hz_;}
    bool Failed()const noexcept{return failed_;}
};
}
