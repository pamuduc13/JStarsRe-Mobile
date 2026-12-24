// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "battle_control_settings.hpp"
#include "training_hooks.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <string>

namespace JStarsControlSettingsMenu {
using namespace JStarsBattleControls;
inline constexpr int BindingRows = int(ActionNames.size());
inline constexpr int VerticalSpeed = BindingRows;
inline constexpr int HorizontalSpeed = BindingRows + 1;
inline constexpr int VerticalControl = BindingRows + 2;
inline constexpr int HorizontalControl = BindingRows + 3;
inline constexpr int AutoLock = BindingRows + 4;
inline constexpr int SimpleControls = BindingRows + 5;
inline constexpr int RowCount = BindingRows + 6, VisibleRows = 3;
inline constexpr std::array<const char16_t*, 6> SettingNames{
    u"Vertical Camera Speed", u"Horizontal Camera Speed", u"Vertical Camera Control",
    u"Horizontal Camera Control", u"Auto Lock-On", u"Simple Controls",
};
inline constexpr std::array<int, 6> StockIndices{-1, -1, 0, 1, -1, 2};

struct Button {
    uint32_t native;
    uint32_t orbis;
    const char16_t* label;
};
inline constexpr std::array<Button, 16> Buttons{{
    {0x80,   DefaultButtons[0],  u"<PAD=□> Square"},
    {0x10,   DefaultButtons[1],  u"<PAD=△> Triangle"},
    // The PS4 text preprocessor swaps these two stock prompt tokens. The
    // complementary tokens keep the displayed glyph tied to the actual button.
    {0x20,   DefaultButtons[2],  u"<PAD=×> Circle"},
    {0x40,   DefaultButtons[3],  u"<PAD=○> Cross"},
    {0x200,  DefaultButtons[4],  u"<PAD=Ｒ１> R1"},
    {0x100,  DefaultButtons[5],  u"<PAD=Ｌ１> L1"},
    {0x400,  DefaultButtons[6],  u"<PAD=Ｌ２> L2"},
    {0x800,  DefaultButtons[7],  u"<PAD=Ｒ２> R2"},
    {0x100000, DefaultButtons[8], u"<PAD=Ｌ３> L3"},
    {0x200000, DefaultButtons[9], u"<PAD=Ｒ３> R3"},
    {0x04,   DefaultButtons[10], u"<PAD=Ｐ㊧> D-Pad Left"},
    {0x08,   DefaultButtons[11], u"<PAD=Ｐ㊨> D-Pad Right"},
    {0x01,   DefaultButtons[12], u"<PAD=Ｐ㊤> D-Pad Up"},
    {0x02,   DefaultButtons[13], u"<PAD=Ｐ㊦> D-Pad Down"},
    {0x400000, 0x8, u"<PAD=Ｆ㊨> Options"},
    {0x1000000, 0x100000, u"<PAD=Ｔ㊦> Touchpad"},
}};
inline constexpr uint32_t CaptureMask = [] {
    uint32_t bits = 0;
    for (const auto& button : Buttons) bits |= button.native;
    return bits;
}();

struct Pane {
    int selected = 0;
    int first = 0;
    bool write_failed = false;
    bool Move(int direction) {
        const int next = std::clamp(selected + direction, 0, RowCount - 1);
        if (next == selected) return false;
        selected = next;
        first = std::clamp(first, std::max(0, selected - VisibleRows + 1),
                           std::min(selected, RowCount - VisibleRows));
        write_failed = false;
        return true;
    }
};

using Clock = std::chrono::steady_clock;
struct Capture {
    void* dialog = nullptr;
    int player = 0;
    int row = 0;
    int port = 0;
    Clock::time_point expires;
    uint32_t blocked = 0;
    bool closing = false;
};
inline Capture capture;
// Native 205790 retains string pointers. The complete dialog text is built
// once for each action and never edited after a widget receives it.
inline const auto Prompts = [] {
    std::array<std::u16string, BindingRows> strings;
    for (int row = 0; row < BindingRows; ++row) {
        strings[row] = u"Choose a button for:\n\n";
        strings[row] += ActionNames[row];
    }
    return strings;
}();

inline std::array<Pane, 2> panes{};
inline std::array<Profile, 2> profiles_at_entry{};
inline bool profiles_snapshotted = false;
inline JStarsTraining::EntryHook dirty_hook;
inline int last_player = 0;
inline uintptr_t base{};
inline JStarsTraining::EntryHook player_input_hook, scene_input_hook, widget_draw_hook, widget_phase_hook;
inline JStarsTraining::EntryHook dialog_update_hook;

template<class T> auto Native(size_t address) { return JStarsGuest::Cast<T>(base + address); }
template<class T> T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<unsigned char*>(object) + offset);
}
using Unary = void(__attribute__((sysv_abi))*)(void*);
using Phase = void(__attribute__((sysv_abi))*)(void*, int);
using NativePair = void*(__attribute__((sysv_abi))*)(void*, int);
using Getter = void*(__attribute__((sysv_abi))*)();
using Context = void*(__attribute__((sysv_abi))*)(void*);
using Select = void(__attribute__((sysv_abi))*)(void*, int, int);
using SetText = void(__attribute__((sysv_abi))*)(void*, const char16_t*);
using Message = const char16_t*(__attribute__((sysv_abi))*)(void*, unsigned);

inline void Sound(int cue) {
    using Play = void(__attribute__((sysv_abi))*)(void*, int, int, int);
    Native<Play>(0x2ec9e0)(Native<Getter>(0x2ebbd0)(), 0, cue, 0);
}

inline void* Widget(void* scene, int index) {
    auto* container = Field<void*>(scene, 0x58);
    return container ? Native<NativePair>(0x263730)(container, index) : nullptr;
}

inline void* TextContext(void* widget) {
    return Field<Context>(Field<void*>(widget, 0), 0xa8)(widget);
}

inline void Text(void* context, int index, const char16_t* label, bool decorated = false) {
    if (!context) return;
    if (auto* text = Native<NativePair>(0x1fa950)(context, index))
        Native<SetText>(decorated ? 0x205800 : 0x205790)(text, label);
}

inline void* Pad(int port) {
    auto* input = Native<Getter>(0x2725f0)();
    return input ? Native<NativePair>(0x273c50)(input, port) : nullptr;
}

inline void* Device(void* scene, int player) {
    return Pad(Field<int>(scene, 0xd0 + player * 8));
}

struct DialogMessage {
    int type = 0;
    int reserved0 = 0;
    const char16_t* text = nullptr;
    int port = 0;
    int reserved1 = 0;
    int allow_cancel = 0;
    int line = -1;
    int column = -1;
    int auto_close = 0;
    int ticks = 900;
    int result = 0;
};
static_assert(sizeof(DialogMessage) == 0x30 && offsetof(DialogMessage, text) == 8);

inline void* DialogManager() {
    auto* game = Native<Getter>(0xd7a00)();
    return game ? Field<void*>(game, 0x178) : nullptr;
}

inline void* Dialog(void* manager, int index) {
    return manager ? Native<NativePair>(0x2659e0)(manager, index) : nullptr;
}

inline bool SaveDialogBusy(void* manager) {
    if (!manager) return true;
    auto* saving = Dialog(manager, 0);
    return !saving || Field<int>(saving, 0x28) != 0 || Field<int>(manager, 0x390) != 0 ||
           Field<int>(manager, 0x3b0) != 0 || Field<int>(manager, 0x3b4) != 0;
}

inline void CloseCapture() {
    if (capture.dialog && !capture.closing) {
        auto* dialog = Dialog(DialogManager(), 1);
        if (dialog == capture.dialog) Native<Unary>(0x265190)(dialog);
        capture.closing = true;
    }
}

inline bool BeginCapture(int player, int port, int row, uint32_t held) {
    // The saving path owns slot 0. Borrow an idle secondary instance of the
    // same stock dialog class and leave the save queue and message data alone.
    auto* manager = DialogManager();
    if (SaveDialogBusy(manager)) return false;
    auto* dialog = Dialog(manager, 1);
    if (!dialog || Field<int>(dialog, 0x28) || !Field<void*>(dialog, 0x48)) return false;
    const DialogMessage message{.text = Prompts[row].c_str(), .port = port};
    using SetMessage = void(__attribute__((sysv_abi))*)(void*, const DialogMessage*);
    Native<SetMessage>(0x264a60)(dialog, &message);
    Native<Unary>(0x265180)(dialog);
    capture = {dialog, player, row, port, Clock::now() + std::chrono::seconds(5), held & CaptureMask};
    return true;
}

inline void CaptureInput() {
    if (capture.closing) return;
    if (Clock::now() >= capture.expires || SaveDialogBusy(DialogManager())) {
        CloseCapture();
        return;
    }
    if (auto* device = Pad(capture.port)) {
        capture.blocked &= Field<uint32_t>(device, 0x34);
        const auto pushed = Field<uint32_t>(device, 0x3c) & ~capture.blocked;
        for (const auto& button : Buttons) {
            if (!(pushed & button.native)) continue;
            auto profile = Get(capture.player);
            profile.buttons[capture.row] = button.orbis;
            panes[capture.player].write_failed = !Set(capture.player, profile);
            CloseCapture();
            break;
        }
    }
}

inline void __attribute__((sysv_abi)) UpdateDialog(void* dialog) {
    const auto original = JStarsGuest::Cast<Unary>(dialog_update_hook.Original());
    // The scene stops receiving input while a native modal is open. This
    // widget tick continues through the active and closing dialog states.
    if (dialog == capture.dialog && Field<int>(dialog, 0x28) != 0) CaptureInput();
    original(dialog);
    if (dialog == capture.dialog && Field<int>(dialog, 0x28) == 0) capture = {};
}

inline int StockRow(int row) {
    return row < BindingRows ? -1 : StockIndices[row - BindingRows];
}

inline void Edit(void* scene, int player, int direction) {
    const int row = panes[player].selected;
    auto profile = Get(player);
    if (const int stock = StockRow(row); stock >= 0) {
        auto& selection = Field<int>(scene, 0x7c + player * 4);
        selection = stock;
        Native<Select>(0x1cd340)(scene, direction < 0 ? 4 : 5, player);
        return;
    }
    if (row == VerticalSpeed || row == HorizontalSpeed) {
        auto& speed = row == VerticalSpeed ? profile.vertical_speed : profile.horizontal_speed;
        const int next = std::clamp(speed + direction, 1, 9);
        if (next == speed) return;
        speed = next;
    } else if (row == AutoLock) {
        profile.auto_lock = !profile.auto_lock;
    } else {
        return;
    }
    panes[player].write_failed = !Set(player, profile);
    if (!panes[player].write_failed) Sound(4);
}

inline void Reset(void* scene, int player) {
    panes[player].write_failed = !Set(player, Profile{});
    if (panes[player].write_failed) return;
    // Restore the native inversion and Simple Controls through the stock menu
    // packet so their existing Options save workflow still owns those fields.
    Native<Phase>(0x1cd1c0)(scene, player);
    Native<Select>(0x1cd340)(scene, 1, player);
    Sound(3);
}

inline void __attribute__((sysv_abi)) PlayerInput(void* scene, int player) {
    const auto original = JStarsGuest::Cast<Phase>(player_input_hook.Original());
    if (static_cast<unsigned>(player) >= panes.size()) {
        original(scene, player);
        return;
    }
    if (capture.dialog) return;
    auto* device = Device(scene, player);
    if (!device) {
        original(scene, player);
        return;
    }
    auto& pane = panes[player];
    const auto pushed = Field<uint32_t>(device, 0x3c);
    const auto repeat = Field<uint32_t>(device, 0x44);
    if (pushed & 0x20) {
        Sound(2);
        Field<int>(scene, 0x6c) = 5;
    } else if (pushed & (0x80 | 0x10)) {
        last_player = player;
        Reset(scene, player);
    } else if (pushed & 0x40) {
        if (pane.selected < BindingRows) {
            last_player = player;
            BeginCapture(player, Field<int>(scene, 0xd0 + player * 8), pane.selected,
                         Field<uint32_t>(device, 0x34));
        }
    } else if (repeat & 0x3003) {
        last_player = player;
        if (pane.Move(repeat & 0x1001 ? -1 : 1)) Sound(4);
    } else if (repeat & 0xc00c) {
        last_player = player;
        Edit(scene, player, repeat & 0x4004 ? -1 : 1);
    } else {
        original(scene, player);
    }
}

inline void Footer(void* scene) {
    auto* guide = Field<void*>(scene, 0x60);
    if (!guide) return;
    // Preserve Back and the stock Triangle default action. Confirm and Square
    // are drawn by the same PS4 footer renderer and measured with its glyphs.
    using Guide = void(__attribute__((sysv_abi))*)(void*, int, int, int, int, int, int, int);
    Native<Guide>(0x2605f0)(guide, 13, 0, 19, 30, 85, 85, 85);
    constexpr const char16_t* reset_text = u"<PAD=□> Reset to Default Controls";
    auto* reset = static_cast<unsigned char*>(guide) + 0x200;
    if (Field<const char16_t*>(reset, 0x60) != reset_text)
        Native<SetText>(0x205800)(reset, reset_text);
}

inline void Help(void* scene) {
    const auto& pane = panes[last_player];
    if (const int stock = StockRow(pane.selected); stock >= 0 && !pane.write_failed) {
        if (auto* widget = Widget(scene, 1)) {
            Native<Select>(0x1d0f80)(widget, last_player, stock);
            Native<Select>(0x1caf00)(scene, 2, *Native<int*>(0x7ef534));
        }
        return;
    }
    auto* widget = Widget(scene, 2);
    if (!widget || Field<int>(widget, 0x48) != 2) return;
    // A negative stock message leaves the text run to the Control Settings
    // owner. Other scenes continue resolving their original resource IDs.
    Native<Select>(0x1caf00)(scene, 2, -1);
    const char16_t* message = u"Press Cross to choose a button.";
    if (pane.write_failed) message = u"Could not save controls. Your previous settings are still active.";
    else if (pane.selected == AutoLock) message = u"Automatically lock on to visible opponents during battle.";
    else if (pane.selected >= BindingRows) message = u"Use Left or Right to adjust camera speed.";
    Text(TextContext(widget), 0, message);
}

inline void __attribute__((sysv_abi)) SceneInput(void* scene) {
    if (capture.dialog) {
        auto* dialog = Dialog(DialogManager(), 1);
        if (dialog != capture.dialog || Field<int>(dialog, 0x28) == 0) capture = {};
    } else {
        JStarsGuest::Cast<Unary>(scene_input_hook.Original())(scene);
    }
    if (Field<int>(scene, 0x6c) == 3) {
        Footer(scene);
        Help(scene);
    }
}

inline void __attribute__((sysv_abi)) ShowWidget(void* widget, int mode) {
    if (mode == 1) {
        panes = {};
        profiles_at_entry = {Get(0), Get(1)};
        profiles_snapshotted = true;
        last_player = 0;
    } else if (mode == 3) {
        profiles_snapshotted = false;
        CloseCapture();
        capture = {};
    }
    JStarsGuest::Cast<Phase>(widget_phase_hook.Original())(widget, mode);
}

inline int __attribute__((sysv_abi)) SettingsChanged(void* scene) {
    // The stock phase-5 exit already commits the stock options and queues
    // the real save dialog when its dirty predicate succeeds. Include edits
    // committed to the shared controls profile in that same predicate.
    using Dirty = int(__attribute__((sysv_abi))*)(void*);
    const auto native = JStarsGuest::Cast<Dirty>(dirty_hook.Original());
    return native(scene) || (profiles_snapshotted &&
        (Get(0) != profiles_at_entry[0] || Get(1) != profiles_at_entry[1]));
}

inline void __attribute__((sysv_abi)) DrawPanes(void* widget) {
    auto* context = TextContext(widget);
    if (!context) {
        JStarsGuest::Cast<Unary>(widget_draw_hook.Original())(widget);
        return;
    }
    constexpr std::array<const char16_t*, 9> speeds{u"1", u"2", u"3", u"4", u"5", u"6", u"7", u"8", u"9"};
    using FindNode = void*(__attribute__((sysv_abi))*)(void*, uint32_t, uint32_t);
    using Visible = void(__attribute__((sysv_abi))*)(void*, int);
    const auto find_node = Native<FindNode>(0x1fc260);
    const auto show_node = Native<Visible>(0x200680);
    auto* root = Field<void*>(context, 8);
    const auto stock_values = Native<const unsigned*>(0x53e640);
    auto* messages = Native<Getter>(0xdbee0)();
    for (int player = 0; player < int(panes.size()); ++player) {
        const auto profile = Get(player);
        const auto& pane = panes[player];
        constexpr std::array<uint32_t, 2> tables{0x6f11e987, 0x6f11ea10};
        constexpr uint32_t light = 0xe2b8f5c7, arrows_on = 0x478cc6db, arrows_off = 0x42d30009;
        const auto visibility = [&](int visible, uint32_t node, bool enabled) {
            if (root) {
                if (auto* clip = find_node(root, tables[player], node + visible * 137))
                    show_node(clip, enabled);
            }
        };
        const int offset = player * VisibleRows * 2;
        for (int visible = 0; visible < VisibleRows; ++visible) {
            const int row = pane.first + visible;
            const bool selected = row == pane.selected && (player == 0 || !Field<int>(widget, 0xa4));
            visibility(visible, light, selected);
            visibility(visible, arrows_on, row >= BindingRows && selected);
            visibility(visible, arrows_off, row >= BindingRows && !selected);
            Text(context, offset + visible, row < BindingRows ? ActionNames[row] : SettingNames[row - BindingRows]);
            const char16_t* value = u"";
            if (row < BindingRows) {
                const auto bit = profile.buttons[row];
                const auto button = std::ranges::find(Buttons, bit, &Button::orbis);
                if (button != Buttons.end()) value = button->label;
            } else if (row == VerticalSpeed || row == HorizontalSpeed) {
                value = speeds[(row == VerticalSpeed ? profile.vertical_speed : profile.horizontal_speed) - 1];
            } else if (row == AutoLock) {
                value = profile.auto_lock ? u"On" : u"Off";
            } else {
                const int stock = StockRow(row);
                const int selected = Field<int>(widget, 0x5c + (player * 3 + stock) * 4);
                value = Native<Message>(0xdc020)(messages, stock_values[stock * 2 + (selected != 0)]);
            }
            Text(context, offset + VisibleRows + visible, value, row < BindingRows);
        }
    }
}

inline void Prepare(uintptr_t image, size_t size) {
    base = image;
    auto install = [&](JStarsTraining::EntryHook& hook, size_t address, const char* prefix, auto callback) {
        auto patch = hook.Prepare(base, size, address, JStarsMods::Hex(prefix),
                                  reinterpret_cast<uintptr_t>(callback));
        patch.owner = "builtin-menu:battle-control-settings";
        JStarsMods::plan.patches.push_back(std::move(patch));
    };
    install(player_input_hook, 0x1cd470, "554889e54157415653504189f64989ff", &PlayerInput);
    install(scene_input_hook, 0x1cd5d0, "554889e553504889fb8b83cc000000", &SceneInput);
    install(widget_draw_hook, 0x1d15c0, "554889e54157415641554154534883ec18", &DrawPanes);
    install(widget_phase_hook, 0x1d1c50, "554889e553504889fb89f083fe03", &ShowWidget);
    install(dialog_update_hook, 0x263be0, "554889e54156534989fe41837e2800", &UpdateDialog);
    // Copy the whole dirty predicate to keep its internal loop branches intact.
    install(dirty_hook, 0x1cd210,
            "4881c7b400000031c931d24889fe669083fa027f1b8b46d0ffc23b06488d7604b80100000074e9eb150f1f800000000048ffc14883c70c31c083f9027ccbc3", &SettingsChanged);
}
}  // namespace JStarsControlSettingsMenu
