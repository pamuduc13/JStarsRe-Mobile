// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "performance_config.hpp"
#include "frame_rate.hpp"
#include "local_dual_view.hpp"
#include "stage_perf_context.hpp"
#include <array>
#include <chrono>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
namespace JStarsDualView {
inline bool PresentHitchEnabled(){
    static const bool enabled=[] {
        const auto* value=std::getenv("JSTARS_PRESENT_HITCH");
        return value && std::string_view(value)=="1";
    }();
    return enabled;
}
inline std::mutex performance_log_mutex;
inline std::ofstream performance_log;
inline void StartPerformanceLog(const std::filesystem::path& path) {
    std::lock_guard lock(performance_log_mutex);
    performance_log.open(path,std::ios::out|std::ios::trunc);
    if(!performance_log)throw std::runtime_error("Cannot create frame performance log");
}
template<class... Args> inline void PerformanceRecord(const char* format,Args... args) {
    char line[2048];const int count=std::snprintf(line,sizeof(line),format,args...);
    if(count<=0)return;
    std::lock_guard lock(performance_log_mutex);
    std::fputs(line,stderr);
    if(performance_log){performance_log.write(line,std::min<size_t>(count,sizeof(line)-1));performance_log.flush();}
}
inline bool PerformanceEnabled() {return JStarsRate::mode==60||JStarsDualView::Snapshot().active;}
inline void RecordLateFlip(double milliseconds) {
    struct Samples {
        std::chrono::steady_clock::time_point start=std::chrono::steady_clock::now();
        uint64_t count{};double sum{},peak{};
    };
    static thread_local Samples totals;
    ++totals.count;totals.sum+=milliseconds;totals.peak=std::max(totals.peak,milliseconds);
    if(std::chrono::steady_clock::now()-totals.start<std::chrono::seconds(5))return;
    PerformanceRecord("JSTARS_VIDEOOUT_PERF late_frames=%llu late_ms=%.3f/%.3f engine_rate=%d\n",
        static_cast<unsigned long long>(totals.count),totals.sum/totals.count,totals.peak,JStarsRate::mode);
    totals={};
}
struct PresentTimings {
    using Clock=std::chrono::steady_clock;
    struct Totals {
        Clock::time_point start=Clock::now();
        uint64_t frames{},fresh{},secondary{};
        JStarsRate::Snapshot initial_rate{};
        JStarsStagePerfContext::FrameContext initial_context;
        bool rate_valid{};
        std::array<double,5> sum{},peak{};
    };
    static thread_local Totals totals;
    bool enabled{};
    bool trace_hitch=PresentHitchEnabled();
    Clock::time_point last=Clock::now();
    std::array<double,5> times{};
    Clock::time_point lock_acquired{},present_returned{};
    double lock_wait{},present_call{};
    bool recreate{};
    explicit PresentTimings(bool active){enabled=active||JStarsRate::mode==60||trace_hitch||JStarsPerformance::DetailedEnabled();}
    void Mark(size_t phase){
        if(!enabled)return;
        const auto now=Clock::now();times[phase]=std::chrono::duration<double,std::milli>(now-last).count();last=now;
    }
    void PresentLockAcquired(){
        if(!trace_hitch)return;
        lock_acquired=Clock::now();
        lock_wait=std::chrono::duration<double,std::milli>(lock_acquired-last).count();
    }
    void PresentReturned(bool queued){
        if(!trace_hitch)return;
        present_returned=Clock::now();
        present_call=std::chrono::duration<double,std::milli>(present_returned-lock_acquired).count();
        recreate=!queued;
    }
    void ReportPresentHitch(){
        if(!trace_hitch || times[4]<2000./JStarsRate::mode)return;
        const auto after=std::chrono::duration<double,std::milli>(last-present_returned).count();
        PerformanceRecord("JSTARS_PRESENT_HITCH total_ms=%.3f lock_ms=%.3f driver_ms=%.3f after_ms=%.3f recreated=%d\n",
            times[4],lock_wait,present_call,after,int(recreate));
    }
    void Finish(bool reused,bool secondary,uint64_t chains,uint64_t busy,uint64_t duplicates,uint64_t pending=0){
        if(!enabled){totals={};return;}
        auto& t=totals;
        if(!t.frames){
            t.rate_valid=JStarsRate::Sample(t.initial_rate);
            if(JStarsPerformance::DetailedEnabled())t.initial_context=JStarsStagePerfContext::Capture();
        }
        ++t.frames;t.fresh+=!reused;t.secondary+=secondary;
        for(size_t i=0;i<times.size();++i){t.sum[i]+=times[i];t.peak[i]=std::max(t.peak[i],times[i]);}
        const double seconds=std::chrono::duration<double>(Clock::now()-t.start).count();
        if(seconds<5.)return;
        JStarsRate::Snapshot rate{};const bool valid=JStarsRate::Sample(rate) && t.rate_valid;
        const double loops=valid?uint32_t(rate.outer_loops-t.initial_rate.outer_loops)/seconds:-1.;
        const double vblanks=valid?uint32_t(rate.vblank_ticks-t.initial_rate.vblank_ticks)/seconds:-1.;
        PerformanceRecord("JSTARS_DUAL_PERF fresh_fps=%.2f frames=%llu p2=%llu acquire_ms=%.3f/%.3f secondary_ms=%.3f/%.3f compose_ms=%.3f/%.3f submit_ms=%.3f/%.3f present_ms=%.3f/%.3f chains=%llu busy=%llu duplicates=%llu pending_acquires=%llu engine_hz=%.1f loops_per_s=%.2f native_interval_units_per_s=%.2f flip_interval=%u\n",
            t.fresh/seconds,static_cast<unsigned long long>(t.frames),static_cast<unsigned long long>(t.secondary),
            t.sum[0]/t.frames,t.peak[0],t.sum[1]/t.frames,t.peak[1],t.sum[2]/t.frames,t.peak[2],
            t.sum[3]/t.frames,t.peak[3],t.sum[4]/t.frames,t.peak[4],
            static_cast<unsigned long long>(chains),static_cast<unsigned long long>(busy),
            static_cast<unsigned long long>(duplicates),static_cast<unsigned long long>(pending),
            rate.engine_hz,loops,vblanks,rate.last_interval);
        if(JStarsPerformance::DetailedEnabled()){
            const auto end=JStarsStagePerfContext::Capture();
            const auto& start=t.initial_context;
            PerformanceRecord(
                "JSTARS_FRAME_CONTEXT start_map=%d end_map=%d start_variant=%d end_variant=%d "
                "start_scene=%d end_scene=%d start_camera=%d end_camera=%d start_hud_mask=%d end_hud_mask=%d "
                "configured_fps=%d fresh_fps=%.2f window_s=%.3f\n",
                start.map,end.map,start.stage_variant,end.stage_variant,int(start.view.scene),int(end.view.scene),
                int(start.view.camera),int(end.view.camera),start.view.hud_mask,end.view.hud_mask,
                JStarsRate::mode,t.fresh/seconds,seconds);
        }
        t={};
    }
};
inline thread_local PresentTimings::Totals PresentTimings::totals{};

// Producer-side waits were absent from PresentTimings. A pending secondary
// acquire semaphore could hold present_done on the GPU while the CPU-side
// acquire/submit/present calls all returned in under a millisecond.
struct ProducerTotals {
    using Clock=std::chrono::steady_clock;
    Clock::time_point start=Clock::now();
    uint64_t frames{},frame_waits{};
    double queue_sum{},queue_peak{},fence_sum{},fence_peak{},texture_sum{},texture_peak{},work_sum{},work_peak{};
};
inline thread_local ProducerTotals producer_totals{};
struct FrameWaitTimings {
    using Clock=ProducerTotals::Clock;
    bool enabled=PerformanceEnabled();
    Clock::time_point last=Clock::now();
    void QueueReady(){
        if(!enabled)return;
        const auto now=Clock::now();const double ms=std::chrono::duration<double,std::milli>(now-last).count();
        auto& t=producer_totals;t.queue_sum+=ms;t.queue_peak=std::max(t.queue_peak,ms);last=now;
    }
    void FenceReady(){
        if(!enabled)return;
        const double ms=std::chrono::duration<double,std::milli>(Clock::now()-last).count();
        auto& t=producer_totals;t.fence_sum+=ms;t.fence_peak=std::max(t.fence_peak,ms);++t.frame_waits;
    }
};
struct FramePrepareTimings {
    using Clock=ProducerTotals::Clock;
    bool enabled=PerformanceEnabled();
    Clock::time_point last=Clock::now();
    void TextureReady(){
        if(!enabled)return;
        const auto now=Clock::now();const double ms=std::chrono::duration<double,std::milli>(now-last).count();
        auto& t=producer_totals;t.texture_sum+=ms;t.texture_peak=std::max(t.texture_peak,ms);
        last=now;
    }
    void FrameReady(){
        if(!enabled){producer_totals={};return;}
        auto& t=producer_totals;const auto now=Clock::now();
        const double ms=std::chrono::duration<double,std::milli>(now-last).count();
        t.work_sum+=ms;t.work_peak=std::max(t.work_peak,ms);++t.frames;
        if(now-t.start<std::chrono::seconds(5))return;
        const double waits=double(std::max<uint64_t>(1,t.frame_waits));
        PerformanceRecord("JSTARS_RENDER_PERF frames=%llu free_queue_ms=%.3f/%.3f gpu_fence_ms=%.3f/%.3f source_update_ms=%.3f/%.3f prepare_ms=%.3f/%.3f\n",
            static_cast<unsigned long long>(t.frames),t.queue_sum/waits,t.queue_peak,t.fence_sum/waits,t.fence_peak,
            t.texture_sum/t.frames,t.texture_peak,t.work_sum/t.frames,t.work_peak);
        t={};
    }
};
}
