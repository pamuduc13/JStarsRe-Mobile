// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "battle_control_settings.hpp"
#include <array>
#include <cstdint>
#include <cstring>

namespace JStarsBattleButtons {
// ScePad samples are converted to the title's own digital masks in 34f62f.
inline constexpr uint32_t NativeButton(uint32_t sce) {
    switch (sce) {
    case 0x8000: return 0x80;       // Square
    case 0x1000: return 0x10;       // Triangle
    case 0x2000: return 0x20;       // Circle
    case 0x4000: return 0x40;       // Cross
    case 0x0800: return 0x200;      // R1
    case 0x0400: return 0x100;      // L1
    case 0x0100: return 0x400;      // L2
    case 0x0200: return 0x800;      // R2
    case 0x0002: return 0x100000;   // L3
    case 0x0004: return 0x200000;   // R3
    case 0x0080: return 4;          // D-pad Left
    case 0x0020: return 8;          // D-pad Right
    case 0x0010: return 1;          // D-pad Up
    case 0x0040: return 2;          // D-pad Down
    case 0x0008: return 0x400000;   // Options
    case 0x100000: return 0x1000000; // Touchpad
    default: return 0;
    }
}

inline constexpr size_t StockActions = 10;
inline constexpr uint32_t NativeDpad = 0xf;
using Bindings = std::array<uint32_t, 29>;
using JStarsBattleControls::DefaultButtons;
using JStarsBattleControls::Profile;
inline constexpr uint32_t NativeActionMask = [] {
    uint32_t mask = 0;
    for (size_t action = 0; action < StockActions; ++action)
        mask |= NativeButton(DefaultButtons[action]);
    return mask;
}();

// Both Tag families use the dedicated extension directions, rather than the
// native D-pad communication slots. Shared Tag sources pick the first action
// in the Control Settings order. Distinct, simultaneous directions are still
// handled by the original Tag policy.
inline uint32_t TagDirections(uint32_t buttons, const Profile& profile, bool native) {
    uint32_t result = 0, used = 0;
    for (size_t action = StockActions; action < profile.buttons.size(); ++action) {
        const auto source = native ? NativeButton(profile.buttons[action]) : profile.buttons[action];
        if (source && (buttons & source) && !(used & source)) {
            result |= native ? NativeButton(DefaultButtons[action]) : DefaultButtons[action];
            used |= source;
        }
    }
    return result;
}

inline const void* SelectBindings(const void* bindings, Bindings& storage, const Profile& profile,
                                  uint32_t buttons, bool guard_priority) {
    std::array<uint32_t, StockActions> sources;
    bool changed = false;
    for (size_t action = 0; action < StockActions; ++action) {
        sources[action] = NativeButton(profile.buttons[action]);
        changed |= sources[action] != NativeButton(DefaultButtons[action]);
    }
    const bool guard_blocks_run = guard_priority &&
        (buttons & sources[4]) && (buttons & sources[7]);
    if (!changed && !guard_blocks_run) return bindings;

    std::memcpy(storage.data(), bindings, sizeof(storage));
    for (auto& mask : storage) {
        if (guard_blocks_run && (mask & NativeButton(DefaultButtons[7]))) {
            mask = 0;
            continue;
        }
        if (!changed || !(mask & NativeActionMask)) continue;
        uint32_t mapped = mask & ~NativeActionMask;
        for (size_t action = 0; action < StockActions; ++action)
            if (mask & NativeButton(DefaultButtons[action])) mapped |= sources[action];
        mask = mapped;
    }
    return storage.data();
}
} // namespace JStarsBattleButtons
