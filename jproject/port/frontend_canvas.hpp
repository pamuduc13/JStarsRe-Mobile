// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "frontend_canvas_state.hpp"
#include "gallery_replay_native.hpp"
#include "graphics_settings.hpp"

namespace JStarsGraphics::FrontendCanvas {
namespace Detail {
inline constexpr size_t BeginSite = 0x1e0263;
inline constexpr size_t RenderContext = 0x2af5a0;
inline constexpr size_t BattleManager = 0x7e6f40;
inline constexpr size_t BattleDriver = 0x88;
inline constexpr size_t SchedulerSlot = 0x30;
inline constexpr size_t ClockSlot = 0x80;
inline constexpr size_t SchedulerType = 0x7b0d10;
inline constexpr size_t ClockType = 0x7b99f0;
inline constexpr size_t ComponentReady = 0x16890;
inline uintptr_t image{};

template<class T> inline T Read(uintptr_t address, size_t offset = 0) noexcept {
    T result;
    std::memcpy(&result, reinterpret_cast<const void*>(address + offset), sizeof(result));
    return result;
}

inline bool BattleCanvas() noexcept {
    const auto manager = Read<uintptr_t>(image, BattleManager);
    if (!manager) return false;
    // The native getters 0xd3930 and 0xd3ab0 select the same scene table.
    auto table = Read<uintptr_t>(manager, 8);
    if (!table) {
        const auto driver = Read<uintptr_t>(manager);
        if (!driver) return false;
        table = Read<uintptr_t>(driver, BattleDriver);
    }
    if (!table) return false;
    const auto clock = Read<uintptr_t>(table, ClockSlot);
    const auto scheduler = Read<uintptr_t>(table, SchedulerSlot);
    if (!clock || !scheduler || Read<uintptr_t>(clock) != image + ClockType ||
        Read<uintptr_t>(scheduler) != image + SchedulerType) return false;
    // Only check scene activation. Pause and cinematic freezes stop fighter
    // updates without replacing the battle canvas.
    using Ready = int (__attribute__((sysv_abi)) *)(uintptr_t);
    return JStarsGuest::Cast<Ready>(image + ComponentReady)(scheduler) != 0;
}

inline void __attribute__((sysv_abi)) Begin() noexcept {
    wide_menu.store(false, std::memory_order_relaxed);
    active.store(!BattleCanvas(), std::memory_order_relaxed);
}
}

inline void Prepare(uintptr_t image, size_t size) {
    if (!aspect_ratio || *aspect_ratio == AspectRatio::Ratio16x9) return;
    using JStarsGalleryReplayNative::Bytes;
    using namespace JStarsGalleryReplayNative::Detail;
    using namespace Detail;
    const auto original = JStarsMods::Hex("8b83880b000089442454e82ef30c00");
    Verify(image, size, BeginSite, original);
    JStarsMods::Require(BattleManager <= size && sizeof(uintptr_t) <= size - BattleManager,
                        "front-end scene manager outside native image");
    Detail::image = image;
    active.store(true, std::memory_order_relaxed);
    // Scene update has ended and the renderer has yet to enqueue the frame.
    // Keep the native register/stack writes and call its original context getter.
    Bytes bridge(original.begin(), original.begin() + 10);
    const auto call = [&](uintptr_t address) {
        Append(bridge, JStarsMods::Hex("ff1502000000eb08"));
        const auto* bytes = reinterpret_cast<const uint8_t*>(&address);
        bridge.insert(bridge.end(), bytes, bytes + sizeof(address));
    };
    call(JStarsGuest::Address(&Begin));
    call(image + RenderContext);
    Append(bridge, Jump(image + BeginSite + original.size()));
    const auto jump = Jump(Executable(bridge));
    Bytes replacement(original.size(), 0x90);
    std::copy(jump.begin(), jump.end(), replacement.begin());
    JStarsMods::plan.patches.push_back({"graphics:frontend-canvas-mode", BeginSite,
                                      original, std::move(replacement)});
}
}
