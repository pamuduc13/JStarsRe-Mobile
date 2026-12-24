// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_session.hpp"
#include <type_traits>
#include <utility>

namespace JStarsRollback {

// Each simulation pass replaces the unconfirmed frame's requests. Output
// publication belongs to the coordinator and never enters a snapshot.
template<class Intent, size_t Capacity>
class FrameJournal {
    static_assert(Capacity && std::is_nothrow_copy_assignable_v<Intent>);
    struct List {
        Frame frame{};
        std::array<Intent, Capacity> intents{};
        size_t count{};
        bool ready{};
    };
    std::vector<List> ring_;
    Frame next_confirmed_{};
    List* writing_{};
    bool rejected_{}, publishing_{};

public:
    explicit FrameJournal(unsigned frames) {
        if (!frames || frames > 600) throw std::invalid_argument("frame journal window");
        ring_.resize(frames);
    }
    FrameJournal(const FrameJournal&) = delete;
    FrameJournal& operator=(const FrameJournal&) = delete;

    bool Begin(Frame frame) noexcept {
        if (writing_ || publishing_ || frame < next_confirmed_ || frame == std::numeric_limits<Frame>::max() ||
            frame - next_confirmed_ >= ring_.size()) return false;
        auto& list = ring_[frame % ring_.size()];
        list.frame = frame;
        list.count = 0;
        list.ready = false;
        writing_ = &list;
        rejected_ = false;
        return true;
    }
    bool Reject() noexcept {
        if (writing_) rejected_ = true;
        return false;
    }
    bool Record(const Intent& intent) noexcept {
        if (!writing_) return false;
        if (rejected_ || writing_->count == Capacity) return Reject();
        writing_->intents[writing_->count++] = intent;
        return true;
    }
    bool Finish() noexcept {
        if (!writing_) return false;
        writing_->ready = !rejected_;
        writing_ = nullptr;
        return !rejected_;
    }
    template<class Sink> requires std::is_nothrow_invocable_v<Sink&, Frame, const Intent&>
    bool Publish(Frame frame, Sink&& sink) noexcept {
        if (writing_ || publishing_ || frame != next_confirmed_) return false;
        auto& list = ring_[frame % ring_.size()];
        if (!list.ready || list.frame != frame) return false;
        list.ready = false;
        ++next_confirmed_;
        publishing_ = true;
        for (size_t index = 0; index < list.count; ++index)
            sink(frame, static_cast<const Intent&>(list.intents[index]));
        publishing_ = false;
        return true;
    }
};

}
