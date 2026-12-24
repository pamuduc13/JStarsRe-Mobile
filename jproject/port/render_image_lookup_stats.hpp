// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace JStarsImageLookup {
// A hit means the exact-address prepass found the same perfect candidate as
// the native range scan. Common resource validation may still recreate it.
struct Totals {
    std::uint64_t calls{},hits{},fallbacks{};
    std::uint64_t region_hits{},region_misses{},region_scans{},region_bypasses{},region_overflows{};
};
inline thread_local Totals totals;
}
