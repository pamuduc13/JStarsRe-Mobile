// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "local_dual_view.hpp"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>
#include <optional>

namespace JStarsDualView {
struct PrimaryWindowPlacement {
    SDL_Rect client{};
    SDL_WindowFlags flags{};
    std::optional<SDL_DisplayMode> fullscreen_mode;
    float min_aspect{}, max_aspect{};
    bool has_position{};
};

inline std::atomic<Uint32> primary_window_event{};
// This state and all SDL window operations belong to the main thread.
inline std::optional<PrimaryWindowPlacement> previous_placement;

inline void RestorePrimaryWindow(SDL_Window* window) {
    if (!previous_placement) return;
    const auto previous = *previous_placement;
    previous_placement.reset();
    SDL_SetWindowAspectRatio(window, previous.min_aspect, previous.max_aspect);
    if (previous.client.w > 0 && previous.client.h > 0)
        SDL_SetWindowSize(window, previous.client.w, previous.client.h);
    if (previous.has_position)
        SDL_SetWindowPosition(window, previous.client.x, previous.client.y);
    if (previous.flags & SDL_WINDOW_MAXIMIZED) SDL_MaximizeWindow(window);
    if (previous.flags & SDL_WINDOW_FULLSCREEN) {
        SDL_SetWindowFullscreenMode(window, previous.fullscreen_mode ? &*previous.fullscreen_mode : nullptr);
        SDL_SetWindowFullscreen(window, true);
    }
    if (previous.flags & SDL_WINDOW_MINIMIZED) SDL_MinimizeWindow(window);
}

inline void ResizePrimaryWindow(SDL_Window* window) {
    if (!SessionActive()) {
        RestorePrimaryWindow(window);
        return;
    }
    if (previous_placement) return;

    auto& previous = previous_placement.emplace();
    previous.flags = SDL_GetWindowFlags(window);
    if (const auto* mode = SDL_GetWindowFullscreenMode(window)) previous.fullscreen_mode = *mode;
    SDL_GetWindowAspectRatio(window, &previous.min_aspect, &previous.max_aspect);

    if (previous.flags & SDL_WINDOW_FULLSCREEN) SDL_SetWindowFullscreen(window, false);
    if (previous.flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_MAXIMIZED)) SDL_RestoreWindow(window);
    if (previous.flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_MAXIMIZED))
        SDL_SyncWindow(window);
    SDL_GetWindowSize(window, &previous.client.w, &previous.client.h);
    previous.has_position = SDL_GetWindowPosition(window, &previous.client.x, &previous.client.y);

    SDL_Rect work{};
    ClientSize fitted = FitClient16x9(previous.client.w, previous.client.h);
    if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &work)) {
        int top{}, left{}, bottom{}, right{};
        SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
        work.x += left;
        work.y += top;
        work.w -= left + right;
        work.h -= top + bottom;
        fitted = FitClient16x9(std::min(previous.client.w, work.w), std::min(previous.client.h, work.h));
        if (previous.has_position && fitted.width && fitted.height)
            SDL_SetWindowPosition(window,
                std::clamp(previous.client.x, work.x, work.x + work.w - fitted.width),
                std::clamp(previous.client.y, work.y, work.y + work.h - fitted.height));
    }
    SDL_SetWindowAspectRatio(window, WindowAspect, WindowAspect);
    if (fitted.width && fitted.height) SDL_SetWindowSize(window, fitted.width, fitted.height);
}

inline void RegisterPrimaryWindow() {
    if (!enabled) return;
    primary_window_event = SDL_RegisterEvents(1);
    session_changed.store(+[]{
        if (const auto type = primary_window_event.load()) {
            SDL_Event event{};
            event.type = type;
            SDL_PushEvent(&event);
        }
    });
}

inline void UnregisterPrimaryWindow() {
    session_changed = nullptr;
    primary_window_event = 0;
    previous_placement.reset();
}

inline bool HandlePrimaryWindowEvent(SDL_Window* window, Uint32 type) {
    if (!type || type != primary_window_event.load()) return false;
    ResizePrimaryWindow(window);
    return true;
}
}
