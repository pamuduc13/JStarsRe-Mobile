// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <utility>
#include <windows.h>
#include <nlohmann/json.hpp>

namespace JStarsBattleControls {
inline constexpr std::array<uint32_t, 14> DefaultButtons{
    0x8000, 0x1000, 0x2000, 0x4000, 0x800, 0x400, 0x100, 0x200,
    0x2, 0x4, 0x80, 0x20, 0x10, 0x40,
};
inline constexpr std::array<const char16_t*, DefaultButtons.size()> ActionNames{
    u"Weak Attack", u"Strong Attack", u"Special Attack", u"Jump", u"Guard",
    u"Lock-On", u"Assist", u"Run", u"Taunt", u"Victory Burst / Ultimate Attack",
    u"Tag (Left)", u"Tag (Right)", u"Tag Attack 1", u"Tag Attack 2",
};
inline constexpr uint32_t ActionButtons = 0xfff6;
inline constexpr uint32_t BindableButtons = ActionButtons | 0x8 | 0x100000;
inline constexpr wchar_t FileName[] = L"battle-controls.json";

constexpr bool IsBindable(uint32_t bit) {
    return std::has_single_bit(bit) && (bit & BindableButtons) != 0;
}

struct Profile {
    std::array<uint32_t, DefaultButtons.size()> buttons = DefaultButtons;
    int vertical_speed = 5;
    int horizontal_speed = 5;
    bool auto_lock = false;
    bool operator==(const Profile&) const = default;
};

constexpr uint32_t Remap(uint32_t physical, const Profile& profile) {
    uint32_t result = physical & ~ActionButtons;
    for (size_t action = 0; action < DefaultButtons.size(); ++action) {
        if ((physical & profile.buttons[action]) != 0) result |= DefaultButtons[action];
    }
    return result;
}

inline bool ValidSpeed(int speed) { return speed >= 1 && speed <= 9; }
using Profiles = std::array<Profile, 4>;

class Store {
public:
    void Open(std::filesystem::path file, bool legacy_auto_lock = false) {
        std::lock_guard lock(write_mutex_);
        file_ = std::move(file);
        defaults_ = {};
        defaults_[0].auto_lock = legacy_auto_lock;
        auto loaded = Read().value_or(defaults_);
        std::unique_lock snapshot(snapshot_mutex_);
        profiles_ = std::move(loaded);
    }

    Profile Get(int player) {
        if (static_cast<unsigned>(player) >= profiles_.size()) return {};
        std::shared_lock lock(snapshot_mutex_);
        return profiles_[player];
    }

    bool Set(int player, const Profile& profile) {
        if (static_cast<unsigned>(player) >= profiles_.size() ||
            !ValidSpeed(profile.vertical_speed) || !ValidSpeed(profile.horizontal_speed)) {
            return false;
        }
        for (const auto bit : profile.buttons) if (!IsBindable(bit)) return false;

        std::lock_guard lock(write_mutex_);
        if (file_.empty()) return false;
        std::error_code error;
        std::filesystem::create_directories(file_.parent_path(), error);
        if (error) return false;
        // Offline and online launcher sessions share the file. Serialize the
        // read-modify-replace across processes, then publish the new snapshot.
        auto lock_file = file_;
        lock_file += L".lock";
        WriteLock writer(lock_file);
        if (!writer.held) return false;
        auto saved = Read();
        if (!saved) return false;
        (*saved)[player] = profile;
        if (!Write(*saved)) return false;
        std::unique_lock snapshot(snapshot_mutex_);
        profiles_ = *saved;
        return true;
    }

private:
    using Json = nlohmann::json;
    struct WriteLock {
        OVERLAPPED range{};
        HANDLE handle;
        bool held;
        explicit WriteLock(const std::filesystem::path& file)
            : handle(CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                                 FILE_ATTRIBUTE_NORMAL, nullptr)),
              held(handle != INVALID_HANDLE_VALUE &&
                   LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
                              0, 1, 0, &range)) {}
        ~WriteLock() {
            if (held) UnlockFileEx(handle, 0, 1, 0, &range);
            if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        }
    };

    std::optional<Profiles> Read() const {
        std::error_code error;
        const bool exists = std::filesystem::exists(file_, error);
        if (error) return std::nullopt;
        if (!exists) return defaults_;
        if (std::filesystem::file_size(file_, error) > 16384 || error) return std::nullopt;
        std::ifstream file(file_, std::ios::binary);
        const auto data = Json::parse(file, nullptr, false);
        if (!data.is_object() || !data.contains("version") || data["version"] != 1 ||
            !data.contains("players") || !data["players"].is_array()) return std::nullopt;

        Profiles profiles{};
        const auto& players = data["players"];
        for (size_t i = 0; i < profiles.size() && i < players.size(); ++i) {
            const auto& entry = players[i];
            if (!entry.is_object()) continue;
            auto& profile = profiles[i];
            if (entry.contains("buttons") && entry["buttons"].is_array()) {
                const auto& buttons = entry["buttons"];
                for (size_t j = 0; j < profile.buttons.size() && j < buttons.size(); ++j) {
                    const auto* bit = buttons[j].get_ptr<const Json::number_unsigned_t*>();
                    if (bit && *bit <= BindableButtons && IsBindable(uint32_t(*bit)))
                        profile.buttons[j] = uint32_t(*bit);
                }
            }
            const auto read_speed = [&](const char* key) {
                if (!entry.contains(key) || !entry[key].is_number_integer() ||
                    entry[key] < 1 || entry[key] > 9) return 5;
                return entry[key].get<int>();
            };
            profile.vertical_speed = read_speed("vertical_speed");
            profile.horizontal_speed = read_speed("horizontal_speed");
            if (entry.contains("auto_lock") && entry["auto_lock"].is_boolean())
                profile.auto_lock = entry["auto_lock"].get<bool>();
        }
        return profiles;
    }

    bool Write(const Profiles& profiles) const {
        auto players = Json::array();
        for (const auto& profile : profiles)
            players.push_back({{"buttons", profile.buttons},
                               {"vertical_speed", profile.vertical_speed},
                               {"horizontal_speed", profile.horizontal_speed},
                               {"auto_lock", profile.auto_lock}});
        auto temporary = file_;
        temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        output << Json{{"version", 1}, {"players", std::move(players)}}.dump(2) << '\n';
        output.close();
        if (output && MoveFileExW(temporary.c_str(), file_.c_str(),
                                  MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        std::error_code error;
        std::filesystem::remove(temporary, error);
        return false;
    }

    std::mutex write_mutex_;
    std::shared_mutex snapshot_mutex_;
    std::filesystem::path file_;
    Profiles defaults_{};
    Profiles profiles_{};
};

inline Store settings;
inline Profile Get(int player) { return settings.Get(player); }
inline bool Set(int player, const Profile& profile) { return settings.Set(player, profile); }

inline void Configure(const std::filesystem::path& user_directory, bool legacy_auto_lock) {
    auto file = user_directory / FileName;
    const auto size = GetEnvironmentVariableW(L"JSTARS_BATTLE_CONTROLS", nullptr, 0);
    if (size > 1 && size <= 32768) {
        std::wstring value(size, L'\0');
        const auto length = GetEnvironmentVariableW(L"JSTARS_BATTLE_CONTROLS", value.data(), size);
        if (length > 0 && length < size) {
            value.resize(length);
            std::filesystem::path shared(value);
            if (shared.is_absolute() && shared.filename() == FileName) file = std::move(shared);
        }
    }
    settings.Open(std::move(file), legacy_auto_lock);
}
}  // namespace JStarsBattleControls
