// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "effort_screen_shake.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>

namespace JStarsDualView {
inline constexpr float WindowAspect = 16.f / 9.f;

struct ClientSize {
    int width{}, height{};
    constexpr bool operator==(const ClientSize&) const = default;
};

constexpr ClientSize FitClient16x9(int width, int height) {
    const int units = std::min(width / 16, height / 9);
    return units > 0 ? ClientSize{16 * units, 9 * units} : ClientSize{};
}

constexpr ClientSize ResizeClient16x9(int extent, bool by_height) {
    const int unit = by_height ? 9 : 16;
    const int blocks = std::max(1, extent / unit + (extent % unit * 2 >= unit));
    return {16 * blocks, 9 * blocks};
}

struct Rect {
    float left{}, top{}, right{}, bottom{};
};
inline Rect ShakeSource(Rect source, JStarsEffortShake::Offset shake) {
    const float x = std::abs(shake.x), y = std::abs(shake.y);
    const float width = source.right - source.left, height = source.bottom - source.top;
    // Shift the sample rectangle wholly within its own camera image.
    return {source.left + (x + shake.x) * width, source.top + (y + shake.y) * height,
            source.right - (x - shake.x) * width, source.bottom - (y - shake.y) * height};
}
struct Region {
    Rect source;
    Rect destination;
};
struct Layout {
    std::array<Rect, 2> cameras{};
    bool active{};
    bool native_hud{};
    bool paused{};
    bool mirrored{};
};
inline bool enabled{};
inline bool preserve_source_pixels{};
// Written by the guest HUD loader and copied into each published frame.
inline std::atomic<bool> native_hud_active{};
inline std::mutex layout_mutex;
inline Layout current;
inline std::atomic<bool> session_active{};
inline std::atomic<void(*)()> session_changed{};
inline std::chrono::steady_clock::time_point drawn_at;
inline std::chrono::steady_clock::time_point paused_at;

inline bool SessionActive() {
    return session_active.load(std::memory_order_relaxed);
}

inline void NotifySessionChange(bool changed) {
    if (changed)
        if (const auto notify = session_changed.load()) notify();
}

inline void SetSession(bool active) {
    if (!enabled) return;
    bool changed;
    {
        std::scoped_lock lock(layout_mutex);
        changed = session_active.exchange(active) != active;
        current = {};
        current.active = active;
        current.mirrored = true;
        drawn_at = {};
        paused_at = {};
    }
    NotifySessionChange(changed);
}

inline void Leave() {
    if (!enabled) return;
    std::scoped_lock lock(layout_mutex);
    // A single-camera cinematic replaces the split frame, while the second
    // capture window belongs to the whole local two-player session.
    current = {};
    current.active = SessionActive();
    current.mirrored = true;
    paused_at = {};
}

inline void MarkPauseDraw() {
    std::scoped_lock lock(layout_mutex);
    if (current.active)
        paused_at = std::chrono::steady_clock::now();
}

inline void Publish(std::array<Rect, 2> cameras) {
    const auto valid = [](Rect r, float half) {
        return r.left >= half - .01f && r.right <= half + .51f &&
               r.right - r.left > .47f && r.top > .10f &&
               r.bottom < .83f && r.bottom - r.top > .46f;
    };
    std::unique_lock lock(layout_mutex);
    if (!valid(cameras[0], 0.f) || !valid(cameras[1], .5f)) {
        if (!current.active) {
            std::fprintf(stderr, "JSTARS_DUAL_VIEW fallback viewport P1=%f,%f,%f,%f P2=%f,%f,%f,%f\n",
                         cameras[0].left, cameras[0].top, cameras[0].right, cameras[0].bottom,
                         cameras[1].left, cameras[1].top, cameras[1].right, cameras[1].bottom);
        }
        // The title's split-screen layout centers the half-size 16:9 world
        // images between the top and bottom UI bands.
        cameras = {Rect{0.f, .1875f, .5f, .6875f},
                   Rect{.5f, .1875f, 1.f, .6875f}};
    }
    const bool changed = !SessionActive();
    if (changed) session_active.store(true, std::memory_order_relaxed);
    current = {cameras, true, native_hud_active};
    drawn_at = std::chrono::steady_clock::now();
    lock.unlock();
    NotifySessionChange(changed);
}

inline Layout Snapshot() {
    if (!enabled) return {};
    std::scoped_lock lock(layout_mutex);
    const auto now = std::chrono::steady_clock::now();
    auto layout = current;
    layout.paused = current.active && now - paused_at <= std::chrono::milliseconds(120);
    if (!layout.paused && now - drawn_at > std::chrono::milliseconds(120)) {
        layout = {};
        layout.active = SessionActive();
        layout.mirrored = true;
    }
    return layout;
}

inline std::array<Region, 3> Regions(Rect camera, int player) {
    const float left = player == 0 ? 0.f : .5f;
    const float inset = .002f;
    return {Region{camera, {0.f, 0.f, 1.f, 1.f}},
            Region{{left + inset, .046f, left + .5f - inset, camera.top},
                   {.21f, .013f, .79f, .095f}},
            Region{{left + inset, camera.bottom, left + .5f - inset, .984f},
                   {.014f, .80f, .66f, .986f}}};
}
}
