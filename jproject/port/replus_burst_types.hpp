// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "replus_burst_state.hpp"
#include "replus_burst_effects.hpp"
#include "replus_justaway.hpp"
#include "replus_kenshin_cancel.hpp"
#include "replus_toriko.hpp"
#include "replus_tsuna_dash_uppercut.hpp"
#include "replus_voltage.hpp"
#include "rollback_health_timed_hooks.hpp"

namespace JStarsBurstTypes {
inline JStarsTraining::EntryHook support_duration_hook;
inline JStarsTraining::EntryHook stamina_delta_hook;
inline JStarsTraining::EntryHook guard_stamina_hook;
inline JStarsTraining::EntryHook health_recovery_hook;
inline void (*previous_tick)(const void*, bool){};
inline void (*previous_motion)(void*){};
inline void (*previous_damage)(int&, int&, const void*, const void*){};
inline void (*previous_model_start)(void*, const void*, int, int){};
inline int last_burst_team = -1;

inline void TrackOpeningNormal(void* model, const void* descriptor, int result, int token) {
    if (previous_model_start) previous_model_start(model, descriptor, result, token);
    if (!descriptor || Read<uintptr_t>(model, 0) != image + 0x7b1340) return;
    const int action = Read<int>(descriptor, 4);
    if (Read<int>(model, 0x594) != action) return;
    const auto* owner = Read<const void*>(model, 0x10);
    if (!owner) return;
    const auto id = static_cast<unsigned>(Read<int>(owner, 8));
    if (id >= ActorSlots) return;
    if (!OpeningNormal(action)) {
        opening_armor[id].store(nullptr, std::memory_order_relaxed);
        return;
    }
    // The immediate and blended native paths both install the action before
    // returning. Advancing the current pose never rearms its absorbed hit.
    const auto* context = Read<const void*>(model, 0x890);
    if (Read<uintptr_t>(context, 0) == image + 0x7aef10 &&
        Read<unsigned>(context, 8) == id && Read<const void*>(context, 0x50))
        opening_armor[id].store(model, std::memory_order_relaxed);
}

inline int SupportActor(int team) {
    using GetTeam = const void* (__attribute__((sysv_abi)) *)(int);
    using Resolve = int (__attribute__((sysv_abi)) *)(int, int);
    const auto* entry = Native<GetTeam>(0x3cc50)(team);
    const int slot = entry ? Read<int>(entry, 0x1c) : -1;
    return static_cast<unsigned>(slot) < 6 ? Native<Resolve>(0x3b740)(slot, 0) : -1;
}

inline void* SupportComponent(int actor) {
    return reinterpret_cast<void*>(JStarsTraining::Live::TagFighterComponent(image, actor, 14, 0x7b1520));
}

inline int DamageOwner(int source, int action, int team) {
    if (action < 109 || action > 128 || static_cast<unsigned>(source) >= ActorSlots) return source;
    if (source == SupportActor(team)) {
        const auto* support = SupportComponent(source);
        return support ? Read<int>(support, 0x2c) : -1;
    }
    const unsigned caller = tag_attack_owner[source].load(std::memory_order_relaxed);
    return caller ? static_cast<int>(caller - 1) : source;
}

inline void Damage(int& damage, int& permanent, const void* hit, const void* fighter) {
    if (previous_damage) previous_damage(damage, permanent, hit, fighter);
    if (damage <= 0 && permanent <= 0) return;
    const int team = ActiveTeam();
    if (team < 0) return;
    const int owner = DamageOwner(Read<int>(hit, 0), Read<int>(hit, 0x84), team);
    if (ActorType(owner, team) != Type::Triumph) return;
    damage = ScaleDamage(damage, 125);
    permanent = ScaleDamage(permanent, 125);
}

inline int __attribute__((sysv_abi)) GuardStamina(void* collision, const void* hit, void* fighter, int damaging) {
    using Resolve = int (__attribute__((sysv_abi)) *)(void*, const void*, void*, int);
    if (Read<int>(hit, 0x14) == 3 && ActiveType(FighterId(fighter)) == Type::Effort) return 0;
    return JStarsGuest::Cast<Resolve>(guard_stamina_hook.Original())(collision, hit, fighter, damaging);
}

inline void __attribute__((sysv_abi)) StaminaDelta(void* fighter, int debit) {
    using Debit = void (__attribute__((sysv_abi)) *)(void*, int);
    if (debit < 0 && StaminaLocked(FighterId(fighter))) return;
    JStarsGuest::Cast<Debit>(stamina_delta_hook.Original())(fighter, debit);
}

inline void __attribute__((sysv_abi)) RecoverWhileInvulnerable(void* fighter) {
    using Recover = void (__attribute__((sysv_abi)) *)(void*);
    using Expired = int (__attribute__((sysv_abi)) *)(const void*);
    auto* timer=static_cast<unsigned char*>(fighter)+0xf0;
    Native<Recover>(0x2f2df0)(timer);
    if(!Native<Expired>(0x2f2e40)(timer))return;
    const int health=Read<int>(fighter,0xac);
    const int rate=Read<int>(fighter,JStarsRollbackHealthTimedHooks::Detail::RecoveryDeltaOffset);
    Write(fighter,0xac,std::min(health+rate,Read<int>(fighter,0xb0)));
}

inline void __attribute__((sysv_abi)) RecoverHealth(void* fighter) {
    namespace Timed = JStarsRollbackHealthTimedHooks::Detail;
    using Recover = void (__attribute__((sysv_abi)) *)(void*);
    const auto original = Timed::timer_hook.Size() ? &Timed::ObserveTimedRecovery :
        JStarsGuest::Cast<Recover>(health_recovery_hook.Original());
    constexpr uint8_t ActionRecoveryPause = 0x10, KnockedOut = 0x20;
    const auto flags = Read<uint8_t>(fighter, 0x80);
    const int health = Read<int>(fighter, 0xac);
    const int rate = Read<int>(fighter, Timed::RecoveryDeltaOffset);
    if (rate <= 0 || health <= 0 || (flags & KnockedOut) ||
        health >= Read<int>(fighter, 0xb0) ||
        ActiveType(FighterId(fighter)) != Type::Effort) return original(fighter);
    const int boosted=static_cast<int>(std::min<int64_t>(2LL*rate,INT32_MAX-health));
    Write(fighter, Timed::RecoveryDeltaOffset, boosted);
    if (flags & ActionRecoveryPause) {
        // Flag 4 also suppresses ailment damage. Advance only the stock
        // healing timer and cap while the action holds that protection.
        Timed::TrackTimedRecovery(fighter,&RecoverWhileInvulnerable);
    } else {
        original(fighter);
    }
    Write(fighter, Timed::RecoveryDeltaOffset, rate);
}

inline void PrepareHealthRecovery(uintptr_t base, size_t size) {
    namespace Timed = JStarsRollbackHealthTimedHooks::Detail;
    JStarsRollbackHealthTimedHooks::Prepare(base, size);
    if (!image) return;
    const auto callback = JStarsGuest::Address(&RecoverHealth);
    auto& patches = JStarsMods::plan.patches;
    if (Timed::timer_hook.Size()) {
        // Preserve the diagnostic trampoline and wrap its planned entry.
        auto& patch = patches.back();
        JStarsMods::Require(patch.rva == Timed::EntryRva && patch.after.size() >= 14,
                           "unexpected timed health patch");
        std::memcpy(patch.after.data() + 6, &callback, sizeof(callback));
    } else {
        auto patch = health_recovery_hook.Prepare(base, size, Timed::EntryRva,
            JStarsMods::Hex(Timed::EntryPrefix), callback);
        patch.owner = "replus:effort-health-recovery";
        patches.push_back(std::move(patch));
    }
}

inline void __attribute__((sysv_abi)) SupportDuration(void* component) {
    using SetDuration = void (__attribute__((sysv_abi)) *)(void*);
    JStarsGuest::Cast<SetDuration>(support_duration_hook.Original())(component);
    if (ActiveType(Read<int>(component, 0x2c)) != Type::Friendship) return;
    const float duration = Read<float>(component, 0x48);
    if (duration > 0.f && std::isfinite(duration)) Write(component, 0x48, duration * .25f);
}

inline bool TeamHasFriendship(int team) {
    const auto tags = JStarsTraining::Live::tag_active_pair.load(std::memory_order_relaxed);
    for (const int fighter : JStarsTraining::Live::TeamFighters(team)) {
        if (JStarsJustaway::ActiveTagFighter(fighter, tags) == fighter &&
            ActorType(fighter, team) == Type::Friendship) return true;
    }
    return false;
}

inline void ResetSupport(int team) {
    if (!TeamHasFriendship(team)) return;
    auto* support = SupportComponent(SupportActor(team));
    if (!support || Read<int>(support, 0x38) != 1) return;
    const float duration = Read<float>(support, 0x48);
    if (duration > 0.f && std::isfinite(duration)) Write(support, 0x3c, duration);
}

inline void Reset() {
    ResetStaminaLocks();
    JStarsBurstEffects::Reset();
    last_burst_team = -1;
}

inline uint32_t ShieldOwners(int team) {
    uint32_t result = 0;
    if (team < 0) return result;
    const auto tags = JStarsTraining::Live::tag_active_pair.load(std::memory_order_relaxed);
    for (const int actor : JStarsTraining::Live::TeamFighters(team)) {
        if (static_cast<unsigned>(actor) >= ActorSlots ||
            JStarsJustaway::ActiveTagFighter(actor, tags) != actor || ActorType(actor, team) != Type::Effort)
            continue;
        if (Read<int>(JStarsMotionProbe::FindFighterComponent(actor), 0xac) > 0 &&
            JStarsMotionProbe::Guarding(actor))
            result |= 1u << actor;
    }
    return result;
}

inline void BattleTick(const void* scheduler, bool active) {
    if (previous_tick) previous_tick(scheduler, active);
    if (!active) return;
    using Speed = float (__attribute__((sysv_abi)) *)();
    const float speed = Native<Speed>(0x3c320)();
    if (speed > 0.f && speed <= 4.f)
        battle_time.fetch_add(static_cast<uint64_t>(std::llround(speed * TimeUnitsPerSecond / JStarsRate::mode)),
                              std::memory_order_relaxed);
    const int team = ActiveTeam();
    const auto now = battle_time.load(std::memory_order_relaxed);
    JStarsBurstEffects::UpdateShields(ShieldOwners(team), now);
    if (team == last_burst_team) return;
    last_burst_team = team;
    if (team >= 0) ResetSupport(team);
}

inline void AfterBattleTick() {
    // Damage dispatched after Voltage activation in this scheduler tick
    // still belongs to the activation. Later knockouts cannot extend it.
    JStarsVoltage::CaptureActivationEndOfTick();
    JStarsBurstEffects::UpdateCancelCues(battle_time.load(std::memory_order_relaxed));
}

inline void GuardCancel(void* actor) {
    if (previous_motion) previous_motion(actor);
    const int action = Read<int>(actor, 0xb4);
    const int id = Read<int>(actor, 8);
    const bool normal_range = action >= 23 && action <= 42;
    if ((!normal_range && action != JStarsToriko::Knife) || !(Read<float>(actor, 0xbe4) > 0.f)) return;
    const auto* input = JStarsMotionProbe::LocalBattleInput(id);
    if (!input || !(Read<uint32_t>(input, 0x224) & (1u << 8))) return;
    const int team = ActiveTeam();
    if (ActorType(id, team) != Type::Triumph) return;
    const auto tags = JStarsTraining::Live::tag_active_pair.load(std::memory_order_relaxed);
    if (JStarsJustaway::ActiveTagFighter(id, tags) != id || id == SupportActor(team)) return;
    auto* fighter = const_cast<void*>(JStarsMotionProbe::FindFighterComponent(id));
    const int stamina = Read<int>(fighter, 0xb8);
    if (Read<int>(fighter, 0xac) <= 0 || stamina < GuardCancelCost ||
        (Read<uint8_t>(fighter, 0x80) & 0x40) || JStarsEffortCounter::InParryExchange(id)) return;
    auto* model = const_cast<void*>(JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340));
    const auto* context = Read<const void*>(model, 0x890);
    const auto* pose = Read<const void*>(context, 0x50);
    if (!pose || Read<int>(model, 0x594) != action ||
        Read<uintptr_t>(context, 0) != image + 0x7aef10 || Read<int>(context, 8) != id) return;
    const int clip = Read<int16_t>(pose, 0);
    const bool eligible = normal_range ? JStarsKenshinCancel::GroundNormal(action, clip) ||
        JStarsTsunaDashUppercut::Pose(action, clip) : JStarsToriko::FourthSquareActive(id, fighter, model);
    if (!eligible) return;
    const auto* physics = JStarsMotionProbe::LandingComponent(id, 9, 0x7b1780);
    using Grounded = int (__attribute__((sysv_abi)) *)(const void*, int);
    if (!physics || Native<Grounded>(0x608d0)(physics, 2) != 1) return;
    if (!JStarsKenshinCancel::StartSpecial(model, id, action, 1, "triumph_guard_cancel")) return;
    const int remaining = stamina - GuardCancelCost;
    Write(fighter, 0xb8, remaining);
    if (!remaining) Write(fighter, 0x80, uint8_t(Read<uint8_t>(fighter, 0x80) | 0x40));
    StartStaminaLock(id);
    JStarsBurstEffects::Triumph(id);
}

inline void Prepare(uintptr_t base, size_t size) {
    if (!JStarsMotionProbe::fast_r2_animations) return;
    image = base;
    JStarsBurstEffects::Prepare(base, size);
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&Reset), "Victory Burst reset registration failed");
    previous_tick = JStarsTraining::Live::observe_battle_tick;
    JStarsTraining::Live::observe_battle_tick = &BattleTick;
    JStarsTraining::Live::after_battle_tick = &AfterBattleTick;
    previous_motion = JStarsMotionProbe::after_motion;
    JStarsMotionProbe::after_motion = &GuardCancel;
    previous_damage = JStarsMotionProbe::adjust_resolved_damage;
    JStarsMotionProbe::adjust_resolved_damage = &Damage;
    previous_model_start = JStarsMotionProbe::after_model_start;
    JStarsMotionProbe::after_model_start = &TrackOpeningNormal;
    auto& patches = JStarsMods::plan.patches;
    // Keep the native card/stat update and skip its three original Burst adds.
    patches.push_back({"replus:victory-burst-types", 0x9d111, JStarsMods::Hex("745e"), JStarsMods::Hex("eb5e")});
    const auto add = [&](JStarsTraining::EntryHook& hook, size_t address, const char* prefix, uintptr_t callback) {
        auto patch = hook.Prepare(base, size, address, JStarsMods::Hex(prefix), callback);
        patch.owner = "replus:victory-burst-types";
        patches.push_back(std::move(patch));
    };
    add(support_duration_hook, 0x55c20, "554889e553504889fbe872470300", uintptr_t(&SupportDuration));
    add(stamina_delta_hook, 0x5dea0, "554889e54156534189f64889fbe8cee6fdff", uintptr_t(&StaminaDelta));
    add(guard_stamina_hook, 0x58850, "554889e54157415641554154534883ec18", uintptr_t(&GuardStamina));
}
}
