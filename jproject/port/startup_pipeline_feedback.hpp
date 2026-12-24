// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <chrono>
#include <cstdio>

namespace JStarsStartup {

// The pinned renderer already requires Vulkan 1.3. Feedback can still be
// invalid on a particular driver, so report those results separately.
struct PipelineStats {
    unsigned created{};
    unsigned application_hits{};
    unsigned valid_feedback{};
    std::chrono::nanoseconds creation_time{};
    void Report() const {
        std::fprintf(stderr,
                     "JSTARS_STARTUP_VULKAN created=%u feedback_valid=%u application_hits=%u "
                     "creation_ms=%.3f\n",
                     created, valid_feedback, application_hits,
                     std::chrono::duration<double, std::milli>(creation_time).count());
    }
};

inline thread_local PipelineStats* active_stats{};

class PipelineMeasurement {
    using Clock = std::chrono::steady_clock;
    PipelineStats* stats = active_stats;
    vk::PipelineCreationFeedback feedback{};
    vk::PipelineCreationFeedbackCreateInfo info{};
    Clock::time_point started{};

public:
    // Existing graphics pNext data stays in the chain. Only the startup
    // worker requests feedback. Live draws keep their original create info.
    const void* Begin(const void* next = nullptr) {
        if (!stats) {
            return next;
        }
        info.pNext = next;
        info.pPipelineCreationFeedback = &feedback;
        started = Clock::now();
        return &info;
    }

    void Finish() const {
        if (!stats) {
            return;
        }
        ++stats->created;
        stats->creation_time += Clock::now() - started;
        if (feedback.flags & vk::PipelineCreationFeedbackFlagBits::eValid) {
            ++stats->valid_feedback;
            if (feedback.flags & vk::PipelineCreationFeedbackFlagBits::eApplicationPipelineCacheHit) {
                ++stats->application_hits;
            }
        }
    }
};

} // namespace JStarsStartup
