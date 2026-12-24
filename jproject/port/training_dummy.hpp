// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <utility>

namespace JStarsTraining {
// These enum values are stored in version 1 Training preferences. Keep the
// existing IDs and define the on-screen cycling order independently.
enum class DummyBehavior { Stand, Cpu, Guard, GuardAfterHit, Jump, Weak, Strong, Area, EffortCounter, StaminaBurst,
                           Recovery, GuardAfterHitRecover };
inline constexpr std::array DummyLabels{
    u"Behavior: No Activity",u"Behavior: Active",u"Behavior: Guard",
    u"Behavior: Guard After First Hit",u"Behavior: Jump",u"Behavior: Weak Attack",
    u"Behavior: Strong Attack",u"Behavior: Area Attack",u"Behavior: Effort Counter",u"Behavior: Stamina Burst",
    u"Behavior: Recovery",u"Behavior: Guard After Hit & Recover"};
inline constexpr std::array DummyNames{
    u"No Activity",u"Active",u"Guard",u"Guard After First Hit",u"Jump",u"Weak Attack",
    u"Strong Attack",u"Area Attack",u"Effort Counter",u"Stamina Burst",u"Recovery",u"Guard After Hit & Recover"};
inline constexpr std::array DummyMenuOrder{
    DummyBehavior::Stand,DummyBehavior::Cpu,DummyBehavior::Guard,DummyBehavior::GuardAfterHit,
    DummyBehavior::Recovery,DummyBehavior::GuardAfterHitRecover,DummyBehavior::Jump,
    DummyBehavior::Weak,DummyBehavior::Strong,DummyBehavior::Area,DummyBehavior::EffortCounter,DummyBehavior::StaminaBurst};
static_assert(DummyMenuOrder.size()==DummyNames.size() && DummyNames.size()==DummyLabels.size());
inline constexpr unsigned DummyMenuIndex(DummyBehavior behavior){
    const auto found=std::find(DummyMenuOrder.begin(),DummyMenuOrder.end(),behavior);
    return found==DummyMenuOrder.end()?0u:unsigned(found-DummyMenuOrder.begin());
}
inline constexpr bool DummyBehaviorUsesDrill(DummyBehavior behavior){
    return behavior>=DummyBehavior::Weak && behavior<=DummyBehavior::StaminaBurst;
}
inline constexpr bool DummyBehaviorGuardsAfterHit(DummyBehavior behavior){
    return behavior==DummyBehavior::GuardAfterHit || behavior==DummyBehavior::GuardAfterHitRecover;
}
inline constexpr bool DummyBehaviorRecovers(DummyBehavior behavior){
    return behavior==DummyBehavior::Recovery || behavior==DummyBehavior::GuardAfterHitRecover;
}
struct DummyInput {
    uint32_t buttons=0;
    std::array<float,4> axes{};
    int tag=-1;
};
inline DummyInput EffortDrillCommand(unsigned phase){
    DummyInput input;
    if(phase==3 || phase==1)input.axes[1]=1.f;
    if(phase==1)input.buttons=0x10;
    return input;
}

// One pulse, then observe the native action leave neutral and finish before
// starting the interval. A rejected pulse is retried after the same interval.
struct DummyDrill {
    enum class Phase { Ready, AwaitStart, Playing, Buffer };
    Phase phase=Phase::Ready;
    unsigned ticks=0;
    bool Advance(bool neutral,unsigned hz,bool can_start=true,unsigned buffer_seconds=2){
        hz=hz==30?30:60;
        switch(phase){
        case Phase::Ready:if(!can_start)return false;phase=Phase::AwaitStart;ticks=0;return true;
        case Phase::AwaitStart:
            if(!neutral){phase=Phase::Playing;return false;}
            if(++ticks<hz/2)return false;
            phase=Phase::Buffer;ticks=0;return false;
        case Phase::Playing:if(!neutral)return false;phase=Phase::Buffer;ticks=0;return false;
        case Phase::Buffer:
            if(!neutral){ticks=0;return false;}
            if(++ticks<buffer_seconds*hz)return false;
            phase=Phase::Ready;return Advance(neutral,hz,can_start,buffer_seconds);
        }
        return false;
    }
};

// Use the native 84e20 human route, including its binding table, stick
// inversion/deadzone handling and command mask. Raw ScePad bits are not game
// command bits. Route zero is the native neutral producer for tape playback.
template<class Produce> inline void ProduceDummyInput(void* state, bool controlled,
                                                      bool replaced, Produce produce) {
    auto* bytes=static_cast<unsigned char*>(state);
    int device{},route{};
    std::memcpy(&device,bytes+8,4);
    std::memcpy(&route,bytes+0x14,4);
    struct Restore {
        unsigned char* bytes; int device,route;
        ~Restore(){std::memcpy(bytes+8,&device,4);std::memcpy(bytes+0x14,&route,4);}
    } restore{bytes,device,route};
    if(controlled){
        constexpr int second_device=1,human_route=1;
        std::memcpy(bytes+8,&second_device,4);
        std::memcpy(bytes+0x14,&human_route,4);
    }else if(replaced){
        constexpr int neutral_route=0;
        std::memcpy(bytes+0x14,&neutral_route,4);
    }
    produce(state);
}
struct RecoveryGuard {
    enum class Phase { Idle, Waiting, Holding };
    Phase phase=Phase::Idle;
    unsigned ticks=0;
    void Hit(){phase=Phase::Waiting;ticks=0;}
    void Advance(){
        if(phase==Phase::Holding && --ticks==0)phase=Phase::Idle;
    }
    bool Command(bool ready,unsigned hz){
        if(phase==Phase::Waiting && ready){
            phase=Phase::Holding;
            ticks=2*(hz==30?30:60);
        }
        return phase==Phase::Holding;
    }
};
inline DummyInput DummyCommand(DummyBehavior behavior,bool hit,bool jump){
    // This hook writes the synthesized fighter command at +0x1c.
    // Native CPU route 3 raises bit 7 immediately before jump onset.
    constexpr uint32_t guard=0x100,jump_button=0x80;
    if(behavior==DummyBehavior::Guard || (DummyBehaviorGuardsAfterHit(behavior) && hit))return {guard};
    if(behavior==DummyBehavior::Jump && jump)return {jump_button};
    if(jump){
        // The stock bindings at 84a10 and sampler 85300 emit both the
        // button and its logical attack command. The standing action graph
        // selects Weak via command 13, Strong via 15 and Area via 14.
        if(behavior==DummyBehavior::Weak)return {0x10|(1u<<13)};
        if(behavior==DummyBehavior::Strong)return {0x20|(1u<<15)};
        if(behavior==DummyBehavior::Area)return {guard|0x10|(1u<<13)|(1u<<14)};
        if(behavior==DummyBehavior::StaminaBurst)return {guard|jump_button};
    }
    return {};
}

// Retain the saved indices: the old one-shot Full selection is now ongoing
// health regeneration at the full-health cap.
enum class HealthMode { Normal, Infinite, Regenerate, Half, Quarter, Minimum };
inline constexpr std::array HealthValues{u"Normal",u"Infinite",u"Regenerate",u"50%",u"25%",u"Minimum"};
struct HealthSetting {
    HealthMode mode=HealthMode::Normal;
    bool pending=false;
    bool Regenerates()const {
        return mode==HealthMode::Regenerate || mode==HealthMode::Half || mode==HealthMode::Quarter;
    }
    void Next(){
        mode=static_cast<HealthMode>((static_cast<unsigned>(mode)+1)%HealthValues.size());
        pending=mode!=HealthMode::Normal;
    }
    std::optional<int> Target(int maximum)const {
        if((!pending && !Regenerates()) || maximum<100 || mode==HealthMode::Normal)return {};
        switch(mode){
        case HealthMode::Half:return std::max(100,maximum/2);
        case HealthMode::Quarter:return std::max(100,maximum/4);
        case HealthMode::Minimum:return 100;
        default:return maximum;
        }
    }
};
// HP display uses 100 raw units per point. Preserve at least one native point
// at the lethal check inside the original damage routine.
inline int NonlethalDamage(int damage,int current){return std::clamp(damage,0,std::max(0,current-100));}

enum class TapeMode { Idle, Recording, Playing };
class DummyTape {
    static constexpr unsigned Seconds=20,Capacity=Seconds*60;
    std::array<DummyInput,Capacity> frames{};
    unsigned size_=0,position_=0,rate_=60;
    bool loop_=false,recording_started_=false;
    TapeMode mode_=TapeMode::Idle;
    std::optional<DummyInput> pending_,current_;
    int pending_tag_=-1;
public:
    TapeMode Mode()const {return mode_;}
    unsigned Size()const {return size_;}
    unsigned Milliseconds()const {return size_*1000/rate_;}
    bool Loop()const {return loop_;}
    void ToggleLoop(){loop_=!loop_;}
    void Stop(){mode_=TapeMode::Idle;pending_.reset();current_.reset();pending_tag_=-1;recording_started_=false;}
    void Clear(){Stop();size_=position_=0;}
    void Reset(){Clear();rate_=60;loop_=false;}
    void Record(unsigned hz){
        Clear();
        rate_=hz==30?30:60;
        mode_=TapeMode::Recording;
    }
    bool Play(){
        Stop();
        if(!size_)return false;
        position_=0;mode_=TapeMode::Playing;
        return true;
    }
    void BeginTick(){
        if(mode_==TapeMode::Recording && size_==rate_*Seconds)Stop();
        if(mode_==TapeMode::Playing && position_==size_){
            if(loop_)position_=0;
            else Stop();
        }
        // The simulation owns tape time. A blocked/missing CPU input callback
        // must not stretch the recording, and repeated reads must not advance it.
        if(mode_==TapeMode::Playing){current_=frames[position_++];return;}
        current_=pending_;
        if(pending_tag_>=0){if(!current_)current_=DummyInput{};current_->tag=std::exchange(pending_tag_,-1);}
        pending_.reset();
        if(mode_!=TapeMode::Recording)return;
        recording_started_|=current_.has_value();
        if(!recording_started_)return;
        if(!current_)current_=DummyInput{};
        frames[size_++]=*current_;
    }
    void TakePlayerInput(DummyInput input){if(mode_==TapeMode::Recording)pending_=input;}
    void TakeTag(int direction){if(mode_==TapeMode::Recording && direction>=0 && direction<4)pending_tag_=direction;}
    std::span<const DummyInput> Frames()const{return {frames.data(),size_};}
    unsigned Rate()const{return rate_;}
    bool Restore(std::span<const DummyInput> inputs,unsigned hz,bool loop){
        if(inputs.size()>Capacity || (hz!=30 && hz!=60) || inputs.size()>hz*Seconds)return false;
        Clear();std::copy(inputs.begin(),inputs.end(),frames.begin());size_=unsigned(inputs.size());rate_=hz;loop_=loop;return true;
    }
    std::optional<DummyInput> ForDummy(){
        if(mode_==TapeMode::Idle)return {};
        return current_.value_or(DummyInput{});
    }
};
}
