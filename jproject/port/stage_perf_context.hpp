// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>

// One-way diagnostic context only: never controls stage or renderer behavior.
namespace JStarsStagePerfContext {
inline std::atomic<int> map_id{-1};

enum class Scene { Unavailable, Battle, Training, Replay };
enum class Camera { Native, Manual, Orbital, Follow };
struct ViewState {
    Scene scene=Scene::Unavailable;
    Camera camera=Camera::Native;
    int hud_mask=-1;
};
struct FrameContext {
    int map=-1;
    int stage_variant=-1;
    ViewState view;
};
// The runtime installs the provider at startup. Read it only at sample edges
// so diagnostic context does not add an ownership check to each frame.
inline FrameContext (*capture_context)(){};
inline FrameContext Capture(){
    return capture_context ? capture_context() : FrameContext{map_id.load(std::memory_order_relaxed)};
}
}
