// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "title_gate.hpp"
#include "common/path_util.h"
#include <cstdlib>
#include <filesystem>
#include <string_view>

namespace JStarsRecompLauncher {

inline std::filesystem::path Configure(const std::filesystem::path& user) {
#ifdef _WIN32
    const auto* managed = _wgetenv(L"JRE_RECOMPLAUNCHER_CHILD");
    if (!managed || std::wstring_view(managed) != L"1") return {};
    const auto* value = _wgetenv(L"RECOMPLAUNCHER_DATA");
    const std::filesystem::path data(value ? value : L"");
    const auto profile = user.parent_path();
    const auto session = profile.parent_path();
    const auto rules = session.filename();
    const auto profiles = session.parent_path();
    JStars::check(data.is_absolute() && std::filesystem::is_directory(data) &&
                  profile.filename() == L"profile" && profiles.filename() == L"profiles" &&
                  (rules == L"offline" || rules == L"replus-offline" || rules == L"relite-offline") &&
                  std::filesystem::equivalent(profiles.parent_path(), data),
                  "RecompLauncher requires an isolated profile in its data directory");
    const auto cache = data / "cache" / "profiles" / rules;
    using Common::FS::PathType;
    const auto map = [](PathType type, const std::filesystem::path& target) {
        std::filesystem::create_directories(target);
        Common::FS::SetUserPath(type, target);
    };
    map(PathType::CacheDir, cache / "pipeline");
    map(PathType::ShaderDir, cache / "shaders");
    map(PathType::LogDir, data / "logs");
    return data;
#else
    (void)user;
    return {};
#endif
}

}
