// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

// Included by custom_bgm.hpp after the native guest accessors.
namespace NativeSelection {
inline constexpr uintptr_t SelectorType = 0x7c65c0;
inline constexpr int StockChoices = 25;
inline constexpr int First = 22, Random = 46;
inline constexpr int Confirm = 4, Previous = 6, Next = 7;
inline JStarsTraining::EntryHook selector_hook;
using ChoiceStorage = std::array<int, SlotCount + 1>;

inline std::array<std::atomic<int>, StockChoices> local_online_cues{};

inline bool NetworkMenu() {
    if (!JStarsNetworkInput::connection_online) return false;
    using Get = uintptr_t(__attribute__((sysv_abi))*)();
    return !JStarsTraining::Live::LocalQuickSelectContext(Native<Get>(0xde310)());
}

inline int OnlinePlaybackSlot(int cue) {
    if (!JStarsNetworkInput::connection_online || cue < First || cue >= Random) return StockTrack;
    using Get = uintptr_t(__attribute__((sysv_abi))*)();
    const auto config = Native<Get>(0x17220)();
    if (!JStarsTraining::Live::Readable(config, 8) ||
        Field<int>(reinterpret_cast<const void*>(config), 4) != 2) return StockTrack;
    return ExtraEditorCue(local_online_cues[cue - First].load(std::memory_order_relaxed));
}

inline void ConfirmOnline(void* selector, NativeVoid original) {
    for (auto& slot : local_online_cues) slot.store(0, std::memory_order_relaxed);
    // Match settings retain stock cues. The extra cue is a local playback
    // choice. Keep the other row and the game's Random resolution intact.
    auto other = Field<int>(selector, 0x68);
    for (size_t offset : {size_t{0x64}, size_t{0x68}}) {
        const int cue = Field<int>(selector, offset);
        if (ExtraEditorCue(cue) != StockTrack) {
            const int stock = other == First ? First + 1 : First;
            local_online_cues[stock - First].store(cue, std::memory_order_relaxed);
            Write(selector, offset, stock);
            other = stock;
        } else if (offset == 0x64) {
            other = cue;
        }
    }
    original(selector);
}

inline void InvokeOnlineStock(void* selector, NativeVoid original, int other_row = -1) {
    std::array<int, 2> choices{};
    for (unsigned row = 0; row < choices.size(); ++row) {
        const size_t offset = 0x64 + row * sizeof(int);
        if (int(row) == other_row) continue;
        const int cue = Field<int>(selector, offset);
        if (ExtraEditorCue(cue) == StockTrack) continue;
        choices[row] = cue;
        Write(selector, offset, First);
    }
    original(selector);
    for (unsigned row = 0; row < choices.size(); ++row) {
        const size_t offset = 0x64 + row * sizeof(int);
        if (choices[row] && Field<int>(selector, offset) == First)
            Write(selector, offset, choices[row]);
    }
}

inline std::span<int> FillChoices(ChoiceStorage& choices) {
    for (int i = 0; i < StockChoices; ++i) choices[i] = First + i;
    choices[StockChoices] = ExtraSelectionCue;
    auto slots = std::span{choices}.subspan<StockChoices + 1>();
    const size_t assigned = library.AssignedAdditionalCues(slots);
    for (int& cue : slots.first(assigned)) cue = SelectionCueForAdditionalSlot(cue);
    return std::span{choices}.first(StockChoices + 1 + assigned);
}

inline int AdjacentChoice(int cue, bool forward) {
    ChoiceStorage storage;
    const auto choices = FillChoices(storage);
    if (forward) {
        const auto position = std::ranges::upper_bound(choices, cue);
        return position == choices.end() ? choices.front() : *position;
    }
    const auto position = std::ranges::lower_bound(choices, cue);
    return position == choices.begin() ? choices.back() : *(position - 1);
}

inline int RandomTrack(int other) {
    ChoiceStorage storage;
    const auto choices = FillChoices(storage);
    const auto end = std::remove_if(choices.begin(), choices.end(), [=](int cue) {
        return cue == Random || cue == other;
    });
    using RandomIndex = int(__attribute__((sysv_abi))*)(int);
    const int maximum = static_cast<int>(end - choices.begin()) - 1;
    return choices[Native<RandomIndex>(0x403650)(maximum)];
}

inline void __attribute__((sysv_abi)) SelectTrack(void* selector) {
    const auto original = JStarsGuest::Cast<NativeVoid>(selector_hook.Original());
    if (!selector || Field<uintptr_t>(selector, 0) != image + SelectorType ||
        Field<int>(selector, 0x5c) != StockChoices) {
        original(selector);
        return;
    }
    const bool network = NetworkMenu();
    const int command = Field<int>(selector, 0x4c);
    if (command == Confirm) {
        if (network) { ConfirmOnline(selector, original); return; }
        // Match the native draw order and exclude the opposite row, while
        // keeping the extra cue out of the guest's stock track table.
        if (Field<int>(selector, 0x64) == Random)
            Write(selector, 0x64, RandomTrack(Field<int>(selector, 0x68)));
        if (Field<int>(selector, 0x68) == Random)
            Write(selector, 0x68, RandomTrack(Field<int>(selector, 0x64)));
        original(selector);
        return;
    }
    const unsigned row = Field<unsigned>(selector, 0x60);
    if ((command != Previous && command != Next) || row >= 2) {
        if (network) InvokeOnlineStock(selector, original);
        else original(selector);
        return;
    }
    const size_t offset = row * sizeof(int);
    const size_t current = 0x64 + offset;
    const int cue = Field<int>(selector, current);
    const bool extra = ExtraEditorCue(cue) != StockTrack;
    const bool stock_wrap = command == Next ? cue == Random : cue == First;
    if (!extra && !stock_wrap) {
        if (network) InvokeOnlineStock(selector, original, int(row));
        else original(selector);
        return;
    }

    const int next = AdjacentChoice(cue, command == Next);

    // Let the native path animate a stock wrap. Its table and count stay
    // unchanged while the title update receives the two actual cue IDs.
    if (extra) Write(selector, current, command == Next ? Random : First);
    if (network) InvokeOnlineStock(selector, original, int(row));
    else original(selector);
    Write(selector, 0x74 + offset, cue);
    Write(selector, current, next);
}

inline void Prepare(uintptr_t base, size_t size) {
    auto patch = selector_hook.Prepare(base,size,0x193500,
        JStarsMods::Hex("554889e5415741564154534881ecc0000000"),
        JStarsGuest::Address(&SelectTrack));
    patch.owner = "builtin-audio:custom-bgm-selector";
    JStarsMods::plan.patches.push_back(std::move(patch));
}
}
