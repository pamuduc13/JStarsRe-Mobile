// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

// Included inside JStarsCustomBgm after the guest-call helpers and menu state.
inline JStarsTraining::EntryHook popup_hook;

inline void __attribute__((sysv_abi)) UpdatePopup(void* popup) {
    using Update = void(__attribute__((sysv_abi))*)(void*);
    const auto stock = JStarsGuest::Cast<Update>(popup_hook.Original());
    constexpr size_t menu_pointer = 0x50;
    const auto* vtable = Field<const void*>(popup, 0);
    if (vtable != Native<const void*>(0x7ca270) || Field<int>(popup, 0x48) == 0) {
        stock(popup);
        return;
    }
    auto* state = Field<void*>(popup, menu_pointer);
    if (!state) {
        stock(popup);
        return;
    }
    const auto menu = Field<BgmMenuState>(state, 0);
    const bool categories = menu.depth == 1 && menu.section == CategorySection &&
        menu.count >= 1 && menu.count <= 3;
    const bool custom_songs = menu.depth == 2 && menu.section == 4;
    if (!categories && !custom_songs) {
        stock(popup);
        return;
    }

    if (categories && menu.count == 3) {
        // The stock widget stores only two category string IDs. Bound the native
        // lookup, then reuse its Limited label below the inserted Custom row.
        constexpr size_t count_offset = offsetof(BgmMenuState, count);
        Write(state, count_offset, 2);
        stock(popup);
        Write(state, count_offset, menu.count);
    } else {
        stock(popup);
    }

    using TextController = void*(__attribute__((sysv_abi))*)(void*);
    const auto text_controller = Field<TextController>(vtable, 0xa8);
    const auto* text = text_controller(popup);
    if (!text) return;
    // The original popup allocates nine native text objects, starting at +0x30.
    const auto allocation = Field<unsigned>(text, 0x38);
    auto* const* slots = Field<void* const*>(text, 0x30);
    if ((allocation & 1) == 0 || (allocation >> 1) != 9 || !slots) return;

    using SetText = void(__attribute__((sysv_abi))*)(void*, const char16_t*);
    const auto set_text = Native<SetText>(0x205790);
    constexpr const char16_t* custom = u"Custom";
    if (categories) {
        if (menu.count == 1) {
            if (slots[2]) set_text(slots[2], custom);
            return;
        }
        if (!slots[3]) return;
        if (menu.count == 3 && slots[4]) {
            set_text(slots[4], Field<const char16_t*>(slots[3], 0x60));
            if (menu.row == 2) {
                using SetStyle = void(__attribute__((sysv_abi))*)(void*, int);
                Native<SetStyle>(0x2054b0)(slots[4], 4);
            }
        }
        set_text(slots[3], custom);
        return;
    }

    if (slots[0]) set_text(slots[0], custom);
    if (menu.page < 0 || menu.count < 0) return;
    const auto& tracks = library.Tracks();
    const size_t count = std::min(static_cast<size_t>(menu.count), tracks.size());
    const size_t first = static_cast<size_t>(menu.page);
    for (size_t row = 0; row < 7; ++row) {
        const size_t index = first + row;
        const char16_t* title = index < count ? tracks[index].label.c_str() : nullptr;
        if (!count && row == 0) title = u"No MP3, OGG or WAV files found.";
        if (slots[row + 2]) set_text(slots[row + 2], title);
    }
}
