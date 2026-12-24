// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "render_gpu_timing_core.hpp"
#include "stage_perf_context.hpp"
#include "local_dual_perf.hpp"
#include "performance_config.hpp"
#include "video_core/renderer_vulkan/vk_instance.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>

namespace JStarsGpuTiming {
using Clock=std::chrono::steady_clock;
struct Totals {
    Clock::time_point start=Clock::now();
    uint64_t sessions{};
    double sum_ms{},peak_ms{};
    int map_id=-1;
};
struct State {
    vk::Device device{};
    vk::QueryPool pool{};
    Ring ring{};
    Totals totals{};
    uint64_t id{};
    uint32_t valid_bits{};
    double period_ns{};
    bool attempted{},disabled{};
};
// The pinned Presenter owns three schedulers. The fixed registry also bounds
// metadata if that topology ever changes; exhausting it simply skips timings.
inline constexpr std::size_t SchedulerCapacity=8;
struct Entry {std::atomic<const void*> owner{};State state{};};
inline std::array<Entry,SchedulerCapacity> registry{};
inline std::mutex registry_mutex;
inline const unsigned char retired_owner_sentinel{};
inline std::atomic<uint64_t> next_id{1};
inline State* Find(const void* owner) {
    for(auto& entry:registry)
        if(entry.owner.load(std::memory_order_acquire)==owner)return &entry.state;
    return nullptr;
}
inline State* Acquire(const void* owner) {
    if(auto* state=Find(owner))return state;
    std::lock_guard lock(registry_mutex);
    if(auto* state=Find(owner))return state;
    for(auto& entry:registry){
        if(entry.owner.load(std::memory_order_relaxed))continue;
        entry.state={};
        entry.state.id=next_id.fetch_add(1,std::memory_order_relaxed);
        entry.owner.store(owner,std::memory_order_release);
        return &entry.state;
    }
    return nullptr;
}
inline void Disable(State& state,const char* reason) {
    if(state.disabled)return;
    state.disabled=true;
    JStarsDualView::PerformanceRecord(
        "JSTARS_SCENE_GPU_DISABLED scheduler=%llu reason=%s capacity_pairs=64\n",
        static_cast<unsigned long long>(state.id),reason);
}
inline void Report(State& state,bool force=false) {
    const double seconds=std::chrono::duration<double>(Clock::now()-state.totals.start).count();
    if((!force&&seconds<5.)||(!state.totals.sessions&&!state.ring.skipped))return;
    const auto& totals=state.totals;
    JStarsDualView::PerformanceRecord(
        "JSTARS_SCENE_GPU scheduler=%llu map_id=%d seconds=%.3f sessions=%llu gpu_session_total_ms=%.3f gpu_session_avg_ms=%.3f gpu_session_peak_ms=%.3f skipped_sessions=%llu pending_pairs=%zu capacity_pairs=64 timestamp_valid_bits=%u timestamp_period_ns=%.6f units=gpu_primary_command_buffer_session_not_frame_ms mixed_map_id=-2\n",
        static_cast<unsigned long long>(state.id),totals.map_id,seconds,
        static_cast<unsigned long long>(totals.sessions),totals.sum_ms,
        totals.sessions?totals.sum_ms/static_cast<double>(totals.sessions):0.,totals.peak_ms,
        static_cast<unsigned long long>(state.ring.skipped),state.ring.Pending(),state.valid_bits,state.period_ns);
    state.totals={};
    state.ring.skipped=0;
}
inline void Initialize(State& state,const Vulkan::Instance& instance) {
    state.attempted=true;
    state.device=instance.GetDevice();
    const auto physical=instance.GetPhysicalDevice();
    const auto families=physical.getQueueFamilyProperties();
    const auto family=instance.GetGraphicsQueueFamilyIndex();
    state.period_ns=physical.getProperties().limits.timestampPeriod;
    if(family>=families.size())return Disable(state,"queue_family_missing");
    state.valid_bits=families[family].timestampValidBits;
    if(!state.valid_bits||state.valid_bits>64||!std::isfinite(state.period_ns)||state.period_ns<=0.)
        return Disable(state,"timestamps_unsupported");
    const vk::QueryPoolCreateInfo info={
        .queryType=vk::QueryType::eTimestamp,
        .queryCount=static_cast<uint32_t>(PairCount*2),
    };
    const auto result=state.device.createQueryPool(&info,nullptr,&state.pool);
    if(result!=vk::Result::eSuccess)return Disable(state,"query_pool_creation_failed");
}
inline void Poll(State& state,uint64_t completed) {
    if(!state.pool||state.disabled)return;
    const bool ok=state.ring.Poll(completed,[&](uint32_t index,QueryValues& values){
        // Interleaved 64-bit timestamp/availability values, with no WAIT or
        // PARTIAL flag. Timeline completion alone never substitutes for availability.
        std::array<uint64_t,4> data{};
        const auto result=state.device.getQueryPoolResults(state.pool,index*2,2,sizeof(data),
            data.data(),sizeof(uint64_t)*2,
            vk::QueryResultFlagBits::e64|vk::QueryResultFlagBits::eWithAvailability);
        if(result!=vk::Result::eSuccess&&result!=vk::Result::eNotReady)return QueryStatus::Error;
        if(result==vk::Result::eNotReady||!data[1]||!data[3])return QueryStatus::NotReady;
        values={data[0],data[2]};
        return QueryStatus::Ready;
    },[&](QueryValues values,int map_id){
        auto& totals=state.totals;
        if(!totals.sessions)totals.map_id=map_id;
        else if(totals.map_id!=map_id)totals.map_id=-2;
        const double ms=Milliseconds(values,state.valid_bits,state.period_ns);
        ++totals.sessions;
        totals.sum_ms+=ms;
        totals.peak_ms=std::max(totals.peak_ms,ms);
    });
    if(!ok)Disable(state,"query_results_failed");
    Report(state);
}
inline void Begin(const void* owner,const Vulkan::Instance& instance,vk::CommandBuffer command,
                  uint64_t completed) {
    if(!JStarsPerformance::DetailedEnabled())return;
    auto* state=Find(owner);
    const bool enabled=JStarsDualView::PerformanceEnabled();
    if(!state&&enabled)state=Acquire(owner);
    if(!state)return;
    if(!state->attempted&&enabled)Initialize(*state,instance);
    Poll(*state,completed);
    if(!enabled||state->disabled||!state->pool)return;
    const int index=state->ring.Begin(JStarsStagePerfContext::map_id.load(std::memory_order_relaxed));
    if(index<0){Report(*state);return;}
    command.resetQueryPool(state->pool,index*2,2);
    command.writeTimestamp(vk::PipelineStageFlagBits::eTopOfPipe,state->pool,index*2);
}
inline void End(const void* owner,vk::CommandBuffer command) {
    if(!JStarsPerformance::DetailedEnabled())return;
    auto* state=Find(owner);
    if(!state||state->disabled||!state->pool)return;
    const int index=state->ring.End();
    if(index>=0)command.writeTimestamp(vk::PipelineStageFlagBits::eBottomOfPipe,state->pool,index*2+1);
}
inline void Submitted(const void* owner,uint64_t tick,vk::Result result) {
    if(!JStarsPerformance::DetailedEnabled())return;
    auto* state=Find(owner);
    if(!state||state->disabled||!state->pool)return;
    if(result!=vk::Result::eSuccess)return Disable(*state,"queue_submission_failed");
    state->ring.Submitted(tick);
}
inline void Destroy(const void* owner,uint64_t completed) {
    std::lock_guard lock(registry_mutex);
    for(auto& entry:registry){
        if(entry.owner.load(std::memory_order_acquire)!=owner)continue;
        auto& state=entry.state;
        // adapt_render_cost audits native Presenter::Finish for all three
        // schedulers, then reset of their newly begun, unsubmitted command buffers.
        // Never introduce a profiling wait, even if that contract is violated.
        if(!state.ring.AllSubmittedComplete(completed)){
            Disable(state,"shutdown_incomplete_pool_retained_until_device_destroy");
            entry.owner.store(&retired_owner_sentinel,std::memory_order_release);
            return; // Keep this registry slot occupied too: the fallback stays bounded.
        }
        Poll(state,completed);
        Report(state,true);
        if(state.pool)state.device.destroyQueryPool(state.pool);
        entry.owner.store(nullptr,std::memory_order_release);
        return;
    }
}
}
