// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>

namespace JStarsPipelineProfile {
using Clock = std::chrono::steady_clock;

// Only instantiate on cache misses. Leave regular draws and dispatches alone.
struct Creation {
    const char* kind;
    std::uint64_t key;
    Clock::time_point start = Clock::now();

    ~Creation() {
        const auto elapsed = Clock::now() - start;
        if (elapsed < std::chrono::milliseconds(2))
            return;
        static thread_local Clock::time_point last_report{};
        if (start - last_report < std::chrono::milliseconds(100))
            return;
        last_report = start;
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            start.time_since_epoch()).count();
        std::fprintf(stderr, "JSTARS_PIPELINE_MISS kind=%s key=%llx steady_ns=%lld ms=%.3f\n",
                     kind, static_cast<unsigned long long>(key), static_cast<long long>(ns),
                     std::chrono::duration<double, std::milli>(elapsed).count());
    }
};
}
