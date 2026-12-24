// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_motion_probe.hpp"

namespace JStarsNarutoGuard {
inline int frame_rate{};
inline uintptr_t base{};
inline JStarsTraining::EntryHook guard_update;

inline int Window(int authored, int fps) {
    if (authored < 0 || authored > 120 || (fps != 30 && fps != 60)) return authored;
    // Two authored ticks of additional input leniency, expressed in live updates.
    return (authored + 2) * (fps / 30);
}

inline void __attribute__((sysv_abi)) Update(void* fighter, void* state) {
    using JStarsMotionProbe::Field;
    using Original = void (__attribute__((sysv_abi)) *)(void*, void*);
    using Entity = int (__attribute__((sysv_abi)) *)(const void*);
    using Character = int (__attribute__((sysv_abi)) *)(int);
    const auto original = JStarsGuest::Cast<Original>(guard_update.Original());
    const int authored = Field<int>(fighter, 0x258);
    const int window = Window(authored, frame_rate);
    if (window == authored ||
        JStarsGuest::Cast<Character>(base + 0x3cd40)(
            JStarsGuest::Cast<Entity>(base + 0x8a3a0)(fighter)) != 4) {
        original(fighter, state);
        return;
    }
    // The native R1 edge handler copies the configured value into its
    // countdown at +0x25c. Keep the authored field intact outside that call.
    auto* configured = static_cast<unsigned char*>(fighter) + 0x258;
    std::memcpy(configured, &window, sizeof(window));
    original(fighter, state);
    std::memcpy(configured, &authored, sizeof(authored));
}

inline void Prepare(uintptr_t address, size_t size) {
    if (!frame_rate) return;
    base = address;
    auto patch = guard_update.Prepare(base, size, 0x56e50,
        JStarsMods::Hex("554889e553504889fb83bb5802000000"),
        JStarsGuest::Address(&Update));
    patch.owner = "replus:naruto-perfect-guard-window";
    auto& patches = JStarsMods::plan.patches;
    patches.insert(std::lower_bound(patches.begin(), patches.end(), patch.rva,
        [](const auto& p, size_t rva) { return p.rva < rva; }), std::move(patch));
}
}
