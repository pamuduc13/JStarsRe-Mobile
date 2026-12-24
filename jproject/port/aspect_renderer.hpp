// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "frontend_canvas_state.hpp"
#include "gallery_replay_native.hpp"
#include "graphics_settings.hpp"
#include <cmath>
#include <cstring>
#include <immintrin.h>

namespace JStarsGraphics::AspectRenderer {
inline bool UsesNativeProjection() {
    return !FrontendCanvas::Active() &&
           ((aspect_ratio && *aspect_ratio != AspectRatio::Ratio16x9) || JStarsDualView::SessionActive());
}

inline constexpr float StockAspect = 16.f / 9.f;

inline bool AuthoredWideProjection() noexcept {
    return FrontendCanvas::Active() && !JStarsDualView::SessionActive() &&
           (aspect_ratio == AspectRatio::Ratio21x9 || aspect_ratio == AspectRatio::Ratio32x9);
}

inline float ViewportAspect(WindowSize canvas, JStarsDualView::Rect viewport, bool dual) {
    // Outside dual play, useful subviews have their own effective aspect.
    // The dual presenter shows each native crop at 16:9.
    const float width = viewport.right - viewport.left;
    const float height = viewport.bottom - viewport.top;
    const bool valid = width > 0.f && height > 0.f && width <= 1.f && height <= 1.f;
    const float coverage = !dual && valid ? width / height : 1.f;
    return (static_cast<float>(canvas.width) / canvas.height) * coverage;
}

struct NativeProjection {
    float near_plane, far_plane, horizontal, vertical;
};
static_assert(sizeof(NativeProjection) == sizeof(__m128));

using Aperture = std::array<float,2>;

inline Aperture ViewportAperture(const void* viewport) {
    Aperture aperture;
    std::memcpy(aperture.data(), static_cast<const uint8_t*>(viewport) + 0x28, sizeof(aperture));
    return aperture;
}

inline bool PositiveFinite(float value) { return std::isfinite(value) && value > 0.f; }

inline __m128 __attribute__((sysv_abi)) BattleProjection(const void* descriptor, const void* renderer_viewport) {
    NativeProjection projection;
    const auto* bytes = static_cast<const uint8_t*>(descriptor);
    std::memcpy(&projection, bytes + 0x30, sizeof(projection));
    const auto extent = PresentationAspectSize();
    if (renderer_viewport && extent && extent->height && (UsesNativeProjection() || AuthoredWideProjection())) {
        JStarsDualView::Rect viewport;
        std::memcpy(&viewport, bytes + 8, sizeof(viewport));
        const auto [x, y] = ViewportAperture(renderer_viewport);
        if (PositiveFinite(x) && PositiveFinite(y)) {
            // The renderer multiplies these descriptor fields by the native
            // viewport aperture at 33fbb5..33fbce. Its vertical aperture is
            // height/width, so at 32:9 it already halved vertical coverage.
            // Restore the 16:9 vertical aperture while retaining authored zoom
            // and preserve the first two floats (near/far planes) unchanged.
            const bool dual = JStarsDualView::SessionActive();
            const float ratio = ViewportAspect(*extent, viewport, dual);
            if (UsesNativeProjection()) projection.horizontal *= ratio / StockAspect;
            projection.vertical *= x / (y * StockAspect);
        }
    }
    __m128 result;
    std::memcpy(&result, &projection, sizeof(result));
    return result;
}

struct CullingLens {
    float width, height, near_plane, half_angle;
};
static_assert(sizeof(CullingLens) == 16);

inline void __attribute__((sysv_abi)) CullWithRenderAperture(CullingLens* lens, const void* context) {
    std::array<const uint8_t*,2> sources;
    std::memcpy(sources.data(), static_cast<const uint8_t*>(context) + 0x30, sizeof(sources));
    const auto [projection,viewport] = sources;
    if (!projection || !viewport || !PositiveFinite(lens->width) || !PositiveFinite(lens->height)) return;
    NativeProjection fields;
    std::memcpy(&fields, projection + 0x1c4, sizeof(fields));
    const auto [x,y] = ViewportAperture(viewport);
    const float horizontal = x * fields.horizontal;
    const float vertical = y * fields.vertical;
    if (!PositiveFinite(horizontal) || !PositiveFinite(vertical) ||
        !PositiveFinite(lens->half_angle) || lens->half_angle >= 1.57079632679f) return;
    // The stage plane builder at 33fea0 assumes horizontal scale 1 and
    // vertical scale height/width. Supply equivalent inputs for the actual
    // perspective at 33fb60, without writing to the shared camera state.
    lens->half_angle = std::atan(std::tan(lens->half_angle) * horizontal);
    lens->height = lens->width * vertical / horizontal;
}

inline __m128 __attribute__((sysv_abi)) ShadowProjection(float horizontal, float vertical) {
    const auto extent = PresentationAspectSize();
    if (UsesNativeProjection() && extent && extent->height && std::isfinite(horizontal) && horizontal > 0.f) {
        vertical = horizontal / StockAspect;
        horizontal = vertical * ViewportAspect(*extent,{},JStarsDualView::SessionActive());
    }
    return _mm_setr_ps(horizontal, vertical, 0.f, 0.f);
}

inline void Prepare(uintptr_t image, size_t size) {
    const bool nonstandard = aspect_ratio && *aspect_ratio != AspectRatio::Ratio16x9;
    if (!nonstandard && !JStarsDualView::enabled) return;
    static_assert(sizeof(std::atomic_bool) == 1 && std::atomic_bool::is_always_lock_free);
    const auto gate = reinterpret_cast<uintptr_t>(nonstandard ? &FrontendCanvas::active : &JStarsDualView::session_active);
    using JStarsGalleryReplayNative::Bytes;
    using namespace JStarsGalleryReplayNative::Detail;
    const auto address=[](Bytes& bridge, uintptr_t destination) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(&destination);
        bridge.insert(bridge.end(), bytes, bytes + sizeof(destination));
    };
    const auto call=[&](Bytes& bridge, uintptr_t callback) {
        Append(bridge, JStarsMods::Hex("ff1502000000eb08"));
        address(bridge, callback);
    };
    const auto add=[&](size_t start, Bytes before, Bytes stock, const Bytes& adjusted, bool always_adjust = false) {
        Verify(image, size, start, before);
        const auto resume = Jump(image + start + before.size());
        Append(stock, resume);
        // Do not enter host code when the projection is unchanged. Preserve
        // the live guest register and flags while reading the one-byte gate.
        Bytes bridge;
        if (!always_adjust) {
            bridge = JStarsMods::Hex("9c5048b8");
            address(bridge, gate);
            Append(bridge, JStarsMods::Hex("80380058"));
            JStarsMods::Require(stock.size() < 127, "native aspect branch outside short jump range");
            bridge.push_back(nonstandard ? 0x74 : 0x75);
            bridge.push_back(static_cast<uint8_t>(stock.size() + 1));
            bridge.push_back(0x9d);
            Append(bridge, stock);
            bridge.push_back(0x9d);
        }
        Append(bridge, adjusted);
        Append(bridge, resume);
        const auto jump = Jump(Executable(bridge));
        auto replacement = Bytes(before.size(), 0x90);
        std::copy(jump.begin(), jump.end(), replacement.begin());
        JStarsMods::plan.patches.push_back({"graphics:camera-aspect", start, std::move(before), std::move(replacement)});
    };

    // Live viewport projection, after the native or Free Camera lens read.
    // Preserve that lens and adapt the descriptor's horizontal/vertical scales.
    auto view_tail = JStarsMods::Hex("49bf");
    address(view_tail, image + 0x81a8f8);
    Append(view_tail, JStarsMods::Hex("4d8b2f"));
    auto view = view_tail;
    Append(view, JStarsMods::Hex("4883ec20c5f829142448894424104c89e7498bb5c8000000"));
    call(view, JStarsGuest::Address(&BattleProjection));
    Append(view, JStarsMods::Hex("c5f828d8c5f8281424488b4424104883c420"));
    auto view_stock = JStarsMods::Hex("c4c17a6f5c2430");
    Append(view_stock, view_tail);
    add(0xdb185, JStarsMods::Hex("c4c17a6f5c24304c8d3d65f773004d8b2f"), std::move(view_stock), view,
        aspect_ratio == AspectRatio::Ratio21x9 || aspect_ratio == AspectRatio::Ratio32x9);

    // SpJobViewFrustumCulling consumes the plane packet produced here. Leave
    // its native construction and visibility jobs intact, changing only the
    // two private inputs used by the stage plane builder for this camera.
    auto cull_stock = JStarsMods::Hex("bf0100000031f6c5fa1045ec");
    call(cull_stock, image + 0x538bb0);
    auto cull = JStarsMods::Hex("488d7de04c89f6");
    call(cull, JStarsGuest::Address(&CullWithRenderAperture));
    Append(cull, cull_stock);
    add(0x33ff51, JStarsMods::Hex("bf0100000031f6c5fa1045ece84e8c1f00"), std::move(cull_stock), cull);

    const auto shadow_scale=[&]() {
        // Both shadow matrices receive the lens in xmm0, horizontal/vertical
        // scales in xmm1/2, and represent the same camera coverage. The cascade
        // builder has also computed its near/far planes in xmm3/4 at this point.
        auto code = JStarsMods::Hex("4883ec30c5f8290424c5f8295c2410c5f829642420c5f828c1c5f828ca");
        call(code, JStarsGuest::Address(&ShadowProjection));
        Append(code, JStarsMods::Hex("c5f828c8c5f970d001c5f8280424c5f8285c2410c5f8286424204883c430"));
        return code;
    };

    // Each shadow update first builds the full frustum at 25d4d0, then
    // reloads its original scales for each depth cascade at 258e80.
    // Match the two render frusta so their coverage agrees at wide angles.
    auto shadow = shadow_scale();
    auto shadow_stock = JStarsMods::Hex("498d5f20c4c17a109f00010000c4c17a10a704010000");
    Append(shadow, shadow_stock);
    add(0x25d573, shadow_stock, shadow_stock, shadow);

    auto cascade = shadow_scale();
    auto cascade_stock = JStarsMods::Hex("488dbd60ffffff");
    const auto cascade_reload = JStarsMods::Hex("c5f96f85e0feffff");
    call(cascade_stock, image + 0x3ec310);
    Append(cascade_stock, cascade_reload);
    Append(cascade, cascade_stock);
    add(0x258f61, JStarsMods::Hex("488dbd60ffffffe8a3331900c5f96f85e0feffff"), std::move(cascade_stock), cascade);
}
}
