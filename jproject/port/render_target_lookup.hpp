// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <cstdint>

namespace JStarsImageLookup {
struct TargetKey {
    std::uint64_t address, size;
    std::uint32_t width, height, depth, format, type;
    bool exact_format;
    bool operator==(const TargetKey&) const = default;
};

// An exact match must begin at the requested address. Registrations at
// other addresses can only displace entries that share this version bucket.
inline std::array<std::atomic<std::uint64_t>,1024> target_epochs{};
inline auto& TargetEpoch(std::uint64_t address) {
    const auto hash=(address>>8)^(address>>18)^(address>>28)^(address>>38);
    return target_epochs[hash & (target_epochs.size()-1)];
}
inline void InvalidateTarget(std::uint64_t address) {
    TargetEpoch(address).fetch_add(1,std::memory_order_release);
}
inline void InvalidateTargets() {
    for(auto& epoch:target_epochs)epoch.fetch_add(1,std::memory_order_release);
}

template<class Id> struct TargetEntry {
    TargetKey key{};
    const void* owner{};
    std::uint64_t epoch{};
    Id id{};
};

template<class Id> TargetEntry<Id>& TargetSlot(const TargetKey& key) {
    static thread_local std::array<TargetEntry<Id>, 128> entries{};
    const auto hash = (key.address >> 8) ^ (key.address >> 18) ^
                      (key.address >> 26) ^ (key.size >> 8);
    return entries[hash & (entries.size() - 1)];
}
}
