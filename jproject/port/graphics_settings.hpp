// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <atomic>
#include <charconv>
#include <cstdio>
#include <cstdint>
#include <optional>
#include <string_view>
#include <windows.h>
#include "local_dual_view.hpp"

namespace JStarsGraphics {
struct WindowSize { unsigned width, height; };
enum class AspectRatio { Ratio16x9, Ratio21x9, Ratio32x9, Ratio4x3 };
inline std::optional<AspectRatio> aspect_ratio;
inline std::optional<WindowSize> guest_resolution;

inline constexpr std::optional<AspectRatio> ParseAspectRatio(std::string_view value) {
    if (value == "16:9") return AspectRatio::Ratio16x9;
    if (value == "21:9") return AspectRatio::Ratio21x9;
    if (value == "32:9") return AspectRatio::Ratio32x9;
    if (value == "4:3") return AspectRatio::Ratio4x3;
    return {};
}

inline constexpr WindowSize AspectTerms(AspectRatio ratio) {
    switch (ratio) {
    case AspectRatio::Ratio21x9: return {7, 3};
    case AspectRatio::Ratio32x9: return {32, 9};
    case AspectRatio::Ratio4x3: return {4, 3};
    default: return {16, 9};
    }
}

inline constexpr bool MatchesAspect(WindowSize extent, AspectRatio ratio) {
    const auto terms = AspectTerms(ratio);
    if (ratio == AspectRatio::Ratio21x9) {
        // The 21:9 family spans exact 7:3 and the 64:27 and 12:5 panel sizes.
        return extent.width * 3 >= extent.height * 7 && extent.width * 5 <= extent.height * 12;
    }
    const auto difference = int64_t{extent.width} * terms.height - int64_t{extent.height} * terms.width;
    return difference >= -int64_t{terms.height} / 2 && difference <= int64_t{terms.height} / 2;
}

inline constexpr WindowSize ResolveAspectResolution(WindowSize density, AspectRatio ratio) {
    if (MatchesAspect(density, ratio)) return density;
    if (ratio == AspectRatio::Ratio21x9) {
        if (density.height == 1080) return {2560,1080};
        if (density.height == 1440) return {3440,1440};
        if (density.height == 2160) return {5120,2160};
    }
    const auto [x,y] = AspectTerms(ratio);
    if (const auto width = (density.height*x + y/2)/y; width <= 8192)
        return {width,density.height};
    // Keep the requested aspect when a high density would exceed the texture limit.
    const auto step = 8192/x;
    return {step*x,step*y};
}

inline WindowSize EffectiveHudCanvas(WindowSize target) {
    return JStarsDualView::SessionActive() ? ResolveAspectResolution(target, AspectRatio::Ratio16x9) : target;
}

inline std::optional<WindowSize> PresentationAspectSize() {
    if (JStarsDualView::SessionActive()) return WindowSize{16, 9};
    if (aspect_ratio) return guest_resolution.value_or(ResolveAspectResolution({1280,720}, *aspect_ratio));
    return {};
}
struct ResolutionPreset { std::string_view name; WindowSize size; };
inline constexpr ResolutionPreset resolution_presets[] = {
    {"900p", {1600, 900}}, {"1080p", {1920, 1080}}, {"1440p", {2560, 1440}},
    {"4k", {3840, 2160}}, {"2560x1080", {2560, 1080}}, {"3440x1440", {3440, 1440}},
    {"5120x1440", {5120, 1440}},
};
inline constexpr std::optional<WindowSize> HostedRenderTarget(
    std::optional<WindowSize> size, bool hosted, int fps) {
    if (hosted && fps == 60 && size && size->width == 3840 && size->height == 2160) {
        return WindowSize{2560, 1440};
    }
    return size;
}

inline constexpr bool IsWide(WindowSize size) {
    return size.width * 9 > size.height * 16;
}

inline std::optional<WindowSize> ParseWindowSize(std::string_view value) {
    const auto separator = value.find('x');
    if (separator == std::string_view::npos) return {};
    auto dimension = [](std::string_view text, unsigned minimum) -> std::optional<unsigned> {
        unsigned result{};
        const auto* end = text.data() + text.size();
        const auto [next, error] = std::from_chars(text.data(), end, result);
        if (error != std::errc{} || next != end || result < minimum || result > 8192) return {};
        return result;
    };
    const auto width = dimension(value.substr(0, separator), 640);
    const auto height = dimension(value.substr(separator + 1), 360);
    if (!width || !height) return {};
    return WindowSize{*width, *height};
}

inline std::optional<WindowSize> ParseInternalResolution(std::string_view value) {
    for (const auto& preset : resolution_presets)
        if (value == preset.name) return preset.size;
    return ParseWindowSize(value);
}

// Configured before the renderer starts. This affects presentation only.
inline bool stretch_output = false;
inline std::atomic<uintptr_t> module_base{};
inline std::atomic<bool> render_size_reported{};

inline void ReportRenderSize() {
    if (render_size_reported.load(std::memory_order_relaxed)) return;
    const auto base = module_base.load(std::memory_order_acquire);
    if (!base) return;
    // 3714f0 publishes the renderer. 375e0f creates its scene color target
    // (+40), and 375e46 creates the corresponding depth target (+48).
    // Their allocator (334fc0) stores the requested extent at +0c/+10.
    auto read = [](uintptr_t address, auto& value) {
        return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                                 &value, sizeof(value), nullptr) != FALSE;
    };
    uintptr_t renderer{}, color{}, depth{};
    std::array<unsigned, 2> color_size{}, depth_size{};
    if (!read(base + 0x81f390, renderer) || !renderer ||
        !read(renderer + 0x40, color) || !color || !read(renderer + 0x48, depth) || !depth ||
        !read(color + 0x0c, color_size) || !read(depth + 0x0c, depth_size) ||
        !color_size[0] || !color_size[1] || color_size != depth_size) return;
    if (!render_size_reported.exchange(true, std::memory_order_relaxed)) {
        std::printf("JSTARS_GRAPHICS_TARGETS color=%ux%u depth=%ux%u\n",
                    color_size[0], color_size[1], depth_size[0], depth_size[1]);
        std::fflush(stdout);
    }
}
}
