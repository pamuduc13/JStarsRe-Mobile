// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include <array>
#include <cstdint>
#include <cstring>

namespace JStarsColorPaletteFooter {

inline constexpr char16_t Customize[] = u"<PAD=\u25a1> Customize";

inline void UpdateGuide(uintptr_t address, uintptr_t base, bool roster_active) {
    auto* guide = reinterpret_cast<unsigned char*>(address);
    if (!guide) return;
    uintptr_t vtable{};
    std::memcpy(&vtable, guide, sizeof(vtable));
    if (vtable != base + 0x7d01e0) return;

    // The stock roster lays out seven runs. Its third run is empty and already
    // positioned after Confirm and Back using the native text metrics.
    constexpr std::array<int, 7> roster_prompts{0, 13, 85, 85, 85, 85, 85};
    const bool show = roster_active &&
        std::memcmp(guide + 0x468, roster_prompts.data(), sizeof(roster_prompts)) == 0;
    auto* run = guide + 0x170;
    const char16_t* text{};
    std::memcpy(&text, run + 0x60, sizeof(text));
    using SetText = void(__attribute__((sysv_abi))*)(void*, const char16_t*);
    if (!show && text == Customize) {
        JStarsGuest::Cast<SetText>(base + 0x205790)(run, nullptr);
    } else if (show && !text) {
        int laid_out{};
        std::memcpy(&laid_out, guide + 0x490, sizeof(laid_out));
        if (laid_out)
            JStarsGuest::Cast<SetText>(base + 0x205800)(run, Customize);
    }
}

inline void Update(void* scene, uintptr_t base, bool roster_active) {
    const auto* scene_bytes = static_cast<const unsigned char*>(scene);
    uintptr_t guide{};
    std::memcpy(&guide, scene_bytes + 0x60, sizeof(guide));
    UpdateGuide(guide, base, roster_active);
}

} // namespace JStarsColorPaletteFooter
