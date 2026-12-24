// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_input_state.hpp"

namespace JStarsRollbackFixture {
using Json = JStarsMods::Json;
using Axes = std::array<uint32_t, 4>;
using Counters = std::array<uint32_t, 174>;
static_assert(sizeof(Counters) == 0x2e8 - 0x30);

class RecordedController {
    uintptr_t image_;
    alignas(16) std::array<uint8_t, 0x3a0> state_{};
    std::map<uint32_t, uint8_t> axes_;
    std::unique_ptr<JStarsRollback::HumanInputDomain> domain_;

    template<class T> void Set(size_t offset, const T& value) {
        std::memcpy(state_.data() + offset, &value, sizeof(value));
    }

public:
    RecordedController(uintptr_t image, unsigned hz, int actor, const Json& initial, const Json& counters)
        : image_(image) {
        Set(0, uintptr_t{1});
        Set(0xc, actor);
        Set(0x14, 1);
        Set(0x1c, initial.at("current").get<uint32_t>());
        Set(0x20, initial.at("previous").get<uint32_t>());
        Set(0x24, initial.at("pressed").get<uint32_t>());
        Set(0x28, initial.at("released").get<uint32_t>());
        Set(0x2e8, initial.at("axes").get<Axes>());
        if (!counters.is_null()) Set(0x30, counters.get<Counters>());
        using Convert = float (__attribute__((sysv_abi)) *)(int);
        auto convert = JStarsGuest::Cast<Convert>(image + 0x343a0);
        for (int value = 0; value < 256; ++value)
            axes_.emplace(std::bit_cast<uint32_t>(convert(value)), uint8_t(value));
        domain_ = std::make_unique<JStarsRollback::HumanInputDomain>(1, state_.data(), state_.size(), hz, [] { return true; });
    }

    JStarsRollback::HumanInputDomain& Domain() { return *domain_; }

    JStarsRollback::Pad RecordedPad(const Json& tick) const {
        const auto& command = tick.at("after");
        const auto axes = command.at("axes").get<Axes>();
        return {command.at("current").get<uint32_t>(), axes_.at(axes[0]), axes_.at(axes[1]),
                axes_.at(axes[2]), axes_.at(axes[3])};
    }

    bool Step(bool sample, const JStarsRollback::Pad& input) {
        return !sample ||
            domain_->Advance(image_, {input.buttons, input.lx, input.ly, input.rx, input.ry});
    }

    bool Matches(const Json& tick) const {
        const auto& expected = tick.at("after");
        auto word = [&](size_t off) { return JStarsMotionProbe::Field<uint32_t>(state_.data(), off); };
        if (word(0x1c) != expected.at("current") || word(0x20) != expected.at("previous") ||
            word(0x24) != expected.at("pressed") || word(0x28) != expected.at("released") ||
            JStarsMotionProbe::Field<Axes>(state_.data(), 0x2e8) != expected.at("axes").get<Axes>()) return false;
        if (!tick.contains("history_hash")) return true;
        auto counters = std::span(state_).subspan(0x30, sizeof(Counters));
        if (JStarsRollback::Checksum(counters) != tick.at("history_hash").get<uint64_t>()) return false;
        if (tick.at("history_anchor").is_null()) return true;
        const auto anchor = tick.at("history_anchor").get<Counters>();
        return std::memcmp(counters.data(), anchor.data(), counters.size()) == 0;
    }
};
}
