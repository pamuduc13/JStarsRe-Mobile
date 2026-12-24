// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "latency_trace.hpp"
#include <unordered_map>

namespace JStarsPresentationLatency {
// Local correlation only. These timestamps describe host CPU/API boundaries,
// not GPU completion, monitor scanout, or the input which caused a frame.
struct Ticket {int64_t id{},prepare{},queued{},dequeued{};};
inline constexpr size_t MaximumFrames=4096;
inline std::mutex mutex;
inline std::unordered_map<const void*,Ticket> frames;
inline int64_t next_id{};
inline bool overflow_reported{};
inline int64_t Time(int64_t supplied){return supplied?supplied:JStarsLatency::Now();}
inline int64_t Elapsed(int64_t end,int64_t begin){return begin&&end>=begin?end-begin:0;}
inline void Reset(){std::lock_guard lock(mutex);frames.clear();next_id=0;overflow_reported=false;}
inline Ticket Lookup(const void* frame){
    if(!JStarsLatency::enabled.load(std::memory_order_relaxed))return {};
    std::lock_guard lock(mutex);const auto found=frames.find(frame);return found==frames.end()?Ticket{}:found->second;
}
inline void Forget(const void* frame){
    if(!JStarsLatency::enabled.load(std::memory_order_relaxed))return;
    std::lock_guard lock(mutex);frames.erase(frame);
}
inline void PreparedFrame(const void* frame,int64_t begin,int64_t supplied=0){
    if(!frame || !begin || !JStarsLatency::enabled.load(std::memory_order_relaxed))return;
    const auto now=Time(supplied);Ticket ticket;bool overflow=false;
    {
        std::lock_guard lock(mutex);
        const auto found=frames.find(frame);
        if(found==frames.end()&&frames.size()>=MaximumFrames){overflow=!overflow_reported;overflow_reported=true;}
        else {ticket={++next_id,begin,0,0};frames[frame]=ticket;}
    }
    if(overflow)JStarsLatency::Record("presentation_tracking_full",0,MaximumFrames,0,now);
    if(!ticket.id)return;
    JStarsLatency::Record("frame_prepare_begin",ticket.id,0,0,begin);
    JStarsLatency::Record("frame_obtained",ticket.id,Elapsed(now,begin),0,now);
}
inline void PreparationSubmitted(const void* frame,int64_t supplied=0){
    const auto ticket=Lookup(frame);if(!ticket.id)return;const auto now=Time(supplied);
    JStarsLatency::Record("frame_prepared",ticket.id,Elapsed(now,ticket.prepare),0,now);
}
inline void Enqueued(const void* frame,int64_t depth,int index,int64_t supplied=0){
    if(!JStarsLatency::enabled.load(std::memory_order_relaxed))return;
    const auto now=Time(supplied);int64_t id=0;
    {std::lock_guard lock(mutex);auto found=frames.find(frame);if(found!=frames.end()){found->second.queued=now;id=found->second.id;}}
    if(id)JStarsLatency::Record("flip_enqueue",id,depth,index,now);
}
inline void Dequeued(const void* frame,int64_t remaining,int64_t supplied=0){
    if(!JStarsLatency::enabled.load(std::memory_order_relaxed))return;
    const auto now=Time(supplied);Ticket ticket;
    {std::lock_guard lock(mutex);auto found=frames.find(frame);if(found!=frames.end()){found->second.dequeued=now;ticket=found->second;}}
    if(ticket.id)JStarsLatency::Record("flip_dequeue",ticket.id,ticket.queued?Elapsed(now,ticket.queued):-1,remaining,now);
}
class PresentSpan {
    int64_t id{},begin{},acquire{},call{};
    int status{}; // 0 no successful present, 1 queued successfully, 2 intentionally skipped
public:
    explicit PresentSpan(const void* frame,bool fresh,int64_t supplied=0){
        if(!fresh)return;id=Lookup(frame).id;if(!id)return;begin=Time(supplied);
        JStarsLatency::Record("present_begin",id,0,0,begin);
    }
    void AcquireBegin(int64_t supplied=0){if(id)acquire=Time(supplied);}
    void Acquired(int64_t supplied=0){if(id){const auto now=Time(supplied);JStarsLatency::Record("present_acquired",id,Elapsed(now,acquire),0,now);}}
    void Submitted(int64_t supplied=0){if(id){const auto now=Time(supplied);JStarsLatency::Record("present_submit",id,Elapsed(now,begin),0,now);}}
    void CallBegin(int64_t supplied=0){if(id){call=Time(supplied);JStarsLatency::Record("present_call_begin",id,0,0,call);}}
    void CallReturned(bool queued,int64_t supplied=0){if(id){const auto now=Time(supplied);status=queued?1:0;JStarsLatency::Record("present_call_return",id,Elapsed(now,call),queued,now);}}
    void Skipped(){status=2;}
    ~PresentSpan(){if(id){const auto now=JStarsLatency::Stamp();if(now)JStarsLatency::Record("present_return",id,Elapsed(now,begin),status,now);}}
};
}
