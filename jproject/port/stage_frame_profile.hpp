// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include "local_dual_perf.hpp"
#include "stage_trace.hpp"
#include "stage_perf_context.hpp"

namespace JStarsStageFrameProfile {
// Diagnostic-only, enabled before guest entry. These are elapsed host times in
// native game CPU scopes, including any waits; they are not GPU timestamps.
inline bool enabled{};
// Independent read-only observer, configured before guest entry. Object
// addresses remain opaque local identities; this does not certify lifetimes.
inline void (*observe_operation)(void*,const void*,int,bool) noexcept{};
inline std::atomic<uint64_t> map_generation{};
inline void (*previous_map_load)(const void*){};
inline void (*previous_battle_destroy)(void*){};
inline JStarsTraining::EntryHook operation_hook, postprocess_hook;
inline constexpr size_t OperationCount=32;
inline constexpr size_t Scheduler=32, Postprocess0=33, Postprocess1=34;
inline constexpr size_t RadialSingle=35, RadialSplit=36;
inline constexpr size_t TrainingPre=37, TrainingPost=38, FreeCamera=39, TrainingInput=40;
inline constexpr size_t UnknownOperation=41;
inline constexpr size_t FreeCameraScene=42, FreeCameraShadow=43;
inline constexpr size_t TagUpdate=44, TagService=45, FreeCameraPin=46;
inline constexpr size_t TrainingRules=47, TrainingStamina=48, TrainingRuleChecks=49, BucketCount=50;
inline constexpr unsigned ReportLimit=120;
using Clock=std::chrono::steady_clock;
struct Bucket {uint64_t calls{};double elapsed{},peak{},self{};};
struct Totals {
    std::array<Bucket,BucketCount> buckets{};
    Clock::time_point start{};
    uint64_t generation{},discarded{},unknown{};
    int map{-1};unsigned reports{};
};
inline thread_local Totals totals;
struct Scope;
inline thread_local Scope* current_scope{};

inline const char* Kind(size_t bucket) {
    if(bucket<OperationCount)return "operation";
    if(bucket==Scheduler)return "scheduler";
    if(bucket==Postprocess0 || bucket==Postprocess1)return "postprocess";
    if(bucket==RadialSingle)return "radial_single";
    if(bucket==RadialSplit)return "radial_split";
    if(bucket==TrainingPre)return "training_pre";
    if(bucket==TrainingPost)return "training_post";
    if(bucket==FreeCamera)return "free_camera";
    if(bucket==TrainingInput)return "training_input";
    if(bucket==FreeCameraScene)return "free_camera_scene";
    if(bucket==FreeCameraShadow)return "free_camera_shadow";
    if(bucket==TagUpdate)return "tag_update";
    if(bucket==TagService)return "tag_service";
    if(bucket==FreeCameraPin)return "free_camera_pin";
    if(bucket==TrainingRules)return "training_rules";
    if(bucket==TrainingStamina)return "training_stamina";
    if(bucket==TrainingRuleChecks)return "training_rule_checks";
    return "operation_unknown";
}
inline void Emit(const Totals& t,Clock::time_point now,const char* reason) {
    if(t.map<0 || t.reports>=ReportLimit)return;
    const auto seconds=std::chrono::duration<double>(now-t.start).count();
    for(size_t i=0;i<t.buckets.size();++i) {
        const auto& b=t.buckets[i];if(!b.calls)continue;
        const int phase=i<OperationCount?int(i):-1;
        const int view=i==Postprocess0?0:(i==Postprocess1?1:-1);
        JStarsDualView::PerformanceRecord(
            "JSTARS_NATIVE_PERF map=%d thread=%lu window_s=%.3f kind=%s phase=%d view=%d calls=%llu elapsed_ms=%.3f/%.3f self_ms=%.3f total_ms=%.3f discarded=%llu unknown=%llu reason=%s timing=cpu_scope_wall\n",
            t.map,static_cast<unsigned long>(GetCurrentThreadId()),seconds,Kind(i),phase,view,
            static_cast<unsigned long long>(b.calls),b.elapsed/b.calls,b.peak,b.self/b.calls,b.elapsed,
            static_cast<unsigned long long>(t.discarded),static_cast<unsigned long long>(t.unknown),reason);
    }
}
inline void Record(size_t bucket,int map,uint64_t generation,double elapsed,double self,Clock::time_point now) {
    auto& t=totals;
    if(map!=JStarsStagePerfContext::map_id.load(std::memory_order_relaxed) ||
       generation!=map_generation.load(std::memory_order_relaxed)) {++t.discarded;return;}
    if(t.map!=map || t.generation!=generation) {
        if(t.map>=0)Emit(t,now,"stage_change");
        t={};t.map=map;t.generation=generation;t.start=now;
    }
    if(t.reports>=ReportLimit)return;
    if(bucket>=BucketCount){++t.unknown;return;}
    if(bucket==UnknownOperation)++t.unknown;
    auto& b=t.buckets[bucket];++b.calls;b.elapsed+=elapsed;b.peak=std::max(b.peak,elapsed);b.self+=self;
    if(now-t.start<std::chrono::seconds(5))return;
    Emit(t,now,"interval");++t.reports;
    t.buckets={};t.start=now;t.discarded=0;t.unknown=0;
}
struct Scope {
    Scope* parent{};Clock::time_point start{};double children{};
    size_t bucket{};int map{-1};uint64_t generation{};bool active{};
    explicit Scope(size_t kind):bucket(kind) {
        if(!enabled)return;
        map=JStarsStagePerfContext::map_id.load(std::memory_order_relaxed);
        if(map<0)return;
        generation=map_generation.load(std::memory_order_relaxed);
        // A long earlier match must not exhaust diagnostics for later maps.
        if(totals.map==map && totals.generation==generation && totals.reports>=ReportLimit)return;
        parent=current_scope;current_scope=this;start=Clock::now();active=true;
    }
    Scope(const Scope&)=delete;Scope& operator=(const Scope&)=delete;
    ~Scope() {
        if(!active)return;
        const auto now=Clock::now();
        const double ms=std::chrono::duration<double,std::milli>(now-start).count();
        current_scope=parent;if(parent)parent->children+=ms;
        Record(bucket,map,generation,ms,std::max(0.,ms-children),now);
    }
};
inline void ObserveMapLoad(const void* request) {
    int map=-1;if(request)std::memcpy(&map,request,sizeof(map));
    // No assumptions about stage names or destroyed variants are used here.
    JStarsStagePerfContext::map_id.store(map,std::memory_order_relaxed);
    map_generation.fetch_add(1,std::memory_order_relaxed);
    if(previous_map_load)previous_map_load(request);
}
inline void ObserveBattleDestroy(void* manager) {
    JStarsStagePerfContext::map_id.store(-1,std::memory_order_relaxed);
    map_generation.fetch_add(1,std::memory_order_relaxed);
    if(previous_battle_destroy)previous_battle_destroy(manager);
}
inline void __attribute__((sysv_abi)) ExecuteOperation(void* manager,const void* operation) {
    // 8b110 builds the record; 8b2e0 reads +10 and synchronously calls each
    // registered actor's vtable+18. Phase IDs stay neutral until independently
    // identified. Timing the enqueue wrapper 8b2b0 would omit this work.
    int phase=-1;if(operation)std::memcpy(&phase,static_cast<const unsigned char*>(operation)+0x10,4);
    const Scope scope(phase>=0 && phase<int(OperationCount)?size_t(phase):UnknownOperation);
    struct Observation {
        decltype(observe_operation) observer;void* manager;const void* operation;int detail;
        Observation(void* m,const void* op,int value) noexcept:
            observer(observe_operation),manager(m),operation(op),detail(value){
            if(observer)observer(manager,operation,detail,true);
        }
        ~Observation(){if(observer)observer(manager,operation,detail,false);}
    } observation(manager,operation,phase);
    using Native=void(__attribute__((sysv_abi))*)(void*,const void*);
    JStarsGuest::Cast<Native>(operation_hook.Original())(manager,operation);
}
inline void __attribute__((sysv_abi)) Postprocess(void* renderer,int view) {
    const Scope scope(view==0?Postprocess0:(view==1?Postprocess1:BucketCount));
    using Native=void(__attribute__((sysv_abi))*)(void*,int);
    JStarsGuest::Cast<Native>(postprocess_hook.Original())(renderer,view);
}
inline void Prepare(uintptr_t address,size_t size) {
    if(!enabled && !observe_operation)return;
    const auto add=[&](auto& hook,size_t rva,const char* prefix,uintptr_t callback) {
        if(hook.Size())return;
        auto patch=hook.Prepare(address,size,rva,JStarsMods::Hex(prefix),callback);
        patch.owner="diagnostic:stage-frame-profile";JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(operation_hook,0x8b2e0,"554889e5415741564154534989f7",JStarsGuest::Address(&ExecuteOperation));
    // Trace-only operation capture does not enable timing, map observers,
    // lifecycle detours or postprocess instrumentation.
    if(!enabled)return;
    JStarsStageTrace::base=address;
    if(JStarsStageTrace::observe_map_load!=&ObserveMapLoad) {
        previous_map_load=JStarsStageTrace::observe_map_load;
        JStarsStageTrace::observe_map_load=&ObserveMapLoad;
    }
    if(JStarsMotionProbe::before_battle_destroy!=&ObserveBattleDestroy) {
        previous_battle_destroy=JStarsMotionProbe::before_battle_destroy;
        JStarsMotionProbe::before_battle_destroy=&ObserveBattleDestroy;
    }
    JStarsMotionProbe::battle_lifecycle_hooks=true;
    add(JStarsStageTrace::map_load,0x295110,"554889e54157415641554154534881ec281c0000",JStarsGuest::Address(&JStarsStageTrace::MapLoad));
    add(postprocess_hook,0xd8650,"554889e5415741564154534889fb",JStarsGuest::Address(&Postprocess));
}
}
