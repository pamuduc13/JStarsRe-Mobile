// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdint>

namespace JStarsEffortCounter {
inline constexpr uint32_t ChordFrames = 10;
inline constexpr uint32_t DoubleTapFrames = 18;
inline constexpr uint32_t ParryFramesAt60Hz = 6;
inline constexpr uint32_t FreezeFrames = 6;
inline constexpr uint32_t MissRecoveryFrames = 12;

enum class ExchangePhase { Parry, Frozen, Retaliate, Finished };

constexpr ExchangePhase ExchangeAt(uint32_t triggered, uint32_t frame) {
    const uint32_t elapsed = frame - triggered;
    if (elapsed == 0) return ExchangePhase::Parry;
    if (elapsed < FreezeFrames) return ExchangePhase::Frozen;
    if (elapsed == FreezeFrames) return ExchangePhase::Retaliate;
    return ExchangePhase::Finished;
}

class CounterInput {
public:
    constexpr bool Sample(uint32_t frame, bool up, bool square, int rate) {
        if (sampled_ && last_frame_ == frame) return false;
        last_frame_ = frame;
        if (!sampled_) {
            sampled_ = true;
            up_held_ = up;
            square_held_ = square;
            return false;
        }

        const bool fresh_up = up && !up_held_;
        const bool fresh_square = square && !square_held_;
        up_held_ = up;
        square_held_ = square;

        const auto parry_steps = ParryFramesAt60Hz * rate / 60;
        if (armed_ && frame - armed_frame_ > parry_steps)
            Miss(armed_frame_ + parry_steps + 1);
        if (recovering_ && frame - missed_frame_ >= MissRecoveryFrames)
            recovering_ = false;
        if (!up && !square) wait_for_release_ = false;
        if (armed_ || recovering_ || wait_for_release_) return false;

        if (fresh_up) {
            pairing_ = tap_pending_ && frame - tap_frame_ <= DoubleTapFrames;
            tap_pending_ = !pairing_;
            tap_frame_ = frame;
            if (pairing_) first_frame_ = frame;
        }
        if (!pairing_) return false;
        if (frame - first_frame_ > ChordFrames) {
            pairing_ = false;
            return false;
        }
        if (fresh_square && up) {
            pairing_ = false;
            armed_ = true;
            armed_frame_ = frame;
            wait_for_release_ = true;
            tap_pending_ = false;
            return true;
        }
        return false;
    }

    constexpr bool Ready(uint32_t frame, int rate) const {
        // The native command producer precedes collision admission. A chord
        // published on the collision's update still precedes the actual hit.
        return armed_ && frame - armed_frame_ <= ParryFramesAt60Hz * rate / 60;
    }

    constexpr void Consume() { armed_ = false; }

private:
    constexpr void Miss(uint32_t frame) {
        armed_ = false;
        recovering_ = true;
        missed_frame_ = frame;
    }

    uint32_t last_frame_{};
    uint32_t first_frame_{};
    uint32_t armed_frame_{};
    uint32_t missed_frame_{};
    uint32_t tap_frame_{};
    bool tap_pending_{};
    bool sampled_{};
    bool up_held_{};
    bool square_held_{};
    bool pairing_{};
    bool armed_{};
    bool recovering_{};
    bool wait_for_release_{};
};
}
