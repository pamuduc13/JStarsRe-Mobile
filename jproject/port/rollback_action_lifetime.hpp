// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>

namespace JStarsRollback {

struct ActionContextEpisode {
    uintptr_t runner{}, context{}, engine{};
    uint64_t generation{};
    bool operator==(const ActionContextEpisode&) const = default;
};

// Addresses can be reused by the native allocator during one battle. The
// writer lease protects an observed episode through capture and application.
// Asset ownership requires a separate owner lease.
class ActionContextEpisodes {
    std::mutex mutex_;
    std::array<ActionContextEpisode, 128> entries_{};
    uint64_t generation_{};
    bool unavailable_{};

public:
    void RetireRunner(uintptr_t runner) {
        std::lock_guard lock(mutex_);
        for (auto& entry : entries_)
            if (entry.runner == runner) { entry = {}; return; }
    }
    void RetireContext(uintptr_t context) {
        std::lock_guard lock(mutex_);
        for (auto& entry : entries_)
            if (entry.context == context) { entry = {}; return; }
    }
    void Publish(uintptr_t runner, uintptr_t context, uintptr_t engine) {
        std::lock_guard lock(mutex_);
        if (unavailable_ || !runner || !context || !engine) return;
        auto empty = entries_.end();
        for (auto row = entries_.begin(); row != entries_.end(); ++row) {
            if (row->runner == runner || row->context == context || row->engine == engine) {
                unavailable_ = true;
                return;
            }
            if (!row->runner && empty == entries_.end()) empty = row;
        }
        if (generation_ == UINT64_MAX || empty == entries_.end()) {
            unavailable_ = true;
            return;
        }
        *empty = {runner, context, engine, ++generation_};
    }
    std::optional<ActionContextEpisode> Find(uintptr_t runner) {
        std::lock_guard lock(mutex_);
        if (unavailable_ || !runner) return {};
        for (const auto& entry : entries_)
            if (entry.runner == runner) return entry;
        return {};
    }
    bool Live(const ActionContextEpisode& episode) { return Find(episode.runner) == episode; }
};
}
