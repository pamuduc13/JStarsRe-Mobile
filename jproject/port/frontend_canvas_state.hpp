// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <utility>

namespace JStarsGraphics::FrontendCanvas {
inline std::atomic_bool active{};
inline std::atomic_bool wide_menu{};
enum class FrameCanvas { Battle, Authored, WideMenu };
inline thread_local FrameCanvas preparing_frame{};

inline bool Active() noexcept { return active.load(std::memory_order_relaxed); }
inline void MarkWideMenu() noexcept { wide_menu.store(true, std::memory_order_relaxed); }
inline bool WideMenu() noexcept { return Active() && wide_menu.load(std::memory_order_relaxed); }

inline FrameCanvas Presentation() noexcept {
    if (!Active()) return FrameCanvas::Battle;
    return wide_menu.load(std::memory_order_relaxed) ? FrameCanvas::WideMenu : FrameCanvas::Authored;
}

// Carry the mode captured at guest flip submission across its GPU handoff.
class FlipScope {
    FrameCanvas previous_;
public:
    explicit FlipScope(FrameCanvas frame) noexcept
        : previous_(std::exchange(preparing_frame, frame)) {}
    FlipScope(const FlipScope&) = delete;
    FlipScope& operator=(const FlipScope&) = delete;
    ~FlipScope() { preparing_frame = previous_; }
};
}
