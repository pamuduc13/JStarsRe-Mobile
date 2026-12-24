// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "mods.hpp"

namespace JStarsStartup {
inline std::vector<JStarsMods::Patch> Patches(bool enabled) {
    if (!enabled) return {};
    // CUSA01593 01.02, admitted by the existing executable SHA/version gate.
    // d51d0 initializes scene+50 to null. d5440 builds the logo list (+58/+60)
    // and finally assigns its head to the current-display cursor (+50).
    // Leave that cursor null: d5350 uses its normal empty-list completion path.
    // All initialization, resource loading and ownership remain intact. Both
    // destructors traverse +58, not +50, so the undisplayed list is still freed.
    // This is the boot-logo scene only; no shared factory/movie selector changes.
    return {{"builtin-startup:skip-logo-display", 0xd5e41,
             JStarsMods::Hex("49894f50"), JStarsMods::Hex("90909090")}};
}
inline void Configure(bool enabled) {
    auto additions=Patches(enabled);
    auto& patches=JStarsMods::plan.patches;
    patches.insert(patches.end(), additions.begin(), additions.end());
    std::sort(patches.begin(), patches.end(), [](auto&a,auto&b){return a.rva<b.rva;});
    for(size_t i=1;i<patches.size();++i)
        JStarsMods::Require(patches[i-1].rva+patches[i-1].before.size()<=patches[i].rva,
                            "mod conflicts with SkipStartupCredits");
    if(enabled) JStarsMods::plan.order.push_back("builtin-skip-startup-credits");
}
}
