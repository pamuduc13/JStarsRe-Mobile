// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "frontend_canvas_state.hpp"
#include "graphics_settings.hpp"
#include "mods.hpp"
#include <algorithm>
#include <cmath>

namespace JStarsGraphics {

inline bool hud_fit_aspect{};

enum class HudPlacement { Center, Top, TopLeft, TopRight, BottomLeft, BottomRight, Projected, Native };

struct FlashCanvas {
    float width = 1280.f, height = 720.f;
    float center_x = 640.f, center_y = 360.f;
};
static_assert(sizeof(FlashCanvas) == sizeof(float) * 4);

inline constexpr float HudPixelScale(WindowSize size) noexcept {
    if (!size.width || !size.height) return 1.f;
    return std::min(size.width / 1280.f, size.height / 720.f);
}

inline constexpr FlashCanvas LayoutHud(WindowSize size, HudPlacement placement, bool fit,
                                       float projected_x = 640.f, float projected_y = 360.f) noexcept {
    if (placement == HudPlacement::Native || !size.width || !size.height ||
        uint64_t{size.width} * 9 == uint64_t{size.height} * 16) return {};
    const float scale = HudPixelScale(size);
    FlashCanvas canvas{size.width / scale, size.height / scale};
    // Projected UI already spent the wide 3D projection to calculate its
    // anchor. Keep that screen point unchanged while using uniform glyph scale.
    if (placement == HudPlacement::Projected) {
        canvas.center_x = projected_x + (.5f - projected_x / 1280.f) * canvas.width;
        canvas.center_y = projected_y + (.5f - projected_y / 720.f) * canvas.height;
    } else if (fit) {
        if (placement == HudPlacement::TopLeft || placement == HudPlacement::BottomLeft)
            canvas.center_x = canvas.width * .5f;
        else if (placement == HudPlacement::TopRight || placement == HudPlacement::BottomRight)
            canvas.center_x = 1280.f - canvas.width * .5f;
        if (placement == HudPlacement::TopLeft || placement == HudPlacement::TopRight || placement == HudPlacement::Top)
            canvas.center_y = canvas.height * .5f;
        else if (placement == HudPlacement::BottomLeft || placement == HudPlacement::BottomRight)
            canvas.center_y = 720.f - canvas.height * .5f;
    }
    return canvas;
}

inline thread_local HudPlacement hud_placement = HudPlacement::Center;

class HudPlacementScope {
    HudPlacement prior_ = hud_placement;
public:
    explicit HudPlacementScope(HudPlacement placement) noexcept { hud_placement = placement; }
    HudPlacementScope(const HudPlacementScope&) = delete;
    HudPlacementScope& operator=(const HudPlacementScope&) = delete;
    ~HudPlacementScope() { hud_placement = prior_; }
};

namespace HudAspectDetail {

inline uintptr_t image{};
inline constexpr size_t ProjectionSite = 0x1fbd5f;

template<class T> inline T Field(const void* object,size_t offset) noexcept {
    T result;
    std::memcpy(&result,static_cast<const std::byte*>(object)+offset,sizeof(result));
    return result;
}

inline WindowSize TargetSize() noexcept {
    // Same owner and fields as the native 34cf20 / 34cf30 extent getters.
    const auto* renderer = Field<const void*>(reinterpret_cast<const void*>(image),0x81f390);
    if (!renderer) return {1280,720};
    const auto target = Field<WindowSize>(renderer,0x18);
    return EffectiveHudCanvas(target);
}

inline void __attribute__((sysv_abi)) UpdateCanvas(FlashCanvas* canvas,const void* context) noexcept {
    if (FrontendCanvas::Active()) {
        *canvas = {};
        return;
    }
    float x = 640.f, y = 360.f;
    if (hud_placement == HudPlacement::Projected && context) {
        const auto origin = Field<std::array<float,2>>(context,0x38);
        if (std::isfinite(origin[0]) && std::isfinite(origin[1])) {
            x = origin[0];
            y = origin[1];
        }
    }
    *canvas = LayoutHud(TargetSize(),hud_placement,hud_fit_aspect,x,y);
}

struct Bridge {
    unsigned char* code{};
    ~Bridge() { if (code) VirtualFree(code,0,MEM_RELEASE); }
};
inline Bridge projection;

}

struct HudViewport {
    float left, top, right, bottom;
};

inline constexpr HudViewport StockHudViewport(WindowSize target, float horizontal_anchor,
                                             float vertical_anchor) noexcept {
    const auto scale = HudPixelScale(target);
    const float width = std::min<float>(target.width, 1280.f * scale);
    const float height = std::min<float>(target.height, 720.f * scale);
    const float x = (target.width - width) * horizontal_anchor;
    const float y = (target.height - height) * vertical_anchor;
    return {x, y, x + width, y + height};
}

class NativeHudViewport {
    using State = void (__attribute__((sysv_abi)) *)(void*);
    using SetViewport = void (__attribute__((sysv_abi)) *)(const HudViewport*);
    const HudPlacement prior_ = hud_placement;
    uintptr_t image_{};
    void* renderer_{};
public:
    explicit NativeHudViewport(float x = .5f, float y = .5f) noexcept {
        if (!HudAspectDetail::image || FrontendCanvas::Active()) return;
        const auto target = HudAspectDetail::TargetSize();
        if (!target.width || !target.height || uint64_t{target.width} * 9 == uint64_t{target.height} * 16) return;
        image_ = HudAspectDetail::image;
        renderer_ = HudAspectDetail::Field<void*>(reinterpret_cast<const void*>(image_), 0x81a8f8);
        if (!renderer_) return;
        // Native split rendering passes the same pixel rectangle to 52b430.
        // Keep the entire presentation pass on the stock canvas, including
        // submissions that use their own sprite or font renderer.
        const auto rect = StockHudViewport(target, x, y);
        JStarsGuest::Cast<State>(image_ + 0x33eea0)(renderer_);
        JStarsGuest::Cast<SetViewport>(image_ + 0x52b430)(&rect);
        hud_placement = HudPlacement::Native;
    }
    NativeHudViewport(const NativeHudViewport&) = delete;
    NativeHudViewport& operator=(const NativeHudViewport&) = delete;
    ~NativeHudViewport() {
        if (!renderer_) return;
        JStarsGuest::Cast<State>(image_ + 0x33ef50)(renderer_);
        hud_placement = prior_;
    }
};

inline void PrepareHudAspect(uintptr_t base,size_t size) {
    using namespace HudAspectDetail;
    if (!aspect_ratio || *aspect_ratio == AspectRatio::Ratio16x9) return;
    auto original = JStarsMods::Hex("48b80000a0440000344448890148b8000020440000b44348894108");
    JStarsMods::Require(!projection.code && ProjectionSite <= size && original.size() <= size - ProjectionSite &&
        !std::memcmp(reinterpret_cast<const void*>(base + ProjectionSite),original.data(),original.size()),
        "native Flash canvas projection changed");
    image = base;
    // RCX is the freshly allocated constant packet and R15 is the Flash context.
    // The original prologue aligns RSP here. The continuation initializes its
    // volatile arguments and the callback preserves the guest's nonvolatiles.
    auto code = JStarsMods::Hex("4889cf4c89fe48b80000000000000000ffd0ff25000000000000000000000000");
    const auto callback = JStarsGuest::Address(&UpdateCanvas);
    const auto resume = base + ProjectionSite + original.size();
    std::memcpy(code.data()+8,&callback,sizeof(callback));
    std::memcpy(code.data()+24,&resume,sizeof(resume));
    projection.code = static_cast<unsigned char*>(VirtualAlloc(nullptr,code.size(),MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    JStarsMods::Require(projection.code,"native Flash canvas bridge allocation failed");
    std::memcpy(projection.code,code.data(),code.size());
    DWORD protect;
    JStarsMods::Require(VirtualProtect(projection.code,code.size(),PAGE_EXECUTE_READ,&protect) &&
        FlushInstructionCache(GetCurrentProcess(),projection.code,code.size()),"native Flash canvas bridge sealing failed");
    auto entry = std::vector<unsigned char>(original.size(),0x90);
    constexpr unsigned char jump[]{0xff,0x25,0,0,0,0};
    std::memcpy(entry.data(),jump,sizeof(jump));
    std::memcpy(entry.data()+sizeof(jump),&projection.code,sizeof(projection.code));
    JStarsMods::plan.patches.push_back({"graphics:native-hud-canvas",ProjectionSite,std::move(original),std::move(entry)});
}

}
