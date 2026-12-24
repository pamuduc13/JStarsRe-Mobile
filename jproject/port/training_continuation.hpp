// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <optional>

namespace JStarsTraining {
// Limited to the verified 3-stock Free Battle rule. Only the native Training
// runtime may call this when its scene, rule, token, and Prevent option match.
// Re-arm at 2/3, not at 3/3: a terminal KO can latch action state before the
// verdict hook is reached. Returning nullopt means no change.
constexpr std::optional<int32_t> RearmStock(int32_t lost,int32_t total) noexcept {
    if(total==3 && lost==2)return int32_t{1};
    return std::nullopt;
}
}
