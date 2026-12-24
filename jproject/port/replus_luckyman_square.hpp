// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "replus_effort_action.hpp"
#include "luckyman_square_timing.hpp"

namespace JStarsLuckymanSquare {
using JStarsMotionProbe::Field;
using JStarsEffortAction::Tables;
using JStarsEffortAction::StockAsset;

inline constexpr int Character = 37;
inline constexpr int FirstSquare = 23;
inline constexpr int FrontLight = 47, RearLight = 48;
inline constexpr uintptr_t Model = 0x7b1340, ModelRunner = 0x7aeea0;
inline constexpr size_t FrontSize = 736, RearSize = 400;
inline constexpr uint64_t FrontFingerprint = 0x86b83b68e310e32cULL;
inline constexpr uint64_t RearFingerprint = 0x70f6d71e88071c62ULL;
inline uintptr_t base{};
inline const void* (*previous_resource)(void*, const void*){};

inline bool FirstHit(const void* descriptor) {
    // The native builder copies the accepted light-hit reaction, source action
    // and motion parameters into this action descriptor. Strike two uses a
    // different reaction and different motion values; guards have no light
    // reaction. These fields persist in the recipient's own active action.
    const int action = Field<int>(descriptor, 4);
    return (action == FrontLight || action == RearLight) &&
        Field<int>(descriptor, 0x10) == 1 && Field<int>(descriptor, 0x3c) == 1 &&
        Field<int>(descriptor, 0x6c) == FirstSquare &&
        Field<float>(descriptor, 0x24) == 15.f && Field<float>(descriptor, 0x28) == 10.f &&
        Field<int>(descriptor, 0x2c) == 1 && Field<int>(descriptor, 0x38) == 0;
}

inline bool GreatFortune(int source) {
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(source);
    if (!fighter || Field<int>(fighter, 0x3c) != Character) return false;
    using Appearance = const void* (__attribute__((sysv_abi)) *)(int);
    const auto* appearance = JStarsGuest::Cast<Appearance>(base + 0x3cd90)(source);
    // The native form accessor's +0xa0 virtual on a fighter appearance
    // (7ad860) returns zero, so it reads this field directly. Resolve only
    // once, before the accessor's otherwise unguarded null dereference.
    return appearance && Field<uintptr_t>(appearance, 0) == base + 0x7ad860 &&
        Field<int>(appearance, 0x3f0) == 0;
}

inline std::vector<unsigned char> BuildReactionGraph(std::span<const unsigned char> native, int action) {
    if (action != FrontLight && action != RearLight) return {};
    const size_t size = action == FrontLight ? FrontSize : RearSize;
    const uint64_t fingerprint = action == FrontLight ? FrontFingerprint : RearFingerprint;
    if (native.size() < size || JStarsMotionProbe::SaikiAssetFingerprint(native.data(), size) != fingerprint)
        return {};
    native = native.first(size);
    Tables tables;
    if (!JStarsEffortAction::SplitTables(native, tables)) return {};
    std::vector<unsigned char> result(native.begin(), native.end());
    const size_t offset = tables[5].data() - native.data();
    for (size_t record = 0; record < tables[5].size(); record += JStarsEffortAction::Widths[5]) {
        // The stock front and rear graphs contain only light-hit animations.
        // Extend their actual playback until the ordinary animation-end exit.
        std::memcpy(result.data() + offset + record + 20,
                    &ReactionPlaybackScale, sizeof(ReactionPlaybackScale));
    }
    return result;
}

inline const void* ReplaceResource(void* runner, const void* stock) {
    const auto* inherited = previous_resource ? previous_resource(runner, stock) : stock;
    if (inherited != stock || !stock || !runner ||
        reinterpret_cast<uintptr_t>(runner) < 0x7c0 ||
        Field<uintptr_t>(runner, 0) != base + ModelRunner ||
        Field<uint32_t>(stock, 0) != JStarsEffortAction::Signature) return inherited;
    const uint32_t groups = Field<uint32_t>(stock, 4);
    if (groups != 5 && groups != 3) return inherited;

    const auto* model = static_cast<const unsigned char*>(runner) - 0x7c0;
    uintptr_t vtable{};
    SIZE_T read{};
    if (!ReadProcessMemory(GetCurrentProcess(), model, &vtable, sizeof(vtable), &read) ||
        read != sizeof(vtable) || vtable != base + Model) return inherited;
    using Entity = int (__attribute__((sysv_abi)) *)(const void*);
    const int receiver = JStarsGuest::Cast<Entity>(base + 0x8a3a0)(model);
    if (static_cast<unsigned>(receiver) >= JStarsMotionProbe::battle_entity_slots ||
        JStarsMotionProbe::LandingComponent(receiver, 3, Model) != model) return inherited;

    const auto* descriptor = model + 0x590;
    if (!FirstHit(descriptor)) return inherited;
    const int source = Field<int>(descriptor, 0x20);
    if (source == receiver || static_cast<unsigned>(source) >= JStarsMotionProbe::battle_entity_slots ||
        !GreatFortune(source)) return inherited;

    const int action = Field<int>(descriptor, 4);
    const void* owner{};
    const auto native = StockAsset(receiver, action, &owner);
    if (owner != runner || native.data() != stock) return inherited;
    const size_t size = action == FrontLight ? FrontSize : RearSize;
    const auto fingerprint = action == FrontLight ? FrontFingerprint : RearFingerprint;
    if (native.size() < size || JStarsMotionProbe::SaikiAssetFingerprint(native.data(), size) != fingerprint)
        return inherited;

    // The parser retains pointers into the resource. Both audited light-hit
    // graphs are identical across the normal roster, so their immutable copies
    // can stay resident without introducing per-fighter rollback state.
    if (action == FrontLight) {
        static const auto front = BuildReactionGraph(native, FrontLight);
        return front.empty() ? inherited : front.data();
    }
    static const auto rear = BuildReactionGraph(native, RearLight);
    return rear.empty() ? inherited : rear.data();
}

inline void Prepare(uintptr_t address, size_t) {
    if (!JStarsMotionProbe::fast_r2_animations) return;
    base = address;
    previous_resource = JStarsMotionProbe::replace_action_resource;
    JStarsMotionProbe::replace_action_resource = &ReplaceResource;
}
}
