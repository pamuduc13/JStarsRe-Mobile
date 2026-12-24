// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_snapshot.hpp"
#include <bit>
#include <cmath>
#include <cstring>

namespace JStarsRollback {

// Native projectile child requests made by 7f3d0. The stage records and their
// delays are fixed for one projectile life. The detached caller owns the
// spawned objects or journals these requests instead of creating objects.
class ProjectileScheduleDomain final : public StateDomain {
    static constexpr size_t SlotCount = 5, TimeOffset = 0xb8, TimeWords = 4;
    uint32_t id_, projectile_id_;
    uintptr_t timer_type_;
    std::span<uint8_t> projectile_;
    std::function<bool()> live_;
    std::array<uintptr_t, SlotCount> records_{};
    std::array<uint32_t, SlotCount> delays_{};
    uint32_t configured_{};

    template<class T> T Read(size_t offset) const noexcept {
        T value;
        std::memcpy(&value, projectile_.data() + offset, sizeof(value));
        return value;
    }
    void Write(size_t offset, uint32_t value) noexcept {
        std::memcpy(projectile_.data() + offset, &value, sizeof(value));
    }
    static size_t Stage(size_t index) noexcept { return 0x40 + index * 0x10; }

public:
    ProjectileScheduleDomain(uint32_t id, uint32_t projectile_id, uintptr_t base,
                             std::span<uint8_t> projectile, std::function<bool()> live)
        : id_(id), projectile_id_(projectile_id), timer_type_(base + 0x7d46f0),
          projectile_(projectile), live_(std::move(live)) {
        if (!id_ || !base || base > UINTPTR_MAX - 0x7d46f0 || !projectile_.data() ||
            projectile_.size() < TimeOffset + TimeWords * 4 || !live_ || !live_())
            throw std::invalid_argument("projectile child schedule binding");
        for (size_t index = 0; index < SlotCount; ++index) {
            records_[index] = Read<uintptr_t>(Stage(index));
            if (!records_[index]) continue;
            const auto delay = Read<uint32_t>(Stage(index) + 12);
            if (!std::isfinite(std::bit_cast<float>(delay))) throw std::invalid_argument("projectile child delay");
            delays_[index] = delay;
            configured_ |= 1u << index;
        }
        if (!Stable()) throw std::invalid_argument("projectile child schedule changed");
    }
    uint32_t Id() const noexcept override { return id_; }
    uint32_t Version() const noexcept override { return 1; }
    size_t Size() const noexcept override { return (3 + TimeWords + SlotCount) * 4; }
    bool Stable() const noexcept override {
        try {
            if (!live_() || Read<uintptr_t>(0xb0) != timer_type_) return false;
            for (size_t index = 0; index < SlotCount; ++index) {
                if (Read<uintptr_t>(Stage(index)) != records_[index] ||
                    (records_[index] && Read<uint32_t>(Stage(index) + 12) != delays_[index])) return false;
            }
            return true;
        } catch (...) { return false; }
    }
    Bytes Capture() const override {
        Bytes state;
        state.reserve(Size());
        AppendCapture(state);
        return state;
    }
    void AppendCapture(Bytes& state) const override {
        Put32(state, projectile_id_);
        Put32(state, configured_);
        uint32_t dispatched{};
        for (size_t index = 0; index < SlotCount; ++index) {
            if (!records_[index]) continue;
            const auto stage = Read<uint32_t>(Stage(index) + 8);
            if (stage > 1) throw std::runtime_error("invalid native projectile dispatch flag");
            dispatched |= stage << index;
        }
        Put32(state, dispatched);
        for (size_t index = 0; index < TimeWords; ++index)
            Put32(state, Read<uint32_t>(TimeOffset + index * 4));
        for (auto delay : delays_) Put32(state, delay);
    }
    bool Validate(std::span<const uint8_t> state) const noexcept override {
        if (state.size() != Size() || Get32(state) != projectile_id_ || Get32(state.subspan(4)) != configured_ ||
            (Get32(state.subspan(8)) & ~configured_) || Get32(state.subspan(12)) > 2) return false;
        for (size_t index = 1; index < TimeWords; ++index)
            if (!std::isfinite(std::bit_cast<float>(Get32(state.subspan(12 + index * 4))))) return false;
        for (size_t index = 0; index < SlotCount; ++index)
            if (Get32(state.subspan((3 + TimeWords + index) * 4)) != delays_[index]) return false;
        return true;
    }
    void Apply(std::span<const uint8_t> state) noexcept override {
        const auto dispatched = Get32(state.subspan(8));
        for (size_t index = 0; index < SlotCount; ++index)
            if (records_[index]) Write(Stage(index) + 8, (dispatched >> index) & 1u);
        for (size_t index = 0; index < TimeWords; ++index)
            Write(TimeOffset + index * 4, Get32(state.subspan(12 + index * 4)));
    }
};

}
