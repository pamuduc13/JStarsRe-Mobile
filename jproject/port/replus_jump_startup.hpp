// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_motion_probe.hpp"
#include "replus_naruto_clone.hpp"
#include "replus_tsuna_air.hpp"
#include "replus_tsuna_ultimate.hpp"

namespace JStarsJumpStartup {
inline constexpr bool extra_jump_development_enabled=false;
inline uintptr_t base{};
inline bool standing_enabled{};
inline bool dash_enabled{};
inline JStarsTraining::EntryHook dash_transition;
inline JStarsTraining::EntryHook effect_schedule, effect_dispatch;

struct AirJumps {
    const void* owner{};
    int character{-1};
    uint64_t serial{};
    int used{};
    bool air_run{};
    const void* queued_jump{};
    bool queued_direction{};
    // Wait for the new launch clip before accepting the powered ascent clip.
    bool effect_launch{};
    bool effect_saw_launch{};
    int effect_clip{-1};
    uint32_t pending_starts{};
    void* effect_track{};
    int player{-1};

    void Update(int action, int clip, int phase) {
        if (phase == 0 && (clip == 34 || ((action == 0 || action == 1) && clip < 31))) {
            used = 0;
            queued_jump = nullptr;
            effect_launch = false;
            effect_saw_launch = false;
            effect_clip = -1;
            pending_starts = 0;
            effect_track = nullptr;
        } else if (action == 9 && used == 0) {
            used = 1;
        } else if (action != 9 && effect_saw_launch) {
            effect_launch = false;
            effect_saw_launch = false;
            pending_starts = 0;
            effect_track = nullptr;
        }
        air_run = action == 11 && ((clip == 44 && phase == 1) ||
                  (clip == 45 && phase == 2) || (clip == 46 && phase == 3) ||
                  (air_run && clip == 37 && phase == 3));
    }
};
inline thread_local std::array<AirJumps, JStarsMotionProbe::battle_entity_slots> air_jumps{};

inline bool AtWalkingTakeoff(float elapsed) {
    // Native action time at 30 Hz. Allow float accumulation roundoff.
    return elapsed >= 3.f / 30.f - 0.000001f && elapsed < 1.f;
}

inline bool MatchesStartup(const void* actor, const void* context, int action, int phase) {
    using JStarsMotionProbe::Field;
    if (!actor || Field<int>(actor, 8) != Field<int>(context, 8) ||
        Field<int>(actor, 0xb4) != action || Field<int>(actor, 0x160) != phase ||
        Field<int>(actor, 0x16c) != -1)
        return false;
    const auto* group = Field<const void*>(context, 0x38);
    const auto* record = Field<const void*>(context, 0x50);
    // The active LFAO record and the actor must agree. A secondary script
    // condition for the same entity must not end its own animation early.
    return group && record && Field<int16_t>(group, 0) == 2 &&
           Field<int16_t>(record, 0) == Field<int>(actor, 0x158) &&
           Field<int16_t>(record, 4) == phase && Field<int16_t>(record, 10) == -1;
}

inline bool StandingJumpStartup(const void* actor, const void* context) {
    return MatchesStartup(actor, context, 8, 0);
}

inline const void* ActiveActor(const void* context) {
    using JStarsMotionProbe::Field;
    using Lookup = void* (__attribute__((sysv_abi)) *)(int);
    const int id = Field<int>(context, 8);
    // 0x52210 builds the character model with its action runner at +0x7c0.
    // 0x89a60 fetches that runner's live condition context at +0xd0.
    using GetComponent = const void* (__attribute__((sysv_abi)) *)(const void*, int, int);
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(base + 0x7e5bb8), 0);
    if (id < 0 || !manager || static_cast<uint32_t>(id) >= (Field<uint32_t>(manager, 0x98) >> 1))
        return nullptr;
    const auto* model = JStarsGuest::Cast<GetComponent>(base + 0x8b0e0)(manager, id, 3);
    if (!model || Field<uintptr_t>(model, 0) != base + 0x7b1340 ||
        Field<const void*>(model, 0x7c0 + 0xd0) != context)
        return nullptr;
    const auto* controller = JStarsGuest::Cast<Lookup>(base + 0x3bce0)(id);
    if (!controller || Field<uintptr_t>(controller, 0) != base + 0x7b13c0)
        return nullptr;
    return Field<const void*>(controller, 0x28);
}

inline bool JumpLandingRecovery(const void* actor, const void* context) {
    using JStarsMotionProbe::Field;
    if (!actor) return false;
    const auto action = Field<int>(actor, 0xb4);
    // Action 22 is ordinary free fall, including walking off a ledge.
    if (action != 8 && action != 9 && action != 22) return false;
    const auto* group = Field<const void*>(context, 0x38);
    const auto* record = Field<const void*>(context, 0x50);
    return group && record && Field<int>(actor, 8) == Field<int>(context, 8) &&
           Field<int>(actor, 0x158) == 34 && Field<int>(actor, 0x160) == 0 &&
           Field<int>(actor, 0x16c) == 0 && Field<uint16_t>(group, 0) == 2 &&
           Field<uint16_t>(group, 6) == 1 && Field<int16_t>(record, 0) == 34 &&
           Field<int16_t>(record, 4) == 0 && Field<int16_t>(record, 10) == 0;
}

inline const void* FindDashAdvance(const void* context) {
    using JStarsMotionProbe::Field;
    if (!context) return nullptr;
    const auto* resource = Field<const void*>(context, 0x30);
    const auto* group = Field<const void*>(context, 0x38);
    const auto* record = Field<const void*>(context, 0x50);
    if (!resource || !group || !record || Field<uint16_t>(group, 0) != 2 ||
        Field<int16_t>(record, 4) != 1 || Field<int16_t>(record, 10) != -1 ||
        Field<uint16_t>(group, 6) != 1)
        return nullptr;

    // 0x89680 and 0x896b0 address the outgoing branches and their conditions.
    const auto branch_index = Field<uint16_t>(group, 4);
    const auto* branches = Field<const unsigned char*>(resource, 0x20);
    if (!branches || branch_index >= Field<uint32_t>(resource, 0x28) / 2)
        return nullptr;
    const auto* branch = branches + branch_index * 8;
    const auto condition_index = Field<uint16_t>(branch, 4);
    const auto* conditions = Field<const unsigned char*>(resource, 0x30);
    if (Field<uint16_t>(branch, 6) != 1 || !conditions ||
        condition_index >= Field<uint32_t>(resource, 0x38) / 2 ||
        Field<uint32_t>(conditions + condition_index * 8, 0) != 1)
        return nullptr;

    // The first byte selects a group in the current action and the second
    // selects an action. Only follow an edge within ordinary dash action 11.
    if (Field<uint8_t>(branch, 1) != 0) return nullptr;
    const auto destination_index = Field<uint8_t>(branch, 0);
    const auto* groups = Field<const unsigned char*>(resource, 0x10);
    if (!groups || destination_index >= Field<uint32_t>(resource, 0x18) / 2)
        return nullptr;
    const auto* destination = groups + destination_index * 8;
    const auto record_index = Field<uint16_t>(destination, 2);
    const auto* records = Field<const unsigned char*>(resource, 0x60);
    if (Field<uint16_t>(destination, 0) != 2 || !records ||
        record_index >= Field<uint32_t>(resource, 0x68) / 2)
        return nullptr;
    const auto* next_record = records + record_index * 0x3c;
    return Field<int16_t>(next_record, 4) == 2 && Field<int16_t>(next_record, 10) >= 0 ? branch : nullptr;
}

inline const void* ExtraJumpBranch(const void* context, bool directed) {
    using JStarsMotionProbe::Field;
    const auto* resource = Field<const void*>(context, 0x30);
    if (!resource || Field<uint32_t>(resource, 0x18) / 2 != 9) return nullptr;
    const auto* groups = Field<const unsigned char*>(resource, 0x10);
    const auto* branches = Field<const unsigned char*>(resource, 0x20);
    const auto* records = Field<const unsigned char*>(resource, 0x60);
    if (!groups || !branches || !records || Field<uint32_t>(resource, 0x28) / 2 < 2 ||
        Field<uint64_t>(groups, 0) != 0x0002000000000001ull ||
        Field<uint64_t>(branches, 0) != 0x00000000ffff0007ull ||
        Field<uint64_t>(branches, 8) != 0x00000000ffff0006ull) return nullptr;
    const auto* destination = groups + (directed ? 6 : 7) * 8;
    const auto index = Field<uint16_t>(destination, 2);
    if (Field<uint16_t>(destination, 0) != 2 ||
        index >= Field<uint32_t>(resource, 0x68) / 2) return nullptr;
    const auto* record = records + index * 0x3c;
    if (Field<int16_t>(record, 0) != 35 || Field<int16_t>(record, 4) != 0 ||
        Field<int16_t>(record, 10) != (directed ? 16 : -1)) return nullptr;
    return branches + (directed ? 8 : 0);
}

inline const void* TsunaAirRunJumpBranch(const void* context, int clip, int phase,
                                       const void* selected) {
    using JStarsMotionProbe::Field;
    const auto* resource = Field<const void*>(context, 0x30);
    if (!resource || Field<uint32_t>(resource, 0x18) != 46 ||
        Field<uint32_t>(resource, 0x28) != 166) return nullptr;
    const auto* branches = Field<const unsigned char*>(resource, 0x20);
    if (!branches || Field<uint64_t>(branches, 57 * 8) != 0x0002005600090900ull ||
        Field<uint64_t>(branches, 73 * 8) != 0x0002007200090900ull) return nullptr;
    // Preserve native landing and attack branches. A dash-only advance can
    // yield to the jump on the same tick, including the last recovery tick.
    if (selected) {
        const auto* edge = static_cast<const unsigned char*>(selected);
        if (Field<uint32_t>(edge, 0) == 0x00090900) return selected;
        if (Field<uint8_t>(edge, 1) != 0) return nullptr;
        const auto* groups = Field<const unsigned char*>(resource, 0x10);
        const auto* records = Field<const unsigned char*>(resource, 0x60);
        const auto group_index = Field<uint8_t>(edge, 0);
        if (!groups || !records || group_index >= 23) return nullptr;
        const auto* group = groups + group_index * 8;
        const auto index = Field<uint16_t>(group, 2);
        if (Field<uint16_t>(group, 0) != 2 || index >= Field<uint32_t>(resource, 0x68) / 2)
            return nullptr;
        const auto* next = records + index * 0x3c;
        const int animation = Field<int16_t>(next, 0);
        const int next_phase = Field<int16_t>(next, 4);
        if (!((animation == 45 && next_phase == 2) ||
              (animation == 46 && next_phase == 3) ||
              (animation == 37 && next_phase == 3))) return nullptr;
    }
    return branches + (phase == 3 || clip == 45 ? 73 : 57) * 8;
}

inline void ResetExtraJumpVerticalVelocity(void* actor) {
    // Native motion adds the carried vector at +0xa80 before integration.
    // Start the extra takeoff with the same zero Y as a stock double jump.
    // The native takeoff supplies the impulse and retains horizontal steering.
    constexpr float zero = 0.f;
    std::memcpy(static_cast<unsigned char*>(actor) + 0xa84, &zero, sizeof(zero));
}

inline const void* TryExtraJump(const void* context, const void* selected) {
    using JStarsMotionProbe::Field;
    if(!extra_jump_development_enabled)return selected;
    if (!JStarsMotionProbe::fast_r2_animations ||
        Field<uintptr_t>(context, 0) != base + 0x7aef10) return selected;
    const int id = Field<int>(context, 8);
    if (id < 0 || id >= JStarsMotionProbe::battle_entity_slots) return selected;
    const auto* actor = ActiveActor(context);
    if (!actor) return selected;
    using Character = int (__attribute__((sysv_abi)) *)(int);
    const int character = JStarsGuest::Cast<Character>(base + 0x3cd40)(id);
    const int player = JStarsMotionProbe::LocalBattlePlayer(id);
    if (player < 0) return selected;
    auto& state = air_jumps[id];
    const auto serial = JStarsMotionProbe::extra_jump_pads[player].cross_serial.load();
    if (state.owner != actor || state.character != character || state.player != player) {
        state = {actor, character, serial};
        state.player = player;
    }
    const bool pad_pressed = state.serial != serial;
    state.serial = serial;
    if (character != 36 && character != 38) return selected;
    const int action = Field<int>(actor, 0xb4);
    const int clip = Field<int>(actor, 0x158);
    const int phase = Field<int>(actor, 0x160);
    state.Update(action, clip, phase);
    const bool from_dash = character == 36 && state.air_run;
    const bool extra = action == 9 && state.used == 1 && !selected &&
        ((phase == 4 && (clip == 36 || clip == 64)) ||
         (phase == 5 && (clip == 37 || clip == 65)));
    if (!from_dash && !extra) return selected;
    const auto* record = Field<const void*>(context, 0x50);
    if (!record || Field<int16_t>(record, 0) != clip || Field<int16_t>(record, 4) != phase)
        return selected;
    const auto* input = JStarsMotionProbe::LocalBattleInput(id);
    if (!input) return selected;
    const bool native_jump = from_dash && selected && Field<uint32_t>(selected, 0) == 0x00090900;
    if (state.used >= 2)
        return native_jump && TsunaAirRunJumpBranch(context, clip, phase, selected) ? nullptr : selected;
    using Pressed = int (__attribute__((sysv_abi)) *)(const void*, int);
    if (!native_jump && !pad_pressed &&
        !Field<Pressed>(Field<const void*>(input, 0), 0x50)(input, character == 36 ? 15 : 17))
        return selected;
    using Stick = const float* (__attribute__((sysv_abi)) *)(const void*);
    const auto* stick = JStarsGuest::Cast<Stick>(base + 0x6c4f0)(input);
    const bool directed = stick && std::hypot(stick[0], stick[1]) > 0.000001f;
    const auto* branch = from_dash ? TsunaAirRunJumpBranch(context, clip, phase, selected)
                                  : ExtraJumpBranch(context, directed);
    if (branch) {
        if (from_dash) {
            // Action selectors in the dash runner resolve relative to that
            // runner. The live trace showed selector 9 starting action 16.
            // Dispatch the verified action-9 row after this runner returns.
            const auto* row = JStarsMotionProbe::NativeActionRow(id, 9);
            if (!row || Field<int>(row, 4) != 1) return selected;
            state.queued_jump = row;
            state.queued_direction = directed;
            return nullptr;
        }
        ++state.used;
        if (state.used == 2) {
            state.effect_launch = true;
            state.effect_saw_launch = false;
            state.effect_clip = -1;
            state.pending_starts = 0;
            state.effect_track = nullptr;
        }
        const auto carried_y = Field<uint32_t>(actor, 0xa84);
        if (state.used == 2) ResetExtraJumpVerticalVelocity(const_cast<void*>(actor));
        if (state.used == 2) {
            JStarsLatency::Record("replus_extra_air_jump_branch", id, character, clip);
            JStarsLatency::Record("extra_air_jump_old_vertical_velocity", id, carried_y, 0);
        }
        return branch;
    }
    JStarsLatency::Record("replus_extra_air_jump_branch_unavailable", id, character, clip);
    return selected;
}

inline void FinishAirRunJump(void* actor) {
    using JStarsMotionProbe::Field;
    const auto id = static_cast<unsigned>(Field<int>(actor, 8));
    if (id >= air_jumps.size()) return;
    auto& state = air_jumps[id];
    const auto* row = std::exchange(state.queued_jump, nullptr);
    if (!row || state.owner != actor || state.character != 36 || state.used >= 2 ||
        Field<int>(actor, 0xb4) != 11 || Field<int>(actor, 0x158) == 34) return;
    ++state.used;
    if (state.used == 2) {
        ResetExtraJumpVerticalVelocity(actor);
        state.effect_launch = true;
        state.effect_saw_launch = false;
        state.effect_clip = -1;
        state.pending_starts = 0;
        state.effect_track = nullptr;
    }
    // Group 0 re-runs the entry selector using the dash's input context.
    // The stock action-9 graph uses group 6 for directed launch and 7 for neutral.
    const int group = state.queued_direction ? 6 : 7;
    JStarsMotionProbe::DispatchActorAction(id, group, row);
    JStarsLatency::Record("replus_tsuna_air_run_jump_action9", id, group, state.used);
}

inline uint32_t JumpEffectStarts(const void* track, int character, int clip) {
    using JStarsMotionProbe::Field;
    const auto* resource = Field<const unsigned char*>(track, 0x10);
    const auto* records = Field<const unsigned char*>(track, 0x18);
    if (!resource || records != resource + 0x10) return 0;
    const auto count = Field<uint32_t>(resource, 0xc);
    const auto start = [&](unsigned index, float frame, int effect) {
        const auto* event = records + index * 0x18;
        return Field<float>(event, 0) == frame && Field<int16_t>(event, 4) == 0 &&
               Field<int16_t>(event, 6) == effect && Field<uint64_t>(event, 8) == 0 &&
               Field<int32_t>(event, 0x10) == -1;
    };
    // Tsuna's neutral and directional ascent start two effects at frame 0.
    // Taro's launch starts one at frame 10. Other commands remain native.
    if (character == 36 && (clip == 36 || clip == 64) && count == 8 &&
        start(0, 0.f, 29) && start(3, 0.f, 28)) return 0x09;
    if (character == 38 && clip == 35 && count == 2 && start(0, 10.f, 0)) return 0x01;
    return 0;
}

inline void __attribute__((sysv_abi)) ScheduleJumpEffects(void* track, int enabled, float time) {
    using JStarsMotionProbe::Field;
    using Schedule = void (__attribute__((sysv_abi)) *)(void*, int, float);
    JStarsGuest::Cast<Schedule>(effect_schedule.Original())(track, enabled, time);
    const auto id = static_cast<unsigned>(Field<int>(track, 8));
    if (id >= air_jumps.size()) return;
    auto& state = air_jumps[id];
    if ((!state.effect_launch && !state.pending_starts) ||
        Field<uintptr_t>(track, 0) != base + 0x7b1250) return;
    const auto* presentation = static_cast<const unsigned char*>(track) - 0x908;
    if (Field<uintptr_t>(presentation, 0) != base + 0x7b1490 ||
        Field<int>(presentation, 0xb78) != static_cast<int>(id)) return;
    const int clip = Field<int>(presentation, 0xb84);
    if (state.pending_starts && (track != state.effect_track || clip != state.effect_clip)) {
        state.pending_starts = 0;
        state.effect_track = nullptr;
    }
    if (!state.effect_launch) return;
    if (clip == 35) state.effect_saw_launch = true;
    if (!enabled || !state.effect_saw_launch || !std::isfinite(time) ||
        time < (state.character == 38 ? 10.f : 0.f)) return;
    const auto mask = JumpEffectStarts(track, state.character, clip);
    if (!mask) return;
    state.effect_launch = false;
    if (state.character == 36) {
        // Deliver the two authored starts at the new clip's first schedule.
        // Deferring to the frame-2 replay mixed the start and update events
        // for the same emitters, even though the dispatcher logged success.
        using Start = void (__attribute__((sysv_abi)) *)(void*, const void*);
        using Admit = int (__attribute__((sysv_abi)) *)(void*, const void*);
        using Suppressed = int (__attribute__((sysv_abi)) *)(int);
        if (JStarsGuest::Cast<Suppressed>(base + 0x3ef50)(1)) return;
        const auto fire = JStarsGuest::Cast<Start>(base + 0x4b4e0);
        const auto admit = JStarsGuest::Cast<Admit>(base + 0x4b480);
        const auto* records = Field<const unsigned char*>(track, 0x18);
        constexpr uint32_t one = 1, zero = 0;
        for (unsigned i : {0u, 3u}) {
            const auto* event = records + i * 0x18;
            if (!admit(track, event)) continue;
            fire(track, event);
            std::memcpy(static_cast<unsigned char*>(track) + 0x20 + i * sizeof(one),
                        &one, sizeof(one));
            std::memcpy(static_cast<unsigned char*>(track) + 0x120 + i * sizeof(zero),
                        &zero, sizeof(zero));
        }
        JStarsLatency::Record("replus_extra_jump_effect_started", id, clip, mask);
        return;
    }
    state.effect_clip = clip;
    state.pending_starts = mask;
    state.effect_track = track;
    JStarsLatency::Record("replus_extra_jump_effect_queued", id, clip, mask);
}

inline void __attribute__((sysv_abi)) DispatchJumpEffects(void* track) {
    using JStarsMotionProbe::Field;
    using Dispatch = void (__attribute__((sysv_abi)) *)(void*);
    using Suppressed = int (__attribute__((sysv_abi)) *)(int);
    const auto id = static_cast<unsigned>(Field<int>(track, 8));
    if (id < air_jumps.size()) {
        auto& state = air_jumps[id];
        if (state.pending_starts && state.effect_track == track &&
            JumpEffectStarts(track, state.character, state.effect_clip) == state.pending_starts &&
            !JStarsGuest::Cast<Suppressed>(base + 0x3ef50)(1)) {
            // The scheduler clears the pending array on each evaluation.
            // Keep only these verified start events until native dispatch;
            // its masks, registered callbacks and emitter ownership still apply.
            constexpr uint32_t one = 1;
            for (unsigned i = 0; i < 4; ++i)
                if (state.pending_starts & (1u << i))
                    std::memcpy(static_cast<unsigned char*>(track) + 0x120 + i * sizeof(one),
                                &one, sizeof(one));
            JStarsLatency::Record("replus_extra_jump_effect_dispatch", id, state.effect_clip,
                                  state.pending_starts);
            state.pending_starts = 0;
            state.effect_track = nullptr;
        }
    }
    JStarsGuest::Cast<Dispatch>(effect_dispatch.Original())(track);
}

struct SidestepInput {
    const void* actor{};
    int clip{-1};
    uint32_t buffered{};
    uint32_t queued_direction{};
    uint32_t launch_direction{};
    unsigned launch_updates{};
};
inline thread_local std::array<SidestepInput, JStarsMotionProbe::battle_entity_slots> sidestep_input{};
inline std::array<SidestepInput, JStarsMotionProbe::battle_entity_slots> online_sidestep_input{};
inline std::array<std::mutex, JStarsMotionProbe::battle_entity_slots> online_sidestep_mutexes;

template<class Visit>
inline auto WithSidestepInput(unsigned id, Visit visit) {
    if (JStarsGalleryReplayInput::SimulatedOnline()) {
        std::lock_guard lock(online_sidestep_mutexes[id]);
        return visit(online_sidestep_input[id]);
    }
    return visit(sidestep_input[id]);
}

inline void ResetOnlineSidestepInput() {
    for (unsigned id = 0; id < online_sidestep_input.size(); ++id) {
        std::lock_guard lock(online_sidestep_mutexes[id]);
        online_sidestep_input[id] = {};
    }
}

inline constexpr uint32_t SidestepDirections = 0x0f;
inline uint32_t (*tag_sidestep_direction)(int) = nullptr;
inline const void* (*auto_sidestep_branch)(const void*) = nullptr;
inline constexpr uint32_t SidestepGuard = 1u << 8;

inline const void* SidestepPlayerInput(int id) {
    const auto* input = JStarsMotionProbe::LocalBattleInput(id);
    if(!input)return nullptr;
    const auto role=JStarsGalleryReplayInput::EffectiveRole(id,JStarsMotionProbe::Field<int>(input,0x214),
                                                               JStarsMotionProbe::Field<int>(input,0x208));
    return JStarsGalleryReplayInput::Human(role.route,JStarsGalleryReplayInput::SimulatedOnline()) ? input : nullptr;
}

inline const unsigned char* SidestepDirectionBranch(const void* resource, const void* selector,
                                                     uint32_t directions) {
    using JStarsMotionProbe::Field;
    const auto first = std::countr_zero(directions & SidestepDirections);
    constexpr std::array clips{49, 51, 53, 55};
    if (first >= 4 || !resource || !selector) return nullptr;
    const auto* groups = Field<const unsigned char*>(resource, 0x10);
    const auto* branches = Field<const unsigned char*>(resource, 0x20);
    const auto* conditions = Field<const unsigned char*>(resource, 0x30);
    const auto* parameters = Field<const float*>(resource, 0x40);
    const auto* records = Field<const unsigned char*>(resource, 0x60);
    const auto group_count = Field<uint32_t>(resource, 0x18) / 2;
    const auto* rows = Field<const unsigned char*>(resource, 0x50);
    if (!groups || !branches || !conditions || !parameters || !records || !rows ||
        !Field<uint32_t>(resource, 0x58) || Field<int>(rows, 0) != 16) return nullptr;
    const auto start = Field<uint16_t>(selector, 4);
    if (Field<uint16_t>(selector, 0) != 0 || Field<uint16_t>(selector, 6) != 5 ||
        start + 5u > Field<uint32_t>(resource, 0x28) / 2) return nullptr;
    const auto* edge = branches + (start + first) * 8;
    const auto target = Field<uint8_t>(edge, 0);
    const auto condition = Field<uint16_t>(edge, 4);
    if (!target || target >= group_count || Field<uint8_t>(edge, 1) ||
        Field<uint16_t>(edge, 6) != 1 ||
        condition >= Field<uint32_t>(resource, 0x38) / 2) return nullptr;
    const auto* test = conditions + condition * 8;
    const auto param = Field<uint16_t>(test, 4);
    if (Field<uint32_t>(test, 0) != 2 || Field<uint16_t>(test, 6) != 2 ||
        param + 2u > Field<uint32_t>(resource, 0x48) / 2 ||
        parameters[param] != static_cast<float>(first) || parameters[param + 1] != 1.f)
        return nullptr;
    const auto* destination = groups + target * 8;
    const auto record = Field<uint16_t>(destination, 2);
    return Field<uint16_t>(destination, 0) == 2 &&
           record < Field<uint32_t>(resource, 0x68) / 2 &&
           Field<int16_t>(records + record * 60, 0) == clips[first] ? edge : nullptr;
}

inline const void* SelectHeldSidestepDirection(const void* context) {
    using JStarsMotionProbe::Field;
    if (Field<uintptr_t>(context, 0) != base + 0x7aef10) return nullptr;
    const auto id = static_cast<unsigned>(Field<int>(context, 8));
    if (id >= sidestep_input.size()) return nullptr;
    const auto* owner = WithSidestepInput(id, [](const SidestepInput& state) {
        return state.launch_updates ? state.actor : nullptr;
    });
    if (!owner || ActiveActor(context) != owner) return nullptr;
    uint32_t direction{};
    const auto* edge = WithSidestepInput(id, [&](SidestepInput& state) -> const unsigned char* {
        if (state.actor != owner || !state.launch_updates) return nullptr;
        const auto* candidate = SidestepDirectionBranch(Field<const void*>(context, 0x30),
                                                        Field<const void*>(context, 0x38),
                                                        state.launch_direction);
        if (candidate) {
            state.launch_updates = 0;
            direction = state.launch_direction;
        }
        return candidate;
    });
    if (edge) JStarsLatency::Record("sidestep_held_direction_branch", id, direction, Field<uint8_t>(edge, 0));
    return edge;
}

inline bool SidestepRecoveryExit(const void* context, const void* selected) {
    using JStarsMotionProbe::Field;
    if (!selected || Field<uint8_t>(selected, 0) != 0 ||
        Field<uint16_t>(selected, 6) != 1) return false;
    const auto* resource = Field<const void*>(context, 0x30);
    if (!resource) return false;
    const auto* conditions = Field<const unsigned char*>(resource, 0x30);
    const auto first = Field<uint16_t>(selected, 4);
    if (!conditions || first >= Field<uint32_t>(resource, 0x38) / 2) return false;
    const auto* condition = conditions + first * 8;
    // Only replace the authored animation-complete exit. Preserve attack,
    // dash and other transitions selected earlier by the native graph.
    return Field<uint32_t>(condition, 0) == 1 && Field<uint16_t>(condition, 6) == 0;
}

inline const void* QueueHeldSidestep(const void* context, const void* selected) {
    using JStarsMotionProbe::Field;
    if (!JStarsMotionProbe::fast_r2_animations ||
        Field<uintptr_t>(context, 0) != base + 0x7aef10)
        return selected;
    const int id = Field<int>(context, 8);
    if (static_cast<unsigned>(id) >= sidestep_input.size()) return selected;
    const auto* actor = ActiveActor(context);
    if (!actor) return selected;
    const auto* input = SidestepPlayerInput(id);
    const uint32_t held = input ? Field<uint32_t>(input, 0x21c) : 0;
    const int action = Field<int>(actor, 0xb4);
    const int clip = Field<int>(actor, 0x158);
    const bool stepping = JStarsMotionProbe::IsGuardSidestep(action, clip);
    const bool guarding = action == 1 && clip == 1;
    if (JStarsMotionProbe::StaminaBroken(id) || !(held & SidestepGuard) || (!stepping && !guarding)) {
        WithSidestepInput(id, [](SidestepInput& state) { state = {}; });
        return selected;
    }
    const auto* record = Field<const void*>(context, 0x50);
    if (!record || Field<int16_t>(record, 0) != clip) return selected;
    const bool recovered = stepping && (clip % 2 == 0) &&
                           SidestepRecoveryExit(context, selected);
    const bool allowed = recovered || (guarding && !selected);
    const uint32_t direction = held & SidestepDirections;
    const auto pressed = stepping ? Field<uint32_t>(input, 0x224) & SidestepDirections : 0;
    const auto requested = WithSidestepInput(id, [&](SidestepInput& state) {
        if (state.actor != actor) state = {actor};
        if (stepping && state.clip == clip && pressed) state.buffered = pressed;
        state.clip = clip;
        return allowed && !state.queued_direction && !state.launch_updates ?
            (direction ? direction : state.buffered) : 0;
    });
    if (!requested || !JStarsMotionProbe::NativeActionRow(id, 16)) return selected;
    const bool queued = WithSidestepInput(id, [&](SidestepInput& state) {
        if (state.actor != actor || state.clip != clip || state.queued_direction || state.launch_updates)
            return false;
        state.queued_direction = requested;
        state.buffered = 0;
        return true;
    });
    return queued ? nullptr : selected;
}

inline void FinishHeldSidestep(void* actor) {
    using JStarsMotionProbe::Field;
    const auto id = static_cast<unsigned>(Field<int>(actor, 8));
    if (id >= sidestep_input.size()) return;
    if (!WithSidestepInput(id, [actor](const SidestepInput& state) { return state.actor == actor; })) return;
    if (JStarsMotionProbe::StaminaBroken(id)) {
        WithSidestepInput(id, [actor](SidestepInput& state) {
            if (state.actor == actor) state = {};
        });
        return;
    }
    const auto [direction, queued_clip] = WithSidestepInput(id, [&](SidestepInput& state) {
        if (state.actor != actor) return std::pair{0u, -1};
        if (state.launch_updates) --state.launch_updates;
        return std::pair{std::exchange(state.queued_direction, 0u), state.clip};
    });
    if (!direction) return;
    const auto* input = SidestepPlayerInput(id);
    const int action = Field<int>(actor, 0xb4);
    const int clip = Field<int>(actor, 0x158);
    if (!input || !(Field<uint32_t>(input, 0x21c) & SidestepGuard) || clip != queued_clip ||
        (!(action == 1 && clip == 1) && !JStarsMotionProbe::IsGuardSidestep(action, clip))) return;
    const auto* row = JStarsMotionProbe::NativeActionRow(id, 16);
    if (!row) return;
    const bool armed = WithSidestepInput(id, [&](SidestepInput& state) {
        if (state.actor != actor || state.clip != clip || state.launch_updates) return false;
        state.clip = -1;
        state.launch_direction = direction;
        state.launch_updates = 3;
        return true;
    });
    if (!armed) return;
    // 0x89940 passes this argument to 0x89fe0 as an outgoing edge index
    // on the entry node. Edge 0 reaches the native direction selector.
    JStarsMotionProbe::DispatchActorAction(id, 0, row);
    JStarsLatency::Record("sidestep_held_action16", id, clip, direction);
}

inline void FinishMovementActions(void* actor) {
    FinishAirRunJump(actor);
    JStarsTsunaAir::FinishMovement(actor);
    FinishHeldSidestep(actor);
}

inline const void* __attribute__((sysv_abi)) SelectDashBranch(void* context) {
    using JStarsMotionProbe::Field;
    using Lookup = void* (__attribute__((sysv_abi)) *)(int);
    using Select = const void* (__attribute__((sysv_abi)) *)(void*);
    if(const auto direction=JStarsNarutoClone::RetreatDirection(context))
        if(const auto* edge=SidestepDirectionBranch(Field<const void*>(context,0x30),
                                                   Field<const void*>(context,0x38),direction))return edge;
    if (tag_sidestep_direction && Field<uintptr_t>(context, 0) == base + 0x7aef10) {
        const int id=Field<int>(context, 8);
        const auto direction = tag_sidestep_direction(id);
        if (direction)
            if (const auto* edge = SidestepDirectionBranch(Field<const void*>(context, 0x30),
                                                          Field<const void*>(context, 0x38), direction)) {
                std::printf("JSTARS_TAG sidestep-branch actor=%d direction=%s\n",id,direction==2?"backward":"forward");
                std::fflush(stdout);
                return edge;
            }
    }
    if (auto_sidestep_branch)
        if (const auto* direction = auto_sidestep_branch(context)) return direction;
    // Original Auto-LockOn shares only the native sidestep selector. It must
    // not opt Original into Re:+ dash, jump or recovery changes.
    if (!dash_enabled && !standing_enabled && !JStarsMotionProbe::fast_r2_animations)
        return JStarsGuest::Cast<Select>(dash_transition.Original())(context);
    if (const auto* direction = SelectHeldSidestepDirection(context)) return direction;
    if (standing_enabled)
        if (const auto* uppercut = JStarsTsunaDashUppercut::Select(context)) return uppercut;
    if (const auto* branch = FindDashAdvance(context)) {
        const int id = Field<int>(context, 8);
        const auto* controller = JStarsGuest::Cast<Lookup>(base + 0x3bb30)(id);
        if (controller && Field<uintptr_t>(controller, 0) == base + 0x7b13c0) {
            const auto* actor = Field<const void*>(controller, 0x28);
            if (MatchesStartup(actor, context, 11, 1)) {
                const auto* jump = TryExtraJump(context, branch);
                if (jump != branch) return jump;
                JStarsLatency::Record("dash_transition_advanced", id, 1, 2);
                return branch;
            }
        }
    }
    const auto* pose = Field<const void*>(context, 0x50);
    if (pose && (Field<int16_t>(pose, 0) == 57 || Field<int16_t>(pose, 0) == 58))
        if (const auto* cancel = JStarsTsunaAir::SelectDodgeCancel(context, ActiveActor(context))) return cancel;
    const auto* selected = JStarsGuest::Cast<Select>(dash_transition.Original())(context);
    if (JStarsMotionProbe::select_character_branch) {
        const auto* character_branch = JStarsMotionProbe::select_character_branch(context, selected);
        if (character_branch != selected) return character_branch;
    }
    // Suppress a premature phase exit before 89A60 sends event 1F and clears
    // its hitboxes. Returning no edge here also leaves the phase clock live.
    if (JStarsMotionProbe::defer_action_branch && selected &&
        JStarsMotionProbe::defer_action_branch(context, selected)) return nullptr;
    if (const auto* step = QueueHeldSidestep(context, selected); step != selected) return step;
    if (const auto* jump = TryExtraJump(context, selected); jump != selected) return jump;
    if (!JStarsNarutoClone::persist_after_combo) return selected;
    JStarsMotionProbe::TraceGuardSquareSelector(context, selected);
    JStarsNarutoClone::TraceBorrowedCloneExit(context, selected);
    const auto* branch = JStarsNarutoClone::KeepAfterCombo(context, selected);
    if (branch != selected)
        JStarsLatency::Record("naruto_clone_combo_return_to_idle", Field<int>(context, 8),
                              Field<int16_t>(Field<const void*>(context, 0x50), 0), 3);
    return branch;
}

inline bool MomotaroGroundImpact(const void* actor, const void* context) {
    using JStarsMotionProbe::Field;
    using Character = int (__attribute__((sysv_abi)) *)(int);
    if (!actor || Field<int>(actor, 0xb4) != 44 || Field<int>(actor, 0x158) != 146 ||
        Field<int>(actor, 0x16c) != 103 ||
        JStarsGuest::Cast<Character>(base + 0x3cd40)(Field<int>(actor, 8)) != 34)
        return false;
    const auto* resource = Field<const void*>(context, 0x30);
    const auto* group = Field<const void*>(context, 0x38);
    const auto* record = Field<const void*>(context, 0x50);
    if (!resource || !group || !record || Field<uint16_t>(group, 0) != 2 ||
        Field<uint16_t>(group, 6) != 1 || Field<int16_t>(record, 0) != 146 ||
        Field<int16_t>(record, 10) != 103) return false;
    const auto* branches = Field<const unsigned char*>(resource, 0x20);
    const auto* conditions = Field<const unsigned char*>(resource, 0x30);
    const auto edge = Field<uint16_t>(group, 4);
    if (!branches || !conditions || edge >= Field<uint32_t>(resource, 0x28) / 2)
        return false;
    const auto* branch = branches + edge * 8;
    const auto first = Field<uint16_t>(branch, 4);
    // The native evaluator reaches condition 1 only after condition 9 passes.
    return Field<uint32_t>(branch, 0) == 0xffff0003u && Field<uint16_t>(branch, 6) == 2 &&
           static_cast<uint32_t>(first) + 1 < Field<uint32_t>(resource, 0x38) / 2 &&
           Field<uint32_t>(conditions + first * 8, 0) == 9 &&
           Field<uint32_t>(conditions + (first + 1) * 8, 0) == 1;
}

struct ImpactContact {
    const void* context{};
    float elapsed{};
};
inline thread_local std::array<ImpactContact, 24> momotaro_contacts{};

inline int __attribute__((sysv_abi)) AnimationFinished(void*, const void* context,
                                                        int, const void*) {
    using JStarsMotionProbe::Field;
    using Lookup = void* (__attribute__((sysv_abi)) *)(int);
    using Finished = int (__attribute__((sysv_abi)) *)(void*);
    using Elapsed = float (__attribute__((sysv_abi)) *)(const void*);
    const int id = Field<int>(context, 8);
    auto* animation = JStarsGuest::Cast<Lookup>(base + 0x3bbc0)(id);
    if (!animation) return 0;
    const auto vtable = Field<uintptr_t>(animation, 0);
    const int finished = Field<Finished>(reinterpret_cast<void*>(vtable), 0x28)(animation);
    if (finished || reinterpret_cast<uintptr_t>(__builtin_return_address(0)) != base + 0x259f2)
        return finished;
    const auto* clock = static_cast<const unsigned char*>(context) + 0x10;
    const float elapsed = JStarsGuest::Cast<Elapsed>(base + 0x2f2c50)(clock);
    if (standing_enabled && MomotaroGroundImpact(ActiveActor(context), context)) {
        // Condition 9 has passed. Keep the attack record alive for one
        // simulation update so collision can sample it on the ground.
        if (id >= 0 && static_cast<size_t>(id) < momotaro_contacts.size()) {
            auto& contact = momotaro_contacts[id];
            if (contact.context != context || elapsed < contact.elapsed) {
                contact = {context, elapsed};
                return 0;
            }
            if (elapsed <= contact.elapsed) return 0;
            contact = {};
        }
        JStarsLatency::Record("momo_aerial_impact_advanced", id, 44, 147);
        return 1;
    }
    if (JStarsMotionProbe::FinishAcceleratedDashAnimation(context, elapsed)) {
        JStarsLatency::Record("r2_animation_finish_advanced", id, std::bit_cast<uint32_t>(elapsed), 0);
        return 1;
    }
    if (!standing_enabled || !AtWalkingTakeoff(elapsed)) return 0;
    const auto* actor = ActiveActor(context);
    // The short recovery accepted a run after about 171 ms in the reference
    // trace. Use five authored 30 Hz steps for the jump-owned landing exit.
    if (elapsed >= 5.f / 30.f - 0.000001f && JumpLandingRecovery(actor, context)) {
        JStarsLatency::Record("jump_landing_advanced", id, Field<int>(actor, 0xb4),
                              std::bit_cast<uint32_t>(elapsed));
        return 1;
    }
    if (!StandingJumpStartup(actor, context)) return 0;
    JStarsLatency::Record("standing_jump_advanced", id, std::bit_cast<uint32_t>(elapsed),
                          Field<int>(actor, 0x158));
    return 1;
}

inline void Prepare(uintptr_t address, size_t size) {
    base = address;
    JStarsNarutoClone::Prepare(address, size);
    const auto install = [&](JStarsTraining::EntryHook& hook, size_t rva, const char* prefix,
                             uintptr_t callback, const char* owner) {
        auto patch = hook.Prepare(base, size, rva, JStarsMods::Hex(prefix), callback);
        patch.owner = owner;
        auto& patches = JStarsMods::plan.patches;
        patches.insert(std::lower_bound(patches.begin(), patches.end(), rva,
            [](const auto& p, size_t location) { return p.rva < location; }), std::move(patch));
    };
    if (dash_enabled || tag_sidestep_direction) {
        JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&ResetOnlineSidestepInput),
                           "Re:+ online held sidestep reset");
        if (!dash_transition.Size())
            install(dash_transition, 0x8a0e0, "554889e5415741564154534883ec20",
                    JStarsGuest::Address(&SelectDashBranch), "replus:dash-movement-transition");
        if (JStarsMotionProbe::fast_r2_animations) {
            JStarsMotionProbe::after_motion = &FinishMovementActions;
            if constexpr(extra_jump_development_enabled){
            install(effect_schedule, 0x4b2c0, "554889e54156534883ec104189f6",
                    JStarsGuest::Address(&ScheduleJumpEffects), "replus:extra-jump-effects");
            install(effect_dispatch, 0x4b360, "554889e54157415653504989ffbf01000000",
                    JStarsGuest::Address(&DispatchJumpEffects), "replus:extra-jump-effects");
            }
        }
    }
    if (!standing_enabled) return;
    JStarsTsunaAir::Prepare(address, size);
    JStarsTsunaUltimate::Prepare();
    // Complete, decoded predicate body. The callback preserves its native
    // component lookup and virtual predicate before applying the scoped cap.
    auto before = JStarsMods::Hex("554889e58b7e08e8045b01004885c0740a488b084889c75dff612831c05dc3");
    std::vector<unsigned char> after(before.size(), 0x90);
    after[0] = 0xff;
    after[1] = 0x25;
    std::fill_n(after.data() + 2, 4, 0);
    const auto callback = JStarsGuest::Address(&AnimationFinished);
    std::memcpy(after.data() + 6, &callback, sizeof(callback));
    auto& patches = JStarsMods::plan.patches;
    constexpr size_t rva = 0x260b0;
    patches.insert(std::lower_bound(patches.begin(), patches.end(), rva,
        [](const auto& p, size_t location) { return p.rva < location; }),
        {"replus:movement-startup", rva, std::move(before), std::move(after)});
}
}
