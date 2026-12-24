// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_match_clock_state.hpp"

namespace JStarsRollbackFixture {
namespace rb = JStarsRollback;
using NativeUnary = void (__attribute__((sysv_abi)) *)(void*);
inline constexpr size_t ClockBytes = 84;

template<class T>
void Store(uint8_t* memory, size_t offset, T value) {
    std::memcpy(memory + offset, &value, sizeof(value));
}

// Private, separately owned object graph. Native scene getters see a minimal
// context and a null HUD target. The original tick still publishes its result
// and notification bits into the fixture's own buffers.
class Clock {
    uint8_t* image_;
    unsigned hz_;
    alignas(16) std::array<uint8_t, 0x68> clock_{};
    std::array<uint32_t, 3> result_{};
    uint32_t flags_{}, notifications_{};
    uint32_t* flag_source_ = &flags_;
    uint32_t* notification_source_ = &notifications_;
    std::array<uint8_t, 0x10> context_{};
    std::array<uint8_t, 0x70> scene_{};
    std::array<uint8_t, 0x28> control_{};
    std::array<uint32_t, 8> config_{};
    std::unique_ptr<rb::MatchClockDomain> state_;

    void Bind() const {
        Store(image_, 0x7e4fe8, config_.data());
        Store(image_, 0x7e5d88, result_.data());
        Store(image_, 0x7e6f40, context_.data());
        Store(image_, 0x7a88c4, hz_);
    }

    template<class T, size_t Count>
    static std::span<uint8_t> Bytes(std::array<T, Count>& values) {
        return {reinterpret_cast<uint8_t*>(values.data()), values.size() * sizeof(T)};
    }

public:
    Clock(uint8_t* image, unsigned hz) : image_(image), hz_(hz) {
        if (hz != 30 && hz != 60) throw std::invalid_argument("invalid fixture FPS");
        JStarsRate::mode = static_cast<int>(hz);
        config_[2] = 2;
        Store(context_.data(), 8, scene_.data());
        Store(scene_.data(), 8, control_.data());
        Store(control_.data(), 0x18, &flag_source_);
        Store(control_.data(), 0x20, &notification_source_);
        Bind();
        JStarsGuest::Cast<NativeUnary>(image_ + 0xb0ab0)(clock_.data());
        Store(clock_.data(), 0x10, uint32_t{1});
        state_ = std::make_unique<rb::MatchClockDomain>(1, hz, reinterpret_cast<uintptr_t>(image_), clock_,
            Bytes(result_), std::span(reinterpret_cast<uint8_t*>(&notifications_), sizeof(notifications_)), [] { return true; });
        if (state_->Size() != ClockBytes) throw std::logic_error("captured clock layout changed");
    }

    bool Valid(std::span<const uint8_t> bytes) const { return state_->Stable() && state_->Validate(bytes); }

    void Load(std::span<const uint8_t> bytes) {
        if (!Valid(bytes)) throw std::invalid_argument("unsupported canonical clock bytes");
        state_->Apply(bytes);
    }

    rb::Bytes Save() const { return state_->Capture(); }

    void Step(uint32_t flags) {
        flags_ = flags;
        Bind();
        JStarsGuest::Cast<NativeUnary>(image_ + 0xb1100)(clock_.data());
    }
};

}
