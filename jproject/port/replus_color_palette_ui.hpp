// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "online_trace.hpp"
#include "replus_color_palette.hpp"
#include "replus_color_palette_footer.hpp"
#include "training_hooks.hpp"

#include <atomic>

namespace JStarsColorPaletteUi {

inline constexpr int RosterSelection = 8;

struct View {
    bool available{};
    bool open{};
    bool save_failed{};
    int character{-1};
    int preset{};
};

struct Menu {
    void* scene{};
    int player{};
    int pad{};
    View view;
};

inline uintptr_t base{};
inline bool private_selector_only{};
inline thread_local const void* private_selector{};
struct PrivateSelectorScope {
    const void* previous;
    explicit PrivateSelectorScope(const void* scene) : previous(private_selector) { private_selector = scene; }
    ~PrivateSelectorScope() { private_selector = previous; }
    PrivateSelectorScope(const PrivateSelectorScope&) = delete;
    PrivateSelectorScope& operator=(const PrivateSelectorScope&) = delete;
};
inline JStarsTraining::EntryHook input_hook;
inline std::atomic<bool> art_ready{};
inline std::atomic<uint64_t> shown_at{};
inline std::atomic<uint32_t> shown_view{};
inline Menu menu;

inline void Publish(const View& view, uint64_t now) {
    const uint32_t flags = unsigned(view.available) | unsigned(view.open) << 1 |
                           unsigned(view.save_failed) << 2;
    shown_view.store(flags | (unsigned(view.character + 1) << 3) | (unsigned(view.preset) << 16),
                     std::memory_order_relaxed);
    shown_at.store(now, std::memory_order_release);
}

inline void ClosePrivateSelector(const void* scene) {
    if (scene == menu.scene) menu = {};
    if (private_selector_only) Publish({}, GetTickCount64());
}

inline View Display() {
    const auto now = GetTickCount64();
    const auto timestamp = shown_at.load(std::memory_order_acquire);
    if (!timestamp || (now >= timestamp && now - timestamp > 250)) return {};
    const auto bits = shown_view.load(std::memory_order_relaxed);
    return {bool(bits & 1), bool(bits & 2), bool(bits & 4), int((bits >> 3) & 0x1fff) - 1,
            int(bits >> 16)};
}

template <typename T> inline T Read(uintptr_t address) {
    T value{};
    std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(value));
    return value;
}

template <typename T> inline auto Native(uintptr_t offset) {
    return JStarsGuest::Cast<T>(base + offset);
}

using Unary = void(__attribute__((sysv_abi))*)(void*);
using Getter = uintptr_t(__attribute__((sysv_abi))*)();
using Indexed = uintptr_t(__attribute__((sysv_abi))*)(uintptr_t, int);

inline uintptr_t Device(int pad) {
    if (unsigned(pad) >= 4) return 0;
    const auto input = Native<Getter>(0x2725f0)();
    return input ? Native<Indexed>(0x273c50)(input, pad) : 0;
}

inline int Cursor(uintptr_t nav, int limit) {
    const auto table = Read<uintptr_t>(nav);
    const int index = Read<int>(nav + 8);
    return table && unsigned(index) < unsigned(limit) ? Read<int8_t>(table + index * 5 + 4) : -1;
}

inline int Character(uintptr_t scene, int player) {
    const auto container = Read<uintptr_t>(scene + 0x58);
    if (!container) return -1;
    // The native selector positions the grid at slot 3 or 4 for standard or
    // expanded teams.
    for (const int index : {3, 4}) {
        const auto grid = Native<Indexed>(0x263730)(container, index);
        if (!grid || Read<uintptr_t>(grid) != base + 0x7be6e0) continue;
        const int cell = Cursor(grid + 0x80 + player * 0x38, 8);
        const int page = Read<int>(grid + 0x90 + player * 0x38);
        const int rows = Read<int>(base + 0x7e7d7c);
        if (unsigned(cell) >= 8 || rows <= 0 || unsigned(page) >= unsigned(rows)) return -1;
        using GridCharacter = int(__attribute__((sysv_abi))*)(int, int, int);
        return Native<GridCharacter>(0xfdf00)(page, cell / 4, cell % 4);
    }
    return -1;
}

inline void Sound(int cue) {
    using Play = void(__attribute__((sysv_abi))*)(uintptr_t, int, int, int);
    if (const auto audio = Native<Getter>(0x2ebbd0)()) Native<Play>(0x2ec9e0)(audio, 0, cue, 0);
}

inline void HandleOpenMenu(View& view, uintptr_t device) {
    const uint32_t pressed = Read<uint32_t>(device + 0x3c);
    const uint32_t back = Read<uint32_t>(device + 0x80);
    const uint32_t confirm = Read<uint32_t>(device + 0x7c);
    const int count = JStarsColorPalette::Count(view.character);
    if (pressed & back) {
        view = {.available = true};
        Sound(2);
    } else if ((pressed & confirm) && count) {
        if (JStarsColorPalette::Confirm(view.character, view.preset)) {
            view = {.available = true};
            Sound(0);
        } else {
            view.save_failed = true;
        }
    } else if (count > 1) {
        const uint32_t direction = Read<uint32_t>(device + 0x44);
        const bool left = (direction & 0x4004) != 0;
        const bool right = (direction & 0x8008) != 0;
        if (left != right) {
            view.preset = (view.preset + count + (left ? -1 : 1)) % count;
            view.save_failed = false;
            Sound(4);
        }
    }
}

inline bool CanCustomize(uintptr_t scene, unsigned active, int player) {
    return (active & (1u << player)) && Read<int>(scene + 0x88 + player * 0x14) == RosterSelection;
}

inline bool OwnsInput(const void* object) {
    if (private_selector) return private_selector == object;
    if (!private_selector_only) return true;
    // Friendly/Ranked also reset the progress context to zero on entry.
    // A joined room needs its own locally owned picker before it can edit.
    if (JStarsOnline::lobby_room_id.load(std::memory_order_acquire)) return false;
    const auto progress = Read<uintptr_t>(base + 0x7e7078);
    if (!progress) return false;
    const int mode = Read<int>(progress + 0x10);
    const int context = Read<int>(progress + 0x18);
    // The stock selector supports Free Battle, J-Adventure, Victory Road and
    // Arcade while signed in. Their dispatchers set context 0 through 3.
    return unsigned(mode) <= 1 && unsigned(context) <= 3;
}

inline bool HandleInput(void* object) {
    if (!art_ready.load(std::memory_order_acquire)) return false;
    const auto scene = reinterpret_cast<uintptr_t>(object);
    const auto now = GetTickCount64();
    if (menu.scene != object || Read<int>(scene + 0x70) != 3 ||
        now - shown_at.load(std::memory_order_relaxed) > 1500) menu = {};
    if (Read<int>(scene + 0x70) != 3) return false;

    const unsigned active = Read<uint8_t>(base + 0x7e7d78);
    if (menu.view.open && CanCustomize(scene, active, menu.player)) {
        if (const auto device = Device(menu.pad)) {
            HandleOpenMenu(menu.view, device);
            Publish(menu.view, now);
            return true;
        }
    }
    menu = {};

    for (int player = 0; player < 2; ++player) {
        // Native slot confirmation enters the roster after its transition
        // (state 7). While hovering a team slot, Square is Don't Participate.
        if (!CanCustomize(scene, active, player)) continue;
        const int pad = Read<int>(scene + 0x94 + player * 0x14);
        const auto device = Device(pad);
        // The stock binding menu gives Square bit 0x80 in the gameplay pad's
        // translated edge field. Confirm and Back use the region's own masks.
        if (!device || !(Read<uint32_t>(device + 0x3c) & 0x80)) continue;
        const int character = Character(scene, player);
        menu = {object, player, pad, {.available = true, .open = true, .character = character,
                                       .preset = JStarsColorPalette::Selected(character)}};
        Sound(0);
        Publish(menu.view, now);
        return true;
    }
    return false;
}

inline void __attribute__((sysv_abi)) Input(void* object) {
    // The process can be signed in while a local selector owns input.
    // Linked peer scenes must reach native dispatch unchanged.
    if (!OwnsInput(object)) {
        if (menu.scene == object) {
            menu = {};
            Publish({}, GetTickCount64());
        }
        JStarsGuest::Cast<Unary>(input_hook.Original())(object);
        return;
    }
    if (HandleInput(object)) return;
    JStarsGuest::Cast<Unary>(input_hook.Original())(object);
    if (!art_ready.load(std::memory_order_acquire)) return;

    // The native dispatch can complete slot confirmation or return to the
    // team cards. Use its resulting state and its newly positioned guide.
    const auto scene = reinterpret_cast<uintptr_t>(object);
    const auto active = Read<uint8_t>(base + 0x7e7d78);
    const bool available = Read<int>(scene + 0x70) == 3 &&
                           (CanCustomize(scene, active, 0) || CanCustomize(scene, active, 1));
    JStarsColorPaletteFooter::Update(object, base, available);
    Publish({.available = available}, GetTickCount64());
}

inline void Prepare(uintptr_t image, size_t size) {
    if (!JStarsColorPalette::enabled) return;
    base = image;
    auto patch = input_hook.Prepare(image, size, 0x106310,
      JStarsMods::Hex("554889e54157415653504989fe418b4670"), JStarsGuest::Address(&Input));
    patch.owner = "builtin-menu:color-palette";
    JStarsMods::plan.patches.push_back(std::move(patch));
}

} // namespace JStarsColorPaletteUi
