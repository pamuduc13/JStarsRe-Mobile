// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// Included inside JStarsCustomBgm after the common selector and title helpers.
namespace HostedSelection {
inline constexpr uintptr_t WidgetType = 0x7c8ab0;
inline constexpr int Editing = 4, Saved = 0xd, FirstRow = 3;
inline constexpr size_t ControllerCues = 0x3c, WidgetCues = 0x6c;
inline constexpr int LastStockCue = NativeSelection::Random - 1;

using Choices = std::array<int, 2>;
struct LobbyIdentity {
    uint64_t room{}, epoch{};
    bool operator==(const LobbyIdentity&) const = default;
};
inline LobbyIdentity CurrentLobby() {
    return {JStarsOnline::lobby_room_id.load(std::memory_order_acquire),
            JStarsOnline::lobby_room_epoch.load(std::memory_order_acquire)};
}
struct SettingsDraft {
    const void* controller{};
    void* widget{};
    LobbyIdentity lobby;
    Choices choice{StockTrack, StockTrack};
};
inline SettingsDraft draft;
inline std::mutex selection_mutex;
inline LobbyIdentity accepted_lobby;
inline Choices accepted{StockTrack, StockTrack};

inline Choices CurrentChoices(LobbyIdentity lobby) {
    std::scoped_lock lock(selection_mutex);
    if (accepted_lobby != lobby) {
        // A choice from the pre-room setup carries into the next admission.
        // Once bound, retain it on rematches only for that exact room session.
        if (accepted_lobby.room || !lobby.room || lobby.epoch <= accepted_lobby.epoch ||
            lobby.epoch - accepted_lobby.epoch > 2)
            accepted.fill(StockTrack);
        accepted_lobby = lobby;
    }
    return accepted;
}

inline void SaveChoices(LobbyIdentity lobby, Choices choices) {
    std::scoped_lock lock(selection_mutex);
    accepted_lobby = lobby;
    accepted = choices;
}

inline void* SettingsWidget(const void* controller) {
    auto* widgets = Field<void*>(controller, 0x10);
    if (!widgets) return nullptr;
    using Find = void* (__attribute__((sysv_abi)) *)(void*, int);
    const auto lookup = Field<Find>(Field<const void*>(widgets, 0), 0x80);
    auto* widget = lookup(widgets, 0);
    return widget && Field<uintptr_t>(widget, 0) == image + WidgetType ? widget : nullptr;
}

inline int StockStep(int cue, bool forward) {
    if (forward) return cue == StockTrack ? FirstCue : cue == LastStockCue ? StockTrack : cue + 1;
    return cue == StockTrack ? LastStockCue : cue == FirstCue ? StockTrack : cue - 1;
}

inline void AcceptDirection(void* controller, unsigned row, int previous) {
    const size_t offset = row * sizeof(int);
    const int current = Field<int>(controller, ControllerCues + offset);
    if (current == previous || (previous != StockTrack && (previous < FirstCue || previous > LastStockCue))) return;
    const bool forward = current == StockStep(previous, true);
    if (!forward && current != StockStep(previous, false)) return;
    auto& choice = draft.choice[row];
    const int logical = choice != StockTrack ? choice : previous == StockTrack ? NativeSelection::Random : previous;
    const int next = NativeSelection::AdjacentChoice(logical, forward);
    const bool custom = ExtraEditorCue(next) != StockTrack;
    choice = custom ? next : StockTrack;
    // The native controller stores only its stock cue. Save, rematch and
    // matchmaking never see the local selection or its filename.
    const int stock = custom ? previous : next == NativeSelection::Random ? StockTrack : next;
    Write(controller, ControllerCues + offset, stock);
    Write(draft.widget, WidgetCues + offset, stock);
}

inline void Update(void* controller, NativeVoid original) {
    if (!controller || Field<int>(controller, 0x18) != Editing) {
        original(controller);
        return;
    }
    auto* widget = SettingsWidget(controller);
    if (!widget) {
        original(controller);
        return;
    }
    const auto lobby = CurrentLobby();
    if (draft.controller != controller || draft.widget != widget || draft.lobby != lobby)
        draft = {controller, widget, lobby, CurrentChoices(lobby)};
    const unsigned row = static_cast<unsigned>(Field<int>(controller, 0x1c)) - FirstRow;
    const int previous = row < draft.choice.size() ? Field<int>(controller, ControllerCues + row * sizeof(int)) : StockTrack;
    original(controller);
    const int state = Field<int>(controller, 0x18);
    if (state == Editing && row < draft.choice.size() && Field<int>(controller, 0x1c) == int(row) + FirstRow)
        AcceptDirection(controller, row, previous);
    if (state == Saved && lobby == CurrentLobby()) SaveChoices(lobby, draft.choice);
    if (state != Editing) draft = {};
}

inline void RefreshLabels(void* widget) {
    if (!widget || widget != draft.widget || draft.lobby != CurrentLobby()) return;
    using Context = void* (__attribute__((sysv_abi)) *)(void*);
    using Label = void* (__attribute__((sysv_abi)) *)(void*, int);
    using Set = void (__attribute__((sysv_abi)) *)(void*, const char16_t*);
    const auto get_context = Field<Context>(Field<const void*>(widget, 0), 0xa8);
    auto* context = get_context(widget);
    if (!context) return;
    for (size_t row = 0; row < draft.choice.size(); ++row) {
        const int cue = draft.choice[row];
        if (cue == StockTrack) continue;
        const auto* title = CueTitle(Field<void*>(widget, 0x88), cue, 1);
        auto* label = Native<Label>(0x1fa950)(context, FirstRow + static_cast<int>(row));
        if (title && label) Native<Set>(0x205790)(label, title);
    }
}

inline int PlaybackSlot(int cue, uintptr_t caller) {
    if (!JStarsNetworkInput::connection_online || cue < FirstCue || cue > LastStockCue) return StockTrack;
    using Get = uintptr_t (__attribute__((sysv_abi)) *)();
    const auto config = Native<Get>(0x17220)();
    if (!JStarsTraining::Live::Readable(config, 0x18)) return StockTrack;
    const auto* battle = reinterpret_cast<const void*>(config);
    if (Field<int>(battle, 4) != 2) return StockTrack;
    const int main = Field<int>(battle, 0x10), alternate = Field<int>(battle, 0x14);
    if (cue != main && cue != alternate) return StockTrack;
    // Direct battle calls identify the music row even if both stock cues match.
    bool burst = cue != main || caller == image + 0x8fa60;
    if (main == alternate && caller != image + 0xa202d && caller != image + 0x900e5 && !burst) {
        // The native resume helpers tail-call the same stream. At that point
        // the voltage owner distinguishes normal and active-Burst playback.
        const auto gauge = Field<const void*>(reinterpret_cast<const void*>(image), 0x7e5c18);
        burst = gauge && Field<uintptr_t>(gauge, 0) == image + 0x7b3570 && Field<int>(gauge, 8) == 3;
    }
    return ExtraEditorCue(CurrentChoices(CurrentLobby())[burst]);
}
}
