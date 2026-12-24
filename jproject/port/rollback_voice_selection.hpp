// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_snapshot.hpp"
#include <cstring>

namespace JStarsRollback {
// Scalar state written by the action-entry router at 0x742d0 and the cue
// selector at 0x75880. Only caller-verified action indices are admitted.
// The native voice bank, mixer handles and audio lists stay outside gameplay
// snapshots while terminal cue/stop calls are captured for confirmed output.
class ActionVoiceSelectionDomain final : public StateDomain {
    static constexpr size_t LastCue = 0x5f4;
    static constexpr size_t Suppressed = 0x720;
    static constexpr size_t Rng = 0x724;
    static constexpr size_t RngWords = 4;
    // 0x71c begins the separate sample cue offset.
    static constexpr unsigned CueSlots = (0x71c - LastCue) / sizeof(uint16_t);
    uint32_t id_;
    std::span<uint8_t> object_;
    std::vector<uint16_t> actions_;
    std::function<bool()> bound_;

    template<class T> T Read(size_t offset) const noexcept {
        T value{};
        std::memcpy(&value, object_.data() + offset, sizeof(value));
        return value;
    }
    template<class T> void Write(size_t offset, T value) noexcept {
        std::memcpy(object_.data() + offset, &value, sizeof(value));
    }
    static size_t CueOffset(uint16_t action) noexcept {
        return LastCue + sizeof(uint16_t) * action;
    }

public:
    ActionVoiceSelectionDomain(uint32_t id, std::span<uint8_t> object, std::span<const uint16_t> actions,
                               std::function<bool()> bound)
        : id_(id), object_(object), actions_(actions.begin(), actions.end()), bound_(std::move(bound)) {
        std::sort(actions_.begin(), actions_.end());
        if (!id_ || object_.size() < Rng + RngWords * sizeof(uint32_t) || actions_.empty() ||
            actions_.back() >= CueSlots || std::adjacent_find(actions_.begin(), actions_.end()) != actions_.end() ||
            !Stable()) throw std::invalid_argument("action voice selection binding");
    }
    uint32_t Id() const noexcept override { return id_; }
    uint32_t Version() const noexcept override { return 1; }
    size_t Size() const noexcept override { return (1 + RngWords + 2 * actions_.size()) * 4; }
    bool Stable() const noexcept override {
        try {
            return bound_ && bound_();
        } catch (...) {
            return false;
        }
    }
    Bytes Capture() const override {
        Bytes result;
        result.reserve(Size());
        Put32(result, Read<uint32_t>(Suppressed));
        for (size_t index = 0; index < RngWords; ++index)
            Put32(result, Read<uint32_t>(Rng + index * 4));
        for (uint16_t action : actions_) {
            Put32(result, action);
            Put32(result, Read<uint16_t>(CueOffset(action)));
        }
        return result;
    }
    bool Validate(std::span<const uint8_t> bytes) const noexcept override {
        if (bytes.size() != Size() || Get32(bytes) > 1) return false;
        size_t offset = (1 + RngWords) * 4;
        for (uint16_t action : actions_) {
            if (Get32(bytes.subspan(offset)) != action || Get32(bytes.subspan(offset + 4)) > UINT16_MAX)
                return false;
            offset += 8;
        }
        return true;
    }
    void Apply(std::span<const uint8_t> bytes) noexcept override {
        Write(Suppressed, Get32(bytes));
        for (size_t index = 0; index < RngWords; ++index)
            Write(Rng + index * 4, Get32(bytes.subspan(4 + index * 4)));
        size_t offset = (1 + RngWords) * 4;
        for (uint16_t action : actions_) {
            Write(CueOffset(action), static_cast<uint16_t>(Get32(bytes.subspan(offset + 4))));
            offset += 8;
        }
    }
};
}
