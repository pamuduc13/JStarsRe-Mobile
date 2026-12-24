// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "local_present_policy.hpp"
#include "video_core/renderer_vulkan/vk_common.h"
#include <optional>
#include <utility>
namespace JStarsDualView {
struct CompanionPresent {
    PresentRequest<vk::SwapchainKHR,vk::Semaphore> request;
    vk::Result* result{};
};
// Prepared and consumed synchronously on the single presentation thread.
// Both windows share one native queuePresent, with independent result codes.
inline thread_local std::optional<CompanionPresent> companion_present;
}
