// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "online_palette.hpp"
#include "replus_motion_probe.hpp"
#include "training_hooks.hpp"

#include <algorithm>

namespace JStarsColorPaletteRender {

inline constexpr size_t BodyAtlasOffset = 0x1000;
inline constexpr size_t BodyAtlasSize = 0x2b400;
inline constexpr uint64_t StockBodyAtlasHash = 0xce210dab4fc1fe4e;
inline constexpr uint64_t BodyTextureHeaderHash = 0x0470cc87a353b264;
inline constexpr double RimLuminance = 0.2126 * 0.01 + 0.7152 * 0.03 + 0.0722 * 0.09;
inline constexpr std::array<float, 3> BlueRim{0.01f, 0.03f, 0.09f};
inline constexpr std::array<float, 3> RedRim{float(RimLuminance), float(RimLuminance), float(RimLuminance)};

struct ModelPacket {
    uint32_t packed_size, size, model_offset;
    uint64_t packed_hash, plain_hash;
};

// Original CUSA01593 Bobobo model packets. The first is the material;
// the others are the chunks of the color texture whose texels change.
inline constexpr std::array<ModelPacket, 13> BoboboPackets{{
    {4964, 15360, 92160, 0xa8269935d4197efa, 0xc189d44e1f05e51e},
    {5837, 15360, 0, 0xfa04d9f36fe3d218, 0x77fc02bef8aa7f5a},
    {9510, 15360, 15360, 0x6374eb5173482299, 0x603adcf9cb510dde},
    {12096, 15360, 30720, 0xf0f44c6351742ee5, 0xd2832fb1f67c1e69},
    {9284, 15360, 46080, 0xd594a97d9e1ce060, 0xe3241206aaba3054},
    {9508, 15360, 61440, 0x1d6ae02049a0295b, 0xe87de0eb49235f7e},
    {9973, 15360, 76800, 0x0ef9995b79fde69a, 0xfc0d529a3c84b550},
    {10829, 15360, 92160, 0x48e8781f7803463a, 0xc444a8af64bc661f},
    {10929, 15360, 107520, 0x52c1369b678dc79f, 0xa7745dd163c73e69},
    {10938, 15360, 122880, 0x92b98b68bb5301d3, 0xd5259a2c584c6479},
    {11582, 15360, 138240, 0xaced3d0eb28d540e, 0x5f8d75740bc37cec},
    {11744, 15360, 153600, 0x8de3857fcbb248c7, 0x7701467a14b88d52},
    {10162, 15360, 168960, 0x6dff97c3ac743db0, 0x61b231f686b67dc4},
}};

inline uint32_t BigEndian(const unsigned char* bytes) {
    return uint32_t(bytes[0]) << 24 | uint32_t(bytes[1]) << 16 |
           uint32_t(bytes[2]) << 8 | bytes[3];
}

inline uint64_t Hash(std::span<const unsigned char> bytes) {
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (auto byte : bytes) hash = (hash ^ byte) * 0x100000001b3ULL;
    return hash;
}

struct Rgb {
    int r, g, b;
};

inline uint16_t Encode565(Rgb color) {
    return uint16_t(((color.r * 31 + 127) / 255) << 11 |
                    ((color.g * 63 + 127) / 255) << 5 |
                    ((color.b * 31 + 127) / 255));
}

inline Rgb Decode565(uint16_t code) {
    return {(int(code >> 11) * 255 + 15) / 31,
            (int((code >> 5) & 63) * 255 + 31) / 63,
            (int(code & 31) * 255 + 15) / 31};
}

inline uint16_t WarmRed(int source_blue) {
    // Match the validated texture test. Its source blue midpoint is 139
    // and its target color is #682218 before BC1 quantization.
    const int red = (104 * source_blue + 69) / 139;
    const int green = (34 * source_blue + 69) / 139;
    const int blue = (24 * source_blue + 69) / 139;
    return Encode565({red, green, blue});
}

inline bool ShirtBlue(Rgb color) {
    return color.b >= 18 && 100 * color.b >= 135 * color.g &&
           100 * color.b >= 165 * color.r;
}

inline bool CoolShadow(Rgb color) {
    return color.b >= 8 && color.b <= 24 && 100 * color.b > 125 * color.r &&
           100 * color.b > 115 * color.g;
}

struct Bc1 {
    uint16_t a, b;
    uint32_t selectors;
};
static_assert(sizeof(Bc1) == 8);

inline void SetBc1Colors(Bc1& block, uint16_t a, uint16_t b) {
    if (a == block.a && b == block.b) return;

    // BC1 endpoint order controls its transparency mode. Preserve it and
    // remap indices when the new endpoints change the sort order.
    const bool four_colors = block.a > block.b;
    if (four_colors && a == b) {
        if (a < UINT16_MAX) ++a;
        else --b;
    }
    if ((a > b) != four_colors) {
        std::swap(a, b);
        uint32_t mask = 0x55555555;
        if (!four_colors) mask &= ~(block.selectors >> 1);
        block.selectors ^= mask;
    }
    block.a = a;
    block.b = b;
}

inline void Recolor(Bc1& block, bool (*eligible)(Rgb)) {
    const auto first = Decode565(block.a), second = Decode565(block.b);
    SetBc1Colors(block, eligible(first) ? WarmRed(first.b) : block.a,
                        eligible(second) ? WarmRed(second.b) : block.b);
}

inline uint16_t YusukeHairColor(uint16_t source) {
    const auto color = Decode565(source);
    const int brightness = (3 * color.r + 6 * color.g + color.b + 5) / 10;
    // Match shadow, midtone, and highlight samples from the base hair
    // atlas while preserving the awakened mesh's strand layout.
    constexpr std::array stops{51, 95, 149, 172};
    constexpr std::array<Rgb, 4> shades{{{24, 24, 16}, {32, 40, 41}, {41, 52, 57}, {49, 73, 82}}};
    const size_t upper = brightness <= stops[1] ? 1 : brightness <= stops[2] ? 2 : 3;
    const int range = stops[upper] - stops[upper - 1];
    const int mix = std::clamp(brightness - stops[upper - 1], 0, range);
    const auto blend = [&](int Rgb::*channel) {
        const int a = shades[upper - 1].*channel, b = shades[upper].*channel;
        return a + ((b - a) * mix + range / 2) / range;
    };
    return Encode565({blend(&Rgb::r), blend(&Rgb::g), blend(&Rgb::b)});
}

inline void RecolorYusukeHair(std::span<unsigned char> pixels) {
    for (size_t offset = 0; offset + sizeof(Bc1) <= pixels.size(); offset += sizeof(Bc1)) {
        Bc1 block;
        std::memcpy(&block, pixels.data() + offset, sizeof(block));
        if (!block.a && !block.b) continue;
        SetBc1Colors(block, YusukeHairColor(block.a), YusukeHairColor(block.b));
        std::memcpy(pixels.data() + offset, &block, sizeof(block));
    }
}

inline int Spread(int value) {
    return (value & 1) | ((value & 2) << 1) | ((value & 4) << 2);
}

inline size_t TiledBlock(int x, int y, int row) {
    return 8 * ((y / 8 * (row / 8) + x / 8) * 64 + Spread(x % 8) + 2 * Spread(y % 8));
}

inline uint16_t YusukeSkinColor(uint16_t source, bool face) {
    auto color = Decode565(source);
    // The awakened atlas also carries cool markings and very dark padding.
    // Match the sampled base complexion only on warm skin colors.
    if (color.r < color.g + 6 || color.g < color.b + 8) return source;
    const int brightness = (3 * color.r + 6 * color.g + color.b + 5) / 10;
    const int strength = std::clamp(brightness - 38, 0, 36);
    const int shade = std::clamp(123 - brightness, 0, 49);
    const auto correction = [&](int highlight, int shadow) {
        const int offset = highlight + ((shadow - highlight) * shade + 24) / 49;
        return (offset * strength + 18) / 36;
    };
    color.r = std::min(255, color.r + correction(face ? 36 : 35, face ? 54 : 51));
    color.g = std::min(255, color.g + correction(face ? 21 : 16, face ? 28 : 31));
    color.b = std::min(255, color.b + correction(face ? 15 : 8, face ? 23 : 22));
    return Encode565(color);
}

inline void RecolorYusukeSkin(std::span<unsigned char> pixels, bool face) {
    constexpr int atlas_size = 1024;
    constexpr int face_rows = 364;
    size_t mip = 0;
    for (int size = atlas_size; size > 0; size /= 2) {
        const int blocks = std::max(1, size / 4);
        const int row = std::max(8, blocks);
        const size_t mip_size = sizeof(Bc1) * row * row;
        if (mip + mip_size > pixels.size()) return;
        // The face shares its atlas with clothes and shoes below row 364.
        const int rows = face ? face_rows * size / (atlas_size * 4) : blocks;
        for (int y = 0; y < rows; ++y) {
            for (int x = 0; x < blocks; ++x) {
                auto* dest = pixels.data() + mip + TiledBlock(x, y, row);
                Bc1 block;
                std::memcpy(&block, dest, sizeof(block));
                SetBc1Colors(block, YusukeSkinColor(block.a, face), YusukeSkinColor(block.b, face));
                std::memcpy(dest, &block, sizeof(block));
            }
        }
        mip += mip_size;
    }
}

inline bool InShirt(int x, int y, int size) {
    return 1000 * y < 402 * size || (1000 * x < 247 * size && 1000 * y >= 410 * size);
}

inline void RecolorBodyAtlas(std::span<unsigned char> plain, size_t offset) {
    size_t mip = BodyAtlasOffset;
    for (int size = 512; size > 0; size /= 2) {
        const int blocks = std::max(1, size / 4);
        const int row = std::max(8, blocks);
        const size_t next = mip + 8 * row * row;
        if (next > offset && mip < offset + plain.size()) {
            for (int y = 0; y < blocks; ++y) {
                for (int x = 0; x < blocks; ++x) {
                    const bool cloth = InShirt(x * 4 + 2, y * 4 + 2, size);
                    if (!cloth && size >= 16) continue;
                    const size_t address = mip + TiledBlock(x, y, row);
                    if (address < offset || address + sizeof(Bc1) >
                        offset + plain.size()) continue;
                    auto* dest = plain.data() + address - offset;
                    Bc1 block;
                    std::memcpy(&block, dest, sizeof(block));
                    Recolor(block, &ShirtBlue);
                    Recolor(block, &CoolShadow);
                    std::memcpy(dest, &block, sizeof(block));
                }
            }
        }
        mip = next;
    }
}

inline void ApplyBobobo(std::span<unsigned char> plain, const ModelPacket& packet) {
    if (&packet == &BoboboPackets.front()) {
        constexpr size_t rim_offset = 0x16d10;
        std::memcpy(plain.data() + rim_offset - packet.model_offset, RedRim.data(), sizeof(RedRim));
        return;
    }

    RecolorBodyAtlas(plain, packet.model_offset);
}

inline bool CopyRedAtlas(std::span<unsigned char> target, std::span<const unsigned char> stock) {
    if (target.size() != BodyAtlasSize || stock.size() != BodyAtlasSize ||
        target.data() == stock.data() || Hash(stock) != StockBodyAtlasHash) return false;
    std::memcpy(target.data(), stock.data(), BodyAtlasSize);
    RecolorBodyAtlas(target, BodyAtlasOffset);
    return true;
}

inline bool IsBodyTextureHeader(const unsigned char* block) {
    return block && std::memcmp(block, "$TXR", 4) == 0 &&
           BigEndian(block + 4) == 0x10 && BigEndian(block + 8) == 0x60 &&
           Hash({block, 0x80}) == BodyTextureHeaderHash;
}

// Native TXR resources embed the GNM texture descriptor at +0x60.
using TextureDescriptor = std::array<uint64_t, 4>;
using TextureResource = std::array<unsigned char, 0x80>;
inline constexpr uint64_t TextureAddressMask = (uint64_t{1} << 38) - 1;
inline constexpr uintptr_t BodyTexturePool = 0x821420;
inline constexpr uintptr_t NativeTextureVtable = 0x7d72f0;
inline constexpr uint32_t BodyTextureName = 0x54e4192c;

inline uintptr_t TextureData(const TextureDescriptor& descriptor) {
    return (descriptor.front() & TextureAddressMask) << 8;
}

inline bool RelocateTexture(TextureDescriptor& descriptor, uintptr_t pixels) {
    if (!pixels || (pixels & 0xff) || (pixels >> 8) > TextureAddressMask) return false;
    descriptor.front() = (descriptor.front() & ~TextureAddressMask) | (pixels >> 8);
    return true;
}

template<class T> inline T TextureField(const void* texture, size_t offset) {
    T value{};
    std::memcpy(&value, static_cast<const unsigned char*>(texture) + offset, sizeof(value));
    return value;
}

inline uintptr_t guest_base{};
inline std::mutex atlas_gate;
inline std::atomic<const TextureResource*> alternate_body{};
inline bool (*retained_yusuke_model)(const void*){};

struct YusukeTexture {
    uint32_t donor_name;
    uint64_t donor_pixels;
    uint32_t awakened_name;
    uint32_t bytes;
    void (*edit)(std::span<unsigned char>){};
};
// The runtime reads these atlases from the installed game. Only their
// fingerprints and the sampled color corrections are part of the runtime.
inline constexpr std::array<YusukeTexture, 5> YusukeTextures{{
    {0x5bbcd462, 0x969c93baea2c8028, 0x5bbcd462, 0x2b400, &RecolorYusukeHair},
    {0xf8878668, 0x94e264b8c2d581d6, 0x2d5e1af4, 0xb400}, // Left eye
    {0xe893b03e, 0x9350eb1fa10821a5, 0x1d6a44ca, 0xb400}, // Right eye
    {0xf62f71d8, 0x8960335de2d81e44, 0xf62f71d8, 0xab400,
        +[](std::span<unsigned char> pixels) { RecolorYusukeSkin(pixels, false); }},
    {0xdd0bad7b, 0x8eb9e37f905605ae, 0xdd0bad7b, 0xab400,
        +[](std::span<unsigned char> pixels) { RecolorYusukeSkin(pixels, true); }},
}};
inline std::array<std::atomic<const TextureResource*>, YusukeTextures.size()> yusuke_textures;

inline bool IsStockBodyResource(const void* texture) {
    return texture && TextureField<uintptr_t>(texture, 0) == guest_base + NativeTextureVtable &&
           TextureField<uint32_t>(texture, 0x20) == BodyTextureName &&
           TextureField<uint32_t>(texture, 0x58) == BodyAtlasSize;
}

inline const TextureResource* CopyAtlas(const void* texture, size_t bytes, uint64_t expected_hash,
        const char* label, void (*edit)(std::span<unsigned char>)) {
    const auto* stock = TextureField<const unsigned char*>(texture, 0x50);
    auto descriptor = TextureField<TextureDescriptor>(texture, 0x60);
    if (!stock || TextureData(descriptor) != reinterpret_cast<uintptr_t>(stock) ||
        Hash({stock, bytes}) != expected_hash) return nullptr;

    const auto pool = *reinterpret_cast<void* const*>(guest_base + BodyTexturePool);
    if (!pool) return nullptr;
    // Match the title's GPU texture allocation. The immutable copy stays
    // resident across model unloads and in-flight graphics commands.
    using Allocate = void* (__attribute__((sysv_abi)) *)(void*, size_t, unsigned, int, const char*);
    auto* storage = static_cast<unsigned char*>(JStarsGuest::Cast<Allocate>(guest_base + 0x3e8ff0)(
        pool, bytes + sizeof(TextureResource), 0x100, 1, label));
    if (!storage) return nullptr;
    if (!RelocateTexture(descriptor, reinterpret_cast<uintptr_t>(storage))) {
        using Release = void (__attribute__((sysv_abi)) *)(void*, int);
        JStarsGuest::Cast<Release>(guest_base + 0x370820)(storage, 0x7fffffff);
        return nullptr;
    }
    std::memcpy(storage, stock, bytes);
    if (edit) edit({storage, bytes});
    auto* output = reinterpret_cast<TextureResource*>(storage + bytes);
    std::memcpy(output->data(), texture, output->size());
    std::memcpy(output->data() + 0x50, &storage, sizeof(storage));
    std::memcpy(output->data() + 0x60, &descriptor, sizeof(descriptor));
    return output;
}

inline const TextureResource* CreateRedBodyAtlas(const void* texture) {
    if (!IsStockBodyResource(texture)) return nullptr;
    return CopyAtlas(texture, BodyAtlasSize, StockBodyAtlasHash, "Bobobo palette",
        +[](std::span<unsigned char> pixels) { RecolorBodyAtlas(pixels, BodyAtlasOffset); });
}

inline void RememberYusukeTexture(const void* texture) {
    if (!texture || TextureField<uintptr_t>(texture, 0) != guest_base + NativeTextureVtable) return;
    const auto bytes = TextureField<uint32_t>(texture, 0x58);
    const auto name = TextureField<uint32_t>(texture, 0x20);
    for (size_t slot = 0; slot < YusukeTextures.size(); ++slot) {
        const auto& info = YusukeTextures[slot];
        if (info.bytes != bytes || info.donor_name != name) continue;
        auto& binding = yusuke_textures[slot];
        if (binding.load(std::memory_order_acquire)) return;
        std::lock_guard lock(atlas_gate);
        if (binding.load(std::memory_order_relaxed)) return;
        if (const auto* alternate = CopyAtlas(texture, bytes, info.donor_pixels, "Yusuke depowered color", info.edit))
            binding.store(alternate, std::memory_order_release);
        return;
    }
}

inline const TextureResource* RememberRedBody(const void* texture) {
    if (const auto* loaded = alternate_body.load(std::memory_order_acquire)) return loaded;
    std::lock_guard lock(atlas_gate);
    if (const auto* loaded = alternate_body.load(std::memory_order_relaxed)) return loaded;
    const auto* alternate = CreateRedBodyAtlas(texture);
    if (alternate) alternate_body.store(alternate, std::memory_order_release);
    return alternate;
}

inline bool ApplyDecoded(void* destination, int capacity, const void* source) {
    if (capacity < 15360 || !destination || !source) return false;
    const auto* packed = static_cast<const unsigned char*>(source);
    if (std::memcmp(packed, "$CL", 3) != 0 || BigEndian(packed + 4) != 15360) return false;
    const uint32_t length = BigEndian(packed + 8);
    const auto match = std::ranges::find(BoboboPackets, length, &ModelPacket::packed_size);
    if (match == BoboboPackets.end() || JStarsColorPalette::Selected(JStarsColorPalette::Bobobo) != 1 ||
        Hash({packed, length}) != match->packed_hash) return false;

    const std::span plain{static_cast<unsigned char*>(destination), match->size};
    if (Hash(plain) != match->plain_hash) return false;
    ApplyBobobo(plain, *match);
    return true;
}

inline JStarsTraining::EntryHook compression_hook, texture_hook, mesh_hook, sampler_hook, mesh_callback_hook;
using Decode = int (__attribute__((sysv_abi)) *)(void*, int, void*, int, const void*);
using ParseTexture = void (__attribute__((sysv_abi)) *)(void*, const unsigned char*, const void*);
using DrawMesh = uintptr_t (__attribute__((sysv_abi)) *)(void*, int, const void*, const void*, const void*, const void**);
using MeshCallback = uintptr_t (__attribute__((sysv_abi)) *)(void*, int, const void*, const void*, const void*, const void*);
using BindTexture = void (__attribute__((sysv_abi)) *)(void*, int, const void*);

struct MatchModel {
    std::atomic<const void*> model{};
    std::atomic<uint64_t> generation{};
};
inline std::array<MatchModel, 6> models;
inline thread_local bool red_mesh{};
inline thread_local bool depowered_yusuke_mesh{};
inline std::atomic<uint64_t> last_draw_report{};

inline constexpr std::array<float, 4> AwakenedYusukeRim{0.01f, 0.11f, 0.20f, 2.1f};
inline constexpr std::array<float, 4> BaseYusukeRim{0.f, 0.f, 0.f, 1.f};

inline void MarkRimDirty(unsigned char* material) {
    const uint32_t flags = TextureField<uint32_t>(material, 0x118) & ~1u;
    std::memcpy(material + 0x118, &flags, sizeof(flags));
}

struct YusukeRim {
    unsigned char* material;
    const void* owner;
    bool changed{};

    void Apply() {
        if (changed || TextureField<std::array<float, 4>>(material, 0x1c0) != AwakenedYusukeRim) return;
        std::memcpy(material + 0x1c0, BaseYusukeRim.data(), sizeof(BaseYusukeRim));
        MarkRimDirty(material);
        changed = true;
    }

    ~YusukeRim() {
        if (!changed) return;
        std::memcpy(material + 0x1c0, AwakenedYusukeRim.data(), sizeof(AwakenedYusukeRim));
        MarkRimDirty(material);
    }
};
inline thread_local YusukeRim* depowered_yusuke_rim{};

inline void PublishModel(int seat, const void* model, uint64_t generation) {
    if (unsigned(seat) >= models.size()) return;
    models[seat].generation.store(0, std::memory_order_release);
    models[seat].model.store(model, std::memory_order_relaxed);
    models[seat].generation.store(generation, std::memory_order_release);
}

inline void ObserveBattleActor(int actor, const void* descriptor) {
    if (!descriptor || unsigned(actor) >= JStarsMotionProbe::battle_entity_slots ||
        TextureField<int>(descriptor, 8) != 0) return;
    const uint64_t generation = JStarsOnlinePalette::MatchGeneration();
    const int seat = TextureField<int>(descriptor, 4);
    const int character = TextureField<int>(descriptor, 0x14);
    if (!generation || unsigned(seat) >= models.size() || character != JStarsColorPalette::Bobobo) return;
    using GetModel = const void* (__attribute__((sysv_abi)) *)(int);
    const auto* model = JStarsGuest::Cast<GetModel>(guest_base + 0x3cf10)(actor);
    if (JStarsOnlinePalette::MatchGeneration() == generation)
        PublishModel(seat, model, generation);
}

inline bool UsesRedBody(const void* model, uint64_t generation) {
    if (!model || !generation) return false;
    bool red = false;
    for (size_t seat = 0; seat < models.size(); ++seat) {
        const auto& entry = models[seat];
        if (entry.generation.load(std::memory_order_acquire) != generation ||
            entry.model.load(std::memory_order_relaxed) != model ||
            entry.generation.load(std::memory_order_acquire) != generation) continue;
        // A native appearance shared by a blue seat cannot be recolored
        // using a model-address decision for a red seat.
        if (!JStarsOnlinePalette::PresetForRosterSeat(int(seat), JStarsColorPalette::Bobobo))
            return false;
        red = true;
    }
    return red;
}

inline int __attribute__((sysv_abi)) DecodePacket(void* destination, int capacity, void* scratch,
                                                   int scratch_capacity, const void* source) {
    const int success = JStarsGuest::Cast<Decode>(compression_hook.Original())(
        destination, capacity, scratch, scratch_capacity, source);
    // Online never applies the saved local preference to a shared asset.
    if (success == 1 && !JStarsOnlinePalette::Active())
        ApplyDecoded(destination, capacity, source);
    return success;
}

inline void __attribute__((sysv_abi)) ParsePaletteTexture(void* texture, const unsigned char* block,
                                                          const void* pack) {
    JStarsGuest::Cast<ParseTexture>(texture_hook.Original())(texture, block, pack);
    if (retained_yusuke_model) RememberYusukeTexture(texture);
    if (JStarsColorPalette::enabled && JStarsOnlinePalette::Active() && IsBodyTextureHeader(block))
        RememberRedBody(texture);
}

inline bool CompatibleAtlas(const void* resource, const TextureResource& alternate) {
    const auto stock = TextureField<TextureDescriptor>(resource, 0x60);
    const auto red = TextureField<TextureDescriptor>(alternate.data(), 0x60);
    const auto pixels = TextureField<uintptr_t>(resource, 0x50);
    return pixels && TextureData(stock) == pixels &&
           (stock.front() & ~TextureAddressMask) == (red.front() & ~TextureAddressMask) &&
           std::equal(stock.begin() + 1, stock.end(), red.begin() + 1);
}

inline bool CanUseRedTexture(const void* resource, const TextureResource& alternate) {
    return IsStockBodyResource(resource) && CompatibleAtlas(resource, alternate);
}

inline const void* DepoweredYusukeTexture(const void* stock) {
    static std::atomic<unsigned> reported{};
    static constexpr std::array names{"hair", "left-eye", "right-eye", "body-skin", "face-skin"};
    if (TextureField<uintptr_t>(stock, 0) != guest_base + NativeTextureVtable) return stock;
    const auto bytes = TextureField<uint32_t>(stock, 0x58);
    const auto name = TextureField<uint32_t>(stock, 0x20);
    for (size_t slot = 0; name && slot < YusukeTextures.size(); ++slot) {
        const auto& info = YusukeTextures[slot];
        if (bytes != info.bytes || info.awakened_name != name)
            continue;
        const auto* alternate = yusuke_textures[slot].load(std::memory_order_acquire);
        if (!alternate || !CompatibleAtlas(stock, *alternate)) return stock;
        const unsigned bit = 1u << slot;
        if (!(reported.load(std::memory_order_relaxed) & bit) &&
            !(reported.fetch_or(bit, std::memory_order_relaxed) & bit))
            std::fprintf(stderr, "JSTARS_YUSUKE_PALETTE depowered=%s\n", names[slot]);
        return alternate->data();
    }
    return stock;
}

inline void __attribute__((noinline, sysv_abi)) BindPaletteTexture(
        void* context, int slot, const void* stock) {
    if (depowered_yusuke_mesh && stock) {
        // Native model callbacks can bind another texture after the ordinary
        // material submission. Match the retained model's own texture names
        // throughout its draw so a later bind cannot restore the old atlas.
        const auto* alternate = DepoweredYusukeTexture(stock);
        if (alternate != stock && depowered_yusuke_rim) depowered_yusuke_rim->Apply();
        stock = alternate;
    } else if (red_mesh && stock &&
               reinterpret_cast<uintptr_t>(__builtin_return_address(0)) == guest_base + 0x32919d) {
        if (const auto* alternate = alternate_body.load(std::memory_order_acquire);
            alternate && CanUseRedTexture(stock, *alternate)) {
            // The native graphics command retains the TXR object. The sampler
            // reads its mip fields and the embedded descriptor at submission.
            stock = alternate->data();
            const auto generation = JStarsOnlinePalette::MatchGeneration();
            if (generation && last_draw_report.exchange(generation, std::memory_order_relaxed) != generation)
                std::fputs("JSTARS_ONLINE_PALETTE rendered=red-body\n", stderr);
        }
    }
    JStarsGuest::Cast<BindTexture>(sampler_hook.Original())(context, slot, stock);
}

struct PaletteMeshScope {
    bool old_red, old_yusuke;
    YusukeRim* old_rim;
    PaletteMeshScope(bool red, bool yusuke, YusukeRim* rim = nullptr)
        : old_red(std::exchange(red_mesh, red)), old_yusuke(std::exchange(depowered_yusuke_mesh, yusuke)),
          old_rim(std::exchange(depowered_yusuke_rim, rim)) {}
    ~PaletteMeshScope() {
        red_mesh = old_red;
        depowered_yusuke_mesh = old_yusuke;
        depowered_yusuke_rim = old_rim;
    }
};

inline uintptr_t __attribute__((sysv_abi)) DrawModelCallback(
        void* mesh, int pass, const void* group, const void* transform, const void* view, const void* model) {
    const auto native = JStarsGuest::Cast<MeshCallback>(mesh_callback_hook.Original());
    const bool yusuke = retained_yusuke_model && retained_yusuke_model(model);
    if (!yusuke && !depowered_yusuke_mesh)
        return native(mesh, pass, group, transform, view, model);
    auto* rim = depowered_yusuke_rim;
    const PaletteMeshScope scope(red_mesh, yusuke, yusuke && rim && rim->owner == model ? rim : nullptr);
    return native(mesh, pass, group, transform, view, model);
}

inline uintptr_t __attribute__((sysv_abi)) DrawPaletteMesh(
        void* mesh, int pass, const void* group, const void* transform, const void* view,
        const void** last_material) {
    const auto native = JStarsGuest::Cast<DrawMesh>(mesh_hook.Original());
    const auto draw = [&] { return native(mesh, pass, group, transform, view, last_material); };
    if (!mesh || !last_material) return draw();
    const auto index = TextureField<unsigned>(mesh, 0x208);
    if (index >= 6) return draw();
    auto* material = TextureField<unsigned char*>(mesh, 0x50 + 0x48 * index);
    if (!material) return draw();
    const auto* model = TextureField<const void*>(mesh, 0x230);
    const auto* material_owner = TextureField<const void*>(material, 0xf0);
    const bool retained_mesh_owner = retained_yusuke_model && retained_yusuke_model(model);
    const bool yusuke = retained_mesh_owner ||
        (retained_yusuke_model && material_owner != model && retained_yusuke_model(material_owner));
    const bool red = !yusuke && TextureField<uintptr_t>(mesh, 0x228) == guest_base + 0x1e6140 &&
        TextureField<uintptr_t>(material, 0xe8) == guest_base + 0x1e6150 && material_owner == model &&
        UsesRedBody(model, JStarsOnlinePalette::MatchGeneration());
    if (!red && !yusuke) return draw();

    // Native skips the sampler when the material pointer is cached. Force
    // a submission for this draw and leave the following draw to bind its own
    // texture. Queued graphics commands retain the immutable descriptor.
    if (*last_material == material) *last_material = nullptr;
    YusukeRim rim{material, retained_mesh_owner ? model : material_owner};
    const PaletteMeshScope scope(red, yusuke, yusuke ? &rim : nullptr);
    const bool warm_rim = red && TextureField<std::array<float, 3>>(material, 0x1c0) == BlueRim;
    if (warm_rim) {
        std::memcpy(material + 0x1c0, RedRim.data(), sizeof(RedRim));
        MarkRimDirty(material);
    }
    const auto result = draw();
    if (warm_rim) {
        std::memcpy(material + 0x1c0, BlueRim.data(), sizeof(BlueRim));
        MarkRimDirty(material);
    }
    if (*last_material == material) *last_material = nullptr;
    return result;
}

inline void Prepare(uintptr_t base, size_t size, bool (*retained_model)(const void*) = nullptr) {
    retained_yusuke_model = JStarsMotionProbe::fast_r2_animations ? retained_model : nullptr;
    if (!JStarsColorPalette::enabled && !retained_yusuke_model) return;
    const auto add = [&](JStarsTraining::EntryHook& hook, size_t rva, const char* prefix,
                         uintptr_t callback, const char* owner) {
        auto patch = hook.Prepare(base, size, rva, JStarsMods::Hex(prefix), callback);
        patch.owner = owner;
        JStarsMods::plan.patches.push_back(std::move(patch));
    };
    if (JStarsColorPalette::enabled)
        add(compression_hook, 0x3e6430, "554889e54157415653504989d74189f6",
            uintptr_t(&DecodePacket), "replus:bobobo-palette-model");
    const bool online = JStarsColorPalette::enabled && JStarsOnlineCompat::enabled;
    if (!online && !retained_yusuke_model) return;
    guest_base = base;
    if (online) JStarsMotionProbe::observe_battle_actor = &ObserveBattleActor;
    add(texture_hook, 0x33aac0, "554889e5415741564154534883ec20",
        uintptr_t(&ParsePaletteTexture), "replus:online-palette-texture");
    add(mesh_hook, 0x32b3e0, "554889e54157415641554154534883ec58",
        uintptr_t(&DrawPaletteMesh), "replus:online-palette-mesh");
    add(sampler_hook, 0x52c460, "488b4f20488b41504189f04a3914c0",
        uintptr_t(&BindPaletteTexture), "replus:online-palette-sampler");
    if (retained_yusuke_model)
        add(mesh_callback_hook, 0x23b0c0, "554889e54157415641554154534883ec78",
            uintptr_t(&DrawModelCallback), "replus:yusuke-palette-model-callback");
}

} // namespace JStarsColorPaletteRender
