// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "title_gate.hpp"
#include "common/stb.h"
#include "replus_color_palette_heading.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace JStarsColorPalette {

using PaletteBytes = std::vector<unsigned char>;
struct PanelArt {
    PaletteBytes panel;
    PaletteBytes arrow;
};
inline PanelArt art;

namespace Art {
using Bytes = std::span<const unsigned char>;
inline uint32_t Word(Bytes bytes, size_t offset, bool big_endian) {
    JStars::check(offset <= bytes.size() && bytes.size() - offset >= 4,
                  "Truncated palette packet field");
    uint32_t value{};
    for (size_t i = 0; i < 4; ++i)
        value |= uint32_t(bytes[offset + i]) << (8 * (big_endian ? 3 - i : i));
    return value;
}

inline PaletteBytes Decode(Bytes chunk) {
    constexpr size_t max_bytes = 15360;
    const auto size = Word(chunk, 4, true);
    const auto packed = Word(chunk, 8, true);
    JStars::check(size > 0 && size <= max_bytes && packed == chunk.size() && packed >= 16,
                  "Invalid palette packet bounds");
    PaletteBytes result;
    result.reserve(size);
    if (!std::memcmp(chunk.data(), "$CLH", 4)) {
        JStars::check(chunk.size() >= 32 && !std::memcmp(chunk.data() + 16, "$CH0", 4),
                      "Invalid palette Huffman wrapper");
        const auto decoded = Decode(chunk.subspan(16));
        JStars::check(decoded.size() >= 16 && !std::memcmp(decoded.data(), "$CL0", 4),
                      "Invalid palette LZ wrapper");
        result = Decode(decoded);
    } else if (!std::memcmp(chunk.data(), "$CL0", 4)) {
        size_t read = 16;
        while (read < packed) {
            const auto flag = chunk[read++];
            const size_t count = flag & 1 ? (flag >> 1) & 31 : flag >> 1;
            JStars::check(count && count <= size - result.size(), "Palette LZ output overflow");
            if (flag & 1) {
                JStars::check(read < packed, "Truncated palette LZ reference");
                const size_t distance = ((flag >> 6) << 8) | chunk[read++];
                JStars::check(distance && distance <= result.size(), "Invalid palette LZ distance");
                for (size_t i = 0; i < count; ++i)
                    result.push_back(result[result.size() - distance]);
            } else {
                JStars::check(count <= packed - read, "Truncated palette LZ literal");
                result.insert(result.end(), chunk.begin() + read, chunk.begin() + read + count);
                read += count;
            }
        }
    } else if (!std::memcmp(chunk.data(), "$CH0", 4)) {
        struct Node { int edges[2]{-1, -1}; int value{-1}; };
        std::vector<Node> tree(1);
        const auto symbols = Word(chunk, 12, true);
        JStars::check(symbols && symbols <= 256 && 16 + 4 * symbols <= packed, "Invalid palette tree size");
        for (unsigned i = 0; i < symbols; ++i) {
            const uint32_t entry = Word(chunk, 16 + i * 4, false);
            const auto code = entry & 0x7ffff;
            const auto length = (entry >> 19) & 31;
            JStars::check(length && length <= 19 && code < (1u << length), "Invalid palette tree code");
            size_t node = 0;
            for (unsigned bit = length; bit > 0; --bit) {
                JStars::check(tree[node].value < 0, "Overlapping palette tree code");
                const auto edge = (code >> (bit - 1)) & 1;
                int next = tree[node].edges[edge];
                if (next < 0) {
                    next = int(tree.size());
                    tree[node].edges[edge] = next;
                    tree.emplace_back();
                }
                node = size_t(next);
            }
            JStars::check(tree[node].value < 0 && tree[node].edges[0] < 0 && tree[node].edges[1] < 0,
                          "Duplicate palette tree code");
            tree[node].value = entry >> 24;
        }
        size_t cursor = (16 + symbols * 4) * 8;
        while (result.size() < size) {
            int node = 0;
            while (tree[node].value < 0) {
                JStars::check(cursor < chunk.size() * 8, "Truncated palette Huffman stream");
                const auto edge = (chunk[cursor / 8] >> (7 - cursor % 8)) & 1;
                ++cursor;
                node = tree[node].edges[edge];
                JStars::check(node >= 0, "Unknown palette Huffman code");
            }
            result.push_back(static_cast<unsigned char>(tree[node].value));
        }
    } else {
        throw std::runtime_error("Unsupported palette packet");
    }
    JStars::check(result.size() == size, "Palette packet output size mismatch");
    return result;
}

inline PaletteBytes ReadLocalSprites(const std::filesystem::path& game) {
    // Verified CUSA01593 01.02 Skill sprites in progress_scene_character_select_US_v.pak.
    // The four contiguous chunks cover the frame and arrow, with no archive writes.
    constexpr uint64_t offset = 67973757;
    constexpr std::array<size_t, 4> sizes{3365, 1945, 645, 1785};
    constexpr std::array<unsigned char, 32> expected{
        0xfa, 0xd2, 0x34, 0xcd, 0x9f, 0x07, 0x4e, 0x0f, 0x8b, 0xe0, 0xb8, 0xdd, 0xab, 0x2f, 0xca, 0x03,
        0x39, 0xfb, 0x3b, 0xca, 0x48, 0x7c, 0x9a, 0xb4, 0xf9, 0x0f, 0x8b, 0x9b, 0xa1, 0xab, 0x7f, 0xe2,
    };
    std::ifstream archive(game / "data/PS4/partition_op_progress_ps4.cpk", std::ios::binary);
    std::array<unsigned char, 7740> packed{};
    archive.seekg(offset);
    JStars::check(bool(archive.read(reinterpret_cast<char*>(packed.data()), packed.size())),
                  "Cannot read local Skill sprites");
    decltype(packed)::value_type digest[32]{};
    JStars::check(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, packed.data(), ULONG(packed.size()),
                           digest, ULONG(sizeof(digest))) >= 0 &&
                  std::memcmp(digest, expected.data(), sizeof(digest)) == 0,
                  "Local Skill sprites differ from CUSA01593 01.02");
    PaletteBytes decoded;
    decoded.reserve(sizes.size() * 15360);
    size_t at = 0;
    for (const auto size : sizes) {
        const auto chunk = Decode(Bytes(packed).subspan(at, size));
        JStars::check(chunk.size() == 15360, "Unexpected Skill chunk size");
        decoded.insert(decoded.end(), chunk.begin(), chunk.end());
        at += size;
    }
    return decoded;
}

inline PaletteBytes DecodeSprite(Bytes data, size_t start, int width, int height) {
    const auto spread = [](int coordinate) {
        return (coordinate & 1) | ((coordinate & 2) << 1) | ((coordinate & 4) << 2);
    };
    const auto rgb565 = [](uint16_t v) {
        const int r = v >> 11, g = (v >> 5) & 63, b = v & 31;
        return std::array{(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)};
    };
    PaletteBytes image(size_t(width) * height * 4);
    const int tile_columns = ((width + 3) / 4 + 7) / 8;
    for (int y = 0; y < (height + 3) / 4; ++y) {
        for (int x = 0; x < (width + 3) / 4; ++x) {
            const size_t block = (y / 8 * tile_columns + x / 8) * 64 + spread(x) + 2 * spread(y);
            const size_t offset = start + block * 16;
            JStars::check(offset <= data.size() && data.size() - offset >= 16, "Truncated Skill sprite");
            const auto pixel = data.subspan(offset, 16);
            const int first = pixel[0], second = pixel[1];
            std::array<int, 8> alpha{first, second};
            if (first > second) {
                for (int i = 1; i < 7; ++i) alpha[i + 1] = ((7 - i) * first + i * second) / 7;
            } else {
                for (int i = 1; i < 5; ++i) alpha[i + 1] = ((5 - i) * first + i * second) / 5;
                alpha[7] = 255;
            }
            uint64_t masks = 0;
            for (int i = 0; i < 6; ++i) masks |= uint64_t(pixel[2 + i]) << (8 * i);
            const auto c0 = rgb565(uint16_t(pixel[8]) | uint16_t(pixel[9]) << 8);
            const auto c1 = rgb565(uint16_t(pixel[10]) | uint16_t(pixel[11]) << 8);
            const auto selectors = Word(pixel, 12, false);
            for (int i = 0; i < 16; ++i) {
                const int px = x * 4 + i % 4, py = y * 4 + i / 4;
                if (px >= width || py >= height) continue;
                const auto idx = size_t(py * width + px) * 4;
                const int color = (selectors >> (i * 2)) & 3;
                for (int c = 0; c < 3; ++c) {
                    constexpr int weights[]{3, 0, 2, 1};
                    image[idx + c] = static_cast<unsigned char>(
                        (weights[color] * c0[c] + (3 - weights[color]) * c1[c]) / 3);
                }
                image[idx + 3] = static_cast<unsigned char>(alpha[(masks >> (3 * i)) & 7]);
            }
        }
    }
    return image;
}

inline PaletteBytes Png(const PaletteBytes& pixels, int width, int height) {
    PaletteBytes encoded;
    const auto append = [](void* context, void* data, int size) {
        auto& output = *static_cast<PaletteBytes*>(context);
        const auto* bytes = static_cast<const unsigned char*>(data);
        output.insert(output.end(), bytes, bytes + size);
    };
    JStars::check(stbi_write_png_to_func(append, &encoded, width, height, 4, pixels.data(), width * 4) != 0,
                  "Cannot encode palette graphics");
    return encoded;
}

inline PanelArt Load(const std::filesystem::path& game) {
    constexpr int width = 290, height = 240, band = 64, stride = 4 * width;
    const auto data = ReadLocalSprites(game);
    const auto top = DecodeSprite(data, 9216, width, band);
    const auto middle = DecodeSprite(data, 29696, width, band);
    PaletteBytes panel(size_t(stride) * height);
    for (int y = 0; y < height; ++y) {
        const auto* row = y < band ? top.data() + y * stride :
            y < height - band ? middle.data() + 32 * stride : top.data() + (height - 1 - y) * stride;
        std::memcpy(panel.data() + y * stride, row, stride);
    }
    int title_width{}, title_height{}, channels{};
    const auto* title = stbi_load_from_memory(TitlePng.data(), int(TitlePng.size()), &title_width,
                                              &title_height, &channels, 4);
    if (title && title_width > 0 && title_width <= width && title_height > 0 && title_height <= 55) {
        for (int y = 0; y < title_height; ++y) {
            for (int x = 0; x < title_width; ++x) {
                const auto* src = title + (y * title_width + x) * 4;
                auto* dst = panel.data() + (55 + y) * stride + ((width - title_width) / 2 + x) * 4;
                const unsigned alpha = src[3];
                const unsigned blended = alpha * 255 + dst[3] * (255 - alpha);
                if (!blended) continue;
                for (int c = 0; c < 3; ++c)
                    dst[c] = static_cast<unsigned char>(
                        (src[c] * alpha * 255 + dst[c] * dst[3] * (255 - alpha) + blended / 2) / blended);
                dst[3] = static_cast<unsigned char>((blended + 127) / 255);
            }
        }
    }
    stbi_image_free(const_cast<unsigned char*>(title));
    return {Png(panel, width, height), Png(DecodeSprite(data, 50176, 18, 21), 18, 21)};
}
}  // namespace Art

}  // namespace JStarsColorPalette
