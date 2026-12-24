// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>
#include <windows.h>
#include <nlohmann/json.hpp>

namespace JStarsCustomBgm {
namespace fs = std::filesystem;

inline constexpr int FirstCue = 22;
inline constexpr int StockSlotCount = 24;
inline constexpr int LegacySlotCount = StockSlotCount + 1;
inline constexpr int AdditionalSlotCount = 66;
inline constexpr int SlotCount = LegacySlotCount + AdditionalSlotCount;
inline constexpr int ExtraCue = FirstCue + StockSlotCount;
inline constexpr int FirstAdditionalCue = FirstCue + LegacySlotCount;
inline constexpr int StockTrack = -1;
inline constexpr int FirstExtraOriginal = 46;
inline constexpr int LastExtraOriginal = 48;

inline bool EditableCue(int cue) {
    return cue >= FirstCue && cue < FirstCue + SlotCount;
}

inline bool AdditionalCue(int cue) {
    return cue >= FirstAdditionalCue && EditableCue(cue);
}

inline int EditorCue(int depth, int section, int page, int row) {
    if (depth != 0 || section != 0 || page < 0 || row < 0 || row >= 4 ||
        page >= SlotCount || page + row >= SlotCount) return StockTrack;
    return FirstCue + page + row;
}

inline std::string Utf8(const fs::path& path) {
    const auto value = path.u8string();
    return {value.begin(), value.end()};
}

struct Track {
    fs::path path;
    std::string name;
    std::string filename;
    std::u16string label;
};

class Library {
public:
    template<class Supported>
    void Open(const fs::path& folder, fs::path assignments, Supported supported) {
        assignments_ = std::move(assignments);
        selected_.fill(StockTrack);
        extra_original_ = StockTrack;
        tracks_.clear();
        std::error_code error;
        const auto entries = folder.empty() ? fs::directory_iterator{} : fs::directory_iterator(folder, error);
        for (auto it = entries; !error && it != fs::directory_iterator{}; it.increment(error)) {
            std::error_code file_error;
            if (fs::is_regular_file(it->symlink_status(file_error)) && supported(it->path())) {
                const auto& path = it->path();
                const auto stem = path.stem();
                auto label = stem.u16string();
                for (auto& c : label) {
                    if (c < 0x20 || (c >= 0x7f && c <= 0x9f) || (c >= 0x2028 && c <= 0x202e) ||
                        (c >= 0x2066 && c <= 0x2069)) c = u' ';
                }
                tracks_.push_back({path, Utf8(stem), Utf8(path.filename()), std::move(label)});
            }
        }
        // All entries share the same folder prefix. Comparing the native paths
        // sorts their names case-insensitively without allocating during the sort.
        std::ranges::sort(tracks_, [](const Track& first, const Track& second) {
            const int order = CompareStringOrdinal(first.path.c_str(), -1, second.path.c_str(), -1, TRUE);
            if (order == CSTR_LESS_THAN || order == CSTR_GREATER_THAN) return order == CSTR_LESS_THAN;
            return first.filename < second.filename;
        });
        Restore();
    }

    const std::vector<Track>& Tracks() const { return tracks_; }

    int Selection(int cue) const {
        if (!EditableCue(cue)) return StockTrack;
        std::scoped_lock lock(gate_);
        return selected_[cue - FirstCue];
    }

    bool Assign(int cue, int track) {
        if (!EditableCue(cue) || (track != StockTrack && size_t(track) >= tracks_.size())) return false;
        std::scoped_lock lock(gate_);
        auto& choice = selected_[cue - FirstCue];
        if (choice == track) return true;
        const int previous = choice;
        choice = track;
        if (Save()) return true;
        choice = previous;
        return false;
    }

    size_t AssignedAdditionalCues(std::span<int, AdditionalSlotCount> cues) const {
        std::scoped_lock lock(gate_);
        size_t count = 0;
        for (int i = LegacySlotCount; i < SlotCount; ++i) {
            if (selected_[i] != StockTrack) cues[count++] = FirstCue + i;
        }
        return count;
    }

    int ExtraOriginal() const {
        std::scoped_lock lock(gate_);
        return extra_original_;
    }

    bool AssignExtraOriginal(int track) {
        if (track != StockTrack && !ValidExtraOriginal(track)) return false;
        std::scoped_lock lock(gate_);
        auto& extra_choice = selected_[ExtraCue - FirstCue];
        if (extra_original_ == track && extra_choice == StockTrack) return true;
        const int previous = std::exchange(extra_original_, track);
        const int previous_custom = std::exchange(extra_choice, StockTrack);
        if (Save()) return true;
        extra_original_ = previous;
        extra_choice = previous_custom;
        return false;
    }

private:
    static bool ValidExtraOriginal(int track) {
        return track >= FirstExtraOriginal && track <= LastExtraOriginal;
    }

    void Restore() {
        std::error_code error;
        if (fs::file_size(assignments_, error) > 128 * 1024 || error) return;
        std::ifstream file(assignments_, std::ios::binary);
        if (!file) return;
        const auto data = nlohmann::json::parse(file, nullptr, false);
        const auto* custom = &data;
        if (data.is_object()) {
            const auto version = data.find("version");
            const auto selections = data.find("custom");
            if (version == data.end() || *version != 1 || selections == data.end() ||
                !selections->is_array() || selections->size() != LegacySlotCount) return;
            custom = &*selections;
            const auto original = data.find("extra_original");
            if (original != data.end() && original->is_number_integer() &&
                *original >= FirstExtraOriginal && *original <= LastExtraOriginal)
                extra_original_ = original->get<int>();
            // Keep the existing version and field lengths so previous launchers
            // can still read all of their slots from this file.
            const auto additional = data.find("additional");
            if (additional != data.end() && additional->is_array() &&
                additional->size() == AdditionalSlotCount)
                RestoreSlots(*additional, LegacySlotCount);
        } else if (!data.is_array() || data.size() != StockSlotCount) {
            return;
        }
        RestoreSlots(*custom, 0);
    }

    void RestoreSlots(const nlohmann::json& choices, size_t start) {
        for (size_t slot = 0; slot < choices.size(); ++slot) {
            const auto* name = choices[slot].get_ptr<const std::string*>();
            if (!name) continue;
            const auto found = std::ranges::find(tracks_, *name, &Track::filename);
            if (found != tracks_.end())
                selected_[start + slot] = int(found - tracks_.begin());
        }
    }

    bool Save() const {
        auto custom = nlohmann::json::array();
        auto additional = nlohmann::json::array();
        for (int slot = 0; slot < SlotCount; ++slot) {
            auto& choices = slot < LegacySlotCount ? custom : additional;
            const int track = selected_[slot];
            if (track == StockTrack) choices.push_back(nullptr);
            else choices.push_back(tracks_[track].filename);
        }
        const nlohmann::json data{{"version", 1}, {"custom", std::move(custom)},
                                  {"additional", std::move(additional)},
                                  {"extra_original", extra_original_}};
        std::error_code error;
        fs::create_directories(assignments_.parent_path(), error);
        if (error) return false;
        auto temporary = assignments_;
        temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file << data.dump() << '\n';
        file.close();
        if (file && MoveFileExW(temporary.c_str(), assignments_.c_str(), MOVEFILE_REPLACE_EXISTING))
            return true;
        fs::remove(temporary, error);
        return false;
    }

    std::vector<Track> tracks_;
    std::array<int, SlotCount> selected_{};
    int extra_original_{StockTrack};
    fs::path assignments_;
    mutable std::mutex gate_;
};
}
