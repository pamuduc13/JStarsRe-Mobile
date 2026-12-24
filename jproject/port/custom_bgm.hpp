// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "custom_bgm_audio.hpp"
#include "custom_bgm_library.hpp"
#include "network_gameplay_input.hpp"
#include "online_lobby_settings_callbacks.hpp"
#include "online_trace.hpp"
#include "training_hooks.hpp"
#include "core/emulator_settings.h"
#include <climits>
#include <cstdio>

namespace JStarsCustomBgm {
inline bool enabled{};
inline Library library;
inline Audio audio;
inline JStarsTraining::EntryHook section_hook, confirm_hook, reset_hook, preview_hook, title_hook, root_list_hook;
inline JStarsTraining::EntryHook play_hook, play_prepared_hook, detach_hook, release_hook;
inline JStarsTraining::EntryHook tick_hook, gain_hook, destroy_hook;
inline uintptr_t image{};

inline constexpr int BgmCategory = 1;
// The stock selector uses 46 for Random. Host-only IDs must never enter the
// native BGM table, whose consumers expect stock cue IDs.
inline constexpr int ExtraSelectionCue = 47;
inline constexpr int FirstAdditionalSelectionCue = 0x1000;

inline int SelectionCueForAdditionalSlot(int cue) {
    return FirstAdditionalSelectionCue + cue - FirstAdditionalCue;
}

inline int ExtraEditorCue(int cue) {
    if (cue == ExtraSelectionCue) return ExtraCue;
    if (cue >= FirstAdditionalSelectionCue && cue < FirstAdditionalSelectionCue + AdditionalSlotCount)
        return FirstAdditionalCue + cue - FirstAdditionalSelectionCue;
    return StockTrack;
}

inline std::mutex route_gate;
inline void* current_stream{};
inline int current_track = StockTrack;
inline float stock_gain = 1.f;
inline bool stock_muted{};
using NativeVoid = void(__attribute__((sysv_abi))*)(void*);
using NativePlay = void(__attribute__((sysv_abi))*)(void*, int, unsigned, float);
using NativeGain = void(__attribute__((sysv_abi))*)(int, float);

template<class Callable>
inline auto Native(size_t offset) { return JStarsGuest::Cast<Callable>(image + offset); }

template<class T>
inline T Field(const void* object, size_t offset) {
    T result;
    std::memcpy(&result, static_cast<const unsigned char*>(object) + offset, sizeof(result));
    return result;
}

template<class T>
inline void Write(void* object, size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}

struct BgmMenuState {
    int depth, section, count, page, row, viewport;
    float offset;
};
static_assert(sizeof(BgmMenuState) == 0x1c);
inline constexpr int SlotsSection = 0, CategorySection = 1, OriginalSection = 2;
inline constexpr int LimitedSection = 3, CustomSection = 4;

inline BgmMenuState* MenuState(void* editor, int depth) {
    return reinterpret_cast<BgmMenuState*>(static_cast<unsigned char*>(editor) + 0x7c) + depth;
}

inline int SelectedSlot(void* editor) {
    const auto* slots = MenuState(editor, 0);
    return EditorCue(0, slots->section, slots->page, slots->row);
}

inline int CatalogSize() {
    return static_cast<int>(std::min(library.Tracks().size(), size_t{INT_MAX - 7}));
}

inline void Configure(const fs::path& user_dir) {
    wchar_t trace_flag[2]{};
    trace_bgm = GetEnvironmentVariableW(L"JSTARS_TRACE_BGM", trace_flag, 2) == 1 && trace_flag[0] == L'1';
    const auto count = GetEnvironmentVariableW(L"JSTARS_BGM_DIR", nullptr, 0);
    fs::path folder;
    if (count >= 2) {
        std::wstring value(count, L'\0');
        const auto length = GetEnvironmentVariableW(L"JSTARS_BGM_DIR", value.data(), count);
        if (length && length < count) {
            value.resize(length);
            folder = fs::path(value);
        }
        std::error_code error;
        if (!folder.is_absolute() || !fs::is_directory(folder, error)) {
            std::puts("JSTARS_CUSTOM_BGM folder unavailable");
            folder.clear();
        }
    }
    auto assignments = user_dir / "custom-bgm.json";
    wchar_t state[32768]{};
    const auto length = GetEnvironmentVariableW(L"JSTARS_BGM_STATE", state, std::size(state));
    if (length && length < std::size(state)) {
        fs::path shared(state);
        if (shared.is_absolute() && shared.filename() == assignments.filename()) {
            std::error_code error;
            if (!fs::exists(shared, error) && !error) {
                if (!fs::is_regular_file(assignments, error)) {
                    const auto session = user_dir.parent_path().parent_path();
                    const auto name = session.filename().wstring();
                    const auto separator = name.find(L"-online");
                    if (separator != std::wstring::npos)
                        assignments = session.parent_path() / (name.substr(0, separator) + L"-offline") /
                                      "profile" / "user" / "custom-bgm.json";
                }
                error.clear();
                fs::copy_file(assignments, shared, fs::copy_options::none, error);
            }
            assignments = std::move(shared);
        }
    }
    library.Open(folder, assignments, &Audio::Supports);
    enabled = true;
    std::printf("JSTARS_CUSTOM_BGM tracks=%zu\n", library.Tracks().size());
}

using NativeSection = void(__attribute__((sysv_abi))*)(void*, int, int);

inline void __attribute__((sysv_abi)) SetEditorSection(void* editor, int section, int reset) {
    JStarsGuest::Cast<NativeSection>(section_hook.Original())(editor, section, reset);
    if (section == SlotsSection) {
        MenuState(editor, 0)->count = SlotCount;
    } else if (section == CategorySection) {
        auto* category = MenuState(editor, 1);
        const int cue = SelectedSlot(editor);
        if (AdditionalCue(cue)) category->count = 1;
        else category->count = cue == ExtraCue ? 2 : category->count + 1;
    }
}

inline void EndEditorChoice(void* editor) {
    Write(editor, 0xd8, 0);
    Native<NativeSection>(0x1cb7f0)(editor, SlotsSection, 0);
    auto* layout = Field<void*>(editor, 0x60);
    const auto animate = Field<NativeSection>(Field<const void*>(layout, 0), 0x78);
    animate(layout, Field<int>(editor, 0xdc) + 3, 0xb);
    Write(editor, 0x78, 2);
}

inline void __attribute__((sysv_abi)) ConfirmEditor(void* editor) {
    const auto native = JStarsGuest::Cast<NativeVoid>(confirm_hook.Original());
    const int depth = Field<int>(editor, 0xd8);
    const int cue = SelectedSlot(editor);
    if (depth == 1) {
        auto* category = MenuState(editor, 1);
        const int custom_row = AdditionalCue(cue) ? 0 : 1;
        if (category->row == custom_row) {
            // Open the stock popup and retain all of its transitions and focus.
            category->row = 0;
            native(editor);
            category->row = custom_row;
            auto* songs = MenuState(editor, 2);
            songs->section = CustomSection;
            songs->count = CatalogSize();
            if (const int index = library.Selection(cue); index >= 0 && index < songs->count) {
                songs->page = std::min(index, std::max(0, songs->count - songs->viewport));
                songs->row = index - songs->page;
            }
            return;
        }
        if (category->row == 2 && category->count == 3) {
            category->row = 1;
            native(editor);
            category->row = 2;
            return;
        }
    } else if (depth == 2) {
        const auto* songs = MenuState(editor, 2);
        const int index = songs->page + songs->row;
        if (songs->section == CustomSection) {
            if (index >= 0 && index < songs->count && library.Assign(cue, index)) EndEditorChoice(editor);
            return;
        }
        if (cue == ExtraCue || AdditionalCue(cue)) {
            if (cue == ExtraCue && songs->section == OriginalSection && index >= 0 && index < songs->count &&
                library.AssignExtraOriginal(FirstExtraOriginal + index)) EndEditorChoice(editor);
            return;
        }
    }
    native(editor);
    // The final built-in choice returns from depth two to the main track list.
    if (depth == 2 && Field<int>(editor, 0xd8) == 0 && library.Selection(cue) != StockTrack)
        library.Assign(cue, StockTrack);
}

inline int __attribute__((sysv_abi)) ResetStock(void* editor) {
    const int cue = Field<int>(editor, 0xd8) == 0 ? SelectedSlot(editor) : StockTrack;
    if (cue == ExtraCue || AdditionalCue(cue)) {
        const bool cleared = cue == ExtraCue ? library.AssignExtraOriginal(StockTrack) : library.Assign(cue, StockTrack);
        if (!cleared) return 0;
        Native<NativeSection>(0x1cb7f0)(editor, SlotsSection, 0);
        return 1;
    }
    using Reset = int(__attribute__((sysv_abi))*)(void*);
    const int result = JStarsGuest::Cast<Reset>(reset_hook.Original())(editor);
    if (result && library.Selection(cue) != StockTrack) library.Assign(cue, StockTrack);
    return result;
}

inline void ApplyStockMute(bool mute) {
    if (mute == stock_muted) return;
    stock_muted = mute;
    JStarsGuest::Cast<NativeGain>(gain_hook.Original())(BgmCategory, mute ? 0.f : stock_gain);
}

inline void __attribute__((sysv_abi)) SetNativeGain(int category, float gain) {
    const auto native = JStarsGuest::Cast<NativeGain>(gain_hook.Original());
    if (category != BgmCategory) {
        native(category, gain);
        return;
    }
    std::scoped_lock lock(route_gate);
    stock_gain = gain;
    native(category, stock_muted ? 0.f : gain);
}

inline void StopMusic() {
    if (!current_stream) return;
    audio.SetVolume(0.f);
    audio.Stop();
    current_stream = nullptr;
    current_track = StockTrack;
    ApplyStockMute(false);
}

inline void StartReplacement(void* stream, int track, int cue, const char* route) {
    std::scoped_lock lock(route_gate);
    StopMusic();
    const bool mapped = track >= 0 && size_t(track) < library.Tracks().size();
    const bool active = Field<uintptr_t>(stream, 0x120) != 0;
    if (trace_bgm) std::fprintf(stderr, "JSTARS_BGM_TRACE request route=%s cue=%d native_stream=%d track=%s\n",
        route, cue, active, mapped ? library.Tracks()[track].filename.c_str() : "(stock)");
    if (!mapped || !active) return;
    // Keep the stock stream live for its status and fall back if decoding fails.
    audio.SetVolume(0.f);
    if (audio.Play(library.Tracks()[track].path)) {
        current_stream = stream;
        current_track = track;
    }
}

inline int ExtraSong() {
    const int id = library.ExtraOriginal();
    return id == StockTrack ? FirstExtraOriginal : id;
}

inline const char16_t* OriginalSongTitle(int id) {
    using GetTable = void*(__attribute__((sysv_abi))*)();
    using FindTitle = const char16_t*(__attribute__((sysv_abi))*)(void*, int);
    return Native<FindTitle>(0x2043c0)(Native<GetTable>(0x204200)(), id);
}

inline thread_local bool root_cue_names{};

inline void __attribute__((sysv_abi)) UpdateRootList(void* widget) {
    const bool previous = std::exchange(root_cue_names, true);
    JStarsGuest::Cast<NativeVoid>(root_list_hook.Original())(widget);
    root_cue_names = previous;
}

inline const char16_t* __attribute__((sysv_abi)) CueTitle(void* stream, int cue, int flags) {
    int extra = ExtraEditorCue(cue);
    if (root_cue_names && EditableCue(cue) && cue >= ExtraCue) extra = cue;
    if (extra != StockTrack || cue != ExtraCue) {
        const int track = library.Selection(extra == StockTrack ? cue : extra);
        if (track != StockTrack) return library.Tracks()[track].label.c_str();
    }
    if (extra == ExtraCue) return OriginalSongTitle(ExtraSong());
    if (AdditionalCue(extra)) return nullptr;
    using NativeTitle = const char16_t*(__attribute__((sysv_abi))*)(void*, int, int);
    return JStarsGuest::Cast<NativeTitle>(title_hook.Original())(stream, cue, flags);
}

using NativeSong = void(__attribute__((sysv_abi))*)(void*, int, int, float);

inline int __attribute__((sysv_abi)) PreviewEditor(void* editor) {
    using NativePreview = int(__attribute__((sysv_abi))*)(void*);
    const int depth = Field<int>(editor, 0xd8);
    const int cue = SelectedSlot(editor);
    const bool extra = depth == 0 && (cue == ExtraCue || AdditionalCue(cue));
    const auto* songs = MenuState(editor, 2);
    const bool custom = depth == 2 && songs->section == CustomSection;
    if (!extra && !custom) return JStarsGuest::Cast<NativePreview>(preview_hook.Original())(editor);

    const int highlighted = songs->page + songs->row;
    if (custom && (highlighted < 0 || highlighted >= songs->count)) return 0;
    const int track = custom ? highlighted : library.Selection(cue);
    if (extra && AdditionalCue(cue) && track == StockTrack) return 0;
    const int slot_id = cue == ExtraCue ? ExtraSelectionCue : SelectionCueForAdditionalSlot(cue);
    const int preview_id = custom ? -2 - track : slot_id;
    const auto flags = Field<uint32_t>(editor, 0x50);
    if ((flags & 2) && Field<int>(editor, 0xe4) == preview_id) return 0;

    auto* stream = Field<void*>(editor, 0x100);
    const int native_song = AdditionalCue(cue) ? FirstExtraOriginal : ExtraSong();
    Native<NativeSong>(0x2ef040)(stream, 0, native_song, Field<float>(Native<const void*>(0x572c7c), 0));
    StartReplacement(stream, track, cue, "editor-preview");
    Write(editor, 0xe4, preview_id);
    Write(editor, 0xe8, 0);
    Write(editor, 0xf0, track == StockTrack ? OriginalSongTitle(native_song) : library.Tracks()[track].label.c_str());
    auto* layout = Field<void*>(editor, 0x60);
    using Show = void(__attribute__((sysv_abi))*)(void*, int);
    Field<Show>(Field<const void*>(layout, 0), 0x40)(layout, 0xc);
    Write(editor, 0x50, flags | 2);
    return 1;
}

#include "custom_bgm_native_popup.hpp"
#include "custom_bgm_native_select.hpp"
#include "custom_bgm_online.hpp"

template<JStarsTraining::EntryHook& Hook>
inline void __attribute__((sysv_abi)) ReleaseNative(void* stream) {
    if (Field<uintptr_t>(stream, 0) == image + 0x7d43f0) {
        std::scoped_lock lock(route_gate);
        if (stream == current_stream) {
            if (trace_bgm) std::fputs("JSTARS_BGM_TRACE native_release\n", stderr);
            StopMusic();
        }
    }
    JStarsGuest::Cast<NativeVoid>(Hook.Original())(stream);
}

template<JStarsTraining::EntryHook& Hook>
inline void __attribute__((noinline,sysv_abi)) PlayNative(void* stream, int cue, unsigned flags, float fade) {
    // Flag 4 preserves playback for the same logical cue in the native player.
    const int slot = ExtraEditorCue(cue);
    const bool extra = slot != StockTrack;
    const auto activity = Field<uintptr_t>(stream, extra ? 0x120 : 0x138);
    const bool continues = (flags & 4) && activity &&
        Field<int>(stream, 0x140) == cue;
    const auto caller = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    const int hosted = extra ? StockTrack : HostedSelection::PlaybackSlot(cue, caller);
    const int local = extra ? slot : hosted != StockTrack ? hosted : NativeSelection::OnlinePlaybackSlot(cue);
    const int track = library.Selection(local == StockTrack ? cue : local);
    const bool hosted_original = hosted == ExtraCue && track == StockTrack;
    if (extra || hosted_original) {
        if (continues && extra) return;
        constexpr size_t play_song = &Hook == &play_prepared_hook ? 0x2eeec0 : 0x2ef040;
        Native<NativeSong>(play_song)(stream, 0, local == ExtraCue ? ExtraSong() : FirstExtraOriginal, fade);
        Write(stream, 0x140, cue);
    } else {
        JStarsGuest::Cast<NativePlay>(Hook.Original())(stream, cue, flags, fade);
        if (continues) {
            std::scoped_lock lock(route_gate);
            if ((current_stream != stream && hosted == StockTrack) ||
                (current_stream == stream && current_track == track)) return;
        }
    }
    StartReplacement(stream, track, cue, &Hook == &play_prepared_hook ? "prepared" : "direct");
}

inline void __attribute__((sysv_abi)) TickNative(void* manager) {
    JStarsGuest::Cast<NativeVoid>(tick_hook.Original())(manager);
    std::scoped_lock lock(route_gate);
    if (!current_stream) return;
    if (!Field<uintptr_t>(current_stream, 0x120) || audio.Failed()) {
        if (trace_bgm) std::fprintf(stderr, "JSTARS_BGM_TRACE fallback reason=%s\n",
            audio.Failed() ? "audio-worker" : "native-stream-inactive");
        StopMusic();
        return;
    }
    if (!audio.Ready()) return;
    if (trace_bgm && !stock_muted) std::fputs("JSTARS_BGM_TRACE replacement_active\n", stderr);
    ApplyStockMute(true);
    audio.SetVolume(stock_gain * (EmulatorSettings.GetVolumeSlider() * .01f));
}

inline void Prepare(uintptr_t base, size_t size) {
    if (!enabled) return;
    image = base;
    auto add = [&](auto& hook, size_t at, const char* prefix, auto callback) {
        auto patch = hook.Prepare(base, size, at, JStarsMods::Hex(prefix), reinterpret_cast<uintptr_t>(callback));
        patch.owner = "builtin-audio:custom-bgm";
        JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(section_hook, 0x1cb7f0, "554889e5415741564154534881ec90000000", &SetEditorSection);
    add(confirm_hook, 0x1cc5e0, "554889e5415741564154534889fb", &ConfirmEditor);
    add(reset_hook, 0x1cc1d0, "554889e54156534889fb486383d8000000", &ResetStock);
    add(preview_hook, 0x1cc040, "554889e54156534889fb486383d8000000", &PreviewEditor);
    add(title_hook, 0x2ef100, "554889e541565389f3e87252f8ff", &CueTitle);
    add(root_list_hook, 0x1cfb60, "554889e54157415641554154534883ec284889fb", &UpdateRootList);
    add(popup_hook, 0x1d04d0, "554889e5415741564155415453504889fb", &UpdatePopup);
    add(play_hook, 0x2eef60, "554889e54157415641554154534883ec18", &PlayNative<play_hook>);
    add(play_prepared_hook, 0x2eede0, "554889e54157415641554154534883ec18", &PlayNative<play_prepared_hook>);
    add(detach_hook, 0x2eea60, "554889e553504889fb488bbb20010000", &ReleaseNative<detach_hook>);
    add(release_hook, 0x2ee180, "554889e553504889fb488bbb20010000", &ReleaseNative<release_hook>);
    add(destroy_hook, 0x2edce0, "554889e553504889fb488d0520664e00", &ReleaseNative<destroy_hook>);
    add(tick_hook, 0x2ef500, "554889e553504889fb488b7b084885ff", &TickNative);
    add(gain_hook, 0x4ade70, "554889e54156534883ec10c5fa1145ec", &SetNativeGain);
    NativeSelection::Prepare(base, size);
    if (JStarsNetworkInput::connection_online) {
        JStarsOnlineLobbySettings::around_input = &HostedSelection::Update;
        JStarsOnlineLobbySettings::after_labels = &HostedSelection::RefreshLabels;
    }
}
}
