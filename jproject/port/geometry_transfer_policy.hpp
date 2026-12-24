// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <cstdint>

namespace JStarsGeometryTransfer {
inline constexpr std::uint32_t MaxStreamBytes = 16 * 1024;
inline constexpr std::uint64_t GuestPageBytes = 4096;
inline constexpr std::uint64_t RecentTicks = 8;
inline constexpr std::uint64_t StreamTicks = 32;

// Track confirmed uploads only. Static geometry pays one cold arena upload
// and stays resident. Two uploads on a page suggest recurring guest writes.
class History {
    struct Entry {
        std::uint64_t page{};
        std::uint64_t tick{};
        unsigned uploads{};
    };
    std::array<Entry, 256> entries{};

    static constexpr auto Page(std::uint64_t address) {
        return address / GuestPageBytes;
    }
    static constexpr auto Slot(std::uint64_t page) {
        return (page ^ (page >> 8)) & 255;
    }

public:
    [[nodiscard]] bool UseStream(std::uint64_t address, std::uint64_t size,
                                 std::uint64_t tick) const {
        if (!size || size > MaxStreamBytes)
            return false;
        const auto last = Page(address + size - 1);
        for (auto page = Page(address); page <= last; ++page) {
            const auto& entry = entries[Slot(page)];
            if (entry.page == page && entry.uploads >= 2 && tick - entry.tick <= StreamTicks)
                return true;
        }
        return false;
    }

    void RecordUpload(std::uint64_t address, std::uint64_t tick) {
        const auto page = Page(address);
        auto& entry = entries[Slot(page)];
        // Once classified, the next confirmed upload can renew the streamed
        // path. A quiet range receives the normal arena path after this probe.
        const auto age_limit = entry.uploads >= 2 ? StreamTicks + RecentTicks : RecentTicks;
        const bool repeated = entry.page == page && entry.uploads && tick - entry.tick <= age_limit;
        entry = {page, tick, repeated ? 2u : 1u};
    }
};

// Scope covers only the rasterizer's vertex and index fetches, not shader,
// texture, compute or write paths through the same BufferCache.
struct Request;
inline thread_local Request* current{};
inline thread_local const void* owner{};
inline thread_local History history;
inline thread_local std::uint64_t streamed{};
inline thread_local std::uint64_t arena_uploads{};

struct Request {
    Request* previous = current;
    std::uint64_t tick;

    Request(const void* cache, std::uint64_t command_tick) : tick(command_tick) {
        if (owner != cache) {
            owner = cache;
            history = {};
        }
        current = this;
    }
    ~Request() {
        current = previous;
    }
};

inline void RecordUpload(std::uint64_t address, std::uint64_t size) {
    if (!current || !size)
        return;
    ++arena_uploads;
    const auto last = address + size - 1;
    for (auto page = address & ~(GuestPageBytes - 1); page <= last; page += GuestPageBytes)
        history.RecordUpload(page, current->tick);
}
}
