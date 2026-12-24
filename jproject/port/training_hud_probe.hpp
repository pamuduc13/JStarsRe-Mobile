// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string_view>
namespace JStarsTraining {
enum class HudProbeMode : std::uint8_t { Filtered, Passthrough, Unhooked };
constexpr HudProbeMode ParseHudProbeMode(std::string_view s) noexcept {
    return s == "passthrough" ? HudProbeMode::Passthrough :
           s == "unhooked" ? HudProbeMode::Unhooked : HudProbeMode::Filtered;
}
constexpr bool InstallHudBattleHook(HudProbeMode mode) noexcept {
    return mode != HudProbeMode::Unhooked;
}
constexpr bool RunHudFilter(HudProbeMode mode) noexcept {
    return mode == HudProbeMode::Filtered;
}
constexpr const char* HudProbeModeName(HudProbeMode mode) noexcept {
    switch (mode) {
        case HudProbeMode::Filtered: return "filtered";
        case HudProbeMode::Passthrough: return "passthrough";
        case HudProbeMode::Unhooked: return "unhooked";
    }
    return "invalid";
}
} // namespace JStarsTraining
