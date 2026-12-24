// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

namespace JStarsLatency {
using Clock = std::chrono::steady_clock;
inline constexpr size_t Capacity = 262144;
struct Event {
    const char* kind;
    int64_t us, id, value, detail;
    uint32_t thread;
};
inline std::atomic<bool> enabled{};
inline uint32_t (*route_pad_buttons)(int, int, uint32_t){};
inline std::atomic<bool> training_step_owns_dpad_right{};
inline bool replus_guard_priority{};
inline constexpr uint32_t GuardPriorityButtons(uint32_t buttons) {
    constexpr uint32_t guard = 0x800, dash = 0x200;
    return (buttons & guard) ? (buttons & ~dash) : buttons;
}
inline std::atomic<uint32_t> next_thread{};
inline std::mutex mutex;
inline std::vector<Event> events;
inline std::ofstream output;
inline uint64_t written{};

inline int64_t Now() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
        Clock::now().time_since_epoch()).count();
}
inline int64_t Stamp() {
    return enabled.load(std::memory_order_relaxed) ? Now() : 0;
}
inline void Record(const char* kind, int64_t id, int64_t value, int64_t detail = 0,
                   int64_t when = 0) {
    if (!enabled.load(std::memory_order_relaxed)) return;
    if (!when) when = Now();
    thread_local const uint32_t thread = ++next_thread;
    std::scoped_lock lock(mutex);
    if (enabled.load(std::memory_order_relaxed))
        events[written++ % Capacity] = {kind, when, id, value, detail, thread};
}
inline void Save() {
    if (!enabled.exchange(false, std::memory_order_relaxed)) return;
    std::scoped_lock lock(mutex);
    output << "# overwritten=" << (written > Capacity ? written - Capacity : 0) << '\n';
    output << "event,steady_us,thread,id,value,detail\n";
    for (auto i = written > Capacity ? written - Capacity : 0; i < written; ++i) {
        const auto& e = events[i % Capacity];
        output << e.kind << ',' << e.us << ',' << e.thread << ',' << e.id << ','
               << e.value << ',' << e.detail << '\n';
    }
    output.close();
}
inline void Start(const std::filesystem::path& path) {
    std::scoped_lock lock(mutex);
    if(enabled.load(std::memory_order_relaxed))
        throw std::runtime_error("Latency capture already active");
    events.resize(Capacity);
    written=0;
    output.clear();
    output.open(path, std::ios::out | std::ios::trunc);
    // The pinned emulator exits normally through quick_exit.
    if (!output || std::atexit(Save) != 0 || std::at_quick_exit(Save) != 0)
        throw std::runtime_error("Cannot start latency trace");
    enabled.store(true, std::memory_order_relaxed);
}
struct Wait {
    const char* kind;
    int64_t id, timeout_us;
    int64_t start = Stamp();
    ~Wait() {
        if (start) {
            const auto end = Now();
            Record(kind, id, end - start, timeout_us, end);
        }
    }
};
}
