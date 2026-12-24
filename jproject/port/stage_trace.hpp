// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_motion_probe.hpp"
#include "stage_perf_context.hpp"

namespace JStarsStageTrace {
using JStarsMotionProbe::Field;
inline JStarsTraining::EntryHook selection_assets, map_load, map_ready, map_event;
inline JStarsTraining::EntryHook stage_preview, break_object_parse;
inline JStarsTraining::EntryHook break_visibility, break_retire;
inline JStarsTraining::EntryHook break_collision_a, break_collision_b;
inline uintptr_t base{};
// Shared entry points: production stage variants and optional diagnostics must
// never install overlapping detours. Observers run even when tracing is off.
inline void (*observe_map_load)(const void*){};
using NativeMapLoad=void (__attribute__((sysv_abi)) *)(void*,const void*);
inline void (*around_map_load)(void*,const void*,NativeMapLoad){};
using NativeBreakRetire=void (__attribute__((sysv_abi)) *)(void*);
inline void (*around_break_retire)(void*,NativeBreakRetire){};
inline void (*observe_stage_preview)(void*){};
inline bool (*apply_break_visibility)(void*,int){};
inline bool (*apply_break_collision)(const void*,int,bool){};

inline bool RuntimeBreakable(const void* object) {
    if(!object || !JStarsLatency::enabled.load(std::memory_order_relaxed))return false;
    const auto table=Field<uintptr_t>(object,0);
    // The three authored break kinds use these two native runtime classes.
    // The shared retire routine also serves unrelated effects and props.
    return table==base+0x7ce090 || table==base+0x7ce130;
}
inline int64_t ObjectId(const void* object) {
    return static_cast<int64_t>(reinterpret_cast<uintptr_t>(object));
}
inline const void* BreakSource(const void* object) {
    return Field<const void*>(object,0x290);
}
inline void BreakIdentity(const void* object) {
    const auto* source=BreakSource(object);
    JStarsLatency::Record("stage_break_runtime",ObjectId(object),ObjectId(source),Field<int>(object,0x2b0));
    JStarsLatency::Record("stage_break_runtime_state",ObjectId(object),Field<int>(object,0x140),Field<int>(object,0x1b8));
}
inline void __attribute__((sysv_abi)) BreakVisibility(void* object,int visible) {
    using Native=void(__attribute__((sysv_abi))*)(void*,int);
    const bool trace=RuntimeBreakable(object);
    const int before=trace?Field<int>(object,0x1b8):0;
    const auto* source=trace?BreakSource(object):nullptr;
    const auto flags=source?Field<uint32_t>(source,0x18):0;
    if(!apply_break_visibility || !apply_break_visibility(object,visible))
        JStarsGuest::Cast<Native>(break_visibility.Original())(object,visible);
    if(trace && before!=Field<int>(object,0x1b8)) {
        BreakIdentity(object);
        JStarsLatency::Record("stage_break_visibility",ObjectId(object),before,Field<int>(object,0x1b8));
        if(source)JStarsLatency::Record("stage_break_source_flags",ObjectId(source),flags,Field<uint32_t>(source,0x18));
    }
}
inline void __attribute__((sysv_abi)) BreakRetire(void* object) {
    const bool trace=RuntimeBreakable(object) && Field<int>(object,0x140)!=0;
    const int before=trace?Field<int>(object,0x140):0;
    if(trace)BreakIdentity(object);
    const auto retire=JStarsGuest::Cast<NativeBreakRetire>(break_retire.Original());
    if(around_break_retire)around_break_retire(object,retire);
    else retire(object);
    if(trace) {
        JStarsLatency::Record("stage_break_retire",ObjectId(object),before,Field<int>(object,0x140));
        JStarsLatency::Record("stage_break_retire_caller",ObjectId(object),
            reinterpret_cast<uintptr_t>(__builtin_return_address(0))-base);
    }
}
inline void BreakCollision(JStarsTraining::EntryHook& hook,void* object,int enabled,const char* label) {
    using Native=void(__attribute__((sysv_abi))*)(void*,int);
    if(apply_break_collision && apply_break_collision(object,enabled,&hook==&break_collision_b))return;
    const bool trace=RuntimeBreakable(object);
    JStarsGuest::Cast<Native>(hook.Original())(object,enabled);
    if(trace)JStarsLatency::Record(label,ObjectId(object),enabled,ObjectId(BreakSource(object)));
}
inline void __attribute__((sysv_abi)) BreakCollisionA(void* object,int enabled) {
    BreakCollision(break_collision_a,object,enabled,"stage_break_collision_a");
}
inline void __attribute__((sysv_abi)) BreakCollisionB(void* object,int enabled) {
    BreakCollision(break_collision_b,object,enabled,"stage_break_collision_b");
}

inline void __attribute__((sysv_abi)) SelectionAssets(void* scene) {
    using Native = void (__attribute__((sysv_abi)) *)(void*);
    JStarsLatency::Record("stage_select_assets", 0,
        reinterpret_cast<uintptr_t>(__builtin_return_address(0)) - base);
    JStarsGuest::Cast<Native>(selection_assets.Original())(scene);
}

inline void __attribute__((sysv_abi)) MapLoad(void* loader, const void* request) {
    JStarsStagePerfContext::map_id.store(request ? Field<int>(request, 0) : -1,
                                       std::memory_order_relaxed);
    if(observe_map_load)observe_map_load(request);
    if (request) JStarsLatency::Record("stage_map_load", Field<int>(request, 0),
        Field<int>(request, 4), reinterpret_cast<uintptr_t>(__builtin_return_address(0)) - base);
    const auto load=JStarsGuest::Cast<NativeMapLoad>(map_load.Original());
    if(around_map_load)around_map_load(loader,request,load);
    else load(loader,request);
}

inline void __attribute__((sysv_abi)) MapReady(void* map) {
    using Native = void (__attribute__((sysv_abi)) *)(void*);
    JStarsGuest::Cast<Native>(map_ready.Original())(map);
    const int breakables = Field<int>(map, 0xa8c);
    if (breakables > 0)
        JStarsLatency::Record("stage_map_ready", breakables,
            Field<int>(map, 0xa84), reinterpret_cast<uintptr_t>(__builtin_return_address(0)) - base);
}

inline void __attribute__((sysv_abi)) StagePreview(void* scene) {
    using Native = void (__attribute__((sysv_abi)) *)(void*);
    JStarsLatency::Record("stage_preview_index", Field<int>(scene, 0x4c), Field<int>(scene, 0x48));
    JStarsGuest::Cast<Native>(stage_preview.Original())(scene);
    if(observe_stage_preview)observe_stage_preview(scene);
}

inline void __attribute__((sysv_abi)) BreakObjectParse(void* group, const void* table,
        int index, uintptr_t arg4, uintptr_t arg5, const void* cursor) {
    using Native = void (__attribute__((sysv_abi)) *)(void*, const void*, int,
        uintptr_t, uintptr_t, const void*);
    const int before = Field<int>(group, 0x134);
    const int offset = cursor ? Field<int>(cursor, 0) : -1;
    JStarsGuest::Cast<Native>(break_object_parse.Original())(group, table, index, arg4, arg5, cursor);
    if (Field<int>(group, 0x134) > before) {
        JStarsLatency::Record("stage_break_record", index, offset, reinterpret_cast<uintptr_t>(group));
        using Lookup=const void*(__attribute__((sysv_abi))*)(const void*,int);
        const auto* node=JStarsGuest::Cast<Lookup>(base+0x331290)(group,index);
        const auto* data=node?Field<const void*>(node,0x30):nullptr;
        const auto* definition=data?Field<const void*>(data,0x38):nullptr;
        if(definition) {
            // Join the loader index to the exact source node later owned by
            // the runtime break actor; index alone could not identify a hit.
            JStarsLatency::Record("stage_break_source",ObjectId(node),index,ObjectId(group));
            JStarsLatency::Record("stage_break_definition",ObjectId(node),Field<int>(definition,0),Field<int>(definition,4));
            JStarsLatency::Record("stage_break_links",ObjectId(node),Field<int>(data,0x40),Field<int>(data,0x50));
        }
    }
}

inline void __attribute__((sysv_abi)) MapEvent(void* map, const void* event) {
    using Native = void (__attribute__((sysv_abi)) *)(void*, const void*);
    const auto before = Field<int>(map, 0xa84);
    JStarsGuest::Cast<Native>(map_event.Original())(map, event);
    const auto after = Field<int>(map, 0xa84);
    JStarsLatency::Record("stage_map_event", Field<int>(map, 0xa8c), before, after);
}

inline void Prepare(uintptr_t address, size_t size) {
    if (!JStarsMotionProbe::enabled) return;
    base = address;
    const auto add = [&](auto& hook, size_t rva, const char* expected, uintptr_t callback) {
        if(hook.Size())return;
        auto patch = hook.Prepare(base, size, rva, JStarsMods::Hex(expected), callback);
        patch.owner = "diagnostic:stage-trace";
        JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(selection_assets, 0x29f800, "554889e5415741564154534881ec10010000",
        JStarsGuest::Address(&SelectionAssets));
    add(map_load, 0x295110, "554889e54157415641554154534881ec281c0000",
        JStarsGuest::Address(&MapLoad));
    add(map_ready, 0x210bf0, "554889e5415741564154534883ec104989ff",
        JStarsGuest::Address(&MapReady));
    add(map_event, 0x210e20, "554889e54157415641554154534883ec18",
        JStarsGuest::Address(&MapEvent));
    add(stage_preview, 0x1dc330, "554889e54157415641554154534881ec88000000",
        JStarsGuest::Address(&StagePreview));
    add(break_object_parse, 0x212600, "554889e541574156415541545350",
        JStarsGuest::Address(&BreakObjectParse));
    add(break_visibility,0x217f40,"554889e54156534189f64889fb4489b3b8010000",
        JStarsGuest::Address(&BreakVisibility));
    add(break_retire,0x2160e0,"554889e553504889fb83bb4001000000",
        JStarsGuest::Address(&BreakRetire));
    add(break_collision_a,0x217ed0,"554889e54157415653504189f64989ff",
        JStarsGuest::Address(&BreakCollisionA));
    add(break_collision_b,0x217e20,"554889e54157415653504189f64989ff",
        JStarsGuest::Address(&BreakCollisionB));
}
}
