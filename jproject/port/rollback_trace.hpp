// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace JStarsRollbackTrace {
enum class Kind:uint16_t {
    DriverEnter,DriverLeave,PhaseEnter,PhaseLeave,DispatchEnter,DispatchLeave,
    WorkerEnter,WorkerLeave,WaitEnter,WaitLeave,SignalEnter,SignalLeave,
    AllocationBegin,AllocationEnd,Gap,JobPending,JobComplete
};
struct Window {uint64_t id{};bool inside{};};
// A temporal driver-call label, NOT a simulation frame or worker-completion
// proof. An asynchronous operation may begin in one window and end in another.
class DriverWindows {
    inline static std::atomic<uint64_t> next_instance_{1};
    uint64_t instance_{};
    std::atomic<uint64_t> encoded_{};
    std::atomic<uint64_t> ambiguous_{};
public:
    class Ticket {
        friend class DriverWindows;
        const DriverWindows* owner_{};uint64_t instance_{};
        Ticket(const DriverWindows* owner,uint64_t instance,uint64_t label,bool active):
            owner_(owner),instance_(instance),id(label),opened(active){}
    public:
        uint64_t id{};bool opened{};
        Ticket()=default;
    };
    DriverWindows(){
        auto next=next_instance_.load(std::memory_order_relaxed);
        do{
            if(next==std::numeric_limits<uint64_t>::max())throw std::overflow_error("trace window identity exhausted");
        }while(!next_instance_.compare_exchange_weak(next,next+1,std::memory_order_relaxed));
        instance_=next;
    }
    DriverWindows(const DriverWindows&)=delete;
    DriverWindows& operator=(const DriverWindows&)=delete;
    Ticket Enter()noexcept{
        auto old=encoded_.load(std::memory_order_acquire);
        if((old&1)||old>=std::numeric_limits<uint64_t>::max()-2){
            ambiguous_.fetch_add(1,std::memory_order_relaxed);return Ticket(this,instance_,old>>1,false);
        }
        const auto next=old+3; // next monotonically numbered window, active
        if(!encoded_.compare_exchange_strong(old,next,std::memory_order_acq_rel)){
            ambiguous_.fetch_add(1,std::memory_order_relaxed);return Ticket(this,instance_,old>>1,false);
        }
        return Ticket(this,instance_,next>>1,true);
    }
    bool Leave(Ticket ticket)noexcept{
        if(!ticket.opened)return false;
        // Local correlation lifetime only, never a security/worker-fence token.
        // Address reuse must not let an older observer close a new instance.
        if(ticket.owner_!=this||ticket.instance_!=instance_){
            ambiguous_.fetch_add(1,std::memory_order_relaxed);return false;
        }
        auto expected=(ticket.id<<1)|1u;
        if(!encoded_.compare_exchange_strong(expected,ticket.id<<1,std::memory_order_acq_rel)){
            ambiguous_.fetch_add(1,std::memory_order_relaxed);return false;
        }
        return true;
    }
    Window Observe()const noexcept{const auto n=encoded_.load(std::memory_order_acquire);return {n>>1,(n&1)!=0};}
    uint64_t Ambiguous()const noexcept{return ambiguous_.load(std::memory_order_relaxed);}
};
struct Observation {
    uint64_t thread{},object{},generation{},window{};
    uint32_t rva{},detail{},scene_frame{};
    int32_t actor{-1};
    Kind kind{};
    bool generation_known{},inside_driver{},scene_frame_known{};
};
template<class Payload>struct RecordedSample {uint64_t sequence{};Payload observation;};
using Sample=RecordedSample<Observation>;
struct Snapshot {
    size_t reserved{},published{},gaps{};
    uint64_t dropped{},invalid{},reentrant_flushes{},failed_flushes{};
};
// Fixed-capacity append-only sink. No allocation, native-memory dereference,
// file I/O or guest writes occur on Reserve/Publish/Append. Slots never recycle;
// a stalled producer is reported as a gap instead of blocking a reader. Keep
// the sink alive until all possible producers are gone; there is no Reset API.
template<size_t Capacity,class Payload=Observation>class Recorder {
    static_assert(Capacity>0);
    using Entry=RecordedSample<Payload>;
    struct Slot {std::atomic<uint8_t> ready{};Entry sample;};
    std::array<Slot,Capacity> slots_{};
    std::atomic<size_t> next_{};
    std::atomic<uint64_t> dropped_{},invalid_{},reentrant_{},flush_failures_{};
    std::atomic_flag flushing_=ATOMIC_FLAG_INIT;
    static void Increment(std::atomic<uint64_t>& counter)noexcept{
        auto old=counter.load(std::memory_order_relaxed);
        while(old!=std::numeric_limits<uint64_t>::max()&&
              !counter.compare_exchange_weak(old,old+1,std::memory_order_relaxed)){}
    }
public:
    class Reservation {
        friend class Recorder;
        Recorder* owner_{};size_t index_{};
        Reservation(Recorder* owner,size_t index):owner_(owner),index_(index){}
    public:
        Reservation(const Reservation&)=delete;
        Reservation& operator=(const Reservation&)=delete;
        Reservation(Reservation&& other)noexcept:owner_(std::exchange(other.owner_,nullptr)),index_(other.index_){}
        Reservation& operator=(Reservation&& other)noexcept{
            owner_=std::exchange(other.owner_,nullptr);index_=other.index_;return *this;
        }
    };
    Recorder()=default;
    Recorder(const Recorder&)=delete;
    Recorder& operator=(const Recorder&)=delete;
    std::optional<Reservation> Reserve()noexcept{
        auto index=next_.load(std::memory_order_relaxed);
        while(index<Capacity){
            if(next_.compare_exchange_weak(index,index+1,std::memory_order_relaxed))
                return Reservation(this,index);
        }
        Increment(dropped_);return std::nullopt;
    }
    bool Publish(Reservation&& ticket,Payload observation)noexcept{
        if(ticket.owner_!=this||ticket.index_>=Capacity){Increment(invalid_);return false;}
        const auto index=ticket.index_;ticket.owner_=nullptr;
        uint8_t empty=0;
        if(!slots_[index].ready.compare_exchange_strong(empty,1,std::memory_order_acquire)){
            Increment(invalid_);return false;
        }
        // Unknown generations remain explicit. Never infer object lifetime from
        // a reused address, native type, callback occurrence or frame label.
        if constexpr(std::is_same_v<Payload,Observation>){
            if(observation.generation_known&&!observation.generation){
                observation.generation_known=false;Increment(invalid_);
            }
        }
        slots_[index].sample={uint64_t(index)+1,observation};
        slots_[index].ready.store(2,std::memory_order_release);return true;
    }
    bool Append(Payload observation)noexcept{
        auto ticket=Reserve();return ticket&&Publish(std::move(*ticket),observation);
    }
    template<class Visitor>bool ForEachReady(Visitor&& visitor,Snapshot& snapshot){
        if(flushing_.test_and_set(std::memory_order_acquire)){Increment(reentrant_);return false;}
        struct Unlock {std::atomic_flag& lock;~Unlock(){lock.clear(std::memory_order_release);}} unlock{flushing_};
        snapshot={};snapshot.reserved=next_.load(std::memory_order_acquire);
        try{
            for(size_t n=0;n<snapshot.reserved;++n){
                if(slots_[n].ready.load(std::memory_order_acquire)!=2){++snapshot.gaps;continue;}
                visitor(static_cast<const Entry&>(slots_[n].sample));++snapshot.published;
            }
        }catch(...){Increment(flush_failures_);return false;}
        snapshot.dropped=dropped_.load(std::memory_order_relaxed);
        snapshot.invalid=invalid_.load(std::memory_order_relaxed);
        snapshot.reentrant_flushes=reentrant_.load(std::memory_order_relaxed);
        snapshot.failed_flushes=flush_failures_.load(std::memory_order_relaxed);return true;
    }
    static constexpr size_t Limit()noexcept{return Capacity;}
};
}
