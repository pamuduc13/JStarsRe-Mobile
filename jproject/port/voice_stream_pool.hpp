// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_hooks.hpp"
#include <array>
#include <cstddef>
#include <mutex>

namespace JStarsVoicePool {
struct Link { Link* next; };
struct Stream {
    std::array<std::byte, 0x30> native;
    Link link;
    Stream* self;
    void* bank;
    void* owner;
};
struct Queue {
    Link* head;
    Link* tail;
    int count;
};
struct Pool {
    std::array<std::byte, 0x18> native;
    std::array<Stream*, 4> streams;
    Queue available;
    Queue active;
};
struct Voice {
    std::array<std::byte, 0x120> native;
    Stream* stream;
};
static_assert(offsetof(Pool, available) == 0x38 && offsetof(Pool, active) == 0x50);
static_assert(offsetof(Stream, owner) == 0x48 && offsetof(Stream, link) == 0x30);
static_assert(offsetof(Voice, stream) == 0x120);

inline std::recursive_mutex* gate{};
inline uintptr_t image{};
inline JStarsTraining::EntryHook playlist_hook, cue_hook, release_hook;
inline bool (*suppress_stream_output)() noexcept{};

inline unsigned StreamBit(const Pool& pool, const Stream* stream) {
    for (unsigned i = 0; i < pool.streams.size(); ++i) {
        if (stream == pool.streams[i]) return 1u << i;
    }
    return 0;
}

// Walk only links owned by this four-stream pool. Keep the native order of
// every reachable stream and recover tail/count fields before the next append.
inline unsigned RepairQueue(const Pool& pool, Queue& queue, unsigned excluded) {
    unsigned visited = 0;
    Link** next = &queue.head;
    Link* last = nullptr;
    int count = 0;
    while (*next) {
        unsigned bit = 0;
        for (unsigned i = 0; i < pool.streams.size(); ++i) {
            if (*next == &pool.streams[i]->link) bit = 1u << i;
        }
        if (!bit || (bit & (excluded | visited))) {
            *next = nullptr;
            break;
        }
        visited |= bit;
        last = *next;
        next = &last->next;
        ++count;
    }
    queue.tail = last;
    queue.count = count;
    return visited;
}

inline unsigned RepairPool(Pool& pool) {
    const auto active = RepairQueue(pool, pool.active, 0);
    const auto available = RepairQueue(pool, pool.available, active);
    for (unsigned i = 0; i < pool.streams.size(); ++i) {
        if ((active | available) & (1u << i)) continue;
        auto* stream = pool.streams[i];
        stream->owner = nullptr;
        stream->link.next = nullptr;
        auto& queue = pool.available;
        if (queue.tail) queue.tail->next = &stream->link;
        else queue.head = &stream->link;
        queue.tail = &stream->link;
        ++queue.count;
    }
    return active;
}

inline bool Ready(const Pool* pool) {
    if (!pool) return false;
    for (const auto* stream : pool->streams) {
        if (!stream || stream->self != stream) return false;
    }
    return true;
}

inline Pool* CurrentPool() {
    using Context = void*(__attribute__((sysv_abi))*)();
    using GetPool = Pool*(__attribute__((sysv_abi))*)(void*);
    const auto context = JStarsGuest::Cast<Context>(image + 0xd3790)();
    return context ? JStarsGuest::Cast<GetPool>(image + 0xd3ad0)(context) : nullptr;
}

inline bool BeforePlay(Voice& voice) {
    auto* pool = CurrentPool();
    if (!Ready(pool)) return false;
    const auto active = RepairPool(*pool);
    if (!(StreamBit(*pool, voice.stream) & active) || voice.stream->owner != &voice) {
        voice.stream = nullptr;
    }
    return true;
}

inline void __attribute__((sysv_abi)) PlayPlaylist(Voice* voice, const void* row, int slot,
                                                  int flags, int priority) {
    if(suppress_stream_output&&suppress_stream_output())return;
    std::lock_guard lock(*gate);
    using Play = void(__attribute__((sysv_abi))*)(Voice*, const void*, int, int, int);
    if (BeforePlay(*voice)) {
        JStarsGuest::Cast<Play>(playlist_hook.Original())(voice, row, slot, flags, priority);
    }
}

inline void __attribute__((sysv_abi)) PlayCue(Voice* voice, const void* row, int slot,
                                             int cue, int flags, int priority) {
    if(suppress_stream_output&&suppress_stream_output())return;
    std::lock_guard lock(*gate);
    using Play = void(__attribute__((sysv_abi))*)(Voice*, const void*, int, int, int, int);
    if (BeforePlay(*voice)) {
        JStarsGuest::Cast<Play>(cue_hook.Original())(voice, row, slot, cue, flags, priority);
    }
}

inline void __attribute__((sysv_abi)) Release(Pool* pool, Stream* stream) {
    std::lock_guard lock(*gate);
    if (!Ready(pool) || !(RepairPool(*pool) & StreamBit(*pool, stream))) return;
    using Return = void(__attribute__((sysv_abi))*)(Pool*, Stream*);
    JStarsGuest::Cast<Return>(release_hook.Original())(pool, stream);
    stream->owner = nullptr;
}

inline void Prepare(uintptr_t base, size_t size, std::recursive_mutex& audio_gate) {
    image = base;
    gate = &audio_gate;
    auto add = [&](JStarsTraining::EntryHook& hook, size_t rva, const char* prefix, auto callback) {
        auto patch = hook.Prepare(base, size, rva, JStarsMods::Hex(prefix),
                                  reinterpret_cast<uintptr_t>(callback));
        patch.owner = "builtin-audio:voice-stream-pool";
        JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(playlist_hook, 0x93b80, "554889e54157415641554154534883ec18", &PlayPlaylist);
    add(cue_hook, 0x94260, "554889e54157415641554154534883ec18", &PlayCue);
    add(release_hook, 0xafef0, "4883c630488b4f500f1f840000000000", &Release);
}
}
