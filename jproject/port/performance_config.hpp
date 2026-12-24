// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdlib>
#include <cstring>

namespace JStarsPerformance {
// Diagnostic probes execute timers and driver queries in rendering hot paths.
// Ordinary play must not pay that cost. Read the opt-in once before use.
inline bool DetailedEnabled() {
    static const bool enabled=[] {
        const auto* value=std::getenv("JSTARS_DETAILED_PERF");
        return value && std::strcmp(value,"1")==0;
    }();
    return enabled;
}
}
