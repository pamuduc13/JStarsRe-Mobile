// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <atomic>
#include <bit>
#include <cstdint>

namespace JStarsSamplerLookup {

inline std::atomic<std::uint64_t> generation{};

inline void Invalidate() {
    generation.fetch_add(1, std::memory_order_release);
}

struct Key {
    std::uint64_t raw0;
    std::uint64_t raw1;
    bool is_depth;
    bool operator==(const Key&) const = default;
};

template <typename Handle>
struct Entry {
    Key key{};
    const void* owner{};
    std::uint64_t generation{};
    std::uint64_t tick{};
    Handle handle{};

    bool Matches(const Key& wanted, const void* cache, std::uint64_t version,
                 std::uint64_t current_tick) const {
        return owner == cache && generation == version && tick == current_tick && key == wanted;
    }
};

template <typename Handle>
Entry<Handle>& Slot(const Key& key) {
    static thread_local std::array<Entry<Handle>, 32> entries{};
    const auto mixed = key.raw0 ^ std::rotl(key.raw1, 29) ^
                       (key.is_depth ? 0x9e3779b97f4a7c15ULL : 0);
    const auto hash = (mixed ^ (mixed >> 32)) * 0xbf58476d1ce4e5b9ULL;
    return entries[hash >> 59];
}

} // namespace JStarsSamplerLookup
