// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace JStarsShaderCache {

inline bool WriteComplete(std::ostream& file, std::span<const std::byte> data) {
    file.write(reinterpret_cast<const char*>(data.data()), data.size());
    file.flush();
    return static_cast<bool>(file);
}

// Shader blobs are optional acceleration data. Preserve complete cached blobs
// and never expose a partial replacement when a storage operation fails.
inline bool Store(const std::filesystem::path& path, std::span<const std::byte> data) {
    auto temporary = path;
#ifdef _WIN32
    temporary += "." + std::to_string(_getpid()) + ".tmp";
#else
    temporary += "." + std::to_string(getpid()) + ".tmp";
#endif
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        return false;
    }

    const bool written = WriteComplete(file, data);
    file.close();
    std::error_code error;
    if (written && file) {
        std::filesystem::rename(temporary, path, error);
        if (!error) {
            return true;
        }
    }
    std::filesystem::remove(temporary, error);
    return false;
}

} // namespace JStarsShaderCache
