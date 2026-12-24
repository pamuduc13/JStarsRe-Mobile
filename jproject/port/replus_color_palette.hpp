#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
#include "mods.hpp"
#include "replus_color_palette_models.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>

namespace JStarsColorPalette {

inline constexpr int Bobobo = 35;

inline constexpr auto FindModel(int character) {
    return std::ranges::find(ModelPalettes, character, &ModelPalette::id);
}

inline constexpr int Count(int character) {
    if (FindModel(character) == ModelPalettes.end()) return 0;
    return character == Bobobo ? 2 : 1;
}

inline constexpr SwatchSet Swatches(int character, int preset) {
    const auto model = FindModel(character);
    if (model == ModelPalettes.end() || (preset != 0 && !(character == Bobobo && preset == 1)))
        return {};
    auto colors = model->colors;
    // Representative shirt color after decoding the alternate's BC1 texture.
    if (preset == 1) colors[1] = 0x682018ff;
    return colors;
}

// Apply the reference exposure to the swatch only, in linear sRGB.
// A one-stop exposure sets the linear white point to 0.5.
inline uint32_t DisplaySwatch(uint32_t rgba) {
    static const auto exposed = [] {
        constexpr double black_level = 0.015;
        constexpr double white_level = 0.5;
        std::array<uint32_t, 256> channels{};
        for (size_t value = 0; value < channels.size(); ++value) {
            const double srgb = double(value) / 255.0;
            const double linear = srgb <= 0.04045 ? srgb / 12.92 :
                                                  std::pow((srgb + 0.055) / 1.055, 2.4);
            const double adjusted = std::clamp((linear - black_level) /
                                               (white_level - black_level), 0.0, 1.0);
            const double encoded = adjusted <= 0.0031308 ? 12.92 * adjusted :
                                          1.055 * std::pow(adjusted, 1.0 / 2.4) - 0.055;
            channels[value] = uint32_t(std::lround(encoded * 255.0));
        }
        return channels;
    }();
    return (exposed[rgba >> 24] << 24) | (exposed[(rgba >> 16) & 255] << 16) |
           (exposed[(rgba >> 8) & 255] << 8) | (rgba & 255);
}

inline bool enabled{};
inline std::filesystem::path save_file;
inline std::mutex save_gate;
inline std::atomic<int> bobobo_preset{};

inline void BindSave(const std::filesystem::path& title_save) {
    std::lock_guard lock(save_gate);
    // Keep the extension alongside the title slots. The console save manager
    // enumerates directories, and the native SYSTEM-DATA payload is fixed-size.
    save_file = title_save.empty() ? std::filesystem::path{} : title_save / "jre-color-palettes.json";
    bobobo_preset = 0;
    try {
        if (save_file.empty() || !std::filesystem::is_regular_file(save_file) ||
            std::filesystem::file_size(save_file) > 4096) return;
        const auto doc = JStarsMods::ReadJson(save_file);
        if (!doc.is_object() || !doc.contains("schema") || doc.at("schema") != 1 ||
            !doc.contains("characters") || !doc.at("characters").is_object()) return;
        const auto& entries = doc.at("characters");
        const auto value = entries.find("035");
        if (value == entries.end() || !value->is_number_integer() || *value < 0 ||
            *value >= Count(Bobobo)) return;
        bobobo_preset = value->get<int>();
    } catch (const std::exception&) {
        std::fputs("JSTARS_COLOR_PALETTE save-load-failed\n", stderr);
    }
}

inline int Selected(int character) {
    return character == Bobobo ? bobobo_preset.load(std::memory_order_relaxed) : 0;
}

inline bool Confirm(int character, int preset) {
    if (unsigned(preset) >= unsigned(Count(character))) return false;
    if (character != Bobobo) return true;
    std::lock_guard lock(save_gate);
    if (save_file.empty()) return false;
    if (preset == bobobo_preset) return true;

    std::filesystem::path pending;
    try {
        const JStarsMods::Json doc{{"schema", 1}, {"characters", {{"035", preset}}}};
        const auto text = doc.dump();
        std::filesystem::create_directories(save_file.parent_path());
        pending = save_file;
        pending += L".tmp." + std::to_wstring(GetCurrentProcessId());
        HANDLE file = CreateFileW(pending.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("open palette save");
        DWORD size{};
        const bool wrote = WriteFile(file, text.data(), DWORD(text.size()), &size, nullptr) &&
                           size == text.size() && FlushFileBuffers(file);
        const bool closed = CloseHandle(file) != 0;
        if (!wrote || !closed ||
            !MoveFileExW(pending.c_str(), save_file.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("commit palette save");
        bobobo_preset = preset;
        return true;
    } catch (const std::exception&) {
        if (!pending.empty()) DeleteFileW(pending.c_str());
        std::fputs("JSTARS_COLOR_PALETTE save-write-failed\n", stderr);
        return false;
    }
}

} // namespace JStarsColorPalette
