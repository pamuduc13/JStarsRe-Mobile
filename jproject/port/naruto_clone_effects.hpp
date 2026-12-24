// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_hooks.hpp"

namespace JStarsNarutoCloneEffects {
// Native model action replacement emits event 0x1d for every previous runner.
// For a kind-1 helper this means retirement *and* a disappearance puff. A
// persistent clone changes runners for hit reactions/retreat without departing.
// Do not suppress the effect renderer globally: summons, defeated clones and
// every ordinary Naruto animation helper retain the same native effect bank.
inline JStarsTraining::EntryHook helper_event_hook;
inline bool (*persistent_control)(const void*){};
using Handle = int(__attribute__((sysv_abi)) *)(void*, const void*);
inline int EventType(const void* event) {
    int type{};
    if(event)std::memcpy(&type,static_cast<const unsigned char*>(event)+0x10,sizeof(type));
    return type;
}
inline int __attribute__((sysv_abi)) HelperEvent(void* control,const void* event) {
    if(control && event && EventType(event)==0x1d &&
       persistent_control && persistent_control(control))return 1;
    return JStarsGuest::Cast<Handle>(helper_event_hook.Original())(control,event);
}
inline void Prepare(uintptr_t base,size_t size,bool (*is_persistent)(const void*)) {
    persistent_control=is_persistent;
    auto patch=helper_event_hook.Prepare(base,size,0x76ee0,
        JStarsMods::Hex("554889e5415741564154534881eca0000000"),
        JStarsGuest::Address(&HelperEvent));
    patch.owner="replus:persistent-clone-action-transition-effects";
    auto& patches=JStarsMods::plan.patches;
    patches.insert(std::lower_bound(patches.begin(),patches.end(),patch.rva,
        [](const auto& item,size_t rva){return item.rva<rva;}),std::move(patch));
}
}
