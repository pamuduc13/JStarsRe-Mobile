// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_dash.hpp"
#include "replus_effort_action.hpp"
#include "replus_tsuna_dodge_jump.hpp"
#include <mutex>

namespace JStarsTsunaAir {
using JStarsMotionProbe::Field;
using Lookup = const void* (__attribute__((sysv_abi)) *)(int);
using ReadFlag = int (__attribute__((sysv_abi)) *)(const void*, int);
inline constexpr int Character = 36;
inline constexpr int AirSquare = 46;
inline constexpr int AirSquareCutInGroup = 2;
inline constexpr int AirSquareStrikeClip = 152;
inline constexpr int AirSquareStrikeMovement = 103;
inline constexpr int DashAttack = 41;
inline constexpr int DoubleJump = 9;
inline constexpr float FallFrame = 7.f;
// Authored frame 26 is four frames into the strike after the 22-frame startup.
inline constexpr float CutInFrame = 26.f - 22.f;
inline constexpr float AirSquareStrikeLength = 16.f;
inline constexpr size_t AirSquareSize = 968;
inline constexpr uint64_t AirSquareFingerprint = 0x5e82089aade394c6ull;
inline constexpr size_t AirStepSize = 2564;
inline constexpr uint64_t AirStepFingerprint = 0x86625db748773047ull;
inline constexpr size_t AirStepPoseTable = 1184;
inline constexpr size_t PoseSize = 60;
inline constexpr size_t EntryEdgeOffset = 60;
inline constexpr uint32_t PressSquare = 1u << 4;
inline constexpr uint32_t PressCross = 1u << 7;
inline constexpr float DodgeFallGravity = 1.4f * 1.2f;
inline constexpr float DashDescentScale = .6f;
inline uintptr_t base{};

struct FighterState {
    const void* actor{};
    const void* fighter{};
    const void* input{};
    const void* cut_in_runner{};
    bool jump_available{};
    bool stepping{};
    bool forward{};
    bool canceled{};
    bool seek_pending{};
    int step_clip{-1};
};
inline thread_local std::array<FighterState, JStarsMotionProbe::battle_entity_slots> fighters;
inline std::array<FighterState, JStarsMotionProbe::battle_entity_slots> online_fighters;
inline std::array<std::mutex, JStarsMotionProbe::battle_entity_slots> online_fighter_mutexes;
inline const void* (*previous_resource)(void*, const void*){};

// The selector, resource loader and motion update may run on different
// workers. Keep the pending handoff attached to the actor in online battles.
// Callers resolve native objects and action edges outside the lock.
template<class Visit>
inline auto WithFighterState(unsigned id, Visit visit) {
    if (JStarsGalleryReplayInput::SimulatedOnline()) {
        std::lock_guard lock(online_fighter_mutexes[id]);
        return visit(online_fighters[id]);
    }
    return visit(fighters[id]);
}

inline void ResetOnlineFighters() {
    for (unsigned id = 0; id < online_fighters.size(); ++id) {
        std::lock_guard lock(online_fighter_mutexes[id]);
        online_fighters[id] = {};
    }
}

inline bool ForwardStick(float x, float y) {
    return std::isfinite(x) && std::isfinite(y) && y > .2f && y >= std::abs(x);
}

inline const float* NativeMoveStick(const void* input) {
    using GetStick = const float* (__attribute__((sysv_abi)) *)(const void*);
    return base && input ? JStarsGuest::Cast<GetStick>(base + 0x6c4f0)(input) : nullptr;
}

inline bool ForwardStick(const void* input) {
    const auto* stick = NativeMoveStick(input);
    return stick && ForwardStick(stick[0], stick[1]);
}

inline bool VerifiedGraph(const void* stock, size_t size, uint64_t header, uint64_t fingerprint) {
    if (!stock || Field<uint64_t>(stock, 0) != header ||
        Field<uint64_t>(stock, 8) != 0x0001000000000001ull) return false;
    const auto* bytes = static_cast<const unsigned char*>(stock);
    MEMORY_BASIC_INFORMATION region{};
    if (!VirtualQuery(bytes, &region, sizeof(region)) || region.State != MEM_COMMIT ||
        (region.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) return false;
    const auto offset = reinterpret_cast<uintptr_t>(bytes) - reinterpret_cast<uintptr_t>(region.BaseAddress);
    return offset <= region.RegionSize && size <= region.RegionSize - offset &&
           JStarsMotionProbe::SaikiAssetFingerprint(bytes, size) == fingerprint;
}

inline bool VerifiedAirSquare(const void* stock) {
    return VerifiedGraph(stock, AirSquareSize, 0x000000064f41464cull, AirSquareFingerprint);
}

inline bool VerifiedAirStep(const void* stock) {
    return VerifiedGraph(stock, AirStepSize, 0x0000000d4f41464cull, AirStepFingerprint);
}

inline std::array<unsigned char, AirStepSize> BuildAirStep(const void* stock) {
    std::array<unsigned char, AirStepSize> result{};
    if (!VerifiedAirStep(stock)) return result;
    std::memcpy(result.data(), stock, result.size());
    // Recovery keeps the increased gravity that starts during the dodge.
    constexpr size_t recovery_gravity = AirStepPoseTable + 9 * PoseSize + 0x18;
    std::memcpy(result.data() + recovery_gravity, &DodgeFallGravity, sizeof(DodgeFallGravity));
    return result;
}

inline std::array<unsigned char, AirSquareSize> BuildAirSquareCutIn(const void* stock) {
    std::array<unsigned char, AirSquareSize> result{};
    if (!VerifiedAirSquare(stock)) return result;
    std::memcpy(result.data(), stock, result.size());
    result[EntryEdgeOffset] = AirSquareCutInGroup;
    return result;
}

inline const void* ReplaceResource(void* runner, const void* stock) {
    const void* prior = previous_resource ? previous_resource(runner, stock) : stock;
    if (prior != stock) return prior;
    if (VerifiedAirStep(stock)) {
        static const auto step = BuildAirStep(stock);
        return step.data();
    }
    // Native action dispatch queues the new resource. Match the pending
    // runner while its old action context is being replaced.
    if (!runner || !VerifiedAirSquare(stock)) return stock;
    for (unsigned id = 0; id < fighters.size(); ++id) {
        const bool matching_runner = WithFighterState(id, [runner](FighterState& fighter) {
            if (fighter.cut_in_runner != runner) return false;
            fighter.cut_in_runner = nullptr;
            fighter.seek_pending = true;
            return true;
        });
        if (matching_runner) {
            static const auto cut_in = BuildAirSquareCutIn(stock);
            return cut_in.data();
        }
    }
    return stock;
}

inline unsigned char* ActivePlaybackSlot(int id) {
    using PresentationState = void* (__attribute__((sysv_abi)) *)(const void*);
    const auto* presentation = JStarsGuest::Cast<Lookup>(base + 0x3cec0)(id);
    const auto* animation = presentation ? JStarsGuest::Cast<PresentationState>(base + 0x321ef0)(presentation) : nullptr;
    return animation && Field<unsigned>(animation, 8) ? Field<unsigned char*>(animation, 0x20) : nullptr;
}

inline bool EnableDodgeGravity(int id) {
    const auto* slot = ActivePlaybackSlot(id);
    const auto* clip = slot ? Field<const void*>(slot, 0) : nullptr;
    if (!clip || Field<float>(clip, 0x38) != 24.f) return false;
    const float frame = Field<float>(slot, 8);
    if (!std::isfinite(frame) || frame < FallFrame || frame > 24.f) return false;
    auto* gravity = const_cast<void*>(JStarsGuest::Cast<Lookup>(base + 0x3b860)(id));
    if (!gravity || Field<uintptr_t>(gravity, 0) != base + 0x7b1b00) return false;
    if (Field<float>(gravity, 0x30) != 0.f) return false;
    std::memcpy(static_cast<unsigned char*>(gravity) + 0x30, &DodgeFallGravity, sizeof(DodgeFallGravity));
    return true;
}

inline unsigned char* CutInPlaybackSlot(int id, const void* actor) {
    if (Field<int>(actor, 0xb4) != AirSquare ||
        Field<int>(actor, 0x158) != AirSquareStrikeClip ||
        Field<int>(actor, 0x16c) != AirSquareStrikeMovement) return nullptr;
    auto* slot = ActivePlaybackSlot(id);
    const auto* clip = slot ? Field<const void*>(slot, 0) : nullptr;
    return clip && Field<float>(clip, 0x38) == AirSquareStrikeLength ? slot : nullptr;
}

inline void SeekCutIn(FighterState& state, unsigned char* slot) {
    if (!state.seek_pending || !slot) return;
    // Native 4C100 reads the active primary slot's frame at +8. Its previous
    // sample at +C follows in the animation advance routine.
    if (Field<float>(slot, 8) < CutInFrame) {
        std::memcpy(slot + 8, &CutInFrame, sizeof(CutInFrame));
        std::memcpy(slot + 0xc, &CutInFrame, sizeof(CutInFrame));
    }
    state.seek_pending = false;
}

inline int CancelAction(const FighterState& state, uint32_t pressed, bool forward) {
    if (state.canceled) return 0;
    if (state.jump_available && (pressed & PressCross)) return DoubleJump;
    if (pressed & PressSquare) return state.forward || forward ? AirSquare : DashAttack;
    return 0;
}

inline bool GroundFlag(const void* physics) {
    return JStarsGuest::Cast<ReadFlag>(base + 0x608d0)(physics, 2) == 1;
}

inline bool AdjustVerticalDisplacement(const void* actor, float& displacement) {
    if (!base || !actor || !std::isfinite(displacement) || displacement >= 0.f ||
        Field<int>(actor, 0xb4) != DashAttack || Field<int>(actor, 0x158) != 138 ||
        Field<int>(actor, 0x16c) != 104) return false;
    const int id = Field<int>(actor, 8);
    if (static_cast<unsigned>(id) >= fighters.size() ||
        JStarsGuest::Cast<int (__attribute__((sysv_abi)) *)(int)>(base + 0x3cd40)(id) != Character)
        return false;
    const auto* physics = JStarsMotionProbe::LandingComponent(id, 9, 0x7b1780);
    if (!physics || GroundFlag(physics)) return false;
    displacement *= DashDescentScale;
    return true;
}

inline void TrackDodge(FighterState& state, int clip, bool forward) {
    if (!state.stepping || (state.step_clip == 58 && clip == 57)) {
        state.stepping = true;
        state.forward = forward;
        state.canceled = false;
    }
    state.step_clip = clip;
}

inline const void* SelectDodgeCancel(const void* context, const void* actor) {
    if (!base || !actor || Field<uintptr_t>(context, 0) != base + 0x7aef10)
        return nullptr;
    const int clip = Field<int>(actor, 0x158);
    const int movement = Field<int>(actor, 0x16c);
    if (!JStarsMotionProbe::IsTsunaAirSidestep(Field<int>(actor, 0xb4), clip, movement, Character))
        return nullptr;
    const auto* pose = Field<const void*>(context, 0x50);
    if (!pose || Field<int16_t>(pose, 0) != clip || Field<int16_t>(pose, 10) != movement)
        return nullptr;
    const auto id = static_cast<unsigned>(Field<int>(actor, 8));
    if (id >= fighters.size() || Field<int>(context, 8) != static_cast<int>(id) ||
        JStarsGuest::Cast<int (__attribute__((sysv_abi)) *)(int)>(base + 0x3cd40)(id) != Character)
        return nullptr;
    const auto* input = JStarsMotionProbe::LocalBattleInput(id);
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    if (!input || !fighter || JStarsMotionProbe::StaminaBroken(id)) return nullptr;
    const auto* physics = JStarsMotionProbe::LandingComponent(id, 9, 0x7b1780);
    const float delta = Field<float>(actor, 0xbe4);
    if (!physics || GroundFlag(physics) || !(delta > 0.f && delta <= .05f)) return nullptr;
    const auto* stick = NativeMoveStick(input);
    const bool forward = stick && ForwardStick(stick[0], stick[1]);
    const auto pressed = Field<uint32_t>(input, 0x224);
    const auto owns_state = [&](const FighterState& state) {
        return state.actor == actor && state.fighter == fighter && state.input == input;
    };
    const int next = WithFighterState(id, [&](FighterState& state) {
        if (!owns_state(state)) return 0;
        TrackDodge(state, clip, forward);
        return CancelAction(state, pressed, forward);
    });
    if (!next) return nullptr;
    namespace Dodge = JStarsTsunaDodgeJump;
    int link = Dodge::DashAttackLink;
    if (next == DoubleJump)
        link = Dodge::Directed(stick) ? Dodge::DirectedJumpLink : Dodge::NeutralJumpLink;
    else if (next == AirSquare)
        link = Dodge::AirSquareLink;
    const auto* edge = Dodge::CancelEdge(id, context, link);
    if (!edge) return nullptr;
    const void* runner{};
    if (next == AirSquare) {
        const auto graph = JStarsEffortAction::StockAsset(id, AirSquare, &runner);
        if (graph.size() < AirSquareSize || !VerifiedAirSquare(graph.data()) || !runner) return nullptr;
    }
    const bool accepted = WithFighterState(id, [&](FighterState& state) {
        if (!owns_state(state) || !state.stepping || state.step_clip != clip ||
            CancelAction(state, pressed, forward) != next) return false;
        if (next == DoubleJump) state.jump_available = false;
        if (runner) state.cut_in_runner = runner;
        state.canceled = true;
        return true;
    });
    return accepted ? edge : nullptr;
}

inline void FinishMovement(void* actor) {
    const auto id = static_cast<unsigned>(Field<int>(actor, 8));
    if (!base || id >= fighters.size()) return;
    const int action = Field<int>(actor, 0xb4);
    const int clip = Field<int>(actor, 0x158);
    const bool step = JStarsMotionProbe::IsTsunaAirSidestep(action, clip, Field<int>(actor, 0x16c), Character);
    if (!step && action != 8 && action != DoubleJump &&
        !WithFighterState(id, [actor](const FighterState& state) { return state.actor == actor; })) return;
    const int character = JStarsGuest::Cast<int (__attribute__((sysv_abi)) *)(int)>(base + 0x3cd40)(id);
    if (character != Character) {
        WithFighterState(id, [](FighterState& state) { state = {}; });
        return;
    }
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    const auto* input = JStarsMotionProbe::LocalBattleInput(id);
    if (!fighter || Field<int>(fighter, 0xac) <= 0 || !input ||
        Field<int>(input, 0x20c) != static_cast<int>(id)) {
        WithFighterState(id, [](FighterState& state) { state = {}; });
        return;
    }
    auto* slot = action == AirSquare ? CutInPlaybackSlot(id, actor) : nullptr;
    const auto* physics = JStarsMotionProbe::LandingComponent(id, 9, 0x7b1780);
    const bool grounded = physics && GroundFlag(physics);
    const bool forward = step && ForwardStick(input);
    WithFighterState(id, [&](FighterState& state) {
        if (state.actor != actor || state.fighter != fighter || state.input != input)
            state = {actor, fighter, input};
        if (action != AirSquare && !step) {
            state.seek_pending = false;
            state.cut_in_runner = nullptr;
        }
        SeekCutIn(state, slot);
        if (action == DoubleJump) state.jump_available = false;
        else if (grounded || action == 8) state.jump_available = true;
        if (step) TrackDodge(state, clip, forward);
        else state.stepping = false;
    });
    if (!step) return;
    // Let the propelled pose run to its authored exit. Gravity acts in
    // a separate native component and does not cut the horizontal phase.
    if (clip == 57 && physics && !grounded) EnableDodgeGravity(id);
}

inline void Prepare(uintptr_t address, size_t size) {
    base = address;
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&ResetOnlineFighters),
                       "Tsuna online dodge reset");
    // Install the shared graph hook first so later systems can wrap this
    // replacement without displacing Effort Counter's resource handler.
    JStarsEffortAction::Prepare(address, size);
    previous_resource = JStarsMotionProbe::replace_action_resource;
    JStarsMotionProbe::replace_action_resource = &ReplaceResource;
    JStarsReplus::adjust_vertical_displacement = &AdjustVerticalDisplacement;
}
} // namespace JStarsTsunaAir
