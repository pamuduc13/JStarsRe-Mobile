// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <atomic>
#include <chrono>
#include <cmath>

namespace JStarsEffortShake {
using Clock = std::chrono::steady_clock;
inline constexpr auto Duration = std::chrono::milliseconds(110);
struct Offset { float x{}, y{}; };
inline std::atomic<Clock::duration::rep> started{};

inline void Trigger(Clock::time_point now = Clock::now()) {
    started.store(now.time_since_epoch().count(), std::memory_order_relaxed);
}

inline void Clear() {
    started.store(0, std::memory_order_relaxed);
}

inline Offset At(Clock::duration elapsed) {
    if (elapsed < Clock::duration::zero() || elapsed >= Duration) return {};
    const float life = std::chrono::duration<float>(elapsed) / std::chrono::duration<float>(Duration);
    const float gain = 1.f - life;
    // A small kick with a smooth decay. The horizontal amplitude is
    // normalized to the presented view, so it also scales to split view.
    return {.003f * gain * std::cos(life * 12.f),
            .002f * gain * std::sin(life * 15.f + .8f)};
}

inline Offset Sample() {
    auto ticks = started.load(std::memory_order_relaxed);
    if (!ticks) return {};
    const auto elapsed = Clock::now() - Clock::time_point{Clock::duration{ticks}};
    if (elapsed >= Duration) {
        started.compare_exchange_strong(ticks, 0, std::memory_order_relaxed);
        return {};
    }
    return At(elapsed);
}
}
