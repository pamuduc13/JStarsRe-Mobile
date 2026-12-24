// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include <atomic>
#include <utility>
#include "training_hooks.hpp"
#include "local_dual_view.hpp"
#include "stage_frame_profile.hpp"
#include "hud_aspect.hpp"

namespace JStarsRadialBlur {
inline bool available{};
inline std::atomic<bool> visible{true};
inline uintptr_t base{};
inline JStarsTraining::EntryHook single, split;
inline JStarsTraining::EntryHook split_frame, split_divider, exposure_update, pause_draw;
using Draw = void (__attribute__((sysv_abi)) *)(void*, int);
using BattleConfig = const unsigned char* (__attribute__((sysv_abi)) *)();
using DrawWidget = void (__attribute__((sysv_abi)) *)(void*);

inline bool LocalBattle() {
    if (!JStarsDualView::enabled) return false;
    const auto* config = JStarsGuest::Cast<BattleConfig>(base + 0x17220)();
    int local{};
    int mode{-1};
    if (config) {
        std::memcpy(&mode, config + 4, sizeof(mode));
        std::memcpy(&local, config + 0x18, sizeof(local));
    }
    return mode == 0 && local == 1;
}

inline void __attribute__((sysv_abi)) DrawSplitFrame(void* widget) {
    // Suppress the decorative split frame layer. Keep the widget's lifetime
    // and the independent health, stamina and support submissions.
    if (JStarsDualView::Snapshot().active) return;
    JStarsGuest::Cast<DrawWidget>(split_frame.Original())(widget);
}

inline void __attribute__((sysv_abi)) DrawSplitDivider(void* widget) {
    // This is the separate battle_frline_2p submission on the camera boundary.
    if (JStarsDualView::Snapshot().active) return;
    JStarsGuest::Cast<DrawWidget>(split_divider.Original())(widget);
}

inline void __attribute__((sysv_abi)) DrawPause(void* scene) {
    int state{};
    std::memcpy(&state, static_cast<const unsigned char*>(scene) + 0x10, sizeof(state));
    if (state > 0 && LocalBattle()) JStarsDualView::MarkPauseDraw();
    const auto draw = JStarsGuest::Cast<DrawWidget>(pause_draw.Original());
    if (state <= 0 || state > 7) return draw(scene);
    // Native 2f5110 installs a separate 1280x720 projection for the pause
    // rows and Skill Table. Give that pass a centered 16:9 viewport.
    const JStarsGraphics::NativeHudViewport viewport;
    draw(scene);
}

struct SingleViewExposure {
    int* mode{};
    int before{};
    explicit SingleViewExposure(void* renderer) {
        if (!renderer || !LocalBattle()) return;
        mode = reinterpret_cast<int*>(static_cast<unsigned char*>(renderer) + 0x26c);
        before = std::exchange(*mode, 0);
    }
    ~SingleViewExposure() {
        if (mode) *mode = before;
    }
};

inline void __attribute__((sysv_abi)) UpdateExposure(void* renderer) {
    const auto caller = reinterpret_cast<uintptr_t>(__builtin_return_address(0)) - base;
    // Only select the original exposure constants. The scene effects passes
    // still need the split flag to avoid applying one camera's fog to both views.
    const SingleViewExposure single_view(caller == 0xd8569 ? renderer : nullptr);
    if (single_view.before) {
        static bool reported{};
        if (!std::exchange(reported, true))
            std::fprintf(stderr, "JSTARS_DUAL_VIEW using native single-player exposure\n");
    }
    JStarsGuest::Cast<DrawWidget>(exposure_update.Original())(renderer);
}

inline void __attribute__((sysv_abi)) DrawSingle(void* scene, int view) {
    const bool main_pass = reinterpret_cast<uintptr_t>(__builtin_return_address(0)) == base + 0x1e13fc;
    if (main_pass) JStarsDualView::Leave();
    if (visible.load(std::memory_order_relaxed) || !main_pass) {
        const JStarsStageFrameProfile::Scope native_timing(JStarsStageFrameProfile::RadialSingle);
        JStarsGuest::Cast<Draw>(single.Original())(scene, view);
    }
}

inline void __attribute__((sysv_abi)) DrawSplit(void* scene, int view) {
    const bool main_pass = reinterpret_cast<uintptr_t>(__builtin_return_address(0)) == base + 0x1e13b4;
    if (main_pass && view == 1 && LocalBattle()) {
        // The skill table replaces the pause scene, so 2f7c10 no longer marks
        // its draw. Both menus hold the same native battle pause bit; retain
        // full-canvas duplication while that overlay owns the battle.
        using PauseFlag=int(__attribute__((sysv_abi))*)(int);
        if(JStarsGuest::Cast<PauseFlag>(base+0x3c5a0)(0))JStarsDualView::MarkPauseDraw();
        std::array<JStarsDualView::Rect, 2> cameras{};
        // dBA70 and db0d0 read these scene entries for each render camera.
        const auto* cameras_owner = JStarsGuest::Cast<BattleConfig>(base + 0xd7a00)();
        for (int player = 0; player < 2; ++player) {
            const unsigned char* area{};
            if (cameras_owner)
                std::memcpy(&area, cameras_owner + 0x38 + player * 0x18, sizeof(area));
            if (area) std::memcpy(&cameras[player], area + 8, sizeof(cameras[player]));
        }
        JStarsDualView::Publish(cameras);
    }
    if (visible.load(std::memory_order_relaxed) || !main_pass) {
        const JStarsStageFrameProfile::Scope native_timing(JStarsStageFrameProfile::RadialSplit);
        JStarsGuest::Cast<Draw>(split.Original())(scene, view);
    }
}

inline void Prepare(uintptr_t address, size_t size) {
    if (!available) return;
    base = address;
    const auto prefix = JStarsMods::Hex("554889e54156534989fe4863de498bbcde00010000");
    auto add = [&](JStarsTraining::EntryHook& hook, size_t rva, Draw callback) {
        auto patch = hook.Prepare(base, size, rva, prefix, reinterpret_cast<uintptr_t>(callback));
        patch.owner = "graphics:radial-blur";
        auto& patches = JStarsMods::plan.patches;
        patches.insert(std::lower_bound(patches.begin(), patches.end(), rva,
            [](const auto& other, size_t location) { return other.rva < location; }),
            std::move(patch));
    };
    add(single, 0xd95c0, &DrawSingle);
    add(split, 0xd9600, &DrawSplit);
    auto hook = [&](JStarsTraining::EntryHook& entry, size_t rva,
                    const char* bytes, uintptr_t callback) {
        auto patch = entry.Prepare(base, size, rva, JStarsMods::Hex(bytes), callback);
        patch.owner = "graphics:local-dual";
        JStarsMods::plan.patches.push_back(std::move(patch));
    };
    if (JStarsDualView::enabled) {
        hook(split_frame, 0xbcdb0, "554889e553504889fb837b28027307",
             JStarsGuest::Address(&DrawSplitFrame));
        hook(split_divider, 0xbd2c0, "554889e553504889fb837b28027307",
             JStarsGuest::Address(&DrawSplitDivider));
        hook(exposure_update, 0x257860, "554889e553504889fbc5fa108358020000",
             JStarsGuest::Address(&UpdateExposure));
    }
    if (JStarsDualView::enabled ||
        (JStarsGraphics::aspect_ratio && *JStarsGraphics::aspect_ratio != JStarsGraphics::AspectRatio::Ratio16x9)) {
        auto patch = pause_draw.Prepare(base, size, 0x2f7c10,
            JStarsMods::Hex("554889e553504889fb8b431083f807"), JStarsGuest::Address(&DrawPause));
        patch.owner = "graphics:pause-viewport";
        JStarsMods::plan.patches.push_back(std::move(patch));
    }
}
}
