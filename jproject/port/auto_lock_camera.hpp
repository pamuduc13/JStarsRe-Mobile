// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "training_runtime.hpp"

// Legacy entry-point compatibility. Auto-Lock no longer changes camera poses,
// captures SELECT, or installs a native follow-camera observer.
namespace JStarsAutoLockCamera {
inline bool enabled{};
inline uintptr_t base{};
inline void ObserveSelect(int,bool) {}
inline void Follow(void* object,JStarsTraining::Live::Unary native) { native(object); }
inline void Configure(bool) {
    enabled=false;
    JStarsTraining::Live::follow_camera_observer=nullptr;
}
inline void Prepare(uintptr_t,size_t) {}
}
