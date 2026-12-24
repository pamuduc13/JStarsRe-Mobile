// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_runtime.hpp"
#include "local_dual_view.hpp"
#include "local_dual_perf.hpp"
#include "stage_trace.hpp"
#include <unordered_map>

namespace JStarsStageVisibility {
inline bool enabled{};
inline uintptr_t base{};
inline JStarsTraining::EntryHook property_hook;
template<class T>inline T Field(const void* data,size_t offset){
    T value{};std::memcpy(&value,static_cast<const unsigned char*>(data)+offset,sizeof(value));return value;
}
// Keep authored near/middle LOD transitions so distant scenery can still use
// inexpensive meshes. A finite stage-wide terminal radius avoids infinity/NaN
// arithmetic in the native renderer; it comfortably exceeds every arena.
inline bool Maximize(std::array<unsigned char,16>& data) {
    const float last=Field<float>(data.data(),12);
    if(!std::isfinite(last)||last<=0||last>=100000.f)return false;
    const float limit=100000.f;
    std::memcpy(data.data()+12,&limit,4);return true;
}
inline thread_local unsigned stage_depth{};
inline std::atomic<uint64_t> stage_generation{};
inline JStarsTraining::EntryHook bind_hook,area_visibility_hook,draw_hook,area_update_hook;
inline bool UsesExtendedVisibility() {
    constexpr int sanctuary = 6;
    return JStarsStagePerfContext::map_id.load(std::memory_order_relaxed) != sanctuary;
}
using Bind=void(__attribute__((sysv_abi))*)(void*,const void*,const void*);
inline void __attribute__((sysv_abi)) BindStage(void* group,const void* table,const void* model){
    ++stage_generation;
    struct Scope {Scope(){++stage_depth;}~Scope(){--stage_depth;}} scope;
    JStarsGuest::Cast<Bind>(bind_hook.Original())(group,table,model);
}
inline bool KeepAreaVisible(const void* node,size_t caller){
    if(!node||(caller!=0x214b49&&caller!=0x214bdc)||!UsesExtendedVisibility())return false;
    const auto data=Field<uintptr_t>(node,0x30);
    return JStarsTraining::Live::Readable(data,0x54)&&
        Field<uintptr_t>(reinterpret_cast<void*>(data),0x38)==0&&
        Field<unsigned>(reinterpret_cast<void*>(data),0x40)==0&&
        Field<unsigned>(reinterpret_cast<void*>(data),0x50)==0;
}
inline void __attribute__((noinline,sysv_abi)) AreaVisibility(void* node,int visible){
    const auto caller=reinterpret_cast<uintptr_t>(__builtin_return_address(0))-base;
    if(KeepAreaVisible(node,caller)){
        visible=1;
        if(Field<uint32_t>(node,0x18)&0x80000000u)return;
    }
    using Set=void(__attribute__((sysv_abi))*)(void*,int);
    JStarsGuest::Cast<Set>(area_visibility_hook.Original())(node,visible);
}
inline void PrimeArea(void* object){
    if(!UsesExtendedVisibility())return;
    const auto area=reinterpret_cast<uintptr_t>(object);
    if(!JStarsTraining::Live::Readable(area,0x698))return;
    static thread_local uint64_t generation{};
    static thread_local std::unordered_map<uintptr_t,uintptr_t> primed;
    const auto current=stage_generation.load();
    if(generation!=current){primed.clear();generation=current;}
    const auto head=Field<uintptr_t>(object,0x60);
    if(auto it=primed.find(area);it!=primed.end()&&it->second==head)return;
    primed[area]=head;
    // Native214ae0 skips its entire list when initially outside an area whose
    // enabled latch is zero. Prime static nodes once so they are present even
    // before the player has ever entered that area.
    auto entry=head;
    for(unsigned n=0;entry&&n<16384;++n){
        if(!JStarsTraining::Live::Readable(entry,0x18))break;
        const auto node=Field<void*>(reinterpret_cast<void*>(entry),0x10);
        if(node&&KeepAreaVisible(node,0x214b49)&&!(Field<uint32_t>(node,0x18)&0x80000000u)){
            using Set=void(__attribute__((sysv_abi))*)(void*,int);
            JStarsGuest::Cast<Set>(area_visibility_hook.Original())(node,1);
        }
        entry=Field<uintptr_t>(reinterpret_cast<void*>(entry),8);
    }
}
inline void __attribute__((sysv_abi)) UpdateArea(void* area,const void* point){
    PrimeArea(area);
    using Update=void(__attribute__((sysv_abi))*)(void*,const void*);
    JStarsGuest::Cast<Update>(area_update_hook.Original())(area,point);
}
inline void __attribute__((sysv_abi)) DrawStage(void* map,void* context){
    using Clock=std::chrono::steady_clock;
    static thread_local auto start=Clock::now();
    static thread_local double total{},peak{};
    static thread_local unsigned count{};
    const auto before=Clock::now();
    using Draw=void(__attribute__((sysv_abi))*)(void*,void*);
    JStarsGuest::Cast<Draw>(draw_hook.Original())(map,context);
    const auto now=Clock::now();const double ms=std::chrono::duration<double,std::milli>(now-before).count();
    total+=ms;peak=std::max(peak,ms);++count;
    if(now-start>=std::chrono::seconds(5)){
        JStarsDualView::PerformanceRecord("JSTARS_STAGE_DRAW calls=%u cpu_ms=%.3f/%.3f map_id=%d extended_visibility=%d\n",
            count,total/count,peak,JStarsStagePerfContext::map_id.load(std::memory_order_relaxed),
            int(UsesExtendedVisibility()));
        count=0;total=peak=0;start=now;
    }
}
inline bool FarLocator(const char* path) {
    // Native names are bounded strings supplied by the model resource parser.
    if(!path)return false;
    constexpr char prefix[]="|locators_";
    const auto at=reinterpret_cast<uintptr_t>(path);
    return JStarsTraining::Live::Readable(at,sizeof(prefix)-1)&&
           std::memcmp(path,prefix,sizeof(prefix)-1)==0;
}
inline bool CopyCaller(size_t caller) {
    // Every admitted caller copies exactly 16 data bytes immediately. The
    // scratch result is never retained by the native asset manager.
    return caller==0x22518a||caller==0x225646||caller==0x241673||caller==0x241865;
}
struct Scratch {
    std::array<unsigned char,24> property;
    std::array<unsigned char,16> data;
};
inline thread_local Scratch scratch{};
inline const void* Adjust(const void* property,const char* path,size_t caller,bool dual) {
    if(!property||!CopyCaller(caller)||!UsesExtendedVisibility()||(!stage_depth&&!FarLocator(path))||
       !JStarsTraining::Live::Readable(reinterpret_cast<uintptr_t>(property),24))return property;
    const auto data=Field<uintptr_t>(property,0x10);
    if(!JStarsTraining::Live::Readable(data,16))return property;
    std::memcpy(scratch.data.data(),reinterpret_cast<void*>(data),16);
    if(!Maximize(scratch.data))return property;
    std::memcpy(scratch.property.data(),property,24);
    const auto replacement=reinterpret_cast<uintptr_t>(scratch.data.data());
    std::memcpy(scratch.property.data()+0x10,&replacement,sizeof(replacement));
    return scratch.property.data();
}
using Lookup=const void* (__attribute__((sysv_abi)) *)(const void*,const char*,const char*);
inline const void* __attribute__((noinline,sysv_abi)) Property(const void* resource,const char* path,const char* type) {
    const auto result=JStarsGuest::Cast<Lookup>(property_hook.Original())(resource,path,type);
    const auto caller=reinterpret_cast<uintptr_t>(__builtin_return_address(0))-base;
    // Those four calls are all literal LODModelInfo readers in the audited
    // title. Reject all other consumers before taking any layout lock.
    if(!CopyCaller(caller))return result;
    const auto adjusted=Adjust(result,path,caller,true);
    if(adjusted!=result){
        static std::atomic<unsigned> reports{};
        if(reports.fetch_add(1,std::memory_order_relaxed)<8)
            JStarsDualView::PerformanceRecord("JSTARS_FAR_SCENERY native_reader=%zx limit=%.1f stage_wide=1\n",
                caller,Field<float>(scratch.data.data(),12));
    }
    return adjusted;
}
inline void Prepare(uintptr_t address,size_t size) {
    if(!enabled)return;
    base=address;
    auto add=[&](auto& hook,size_t rva,const char* prefix,uintptr_t callback){
        if(hook.Size())return;
        auto p=hook.Prepare(base,size,rva,JStarsMods::Hex(prefix),callback);
        p.owner="graphics:stage-draw-distance";JStarsMods::plan.patches.push_back(std::move(p));
    };
    JStarsStageTrace::base=address;
    add(JStarsStageTrace::map_load,0x295110,"554889e54157415641554154534881ec281c0000",
        JStarsGuest::Address(&JStarsStageTrace::MapLoad));
    add(bind_hook,0x212d80,"554889e54157415641554154534883ec58",JStarsGuest::Address(&BindStage));
    add(area_visibility_hook,0x213200,"4889f88b481889ca81ca00000080",JStarsGuest::Address(&AreaVisibility));
    add(area_update_hook,0x214ae0,"554889e5415653c5fa104714c5fa104f24",JStarsGuest::Address(&UpdateArea));
    add(draw_hook,0x210cf0,"554889e54156534989f64889fb8bb3900a0000",JStarsGuest::Address(&DrawStage));
    auto patch=property_hook.Prepare(base,size,0x52dce0,
        JStarsMods::Hex("554889e5415741564154534989d74989f4"),JStarsGuest::Address(&Property));
    patch.owner="graphics:stage-draw-distance";JStarsMods::plan.patches.push_back(std::move(patch));
}
}
