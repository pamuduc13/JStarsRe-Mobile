// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "local_dual_perf.hpp"
#include "performance_config.hpp"
#include "render_cache_core.hpp"
#include "render_pipeline_binding.hpp"
#include "render_image_lookup_stats.hpp"
#include "geometry_transfer_policy.hpp"

namespace JStarsRenderCost {
using Clock = std::chrono::steady_clock;
enum Kind { Draw, Compute, Wait, Submit, KindCount };
struct Totals {
    Clock::time_point start=Clock::now();
    std::array<uint64_t,KindCount> calls{};
    std::array<double,KindCount> sum{},peak{};
    std::array<double,5> phases{};
    uint64_t issued{},indices{},pipeline_binds{};
    JStarsRate::Snapshot initial{};
    bool sampled=JStarsRate::Sample(initial);
};
inline thread_local Totals totals;
struct Scope {
    bool enabled=JStarsPerformance::DetailedEnabled() && JStarsDualView::PerformanceEnabled();
    Kind kind;
    Clock::time_point start{},last{};
    std::array<double,5> phases{};
    uint64_t issued{},indices{};
    bool pipeline_bound{};
    size_t next_phase{};
    explicit Scope(Kind value):kind(value){if(enabled)start=last=Clock::now();}
    void Mark(size_t phase) {
        if(!enabled)return;
        const auto now=Clock::now();
        phases[phase]+=std::chrono::duration<double,std::milli>(now-last).count();last=now;next_phase=std::min<size_t>(phase+1,4);
    }
    ~Scope() {
        if(!enabled)return;
        const auto now=Clock::now();
        auto& t=totals;
        const double elapsed=std::chrono::duration<double,std::milli>(now-start).count();
        ++t.calls[kind];t.sum[kind]+=elapsed;t.peak[kind]=std::max(t.peak[kind],elapsed);
        if(kind==Draw){
            // Charge early returns to their last unfinished phase as well.
            phases[next_phase]+=std::chrono::duration<double,std::milli>(now-last).count();
            for(size_t i=0;i<5;++i)t.phases[i]+=phases[i];
            t.issued+=issued;t.indices+=indices;t.pipeline_binds+=pipeline_bound;
        }
        const double seconds=std::chrono::duration<double>(now-t.start).count();
        if(seconds<5.)return;
        JStarsRate::Snapshot end{};
        const uint32_t loops=t.sampled&&JStarsRate::Sample(end)?uint32_t(end.outer_loops-t.initial.outer_loops):0;
        // CPU spans overlap: waits/submits can be nested within resource binding.
        // They must never be added together to estimate a complete frame.
        const double divisor=loops?double(loops):1.;
        JStarsDualView::PerformanceRecord(
            "JSTARS_SCENE_CPU seconds=%.3f native_loops=%u draw_calls=%llu issued=%llu direct_indices=%llu draw_ms_per_loop=%.3f pipeline_ms=%.3f resources_ms=%.3f buffers_ms=%.3f commands_ms=%.3f pending_ms=%.3f compute_ms=%.3f wait_ms=%.3f submit_ms=%.3f draw_peak_ms=%.3f wait_peak_ms=%.3f submit_peak_ms=%.3f graphics_pipeline_binds=%llu graphics_pipeline_binds_skipped=%llu units=cpu_wall_ms_per_loop_not_gpu\n",
            seconds,loops,static_cast<unsigned long long>(t.calls[Draw]),
            static_cast<unsigned long long>(t.issued),static_cast<unsigned long long>(t.indices),
            t.sum[Draw]/divisor,t.phases[1]/divisor,t.phases[2]/divisor,t.phases[3]/divisor,
            t.phases[4]/divisor,t.phases[0]/divisor,t.sum[Compute]/divisor,t.sum[Wait]/divisor,
            t.sum[Submit]/divisor,t.peak[Draw],t.peak[Wait],t.peak[Submit],
            static_cast<unsigned long long>(t.pipeline_binds),
            static_cast<unsigned long long>(t.issued-t.pipeline_binds));
        auto& cache=JStarsRenderCache::counters;
        auto& lookup=JStarsImageLookup::totals;
        if(lookup.calls){
            JStarsDualView::PerformanceRecord("JSTARS_IMAGE_LOOKUP calls=%llu exact_hits=%llu overlap_fallbacks=%llu region_cache_hits=%llu region_cache_misses=%llu region_native_scans=%llu region_bypasses=%llu region_overflows=%llu region_capacity=256 region_max_ids=16\n",
                static_cast<unsigned long long>(lookup.calls),static_cast<unsigned long long>(lookup.hits),
                static_cast<unsigned long long>(lookup.fallbacks),
                static_cast<unsigned long long>(lookup.region_hits),static_cast<unsigned long long>(lookup.region_misses),
                static_cast<unsigned long long>(lookup.region_scans),static_cast<unsigned long long>(lookup.region_bypasses),
                static_cast<unsigned long long>(lookup.region_overflows));
            lookup={};
        }
        if(cache.hits+cache.misses+cache.vertex_requests+cache.index_requests){
            JStarsDualView::PerformanceRecord("JSTARS_LAYOUT_CACHE hits=%llu misses=%llu capacity=512 entries=metadata_only vertex_requests=%llu index_requests=%llu geometry_requested_bytes=%llu geometry_streamed=%llu geometry_arena_upload_ranges=%llu\n",
                static_cast<unsigned long long>(cache.hits),static_cast<unsigned long long>(cache.misses),
                static_cast<unsigned long long>(cache.vertex_requests),static_cast<unsigned long long>(cache.index_requests),
                static_cast<unsigned long long>(cache.geometry_bytes),
                static_cast<unsigned long long>(JStarsGeometryTransfer::streamed),
                static_cast<unsigned long long>(JStarsGeometryTransfer::arena_uploads));
            JStarsGeometryTransfer::streamed=JStarsGeometryTransfer::arena_uploads=0;
            cache={};
        }
        t={};
    }
};
}
