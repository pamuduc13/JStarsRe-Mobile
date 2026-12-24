// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include <array>
#include <cmath>
#include "replus_motion_probe.hpp"

namespace JStarsReplus {
inline unsigned dash_percent = 100;
inline uintptr_t image_base{};
inline JStarsTraining::EntryHook dash_hook;
using Correction = void (__attribute__((sysv_abi)) *)(const void*, float*, const float*);
inline bool (*steer_air)(const void*, std::array<float, 4>&){};
inline bool (*owns_air_horizontal_displacement)(const void*){};
inline bool (*adjust_vertical_displacement)(const void*, float&){};
inline bool (*tag_entry_direction)(int,std::array<float,4>&,float&){};
inline constexpr float SidestepTravelPerTick = 1.5f * JStarsMotionProbe::SidestepSpeedRatio;

inline bool FollowSidestepArc(std::array<float, 4>& step, float x, float z) {
    const float radius = std::hypot(x, z);
    const float length = std::hypot(step[0], step[2]);
    if (!std::isfinite(radius) || !std::isfinite(length) || radius < .1f ||
        length <= 0.f || length > radius) return false;
    const float radial = (x * step[0] + z * step[2]) / radius;
    const float tangent = (-z * step[0] + x * step[2]) / radius;
    // Forward and back dodges retain their native displacement.
    if (std::abs(tangent) <= std::abs(radial)) return false;
    const float angle = std::copysign(length / radius, tangent);
    const float half_sine = std::sin(angle * .5f);
    const float radial_change = -2.f * half_sine * half_sine;
    const float tangential_change = std::sin(angle);
    step[0] = x * radial_change - z * tangential_change;
    step[2] = z * radial_change + x * tangential_change;
    return true;
}

inline int LockedTarget(int id) {
    using namespace JStarsMotionProbe;
    if (id < 0 || id >= battle_entity_slots) return -1;
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(image_base + 0x7e5bb8), 0);
    if (!manager) return -1;
    using GetComponent = const void* (__attribute__((sysv_abi)) *)(const void*, int, int);
    using GetTarget = int (__attribute__((sysv_abi)) *)(const void*);
    const auto* targeting = JStarsGuest::Cast<GetComponent>(image_base + 0x8b0e0)(manager, id, 4);
    if (!targeting) return -1;
    const auto* vtable = Field<const void*>(targeting, 0);
    if (!vtable) return -1;
    const auto get_target = Field<GetTarget>(vtable, 0x28);
    if (!get_target) return -1;
    const int target = get_target(targeting);
    return target >= 0 && target < battle_entity_slots && target != id ? target : -1;
}

inline void AdjustLockedSidestep(std::array<float, 4>& step, int id) {
    using namespace JStarsMotionProbe;
    const int target = LockedTarget(id);
    if (target < 0) return;
    alignas(16) CloneTransform player{}, opponent{};
    if (!ReadCloneTransform(id, player) || !ReadCloneTransform(target, opponent)) return;
    if (FollowSidestepArc(step, player[12] - opponent[12], player[14] - opponent[14]))
        JStarsLatency::Record("sidestep_arc", id, target);
}

inline bool AdjustDash(std::array<float, 4>& motion, int action, int descriptor,
                       float x, float z, float step, unsigned percent) {
    if (action != 11 || (descriptor != 12 && descriptor != 24) ||
        percent <= 100 || percent > 125 || !(step > 0 && step <= 0.1f))
        return false;
    const float speed = std::hypot(x, z);
    const float authored = descriptor == 12 ? 14.f : 18.f;
    if (!(std::abs(speed - authored) < 0.05f)) return false;
    const float extra = step * static_cast<float>(percent - 100) / 100.f;
    motion[0] += x * extra;
    motion[2] += z * extra;
    return true;
}

inline bool AdjustAirRun(std::array<float, 4>& motion, int action, int clip, int phase,
                         int descriptor, float x, float z, float step, unsigned percent,
                         bool boosted_pursuit) {
    if (action != 11 || clip != 45 || phase != 2 ||
        (descriptor != 12 && descriptor != 25) ||
        percent < 100 || percent > 125 || !(step > 0.f && step <= 0.1f))
        return false;
    const float native_speed = std::hypot(x, z);
    if (!(std::isfinite(native_speed) && native_speed > 0.05f)) return false;
    // Ground record 12 gets the Re:+ boost. The audited pursuit route
    // uses ground record 25 except Lucky-Man, whose record 24 is boosted.
    const float speed = descriptor == 12 ? 14.f : 18.f;
    const bool boost = descriptor == 12 || boosted_pursuit;
    const float target = boost ? speed * percent / 100.f : speed;
    const float change = (target / native_speed - 1.f) * step;
    motion[0] += x * change;
    motion[2] += z * change;
    return true;
}

inline bool ShortenKenshinTsumuji(const void* actor){
    using JStarsMotionProbe::Field;
    if(!JStarsMotionProbe::fast_r2_animations || Field<int>(actor,0xb4)!=88)return false;
    const int clip=Field<int>(actor,0x158);
    // Action 88 also contains the first Circle and the third-Circle finisher.
    // Only Tsumuji uses movement rows 120 through 122 with clips 304 through 306.
    if(clip<304 || clip>306 || Field<int>(actor,0x16c)!=clip-184)return false;
    const int id=Field<int>(actor,8);
    using Character=int(__attribute__((sysv_abi))*)(int);
    return static_cast<unsigned>(id)<JStarsMotionProbe::battle_entity_slots &&
        JStarsGuest::Cast<Character>(image_base+0x3cd40)(id)==22;
}

inline float (*locomotion_scale)(const void*){};
inline bool (*adjust_pursuit_speed)(const void*,std::array<float,4>&){};
inline void __attribute__((sysv_abi)) DashCorrection(const void* actor, float* out,
                                                      const float* in) {
    const auto original = JStarsGuest::Cast<Correction>(dash_hook.Original());
    if (reinterpret_cast<uintptr_t>(__builtin_return_address(0)) == image_base + 0x2dd18 &&
        in == out) {
        using JStarsMotionProbe::Field;
        alignas(16) std::array<float, 4> proposed;
        std::memcpy(proposed.data(), in, sizeof(proposed));
        const bool steered = steer_air && steer_air(actor, proposed);
        const bool adjusted_vertical = adjust_vertical_displacement &&
            adjust_vertical_displacement(actor, proposed[1]);
        const int action = Field<int32_t>(actor, 0xb4);
        const auto id = Field<int>(actor, 8);
        std::array<float,4> tag_facing;
        float tag_travel=0.f;
        const float speed = locomotion_scale ? locomotion_scale(actor) : 1.f;
        const bool tag_entry=action==16 && tag_entry_direction && tag_entry_direction(id,tag_facing,tag_travel);
        if (!tag_entry && steered && owns_air_horizontal_displacement && owns_air_horizontal_displacement(actor)) {
            // The native helper only enforces target spacing. The caller
            // still submits this displacement to regular world collision.
            proposed[0] *= speed;
            proposed[2] *= speed;
            std::memcpy(out, proposed.data(), sizeof(proposed));
            return;
        }
        const int animation = Field<int32_t>(actor, 0x158);
        const int descriptor = Field<int32_t>(actor, 0x16c);
        const float x = Field<float>(actor, 0xa70);
        const float z = Field<float>(actor, 0xa78);
        const float step = Field<float>(actor, 0xbe4);
        bool air_run = adjust_pursuit_speed && adjust_pursuit_speed(actor,proposed);
        if (!air_run && JStarsMotionProbe::fast_r2_animations && action == 11 && animation == 45 &&
            static_cast<unsigned>(id) < JStarsMotionProbe::battle_entity_slots) {
            using Character = int (__attribute__((sysv_abi)) *)(int);
            const bool boosted_pursuit = descriptor == 25 &&
                JStarsGuest::Cast<Character>(image_base + 0x3cd40)(id) == 37;
            air_run = AdjustAirRun(proposed, action, animation, Field<int32_t>(actor, 0x160),
                                   descriptor, x, z, step, dash_percent, boosted_pursuit);
            if (air_run)
                JStarsLatency::Record("replus_air_run_speed_matched", id, descriptor, dash_percent);
        }
        const bool dashed = !air_run && AdjustDash(proposed, action, descriptor, x, z,
                                                   step, dash_percent);
        if (dashed)
            JStarsLatency::Record("replus_dash_adjusted", Field<int32_t>(actor, 8),
                                  Field<int32_t>(actor, 0x16c), dash_percent);
        const bool mirrored = JStarsMotionProbe::MirrorCloneGroundStep(actor, proposed);
        const auto track = action >= 16 && action <= 19 ?
            JStarsMotionProbe::ReadDashAnimation(id) : JStarsMotionProbe::DashAnimation{};
        const bool tsuna_air = track.actor == actor && track.tsuna_air_sidestep &&
            JStarsMotionProbe::IsTsunaAirSidestep(action, animation, descriptor, 36);
        const bool sidestep = track.actor == actor && track.action == action &&
            track.animation == animation && track.applied &&
            (JStarsMotionProbe::IsGuardSidestep(action, animation) || tsuna_air);
        if (sidestep) {
            proposed[0] *= SidestepTravelPerTick;
            proposed[2] *= SidestepTravelPerTick;
            if (!tag_entry && (!tsuna_air || !steered)) AdjustLockedSidestep(proposed, id);
        }
        if(tag_entry){
            const float distance=std::min(tag_travel,std::hypot(proposed[0],proposed[2]));
            proposed[0]=distance*tag_facing[0];
            proposed[1]=0.f;
            proposed[2]=distance*tag_facing[2];
            // The native correction can replace the full displacement using
            // the locked target's position. World collision consumes this later.
            std::memcpy(out,proposed.data(),sizeof(proposed));
            return;
        }
        const bool tsumuji=ShortenKenshinTsumuji(actor);
        if (steered || dashed || air_run || mirrored || sidestep || tsuna_air || adjusted_vertical || tsumuji || speed != 1.f) {
            proposed[0] *= speed;
            proposed[2] *= speed;
            original(actor, out, proposed.data());
            if (tsumuji) {
                out[0] *= .5f;
                out[2] *= .5f;
            }
            // The target-spacing correction can replace the full vector.
            // Keep the air step's native fall even without a steering command.
            if (tsuna_air || adjusted_vertical) out[1] = proposed[1];
            return;
        }
    }
    original(actor, out, in);
}

inline void Prepare(uintptr_t base, size_t size) {
    if (dash_percent == 100 && !steer_air && !adjust_vertical_displacement && !locomotion_scale) return;
    image_base = base;
    auto patch = dash_hook.Prepare(base, size, 0x32ed0,
        JStarsMods::Hex("554889e5415741564154534881ec80000000"),
        JStarsGuest::Address(&DashCorrection));
    patch.owner = "replus:ground-dash-descriptor";
    auto& patches = JStarsMods::plan.patches;
    auto pos = std::lower_bound(patches.begin(), patches.end(), patch.rva,
        [](const auto& p, size_t address) { return p.rva < address; });
    patches.insert(pos, std::move(patch));
}
}
