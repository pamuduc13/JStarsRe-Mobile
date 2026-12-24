// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_session.hpp"
#include <cstring>

namespace JStarsRollback {
// Local presentation state, deliberately excluded from canonical peer snapshots.
// Native85190 transfers pending motor requests into the physical-device object.
// Use Begin/Process in step, Rewind in load, and Commit in the coordinator's
// confirmed callback. No live hook is installed by this prototype.
class HapticJournal {
public:
    struct Gate {bool present{},enabled{};};
    struct Effect {bool vibration{};std::array<float,3> motors{};bool battle_active{};};
    using Emit=std::function<void(unsigned,const Effect&)>;
    using Query=std::function<Gate(unsigned)>;
private:
    struct Local {bool pending{};std::array<float,3> motors{};};
    struct Tick {
        Frame frame=std::numeric_limits<Frame>::max();
        std::array<Local,2> before{};
        std::array<std::optional<Effect>,2> effects;
        std::array<std::optional<Gate>,2> gates;
        unsigned processed{};
    };
    std::array<void*,2> states_;
    std::function<bool()> live_;
    Emit emit_;
    Frame next_{},committed_{};
    std::vector<Tick> ring_;
    bool failed_{},delivering_{};
    bool Available(){if(delivering_)failed_=true;return !failed_;}
    Tick& At(Frame frame)noexcept{return ring_[frame%ring_.size()];}
    const Tick& At(Frame frame)const noexcept{return ring_[frame%ring_.size()];}
    template<class T>T Read(unsigned p,size_t at)const{T v;std::memcpy(&v,static_cast<const uint8_t*>(states_[p])+at,sizeof(v));return v;}
    template<class T>void Write(unsigned p,size_t at,const T& v){std::memcpy(static_cast<uint8_t*>(states_[p])+at,&v,sizeof(v));}
    bool Live()const{try{return live_();}catch(...){return false;}}
    Local Capture(unsigned p)const{return {(Read<uint8_t>(p,0x36c)&2)!=0,Read<std::array<float,3>>(p,0x370)};}
    void Restore(unsigned p,const Local& state){
        auto flags=Read<uint8_t>(p,0x36c);flags=uint8_t((flags&~2u)|(state.pending?2u:0u));
        Write(p,0x36c,flags);Write(p,0x370,state.motors);
    }
public:
    HapticJournal(std::array<void*,2> states,size_t extent,unsigned limit,std::function<bool()> live,Emit emit):
        states_(states),live_(std::move(live)),emit_(std::move(emit)){
        const auto a=uintptr_t(states[0]), b=uintptr_t(states[1]);
        if(!a||!b||extent<0x37c||extent>UINTPTR_MAX-std::max(a,b)||
           std::max(a,b)-std::min(a,b)<extent||!limit||limit>600||!live_||!emit_||!Live())
            throw std::invalid_argument("haptic journal binding");
        ring_.resize(limit);
    }
    std::optional<unsigned> Slot(const void* state)const noexcept{
        if(state==states_[0])return 0;
        if(state==states_[1])return 1;
        return std::nullopt;
    }
    bool Begin(Frame frame){
        if(!Available()||!Live()||frame!=next_||Pending()>=ring_.size()||next_==std::numeric_limits<Frame>::max())return false;
        if(Pending()&&At(next_-1).processed!=3)return false;
        auto& tick=At(frame);
        if(tick.frame!=frame){tick.frame=frame;tick.gates={};}
        tick.before={Capture(0),Capture(1)};
        tick.effects={};
        tick.processed=0;
        ++next_;
        return true;
    }
    bool Process(Frame frame,unsigned player,bool battle_active,const Query& query){
        if(!Available()||!Live()||player>1||next_==0||frame!=next_-1)return false;
        auto& tick=At(frame);
        const unsigned bit=1u<<player;
        if(tick.processed&bit)return false;
        auto& cached=tick.gates[player];
        try{if(!cached){if(!query)return false;cached=query(player);}}catch(...){failed_=true;return false;}
        tick.processed|=bit;
        if(!cached->present||!cached->enabled)return true;
        auto pending=Capture(player);
        tick.effects[player]=Effect{pending.pending,pending.motors,battle_active};
        if(pending.pending){auto flags=uint8_t(Read<uint8_t>(player,0x36c)&~2u);Write(player,0x36c,flags);}
        return true;
    }
    bool CanRewind(Frame frame)const{
        if(failed_||delivering_||!Live()||frame<committed_||frame>=next_)return false;
        // A failed/partial original step is not a replayable frame. Require
        // every discarded endpoint and its original local gates before writes.
        for(auto cursor=frame;cursor<next_;++cursor)
            if(At(cursor).processed!=3)return false;
        return true;
    }
    bool Rewind(Frame frame){
        if(!Available()||!CanRewind(frame))return false;
        Restore(0,At(frame).before[0]);Restore(1,At(frame).before[1]);
        next_=frame;
        // Gates survive rewind: resimulation never polls physical controllers.
        return true;
    }
    bool Commit(Frame frame){
        if(!Available())return false;
        if(!Live()){failed_=true;return false;}
        if(frame!=committed_||!Pending()||At(frame).processed!=3)return false;
        // Advance the ledger before callbacks. A throwing device backend poisons
        // the journal rather than retrying and duplicating a partially sent effect.
        const auto effects=At(frame).effects;++committed_;
        struct Delivery {bool& active;explicit Delivery(bool& b):active(b){active=true;}~Delivery(){active=false;}} delivery(delivering_);
        try{for(unsigned p=0;p<2;++p)if(effects[p]){
            if(!Live()){failed_=true;return false;}
            emit_(p,*effects[p]);if(failed_)return false;
        }}
        catch(...){failed_=true;return false;}return true;
    }
    Frame Committed()const{return committed_;}
    size_t Pending()const{return static_cast<size_t>(next_-committed_);}
};
}
