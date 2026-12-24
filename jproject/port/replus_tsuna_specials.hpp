// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "replus_dash.hpp"
#include <mutex>
#include <optional>

namespace JStarsTsunaSpecials {
using JStarsMotionProbe::Field;

inline constexpr int CharacterId = 36;
inline constexpr int CircleAction = 88;
inline constexpr int UpCircleAction = 89;
inline constexpr int SupportUpCircle = 109;
inline constexpr float ChaseStrikeReach = 1.2f;
inline constexpr float UppercutApproachSpeed = 32.f;
inline constexpr float UppercutWindupSpeed = 35.f;
inline constexpr float UppercutWindupGap = .75f;
inline constexpr float UppercutReadyGap = 1.05f;
inline constexpr float UppercutTrackingRange = 6.f;
inline constexpr size_t AttackRecordSize = 156;
inline constexpr uint64_t UppercutRecord = 0x3d1374539bc9e342ULL;
inline constexpr uint64_t SupportUppercutRecord = 0xa591d3b8d53e8977ULL;
inline constexpr uint64_t ChaseStrikeRecord = 0xebba4d584b34754eULL;
inline constexpr uint64_t SupportChaseStrikeRecord = 0xaefd9a92f9ce4cfdULL;
inline constexpr uint64_t ExtendedChaseStrikeRecord = 0xa5a54cf6389af879ULL;
inline constexpr uint64_t ExtendedSupportChaseStrikeRecord = 0xf889fda27f0c8592ULL;
inline constexpr size_t ProjectileInit = 0x7e990;
inline constexpr size_t ProjectileRecordSize = 232;
inline constexpr size_t ProjectileSpeed = 0x250;
inline JStarsTraining::EntryHook projectile_init_hook;
inline uintptr_t image_base{};
struct ConfirmedPursuit {
    int action{};
    int victim{-1};
    bool second_connected{};
    std::optional<std::array<float, 2>> crossover;
};
inline std::array<ConfirmedPursuit, JStarsMotionProbe::battle_entity_slots> confirmed_targets{};
inline std::array<std::mutex, JStarsMotionProbe::battle_entity_slots> target_mutexes;
inline std::array<std::atomic<int>, JStarsMotionProbe::battle_entity_slots> assist_targets{};

inline void SetAssistTarget(int actor, int target) {
    if (static_cast<unsigned>(actor) < assist_targets.size())
        assist_targets[actor].store(static_cast<unsigned>(target) < assist_targets.size() && target != actor
            ? target + 1 : 0, std::memory_order_release);
}

inline int AssistTarget(int actor) {
    return static_cast<unsigned>(actor) < assist_targets.size()
        ? assist_targets[actor].load(std::memory_order_acquire) - 1 : -1;
}


inline void ResetConfirmedTargets() {
    for (size_t id = 0; id < confirmed_targets.size(); ++id) {
        std::lock_guard lock(target_mutexes[id]);
        confirmed_targets[id] = {};
        assist_targets[id].store(0, std::memory_order_relaxed);
    }
}

inline void ConfirmTarget(int source, int action, int victim) {
    if (static_cast<unsigned>(source) >= confirmed_targets.size() ||
        static_cast<unsigned>(victim) >= confirmed_targets.size() || victim == source) return;
    std::lock_guard lock(target_mutexes[source]);
    confirmed_targets[source] = {action, victim, false, std::nullopt};
}

inline int ConfirmedTarget(int source, int action) {
    if (static_cast<unsigned>(source) >= confirmed_targets.size()) return -1;
    std::lock_guard lock(target_mutexes[source]);
    const auto& hit = confirmed_targets[source];
    return hit.action == action ? hit.victim : -1;
}

inline void ConfirmSecondStrike(int source, int action, int victim) {
    if (static_cast<unsigned>(source) >= confirmed_targets.size() || victim < 0) return;
    std::lock_guard lock(target_mutexes[source]);
    auto& hit = confirmed_targets[source];
    if (hit.action == action && hit.victim == victim) hit.second_connected = true;
}

inline std::optional<std::array<float, 2>> CrossoverHeading(int source, int action, int victim,
                                                           float x, float z, bool require_second_hit) {
    if (static_cast<unsigned>(source) >= confirmed_targets.size() || victim < 0) return std::nullopt;
    std::lock_guard lock(target_mutexes[source]);
    auto& hit = confirmed_targets[source];
    if (hit.action != action || hit.victim != victim || (require_second_hit && !hit.second_connected))
        return std::nullopt;
    if (!hit.crossover) {
        const float length = std::hypot(x, z);
        if (!(length > .01f) || !std::isfinite(length)) return std::nullopt;
        hit.crossover = std::array{x / length, z / length};
    }
    return hit.crossover;
}
inline void (*previous_hit_motion)(void*, const void*){};
inline const void* (*previous_attack_record)(void*, const void*){};
inline decltype(JStarsMotionProbe::resolved_hit) previous_resolved_hit{};
inline decltype(JStarsMotionProbe::defer_action_branch) previous_defer_action_branch{};

inline bool IsTsuna(int id) {
    using Character = int (__attribute__((sysv_abi)) *)(int);
    return static_cast<unsigned>(id) < JStarsMotionProbe::battle_entity_slots &&
        JStarsGuest::Cast<Character>(image_base + 0x3cd40)(id) == CharacterId;
}

inline bool DeferUppercutWindup(const void* context, const void* edge) {
    if (previous_defer_action_branch && previous_defer_action_branch(context, edge)) return true;
    if (!context || !edge || Field<uintptr_t>(context, 0) != image_base + 0x7aef10) return false;
    const auto* resource = Field<const void*>(context, 0x30);
    const auto* group = Field<const unsigned char*>(context, 0x38);
    const auto* pose = Field<const void*>(context, 0x50);
    const auto* metadata = resource ? Field<const void*>(resource, 0x50) : nullptr;
    if (!metadata || Field<int>(metadata, 0) != UpCircleAction || !pose ||
        Field<int16_t>(pose, 0) != 335 || Field<int16_t>(pose, 10) != -1 ||
        !group || Field<uint16_t>(group, 0) != 2 || Field<uint16_t>(group, 6) != 1 ||
        Field<int>(context, 0x18) != 1) return false;
    const auto* groups = Field<const unsigned char*>(resource, 0x10);
    const auto* edges = Field<const unsigned char*>(resource, 0x20);
    const unsigned edge_index = Field<uint16_t>(group, 4);
    if (!groups || !edges || Field<uint32_t>(resource, 0x18) / 2 != 28 ||
        edge_index >= Field<uint32_t>(resource, 0x28) / 2 ||
        edge != edges + edge_index * 8 || Field<uint32_t>(edge, 0) != 0xffff0008u) return false;
    const bool ground = group == groups + 3 * 8;
    if (!ground && group != groups + 20 * 8) return false;
    const int id = Field<int>(context, 8);
    if (!IsTsuna(id)) return false;
    const auto* model = JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340);
    if (!model || Field<const void*>(model, 0x890) != context ||
        Field<int>(model, 0x594) != UpCircleAction) return false;
    const int target = JStarsReplus::LockedTarget(id);
    using Flag = int (__attribute__((sysv_abi)) *)(int, int);
    const auto flag = JStarsGuest::Cast<Flag>(image_base + 0x40220);
    alignas(16) JStarsMotionProbe::CloneTransform player{}, opponent{};
    if (target < 0 || flag(target, 5) || flag(target, 14) ||
        !JStarsMotionProbe::ReadCloneTransform(id, player) ||
        !JStarsMotionProbe::ReadCloneTransform(target, opponent)) return false;
    const float gap = std::hypot(opponent[12] - player[12], opponent[14] - player[14]);
    using Elapsed = float (__attribute__((sysv_abi)) *)(const void*);
    const float elapsed = JStarsGuest::Cast<Elapsed>(image_base + 0x2f2c50)(
        static_cast<const unsigned char*>(context) + 0x10);
    // Both native branches enter the same uppercut. The aerial branch has
    // no authored windup delay, so allow at most the ground animation's eight
    // frames of travel. The ground route may use four additional source frames.
    const float limit = ground ? 12.f / 30.f : 8.f / 30.f;
    return gap > UppercutReadyGap && gap <= UppercutTrackingRange &&
        elapsed >= 0.f && elapsed < limit;
}

inline void AdjustUpCircleHit(void* descriptor, const void* hit) {
    if (previous_hit_motion) previous_hit_motion(descriptor, hit);
    const int action = Field<int>(hit, 0x84);
    if ((action != UpCircleAction && action != SupportUpCircle) ||
        Field<int>(hit, 0xc) != 0 || Field<int>(hit, 0x14) != 1) return;
    const auto* record = Field<const unsigned char*>(hit, 0xa0);
    const int source = Field<int>(descriptor, 0x20);
    if (!record || Field<float>(record, 0x44) != 15.f || Field<float>(record, 0x50) != 20.f ||
        !IsTsuna(source)) return;
    const auto hash = JStarsMotionProbe::SaikiAssetFingerprint(record, AttackRecordSize);
    if (hash != (action == SupportUpCircle ? SupportUppercutRecord : UppercutRecord)) return;

    // The physical attacker and the fighter reached by its hitbox can differ
    // from the attacker credited for damage and the fighter selected by lock-on.
    ConfirmTarget(source, action, Field<int>(hit, 8));
}

inline void ResolveSecondStrike(void* receiver, int damage, const void* hit, void* context) {
    if (previous_resolved_hit) previous_resolved_hit(receiver, damage, hit, context);
    if (!hit || damage <= 0 || Field<int>(hit, 0xc) != 0 || Field<int>(hit, 0x14) != 1) return;
    const int action = Field<int>(hit, 0x84), source = Field<int>(hit, 0);
    if (action != UpCircleAction && action != SupportUpCircle) return;
    const auto* record = Field<const unsigned char*>(hit, 0xa0);
    if (!record || Field<float>(record, 0x14) != ChaseStrikeReach || !IsTsuna(source)) return;
    const auto hash = JStarsMotionProbe::SaikiAssetFingerprint(record, AttackRecordSize);
    const bool support = action == SupportUpCircle;
    if (hash == (support ? SupportChaseStrikeRecord : ChaseStrikeRecord) ||
        hash == (support ? ExtendedSupportChaseStrikeRecord : ExtendedChaseStrikeRecord))
        ConfirmSecondStrike(source, action, Field<int>(hit, 8));
}

inline const void* ExtendChaseStrike(void* component, const void* stock) {
    const auto* record = previous_attack_record ? previous_attack_record(component, stock) : stock;
    if (!record || record != stock || Field<int16_t>(record, 0) != 1 ||
        Field<int16_t>(record, 2) != 3 || Field<int8_t>(record, 4) != 3 ||
        Field<int16_t>(record, 6) != 2 || Field<float>(record, 0x14) != ChaseStrikeReach) return record;
    const auto hash = JStarsMotionProbe::SaikiAssetFingerprint(
        static_cast<const unsigned char*>(record), AttackRecordSize);
    if (hash != ChaseStrikeRecord && hash != SupportChaseStrikeRecord) return record;
    using Entity = int (__attribute__((sysv_abi)) *)(const void*);
    if (!IsTsuna(JStarsGuest::Cast<Entity>(image_base + 0x8a3a0)(component))) return record;

    // Player bundle 26 and support bundle 40 carry different damage and
    // reaction properties. Give each its own persistent timing-only copy.
    const auto copy_with_timing = [record] {
        std::array<unsigned char, AttackRecordSize> bytes;
        std::memcpy(bytes.data(), record, bytes.size());
        const int16_t delay = 1;
        const int8_t duration = 6;
        std::memcpy(bytes.data() + 2, &delay, sizeof(delay));
        std::memcpy(bytes.data() + 4, &duration, sizeof(duration));
        return bytes;
    };
    if (hash == SupportChaseStrikeRecord) {
        alignas(16) static const auto support = copy_with_timing();
        return support.data();
    }
    alignas(16) static const auto player = copy_with_timing();
    return player.data();
}

inline bool IsCircleProjectile(const void* record) {
    if (!record || Field<int16_t>(record, 2) != 12) return false;
    // Player Circle's two authored fireball records share the effect with
    // other actions. Match both complete records before changing the instance.
    const auto checksum = JStarsMotionProbe::SaikiAssetFingerprint(
        static_cast<const unsigned char*>(record), ProjectileRecordSize);
    return checksum == 0x57457959e88c7bfbULL || checksum == 0xcd0e55bbd7e4a683ULL;
}

inline int __attribute__((sysv_abi)) InitializeProjectile(void* projectile, const void* parent) {
    using Initialize = int (__attribute__((sysv_abi)) *)(void*, const void*);
    const auto result = JStarsGuest::Cast<Initialize>(projectile_init_hook.Original())(projectile, parent);
    if (!result || Field<int>(projectile, 0x270) != CircleAction) return result;

    const int owner = Field<int>(projectile, 8);
    if (!IsTsuna(owner)) return result;
    if (!IsCircleProjectile(Field<const void*>(projectile, 0x38))) return result;

    // The native updater sends this speed to the effect's movement lane.
    // The hit list, repeat interval, effect clock and expiry remain native.
    const float speed = Field<float>(projectile, ProjectileSpeed) * 1.35f;
    std::memcpy(static_cast<unsigned char*>(projectile) + ProjectileSpeed, &speed, sizeof(speed));
    return result;
}

inline void Prepare(uintptr_t base, size_t size) {
    if (!JStarsMotionProbe::fast_r2_animations) return;
    image_base = base;
    auto patch = projectile_init_hook.Prepare(base, size, ProjectileInit,
        JStarsMods::Hex("554889e5415741564154534989f6"), JStarsGuest::Address(&InitializeProjectile));
    patch.owner = "replus:tsuna-circle-travel";
    JStarsMods::plan.patches.push_back(std::move(patch));
    ResetConfirmedTargets();
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&ResetConfirmedTargets),
                        "Tsuna follow-up battle lifecycle");
    previous_hit_motion = JStarsMotionProbe::adjust_hit_motion;
    JStarsMotionProbe::adjust_hit_motion = &AdjustUpCircleHit;
    previous_resolved_hit = JStarsMotionProbe::resolved_hit;
    JStarsMotionProbe::resolved_hit = &ResolveSecondStrike;
    previous_attack_record = JStarsMotionProbe::replace_attack_record;
    JStarsMotionProbe::replace_attack_record = &ExtendChaseStrike;
    previous_defer_action_branch = JStarsMotionProbe::defer_action_branch;
    JStarsMotionProbe::defer_action_branch = &DeferUppercutWindup;
}
}
