// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "mods.hpp"

namespace JStarsAdventureDialogue {

inline std::vector<JStarsMods::Patch> Patches() {
    using JStarsMods::Hex;
    constexpr const char* padding = "6666666666662e0f1f840000000000";
    return {
        // The story script creates its dialogue at 16e65f -> 154b70.
        // ECX is the number of updates between two-character reveals. The
        // leaf returns one for native 30 Hz or two for live 60 Hz.
        {"builtin-fps60:adventure-dialogue-cadence", 0x16e65f,
            Hex("b901000000"), Hex("e8fd64feff")},
        {"builtin-fps60:adventure-dialogue-rate-leaf", 0x154b61,
            Hex(padding), Hex("31c9803d5a3d65003c0f94c1ffc1c3")},

        // Cross already selects the native reveal-all path by zeroing +64.
        // Clear the remaining reveal wait at +26c too so that the next
        // update processes that input even during the added wait frame.
        {"builtin-fps60:adventure-dialogue-confirm", 0x155197,
            Hex("e905010000"), Hex("e955efffff")},
        {"builtin-fps60:adventure-dialogue-confirm-leaf", 0x1540f1,
            Hex(padding), Hex("4183a4246c02000000e9a211000090")},
    };
}

}
