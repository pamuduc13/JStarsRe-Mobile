// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "network_gameplay_input.hpp"

namespace JStarsGalleryReplayInput {

struct Role {
    int route{};
    int device{-1};
};
enum class Signal : uint8_t { EffortSquare, LandingFace, LockCameraMotion, LockVisible, AutoLockEnabled };

// Installed by Gallery before the guest begins. Read callbacks only act on
// an admitted tagged recording, leaving the stock Gallery route untouched.
inline bool (*playback)() noexcept{};
inline bool (*playback_online)() noexcept{};
inline Role (*read_role)(int actor) noexcept{};
inline uint8_t (*read_signal)(int actor, Signal, uint8_t detail) noexcept{};
inline void (*write_signal)(int actor, Signal, uint8_t detail, uint8_t value) noexcept{};

inline bool Playing() noexcept { return playback && playback(); }
inline bool ReplayingOnline() noexcept { return Playing() && playback_online && playback_online(); }
inline bool SimulatedOnline() noexcept {
    return JStarsNetworkInput::enabled.load(std::memory_order_relaxed) || ReplayingOnline();
}

inline Role EffectiveRole(int actor, int route, int device) noexcept {
    return Playing() && read_role ? read_role(actor) : Role{route, device};
}
inline bool Human(int route, bool online) noexcept {
    return route == 1 || (online && route == 2);
}

template<class NativeSample>
uint8_t Sample(int actor, Signal signal, uint8_t detail, NativeSample&& native_sample) {
    // Read an observed frame value without consulting a physical pad or the
    // spectator camera. Missing values are reported by the tape reader.
    if (Playing()) return read_signal ? read_signal(actor, signal, detail) : 0;
    const uint8_t value = native_sample();
    if (write_signal) write_signal(actor, signal, detail, value);
    return value;
}
}
