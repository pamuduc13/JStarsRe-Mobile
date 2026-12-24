// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include <bit>
#include <cmath>
#include <numbers>
#include <optional>
#include <mutex>
#include "network_gameplay_input.hpp"
#include "replus_dash.hpp"
#include "replus_jump_startup.hpp"
#include "replus_tsuna_specials.hpp"

namespace JStarsAirYaw {
inline bool enabled{};
inline bool run_enabled{};
inline uintptr_t base{};
inline JStarsTraining::EntryHook facing_setter, target_facing;
using Lookup = void* (__attribute__((sysv_abi)) *)(int);
using GroundTurn = void (__attribute__((sysv_abi)) *)(void*, int);
using Forward = void (__attribute__((sysv_abi)) *)(void*, float*);
using SetFacing = void (__attribute__((sysv_abi)) *)(void*, const float*);
using GetStick = const float* (__attribute__((sysv_abi)) *)(void*);

enum class TurnMode { Air, Run, Dash };

struct TurnRequest {
    void* transform;
    int actor;
    float step;
    TurnMode mode;
    float target{};
    bool has_target{};
};
inline thread_local TurnRequest* request{};
inline constexpr float air_rate = 540.f;
inline constexpr float run_rate = 360.f;
inline constexpr float dash_rate = 90.f;
inline constexpr float air_drift_speed = 6.f;
inline constexpr float tsuna_air_acceleration = 60.f;

inline float Yaw(float x, float z) { return std::atan2(x, z); }
inline float Approach(float current, float target, float step, float degrees_per_second) {
    constexpr float pi = std::numbers::pi_v<float>;
    const float limit = degrees_per_second * (pi / 180.f) * step;
    const float delta = std::remainder(target - current, 2.f * pi);
    return current + std::clamp(delta, -limit, limit);
}
inline int64_t Bits(float value) { return std::bit_cast<uint32_t>(value); }

inline void ApplyTurn(const TurnRequest& turn, float rate_scale = 1.f) {
    if (!turn.has_target) return;
    alignas(16) float current[4]{};
    const auto read = JStarsGuest::Cast<Forward>(base + 0x62360);
    read(turn.transform, current);
    const float from = Yaw(current[0], current[2]);
    if (!std::isfinite(from) || !(std::hypot(current[0], current[2]) > 0.01f)) return;
    const float rate = turn.mode == TurnMode::Air ? air_rate :
                       turn.mode == TurnMode::Dash ? dash_rate : run_rate;
    const float yaw = Approach(from, turn.target, turn.step, rate * rate_scale);
    alignas(16) const float direction[]{std::sin(yaw), 0.f, std::cos(yaw), 0.f};
    JStarsGuest::Cast<SetFacing>(facing_setter.Original())(turn.transform, direction);
    if (JStarsMotionProbe::enabled) {
        read(turn.transform, current);
        const auto actual = Bits(Yaw(current[0], current[2]));
        if (turn.mode == TurnMode::Air) {
            JStarsLatency::Record("air_yaw_current_target", turn.actor, Bits(from), Bits(turn.target));
            JStarsLatency::Record("air_yaw_applied", turn.actor, actual, Bits(yaw));
        } else {
            JStarsLatency::Record(turn.mode == TurnMode::Dash ? "dash_yaw_applied" :
                                  "run_yaw_applied", turn.actor, actual, Bits(from));
        }
    }
}

inline bool (*tag_entry_facing)(uintptr_t,std::array<float,4>&){};

inline void __attribute__((sysv_abi)) Face(void* transform, const float* desired) {
    auto original = JStarsGuest::Cast<SetFacing>(facing_setter.Original());
    alignas(16) std::array<float,4> tag_facing;
    if(tag_entry_facing && tag_entry_facing(reinterpret_cast<uintptr_t>(transform),tag_facing)){
        original(transform,tag_facing.data());
        return;
    }
    if (request && request->transform == transform &&
        reinterpret_cast<uintptr_t>(__builtin_return_address(0)) == base + 0x2e91d) {
        const float to = Yaw(desired[0], desired[2]);
        if (std::isfinite(to) && std::hypot(desired[0], desired[2]) > 0.01f) {
            request->target = to;
            request->has_target = true;
            if (request->mode != TurnMode::Air) ApplyTurn(*request);
        }
        return; // Degenerate camera or transform vector. Retain existing facing.
    }
    original(transform, desired);
}

inline bool IsJump(int action) { return action == 8 || action == 9; }

inline constexpr bool IsNormalAerialAttack(int action, int animation) {
    return (action == 44 || action == 45) && animation >= 145 && animation <= 150;
}

inline bool IsFreeAirSquare(int id, int action, int animation) {
    // The command banks bind ordinary jump Square to 46 for both fighters.
    // The prior jump clip can still be visible on the first action tick.
    if (action != 46 || animation < 0 || animation == 34 ||
        static_cast<unsigned>(id) >= JStarsMotionProbe::battle_entity_slots) return false;
    using Character = int (__attribute__((sysv_abi)) *)(int);
    const int character = JStarsGuest::Cast<Character>(base + 0x3cd40)(id);
    return character == JStarsTsunaAir::Character || character == 7;
}

inline bool EligibleAction(int action, int phase, int descriptor, bool air, int animation = -1) {
    // The jump and double-jump action records both use phases 4 and 5
    // for airborne locomotion. Phase 0 retains the authored launch.
    if (air) return IsJump(action) && (phase == 4 || phase == 5);
    // Naruto's dash script switches to run animation 39 while action 11
    // remains active. Record 42 follows facing, like the opening record 12.
    // Record 43 is the target-directed counterpart of record 24.
    return (action == 10 && (descriptor == 5 || descriptor == 6)) ||
           (action == 11 && (descriptor == 12 ||
                             (phase == 2 && animation == 39 && descriptor == 42)));
}

struct TurnInput {
    void* transform{};
    const float* stick{};
    int actor{};
    float step{};
    bool sidestep{};
    bool dash_recovery{};
};

inline bool IsAirDashExit(int action, int phase, int animation) {
    return action == 11 && phase == 3 && animation == 46;
}

struct AirDashRecovery {
    const void* owner{};
    bool active{};
    bool flying_loop{};

    bool Update(const void* actor, int action, int phase, int animation) {
        if (owner != actor) {
            owner = actor;
            active = false;
            flying_loop = false;
        }
        const bool falling = (action == 11 && phase == 3 && (animation == 33 || animation == 37)) ||
                             (action == 22 && phase == 0 && animation == 33);
        active = IsAirDashExit(action, phase, animation) || ((active || flying_loop) && falling);
        flying_loop = action == 13 && phase == 0 && animation == 45;
        return active;
    }
};

inline thread_local std::array<AirDashRecovery, JStarsMotionProbe::battle_entity_slots> dash_recoveries;
// Recovery continuity describes the actor, not the worker executing this tick.
// Offline keeps its accepted TLS behavior; synchronized battles share history.
inline std::array<AirDashRecovery, JStarsMotionProbe::battle_entity_slots> network_dash_recoveries;
inline std::array<std::mutex, JStarsMotionProbe::battle_entity_slots> network_dash_recovery_mutexes;
inline bool UpdateDashRecovery(int id,const void* actor,int action,int phase,int animation) {
    if(static_cast<unsigned>(id)>=dash_recoveries.size())return false;
    if(JStarsGalleryReplayInput::SimulatedOnline()){
        std::lock_guard lock(network_dash_recovery_mutexes[id]);
        return network_dash_recoveries[id].Update(actor,action,phase,animation);
    }
    return dash_recoveries[id].Update(actor,action,phase,animation);
}

inline TurnInput ReadTurnInput(void* actor, bool air) {
    using JStarsMotionProbe::Field;
    const auto id = Field<int>(actor, 8);
    const auto action = Field<int>(actor, 0xb4);
    const auto phase = Field<int>(actor, 0x160);
    const auto step = Field<float>(actor, 0xbe4);
    if (air && JStarsMotionProbe::enabled && IsJump(action))
        JStarsLatency::Record(action == 8 ? "air_yaw_tick_phase" : "double_jump_tick_phase",
                              id, phase, Field<int>(actor, 0x16c));
    const int animation = Field<int>(actor, 0x158);
    const int descriptor = Field<int>(actor, 0x16c);
    const bool dash_recovery = air && enabled && id >= 0 && id < JStarsMotionProbe::battle_entity_slots &&
        UpdateDashRecovery(id,actor,action,phase,animation);
    using Character = int (__attribute__((sysv_abi)) *)(int);
    const bool sidestep = air && enabled && phase == 0 &&
        id >= 0 && id < JStarsMotionProbe::battle_entity_slots &&
        JStarsMotionProbe::IsTsunaAirSidestep(action, animation, descriptor, 36) &&
        JStarsGuest::Cast<Character>(base + 0x3cd40)(id) == 36;
    if (!(sidestep || dash_recovery || EligibleAction(action, phase, descriptor, air, animation) ||
          (air && enabled && (IsNormalAerialAttack(action, animation) ||
                             IsFreeAirSquare(id, action, animation)))) ||
        !(step > 0.f && step <= 0.05f) || request) return {};
    auto* input = JStarsGuest::Cast<Lookup>(base + 0x3b7d0)(id);
    // Native local-controller input class. AI/wrapper input keeps its original behavior.
    if (!input || Field<uintptr_t>(input, 0) != base + 0x7b1e20) return {};
    auto* transform = JStarsGuest::Cast<Lookup>(base + 0x3b710)(id);
    if (!transform || Field<uintptr_t>(transform, 0) != base + 0x7b1840) return {};
    return {transform, JStarsGuest::Cast<GetStick>(base + 0x6c4f0)(input), id, step, sidestep, dash_recovery};
}

inline bool HasDirection(const float* stick) {
    return stick && std::isfinite(stick[0]) && std::isfinite(stick[1]) &&
           std::hypot(stick[0], stick[1]) > 0.000001f;
}

inline TurnRequest ReadTarget(void* actor, const TurnInput& input, TurnMode mode) {
    TurnRequest turn{input.transform, input.actor, input.step, mode};
    if (!HasDirection(input.stick)) return turn;
    request = &turn;
    JStarsGuest::Cast<GroundTurn>(base + 0x2cdf0)(actor, 0);
    request = nullptr;
    return turn;
}

struct AirMotion {
    const void* actor;
    const TurnRequest& turn;
    bool neutral;
    bool attack;
    bool sidestep{};
    float dash_drift_speed{};
    std::optional<float> commanded_speed{};
};
inline thread_local const AirMotion* air_motion{};

enum class TsunaPursuit { None, Approach, UppercutWindup, FirstStrike, Followup, Windup, Strike, FinisherWindup, Finisher };

inline TsunaPursuit TsunaPursuitPhase(const void* actor) {
    using JStarsMotionProbe::Field;
    const int action = Field<int>(actor, 0xb4);
    const int movement = Field<int>(actor, 0x16c);
    if (action == JStarsTsunaSpecials::SupportUpCircle) {
        // L2 Assist uses the auxiliary animation bank. Tag Attack maps those
        // clips into the reserve fighter's primary bank and clears the auxiliary clip.
        int clip = Field<int>(actor, 0x15c);
        if (clip == -1) {
            const int primary = Field<int>(actor, 0x158);
            if (primary >= 334 && primary <= 342) clip = primary - 318;
        }
        if (clip == 16 && movement == 114) return TsunaPursuit::Approach;
        if (clip == 18 && movement == -1) return TsunaPursuit::FirstStrike;
        if (clip == 16 && movement == 115) return TsunaPursuit::Followup;
        if (clip == 20 && movement == 116) return TsunaPursuit::Windup;
        if (clip == 21 && movement == 0) return TsunaPursuit::Strike;
        if (clip == 23 && movement == -1) return TsunaPursuit::FinisherWindup;
        if (clip == 24 && movement == 117) return TsunaPursuit::Finisher;
        return TsunaPursuit::None;
    }
    if (action != JStarsTsunaSpecials::UpCircleAction) return TsunaPursuit::None;
    const int clip = Field<int>(actor, 0x158);
    if ((clip == 332 && (movement == 114 || movement == 119)) ||
        (clip == 334 && movement == 114)) return TsunaPursuit::Approach;
    if (clip == 335 && movement == -1) return TsunaPursuit::UppercutWindup;
    if (clip == 336 && movement == -1) return TsunaPursuit::FirstStrike;
    if (clip == 334 && movement == 115) return TsunaPursuit::Followup;
    if (clip == 338 && movement == 116) return TsunaPursuit::Windup;
    if (clip == 339 && movement == 0) return TsunaPursuit::Strike;
    if (clip == 341 && movement == 0) return TsunaPursuit::FinisherWindup;
    if (clip == 342 && movement == 117) return TsunaPursuit::Finisher;
    return TsunaPursuit::None;
}

inline bool IsTsunaPursuitActor(const void* actor) {
    const int id = JStarsMotionProbe::Field<int>(actor, 8);
    using Character = int (__attribute__((sysv_abi)) *)(int);
    return static_cast<unsigned>(id) < JStarsMotionProbe::battle_entity_slots &&
        JStarsGuest::Cast<Character>(base + 0x3cd40)(id) == JStarsTsunaAir::Character;
}

inline bool OwnsAirHorizontalDisplacement(const void* actor) {
    if (air_motion && air_motion->actor == actor && air_motion->commanded_speed) return true;
    const auto phase = TsunaPursuitPhase(actor);
    return phase != TsunaPursuit::None && phase != TsunaPursuit::Approach &&
           phase != TsunaPursuit::FirstStrike && IsTsunaPursuitActor(actor);
}

struct SidestepHeading {
    const void* actor{};
    const void* transform{};
    int clip{};
    std::optional<float> yaw;

    void Begin(const void* owner, const void* current_transform, int animation) {
        if (actor != owner || transform != current_transform || (clip == 58 && animation == 57))
            yaw.reset();
        actor = owner;
        transform = current_transform;
        clip = animation;
    }
};
inline thread_local std::array<SidestepHeading, JStarsMotionProbe::battle_entity_slots> sidestep_headings;
inline std::array<SidestepHeading, JStarsMotionProbe::battle_entity_slots> online_sidestep_headings;

template<class Visit>
inline auto WithSidestepHeading(size_t id, Visit visit) {
    if (JStarsGalleryReplayInput::SimulatedOnline()) {
        std::lock_guard lock(network_dash_recovery_mutexes[id]);
        return visit(online_sidestep_headings[id]);
    }
    return visit(sidestep_headings[id]);
}

inline void ResetOnlineSteering() {
    for (size_t id = 0; id < network_dash_recoveries.size(); ++id) {
        std::lock_guard lock(network_dash_recovery_mutexes[id]);
        network_dash_recoveries[id] = {};
        online_sidestep_headings[id] = {};
    }
}

inline bool RedirectSidestep(std::array<float, 4>& proposed, float yaw) {
    const float length = std::hypot(proposed[0], proposed[2]);
    if (!std::isfinite(length) || !std::isfinite(yaw)) return false;
    proposed[0] = std::sin(yaw) * length;
    proposed[2] = std::cos(yaw) * length;
    return true;
}

inline bool RedirectMomentum(std::array<float, 4>& proposed, float x, float z,
                             float step, float target) {
    const float speed = std::hypot(x, z);
    if (!(speed > 0.00001f) || !std::isfinite(speed)) return false;
    proposed[0] += (std::sin(target) * speed - x) * step;
    proposed[2] += (std::cos(target) * speed - z) * step;
    return true;
}

inline bool RemoveCarriedMomentum(std::array<float, 4>& proposed, float x, float z, float step) {
    if (!std::isfinite(x) || !std::isfinite(z)) return false;
    proposed[0] -= x * step;
    proposed[2] -= z * step;
    return true;
}

inline bool NativeGokuChase(const void* actor) {
    using JStarsMotionProbe::Field;
    // Goku's Square finisher routes Cross into jump group 3: clip 62,
    // movement 101 (target-directed mode 6). Its launch velocity is part of
    // the chase, including with a neutral stick. Free-jump steering used to
    // subtract that velocity, leaving only the slower descriptor contribution.
    if (Field<int>(actor, 0xb4) != 8 || Field<int>(actor, 0x158) != 62 ||
        Field<int>(actor, 0x16c) != 101) return false;
    const auto* movement = Field<const void*>(actor, 0xa68);
    const int id = Field<int>(actor, 8);
    using Character = int (__attribute__((sysv_abi)) *)(int);
    return movement && Field<int>(movement, 4) == 6 &&
        static_cast<unsigned>(id) < JStarsMotionProbe::battle_entity_slots &&
        JStarsGuest::Cast<Character>(base + 0x3cd40)(id) == 7;
}

inline int TsunaPursuitTarget(const void* actor, TsunaPursuit phase) {
    using JStarsMotionProbe::Field;
    const int id = Field<int>(actor, 8);
    const int action = Field<int>(actor, 0xb4);
    if (phase != TsunaPursuit::Approach && phase != TsunaPursuit::UppercutWindup &&
        phase != TsunaPursuit::FirstStrike) {
        const int victim = JStarsTsunaSpecials::ConfirmedTarget(id, action);
        if (victim >= 0) return victim;
    }
    const int target = JStarsReplus::LockedTarget(id);
    if (target >= 0 || action != JStarsTsunaSpecials::SupportUpCircle) return target;
    const int assist_target = JStarsTsunaSpecials::AssistTarget(id);
    if (assist_target < 0) return -1;
    using Flag = int(__attribute__((sysv_abi))*)(int,int);
    const auto flag = JStarsGuest::Cast<Flag>(base + 0x40220);
    return !flag(assist_target, 5) && !flag(assist_target, 14) ? assist_target : -1;
}

inline bool FaceTsunaStrike(int id, float x, float z) {
    const float distance = std::hypot(x, z);
    if (!(distance > .01f) || !std::isfinite(distance)) return false;
    auto* transform = JStarsGuest::Cast<Lookup>(base + 0x3b710)(id);
    if (!transform || JStarsMotionProbe::Field<uintptr_t>(transform, 0) != base + 0x7b1840)
        return false;
    alignas(16) const float direction[]{x / distance, 0.f, z / distance, 0.f};
    JStarsGuest::Cast<SetFacing>(base + 0x625e0)(transform, direction);
    return true;
}

inline std::optional<std::array<float, 2>> TsunaCrossoverHeading(const void* actor, int victim,
        const JStarsMotionProbe::CloneTransform& player, float x, float z, bool require_second_hit) {
    using JStarsMotionProbe::Field;
    const bool separated = std::hypot(x, z) > .05f;
    return JStarsTsunaSpecials::CrossoverHeading(Field<int>(actor, 8), Field<int>(actor, 0xb4), victim,
        separated ? x : player[8], separated ? z : player[10], require_second_hit);
}

inline void __attribute__((sysv_abi)) FaceAttackTarget(void* actor) {
    using namespace JStarsMotionProbe;
    const int id = Field<int>(actor, 8);
    const auto phase = TsunaPursuitPhase(actor);
    if (phase != TsunaPursuit::None && IsTsunaPursuitActor(actor)) {
        const int target = TsunaPursuitTarget(actor, phase);
        alignas(16) CloneTransform source{}, victim{};
        if (target >= 0 && ReadCloneTransform(id, source) && ReadCloneTransform(target, victim)) {
            // The movement step turns first contact at a bounded rate.
            // Native attack-facing would otherwise snap to the target here.
            if (phase == TsunaPursuit::Approach || phase == TsunaPursuit::UppercutWindup ||
                phase == TsunaPursuit::FirstStrike) return;
            const float x = victim[12] - source[12], z = victim[14] - source[14];
            if (phase == TsunaPursuit::Strike) {
                if (const auto heading = TsunaCrossoverHeading(actor, target, source, x, z, true);
                    heading && FaceTsunaStrike(id, (*heading)[0], (*heading)[1])) return;
            }
            if (FaceTsunaStrike(id, x, z)) return;
        }
    }
    // A steerable Air Square keeps its stick-controlled facing.
    if (IsFreeAirSquare(id, Field<int>(actor, 0xb4), Field<int>(actor, 0x158)) &&
        LocalBattleInput(id)) return;
    JStarsGuest::Cast<Update>(target_facing.Original())(actor);
}

inline void AlignTsunaStrikeHeight(float& vertical, float y, float range, float step) {
    if (range > 5.f) return;
    const float error = y - vertical;
    const float lift_cap = 10.f * step;
    vertical += std::clamp(error * (14.f * step), -lift_cap, lift_cap);
}

inline void AlignTsunaStrike(std::array<float, 4>& proposed, float x, float y, float z, float step) {
    const float range = std::hypot(x, z);
    // Both attack records offset their hit volume along Tsuna's facing.
    // As the strike begins, keep the target inside that reach even if
    // inherited momentum would have carried Tsuna past the opponent.
    constexpr float strike_gap = JStarsTsunaSpecials::ChaseStrikeReach - .2f;
    constexpr float max_tracking_speed = 22.f;
    const float blend = std::min(1.f, 20.f * step);
    const float travel = range > .01f
        ? std::clamp(range - strike_gap, -max_tracking_speed * step, max_tracking_speed * step) / range
        : 0.f;
    proposed[0] = std::lerp(proposed[0], x * travel, blend);
    proposed[2] = std::lerp(proposed[2], z * travel, blend);
    if (range > .01f) {
        const float direction_x = x / range, direction_z = z / range;
        const float forwards = proposed[0] * direction_x + proposed[2] * direction_z;
        const float excess = std::max(0.f, forwards - std::max(0.f, range - .25f));
        proposed[0] -= excess * direction_x;
        proposed[2] -= excess * direction_z;
    }
    AlignTsunaStrikeHeight(proposed[1], y, range, step);
}

inline bool CrossTsunaTarget(const void* actor, int target, TsunaPursuit phase,
                             const JStarsMotionProbe::CloneTransform& player,
                             const JStarsMotionProbe::CloneTransform& opponent,
                             float step, std::array<float, 4>& proposed) {
    using JStarsMotionProbe::Field;
    const int id = Field<int>(actor, 8), action = Field<int>(actor, 0xb4);
    const float x = opponent[12] - player[12], z = opponent[14] - player[14];
    // The rear-facing paired contact lives late in the second-hit pose.
    // Start crossing after the damage confirms, before waiting for that contact.
    const bool second_pose = phase == TsunaPursuit::Strike;
    const auto heading = TsunaCrossoverHeading(actor, target, player, x, z, second_pose);
    if (!heading) return false;

    constexpr float speed = 22.f;
    const float gap = action == JStarsTsunaSpecials::SupportUpCircle ? .8f : 1.f;
    const float goal_x = x + (*heading)[0] * gap, goal_z = z + (*heading)[1] * gap;
    const float remaining = std::hypot(goal_x, goal_z);
    const float scale = remaining > speed * step ? speed * step / remaining : 1.f;
    proposed[0] = goal_x * scale;
    proposed[2] = goal_z * scale;

    if (second_pose) {
        AlignTsunaStrikeHeight(proposed[1], opponent[13] - player[13], std::hypot(x, z), step);
        FaceTsunaStrike(id, (*heading)[0], (*heading)[1]);
    } else {
        // The third hit sits in front of Tsuna. Face back toward the victim
        // once the crossing has carried him to the far side.
        FaceTsunaStrike(id, x - proposed[0], z - proposed[2]);
    }
    return true;
}

inline bool CurveTsunaOpener(int id, int action, TsunaPursuit phase,
        const JStarsMotionProbe::CloneTransform& player, float x, float z,
        float step, std::array<float, 4>& proposed) {
    constexpr float opener_turn_rate = 360.f;
    constexpr float strike_speed = 5.5f, strike_range = 4.f, strike_gap = .75f;
    const float distance = std::hypot(x, z);
    const float horizontal = std::hypot(proposed[0], proposed[2]);
    if (!(distance > .05f) || !std::isfinite(distance) || !std::isfinite(horizontal) ||
        !(std::hypot(player[8], player[10]) > .01f)) return false;
    const float yaw = Approach(Yaw(player[8], player[10]), Yaw(x, z), step, opener_turn_rate);
    if (!std::isfinite(yaw) || !FaceTsunaStrike(id, std::sin(yaw), std::cos(yaw))) return false;
    const bool startup = phase == TsunaPursuit::Approach;
    // A preceding launcher can send the opponent away almost as fast as
    // movement 114's native dash. Close that separation in the opening dash
    // before transitioning into the punch, while keeping the curved heading.
    const float approach_speed = action == JStarsTsunaSpecials::UpCircleAction && distance > 3.f
        ? JStarsTsunaSpecials::UppercutApproachSpeed : 0.f;
    const float travel = startup ? std::max(horizontal * 1.10f, approach_speed * step)
                                 : (distance <= strike_range ? strike_speed * step : 0.f);
    const float limited = std::min(travel, std::max(0.f, distance - strike_gap));
    proposed[0] = std::sin(yaw) * limited;
    proposed[2] = std::cos(yaw) * limited;
    return true;
}

inline bool SteerTsunaPursuit(const void* actor, TsunaPursuit phase, std::array<float, 4>& proposed) {
    using JStarsMotionProbe::Field;
    const int id = Field<int>(actor, 8);
    const float step = Field<float>(actor, 0xbe4);
    if (!(step > 0.f && step <= 0.1f)) return false;
    const float previous_x = Field<float>(actor, 0xa90), previous_z = Field<float>(actor, 0xa98);
    const float previous = std::hypot(previous_x, previous_z);
    if (!std::isfinite(previous)) return false;

    const int target = TsunaPursuitTarget(actor, phase);
    alignas(16) JStarsMotionProbe::CloneTransform player{}, opponent{};
    const bool track = target >= 0 && target != id && JStarsMotionProbe::ReadCloneTransform(id, player) &&
        JStarsMotionProbe::ReadCloneTransform(target, opponent);

    if (phase == TsunaPursuit::FinisherWindup || phase == TsunaPursuit::Finisher)
        return track && CrossTsunaTarget(actor, target, phase, player, opponent, step, proposed);
    if (phase == TsunaPursuit::Strike && track &&
        CrossTsunaTarget(actor, target, phase, player, opponent, step, proposed)) return true;

    // Movement 115 supplies 20 units/s. Keep the existing 10% pursuit boost
    // as the carry limit so root motion cannot accumulate on successive ticks.
    constexpr float pursuit_speed = 22.f;
    if (phase == TsunaPursuit::Windup || phase == TsunaPursuit::Strike) {
        if (previous > 0.00001f) {
            const float forward_x = previous_x / previous, forward_z = previous_z / previous;
            float carry = std::min(previous, pursuit_speed * step);
            if (phase == TsunaPursuit::Strike) carry *= std::exp2(-12.f * step);
            const float native_forward = proposed[0] * forward_x + proposed[2] * forward_z;
            if (!std::isfinite(native_forward)) return false;
            const float forward = std::max(native_forward, carry);
            proposed[0] = forward_x * forward;
            proposed[2] = forward_z * forward;
        }
        if (track) {
            const float x = opponent[12] - player[12], z = opponent[14] - player[14];
            AlignTsunaStrike(proposed, x, opponent[13] - player[13], z, step);
            // Aim along the resolved world-space offset. The native sphere's
            // forward offset uses this facing rather than the movement vector.
            FaceTsunaStrike(id, x - proposed[0], z - proposed[2]);
        }
        return track || previous > 0.00001f;
    }

    if (!track) return false;
    const float x = opponent[12] - player[12], z = opponent[14] - player[14];
    if (phase == TsunaPursuit::UppercutWindup) {
        // The native approach ends before the actual punch starts. Keep
        // travelling during clip 335 so recoil cannot open a fresh gap.
        const float distance = std::hypot(x, z);
        if (!std::isfinite(distance) || distance > JStarsTsunaSpecials::UppercutTrackingRange ||
            !(std::hypot(player[8], player[10]) > .01f)) return false;
        if (distance <= .05f) {
            proposed[0] = proposed[2] = 0.f;
            return true;
        }
        const float yaw = Approach(Yaw(player[8], player[10]), Yaw(x, z), step, 360.f);
        if (!std::isfinite(yaw) || !FaceTsunaStrike(id, std::sin(yaw), std::cos(yaw))) return false;
        const float travel = std::clamp(distance - JStarsTsunaSpecials::UppercutWindupGap,
                                      0.f, JStarsTsunaSpecials::UppercutWindupSpeed * step);
        proposed[0] = std::sin(yaw) * travel;
        proposed[2] = std::cos(yaw) * travel;
        return true;
    }
    if (phase == TsunaPursuit::Approach || phase == TsunaPursuit::FirstStrike)
        return CurveTsunaOpener(id, Field<int>(actor, 0xb4), phase, player, x, z, step, proposed);

    const float distance = std::hypot(x, z);
    const float travel = std::hypot(proposed[0], proposed[2]);
    if (!std::isfinite(distance) || !std::isfinite(travel)) return false;
    if (JStarsTsunaSpecials::ConfirmedTarget(id, Field<int>(actor, 0xb4)) == target) {
        // Movement 115's native vertical velocity still comes from lock-on.
        // Retarget that contribution while preserving gravity and root motion.
        const float y = opponent[13] - player[13];
        const float distance_3d = std::hypot(distance, y);
        const float vertical = Field<float>(actor, 0xa74);
        if (distance_3d > .01f && std::isfinite(distance_3d) && std::isfinite(vertical)) {
            const float reach_y = std::min(std::abs(y), 20.f * step * std::abs(y) / distance_3d);
            proposed[1] += std::copysign(reach_y, y) - vertical * step;
        }
    }
    // Once within a step of the target, keep the incoming heading instead of
    // stopping or snapping back as the fighters' horizontal positions cross.
    const float close = std::max(0.5f, pursuit_speed * step * 2.f);
    if (distance <= close && previous > 0.00001f) {
        const float scale = std::min(previous, pursuit_speed * step) / previous;
        proposed[0] = previous_x * scale;
        proposed[2] = previous_z * scale;
    } else if (distance > 0.00001f) {
        const float scale = travel * 1.10f / distance;
        proposed[0] = x * scale;
        proposed[2] = z * scale;
    }
    return true;
}

inline bool SteerAir(const void* actor, std::array<float, 4>& proposed) {
    using JStarsMotionProbe::Field;
    if (NativeGokuChase(actor)) return false;
    const auto pursuit = TsunaPursuitPhase(actor);
    if (pursuit != TsunaPursuit::None && IsTsunaPursuitActor(actor))
        return SteerTsunaPursuit(actor, pursuit, proposed);
    if (!air_motion || air_motion->actor != actor) return false;
    if (air_motion->commanded_speed) {
        // The native proposal at +a90 is still the last tick's submitted
        // displacement. Approach the stick velocity in world space to avoid
        // turning that displacement abruptly when the stick changes direction.
        const auto& turn = air_motion->turn;
        const float distance = *air_motion->commanded_speed * turn.step;
        float previous_x = Field<float>(actor, 0xa90);
        float previous_z = Field<float>(actor, 0xa98);
        if (!std::isfinite(previous_x) || !std::isfinite(previous_z)) {
            previous_x = 0.f;
            previous_z = 0.f;
        }
        const float change_x = std::sin(turn.target) * distance - previous_x;
        const float change_z = std::cos(turn.target) * distance - previous_z;
        const float magnitude = std::hypot(change_x, change_z);
        const float limit = tsuna_air_acceleration * turn.step * turn.step;
        const float scale = magnitude > limit ? limit / magnitude : 1.f;
        proposed[0] = previous_x + change_x * scale;
        proposed[2] = previous_z + change_z * scale;
        return true;
    }
    if (air_motion->sidestep)
        return RedirectSidestep(proposed, air_motion->turn.target);
    if (air_motion->dash_drift_speed > 0.f) {
        const auto& turn = air_motion->turn;
        // The authored exit can already move faster than the fall steering.
        // Preserve that travel and supply directional movement as it runs out.
        const float native_length = std::hypot(proposed[0], proposed[2]);
        if (!std::isfinite(native_length)) return false;
        const float length = std::max(native_length,
                                      air_motion->dash_drift_speed * turn.step);
        proposed[0] = std::sin(turn.target) * length;
        proposed[2] = std::cos(turn.target) * length;
        return true;
    }
    using JStarsMotionProbe::Field;
    // 2dc20 adds the carried velocity at +a80 before multiplying by +be4.
    // Redirect only that horizontal contribution before the stock collision check.
    const float x = Field<float>(actor, 0xa80);
    const float z = Field<float>(actor, 0xa88);
    const auto& turn = air_motion->turn;
    if (air_motion->neutral) {
        if (!RemoveCarriedMomentum(proposed, x, z, turn.step)) return false;
        if (air_motion->attack && (x != 0.f || z != 0.f))
            JStarsLatency::Record("aerial_attack_momentum_removed", turn.actor, Bits(x), Bits(z));
        return true;
    }
    if (!turn.has_target) return false;
    if (!RedirectMomentum(proposed, x, z, turn.step, turn.target)) return false;
    JStarsLatency::Record("air_momentum_before", turn.actor, Bits(x), Bits(z));
    JStarsLatency::Record("air_momentum_target", turn.actor, Bits(turn.target),
                          Bits(std::hypot(x, z)));
    return true;
}

inline std::optional<float> SasukeAirTriangleTarget(const void* actor, int id) {
    using namespace JStarsMotionProbe;
    // Sasuke's atk_jump_2 starts at clip 148 and attacks in clip 149.
    // Its landing and recovery records retain their normal steering.
    const int clip = Field<int>(actor, 0x158);
    if (Field<int>(actor, 0xb4) != 45 || (clip != 148 && clip != 149))
        return std::nullopt;
    using Character = int (__attribute__((sysv_abi)) *)(int);
    if (JStarsGuest::Cast<Character>(base + 0x3cd40)(id) != 5) return std::nullopt;
    using ReadLockState = int (__attribute__((sysv_abi)) *)(const void*);
    const auto* camera = JStarsGuest::Cast<Lookup>(base + 0x3bc50)(id);
    if (!camera || Field<uintptr_t>(camera, 0) != base + 0x7b1bf0) return std::nullopt;
    const auto* commands = Field<const void*>(camera, 0);
    if (!Field<ReadLockState>(commands, 0x28)(camera)) return std::nullopt;
    // Use the active-target getter, which also resolves benched fighters in Tag.
    const int target = Field<ReadLockState>(commands, 0x38)(camera);
    alignas(16) CloneTransform fighter{}, opponent{};
    if (target < 0 || target >= battle_entity_slots || target == id ||
        !ReadCloneTransform(id, fighter) || !ReadCloneTransform(target, opponent))
        return std::nullopt;
    const float x = opponent[12] - fighter[12];
    const float z = opponent[14] - fighter[14];
    const float distance = std::hypot(x, z);
    if (!std::isfinite(distance) || distance <= .01f) return std::nullopt;
    return Yaw(x, z);
}

inline void UpdateMotion(void* actor, JStarsMotionProbe::Update original) {
    using JStarsMotionProbe::Field;
    if (NativeGokuChase(actor)) {
        const auto* previous = air_motion;
        air_motion = nullptr;
        original(actor);
        air_motion = previous;
        return;
    }
    if (run_enabled) {
        const auto input = ReadTurnInput(actor, false);
        const bool dash = JStarsMotionProbe::Field<int>(actor, 0xb4) == 11;
        ReadTarget(actor, input, dash ? TurnMode::Dash : TurnMode::Run);
    }
    const auto input = enabled || JStarsMotionProbe::enabled ? ReadTurnInput(actor, true) : TurnInput{};
    const auto id = static_cast<size_t>(Field<int>(actor, 8));
    if (id < sidestep_headings.size()) {
        if (!input.sidestep)
            WithSidestepHeading(id, [](SidestepHeading& heading) { heading = {}; });
        else if (input.stick) {
            const int clip = Field<int>(actor, 0x158);
            // Clip 57 has a native hang phase. Clip 58 and free fall supply
            // normal gravity through the game's own action records.
            auto yaw = WithSidestepHeading(id, [&](SidestepHeading& heading) {
                heading.Begin(actor, input.transform, clip);
                return heading.yaw;
            });
            TurnRequest turn{input.transform, input.actor, input.step, TurnMode::Air};
            if (!yaw && clip == 57) {
                turn = ReadTarget(actor, input, TurnMode::Air);
                if (turn.has_target) {
                    yaw = WithSidestepHeading(id, [&](SidestepHeading& heading) -> std::optional<float> {
                        if (heading.actor != actor || heading.transform != input.transform ||
                            heading.clip != clip) return std::nullopt;
                        if (!heading.yaw) heading.yaw = turn.target;
                        return heading.yaw;
                    });
                }
            }
            if (yaw) {
                turn.has_target = true;
                turn.target = *yaw;
                const AirMotion motion{actor, turn, false, false, true};
                const auto* previous = air_motion;
                air_motion = &motion;
                original(actor);
                air_motion = previous;
                if (JStarsMotionProbe::IsTsunaAirSidestep(Field<int>(actor, 0xb4),
                        Field<int>(actor, 0x158), Field<int>(actor, 0x16c), 36))
                    ApplyTurn(turn);
                JStarsLatency::Record("air_sidestep_yaw", input.actor, Bits(turn.target),
                                      Field<int>(actor, 0x158));
                return;
            }
        }
    }
    if (!input.stick || input.sidestep) {
        original(actor);
        return;
    }
    JStarsLatency::Record("air_yaw_input", input.actor, Bits(input.stick[0]), Bits(input.stick[1]));
    if (!enabled) {
        original(actor);
        alignas(16) float current[4]{};
        JStarsGuest::Cast<Forward>(base + 0x62360)(input.transform, current);
        JStarsLatency::Record("air_yaw_original", input.actor, Bits(Yaw(current[0], current[2])));
        return;
    }
    const int action = Field<int>(actor, 0xb4);
    const int animation = Field<int>(actor, 0x158);
    const bool free_air_square = IsFreeAirSquare(input.actor, action, animation);
    const bool attack = free_air_square || IsNormalAerialAttack(action, animation);
    const bool neutral = std::isfinite(input.stick[0]) && std::isfinite(input.stick[1]) &&
        !HasDirection(input.stick);
    auto turn = ReadTarget(actor, input, TurnMode::Air);
    if (input.dash_recovery) {
        // Use the native camera-relative heading and the normal collision path.
        // Leave authored coast alone when the stick is neutral.
        const float drift = turn.has_target ? air_drift_speed * std::min(1.f, std::hypot(input.stick[0], input.stick[1])) : 0.f;
        const AirMotion motion{actor, turn, false, false, false, drift};
        const auto* previous = air_motion;
        air_motion = drift > 0.f ? &motion : previous;
        original(actor);
        air_motion = previous;
        if (drift > 0.f) {
            ApplyTurn(turn, .5f);
            JStarsLatency::Record("air_dash_recovery_drift", input.actor,
                                  Field<int>(actor, 0xb4), Field<int>(actor, 0x158));
        }
        return;
    }
    if (attack) {
        const auto read = JStarsGuest::Cast<Forward>(base + 0x62360);
        alignas(16) float forward[4]{};
        read(input.transform, forward);
        const float from = Yaw(forward[0], forward[2]);
        if (std::isfinite(from) && std::hypot(forward[0], forward[2]) > .01f) {
            // Aim from the current heading. A neutral stick retains it,
            // even when the native motion update attempts to auto-face.
            const auto lock_yaw = SasukeAirTriangleTarget(actor, input.actor);
            const float yaw = lock_yaw ? *lock_yaw :
                turn.has_target ? Approach(from, turn.target, turn.step, air_rate) : from;
            alignas(16) const float facing[]{std::sin(yaw), 0.f, std::cos(yaw), 0.f};
            const auto set = JStarsGuest::Cast<SetFacing>(facing_setter.Original());
            if (lock_yaw || turn.has_target) {
                set(input.transform, facing);
                if (!free_air_square) turn.target = yaw;
                turn.has_target = true;
            }
            AirMotion motion{actor, turn, neutral, true};
            if (free_air_square) {
                motion.commanded_speed = turn.has_target ?
                    air_drift_speed * std::min(1.f, std::hypot(input.stick[0], input.stick[1])) : 0.f;
            }
            const auto* previous = air_motion;
            air_motion = &motion;
            original(actor);
            air_motion = previous;
            read(input.transform, forward);
            const float native = Yaw(forward[0], forward[2]);
            if (std::isfinite(native) && std::abs(std::remainder(native-yaw,
                2.f*std::numbers::pi_v<float>)) > .001f) set(input.transform, facing);
            if (JStarsMotionProbe::enabled) {
                read(input.transform, forward);
                JStarsLatency::Record("aerial_attack_yaw", input.actor, Bits(from),
                                     Bits(Yaw(forward[0], forward[2])));
                JStarsLatency::Record("aerial_attack_native_yaw", input.actor, Bits(native),
                                     Field<uint8_t>(actor, 0xb38));
            }
            return;
        }
        original(actor);
        return;
    }
    const AirMotion motion{actor, turn, neutral, attack};
    const auto* previous = air_motion;
    air_motion = &motion;
    original(actor);
    air_motion = previous;
    ApplyTurn(turn);
}

inline void Prepare(uintptr_t address, size_t size) {
    if (!enabled && !run_enabled && !JStarsMotionProbe::enabled) return;
    base = address;
    ResetOnlineSteering();
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&ResetOnlineSteering),
                        "air recovery battle reset registry full");
    JStarsMotionProbe::motion_override = &UpdateMotion;
    if (enabled) {
        JStarsReplus::steer_air = &SteerAir;
        JStarsReplus::owns_air_horizontal_displacement = &OwnsAirHorizontalDisplacement;
    }
    if (enabled || run_enabled) {
        JStarsJumpStartup::standing_enabled = enabled;
        JStarsJumpStartup::dash_enabled = run_enabled;
        JStarsJumpStartup::Prepare(base, size);
    }
    auto add = [&](JStarsTraining::EntryHook& hook, size_t rva, const char* prefix, uintptr_t callback) {
        auto patch = hook.Prepare(base, size, rva, JStarsMods::Hex(prefix), callback);
        patch.owner = "replus:air-yaw";
        auto& patches = JStarsMods::plan.patches;
        patches.insert(std::lower_bound(patches.begin(), patches.end(), rva,
            [](const auto& p, size_t location) { return p.rva < location; }), std::move(patch));
    };
    if (enabled || run_enabled)
        add(facing_setter, 0x625e0, "554889e54156534883ec404889fb", JStarsGuest::Address(&Face));
    if (enabled)
        add(target_facing, 0x2ce80, "554889e54157415641554154534881ecf8000000",
            JStarsGuest::Address(&FaceAttackTarget));
}
}
