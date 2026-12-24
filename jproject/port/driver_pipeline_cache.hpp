// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include "common/elf_info.h"
#include "common/path_util.h"
#include "video_core/renderer_vulkan/vk_instance.h"

namespace JStarsDriverCache {
inline constexpr std::size_t HeaderSize = 32;
inline constexpr std::size_t MaxBytes = 64 * 1024 * 1024;

inline std::filesystem::path Directory() {
    using namespace Common::FS;
    return GetUserPath(PathType::CacheDir) / Common::ElfInfo::Instance().GameSerial();
}

inline std::filesystem::path Path(const Vulkan::Instance& instance) {
    // The driver build number alone may match across two GPUs. Keep compatible
    // snapshots for both when a user switches between integrated and discrete GPUs.
    constexpr char hex[] = "0123456789abcdef";
    std::string uuid;
    for (std::uint8_t byte : instance.GetPipelineCacheUUID()) {
        uuid.push_back(hex[byte >> 4]);
        uuid.push_back(hex[byte & 15]);
    }
    return Directory() / ("vulkan-driver-" + std::to_string(instance.GetDriverVersion()) +
                          "-" + std::to_string(instance.GetVendorID()) +
                          "-" + std::to_string(instance.GetDeviceID()) + "-" + uuid + ".bin");
}

inline bool Compatible(std::span<const std::uint8_t> bytes, const Vulkan::Instance& instance) {
    if (bytes.size() <= HeaderSize || bytes.size() > MaxBytes)
        return false;
    const auto le32 = [&](std::size_t offset) {
        return std::uint32_t(bytes[offset]) | (std::uint32_t(bytes[offset + 1]) << 8) |
               (std::uint32_t(bytes[offset + 2]) << 16) | (std::uint32_t(bytes[offset + 3]) << 24);
    };
    const auto uuid = instance.GetPipelineCacheUUID();
    return le32(0) == HeaderSize && le32(4) == VK_PIPELINE_CACHE_HEADER_VERSION_ONE &&
           le32(8) == instance.GetVendorID() && le32(12) == instance.GetDeviceID() &&
           std::equal(uuid.begin(), uuid.end(), bytes.begin() + 16);
}

// A footer detects incomplete writes or damage before opaque bytes reach a driver.
inline std::uint64_t Checksum(std::span<const std::uint8_t> bytes) {
    std::uint64_t checksum = 14695981039346656037ull;
    for (auto byte : bytes) {
        checksum ^= byte;
        checksum *= 1099511628211ull;
    }
    return checksum;
}

inline std::vector<std::uint8_t> Read(const std::filesystem::path& path,
                                      const Vulkan::Instance& instance) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size <= std::streamoff(HeaderSize + sizeof(std::uint64_t)) ||
        size > std::streamoff(MaxBytes + sizeof(std::uint64_t)))
        return {};
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size) - sizeof(std::uint64_t));
    std::uint64_t checksum{};
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) ||
        !file.read(reinterpret_cast<char*>(&checksum), sizeof(checksum)) ||
        !Compatible(bytes, instance) || checksum != Checksum(bytes))
        return {};
    return bytes;
}

inline std::vector<std::uint8_t> Read(const Vulkan::Instance& instance) {
    auto bytes = Read(Path(instance), instance);
    if (bytes.empty()) {
        // Earlier releases stored one file per driver build. Its Vulkan header
        // and checksum still have to pass the same compatibility checks.
        bytes = Read(Directory() / ("vulkan-driver-" + std::to_string(instance.GetDriverVersion()) +
                                    ".bin"), instance);
    }
    return bytes;
}

inline vk::ResultValue<vk::UniquePipelineCache> Create(const Vulkan::Instance& instance,
                                                       bool enabled) {
    const auto bytes = enabled ? Read(instance) : std::vector<std::uint8_t>{};
    const auto device = instance.GetDevice();
    if (!bytes.empty()) {
        const vk::PipelineCacheCreateInfo info{.initialDataSize = bytes.size(),
                                               .pInitialData = bytes.data()};
        auto result = device.createPipelineCacheUnique(info);
        if (result.result == vk::Result::eSuccess) {
            std::fprintf(stderr, "JSTARS_VULKAN_DRIVER_CACHE loaded_bytes=%zu\n", bytes.size());
            return result;
        }
    }
    std::fprintf(stderr, "JSTARS_VULKAN_DRIVER_CACHE loaded_bytes=0\n");
    return device.createPipelineCacheUnique({});
}

inline bool AlreadyStored(const std::filesystem::path& path, std::span<const std::uint8_t> bytes,
                          std::uint64_t checksum) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (file.tellg() != static_cast<std::streamoff>(bytes.size() + sizeof(checksum)))
        return false;
    file.seekg(static_cast<std::streamoff>(bytes.size()));
    std::uint64_t previous{};
    if (!file.read(reinterpret_cast<char*>(&previous), sizeof(previous)) || previous != checksum)
        return false;
    // A matching footer alone cannot detect damage to the stored payload.
    file.seekg(0);
    std::array<std::uint8_t, 16384> buffer;
    while (!bytes.empty()) {
        const auto size = std::min(buffer.size(), bytes.size());
        if (!file.read(reinterpret_cast<char*>(buffer.data()), size) ||
            !std::equal(buffer.begin(), buffer.begin() + size, bytes.begin()))
            return false;
        bytes = bytes.subspan(size);
    }
    return true;
}

inline void Save(const Vulkan::Instance& instance, vk::PipelineCache cache) {
    const auto device = instance.GetDevice();
    std::size_t size{};
    if (device.getPipelineCacheData(cache, &size, nullptr) != vk::Result::eSuccess ||
        size <= HeaderSize || size > MaxBytes)
        return;
    std::vector<std::uint8_t> bytes(size);
    // A pending pipeline creation can grow the store between the two queries.
    // Keep the existing file if this snapshot is incomplete.
    if (device.getPipelineCacheData(cache, &size, bytes.data()) != vk::Result::eSuccess ||
        size > bytes.size())
        return;
    bytes.resize(size);
    if (!Compatible(bytes, instance))
        return;
    const auto path = Path(instance);
    const auto checksum = Checksum(bytes);
    if (AlreadyStored(path, bytes, checksum))
        return;
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error)
        return;
    auto temporary = path;
#ifdef _WIN32
    temporary += "." + std::to_string(_getpid()) + ".tmp";
#else
    temporary += "." + std::to_string(getpid()) + ".tmp";
#endif
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    file.write(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
    file.close();
    if (file) {
        std::filesystem::rename(temporary, path, error);
        if (!error) {
            std::fprintf(stderr, "JSTARS_VULKAN_DRIVER_CACHE saved_bytes=%zu\n", bytes.size());
            return;
        }
    }
    std::filesystem::remove(temporary, error);
}
}
