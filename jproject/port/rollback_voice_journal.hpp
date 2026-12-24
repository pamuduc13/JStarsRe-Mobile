// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_frame_journal.hpp"

namespace JStarsRollback {
enum class VoiceOperation { Stop, Sample, Stream };

struct VoiceIntent {
    VoiceOperation operation;
    uint32_t actor;
    // Local allocation witness. The presentation sink must resolve the
    // actor through this episode before using any live pointer.
    uint64_t episode;
    int cue{}, channel{}, flags{}, priority{};
    bool operator==(const VoiceIntent&) const = default;
};

// Simulation-thread journal. Native execution records intents inside each
// step, even during replay. The coordinator's commit callback is the only
// caller allowed to publish. Neither audio handles nor intents enter the
// canonical snapshot. Each replay replaces the unconfirmed frame's list.
// A sample intent describes the checked non-positional action voice route.
class VoiceJournal {
    FrameJournal<VoiceIntent, 32> frames_;

public:
    explicit VoiceJournal(unsigned frames) : frames_(frames) {}
    VoiceJournal(const VoiceJournal&) = delete;
    VoiceJournal& operator=(const VoiceJournal&) = delete;

    bool Begin(Frame frame) noexcept { return frames_.Begin(frame); }
    bool Record(const VoiceIntent& command) noexcept {
        return command.episode ? frames_.Record(command) : frames_.Reject();
    }
    bool Finish() noexcept { return frames_.Finish(); }
    template<class Sink> requires std::is_nothrow_invocable_v<Sink&, Frame, const VoiceIntent&>
    bool Publish(Frame frame, Sink&& sink) noexcept {
        return frames_.Publish(frame, std::forward<Sink>(sink));
    }
};
}
