// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "replus_motion_probe.hpp"

namespace JStarsTsunaStamina {
using JStarsMotionProbe::Field;
inline JStarsTraining::EntryHook action_cost_hook;
inline uintptr_t image_base{};

inline void __attribute__((sysv_abi)) SetActionCosts(void* fighter, const void* action) {
    using SetCosts = void (__attribute__((sysv_abi)) *)(void*, const void*);
    JStarsGuest::Cast<SetCosts>(action_cost_hook.Original())(fighter, action);
    if (!action || Field<uintptr_t>(fighter, 0) != image_base + 0x7b1620 ||
        Field<int>(fighter, 0x3c) != 36 || !Field<const void*>(action, 0x90)) return;

    // The fighter has loaded the action row and applied its native modifiers.
    // The same dash and sidestep actions serve their ground and air poses.
    const int action_id = Field<int>(action, 4);
    if (action_id != 11 && action_id != 16) return;

    constexpr size_t entry_cost_offset = 0x118;
    constexpr size_t continuing_cost_offset = 0x11c;
    auto* bytes = static_cast<unsigned char*>(fighter);
    const int entry_cost = Field<int>(fighter, entry_cost_offset);
    const int continuing_cost = Field<int>(fighter, continuing_cost_offset);
    if (entry_cost > 0) {
        const int cost = action_id == 11 ? 0 : entry_cost / 2;
        std::memcpy(bytes + entry_cost_offset, &cost, sizeof(cost));
    }
    if (continuing_cost > 0) {
        const int cost = continuing_cost / 2;
        std::memcpy(bytes + continuing_cost_offset, &cost, sizeof(cost));
    }
}

inline void Prepare(uintptr_t base, size_t size) {
    if (!JStarsMotionProbe::fast_r2_animations) return;
    image_base = base;
    auto patch = action_cost_hook.Prepare(base, size, 0x5cfc0,
        JStarsMods::Hex("554889e5415741564154534883ec10"),
        JStarsGuest::Address(&SetActionCosts));
    patch.owner = "replus:tsuna-movement-stamina";
    JStarsMods::plan.patches.push_back(std::move(patch));
}
} // namespace JStarsTsunaStamina
