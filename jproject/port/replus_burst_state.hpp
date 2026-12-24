// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace JStarsBurstTypes {
enum class Type : int { None = -1, Friendship, Effort, Triumph };

inline uintptr_t image{};
inline constexpr unsigned ActorSlots = 32;
inline constexpr unsigned TimeUnitsPerSecond = 60 * 65536;
inline constexpr int GuardCancelCost = 30000;
inline std::atomic<uint64_t> battle_time{};
inline std::atomic<uint64_t> round_generation{};
inline std::array<std::atomic<uint64_t>, ActorSlots> no_stamina_until{};
inline constexpr uint64_t UltimateResponseDuration = 3 * TimeUnitsPerSecond;
inline std::array<std::atomic<uint64_t>, ActorSlots> ultimate_response_until{};
inline std::array<std::atomic<const void*>, ActorSlots> toriko_square_victim{};
enum class TorikoNailResponse { None, Opening, FollowUp };
inline std::array<std::atomic<const void*>, ActorSlots> toriko_nail_opening_victim{};
inline std::array<std::atomic<const void*>, ActorSlots> toriko_nail_follow_up_victim{};
inline bool (*delayed_ultimate_contact)(const void*){};
inline bool (*toriko_fourth_square)(const void*){};
inline TorikoNailResponse (*toriko_nail_contact)(const void*){};
inline constexpr int BurstChargeDivisor=3;
inline constexpr uint64_t BurstChargeDuration=4 * TimeUnitsPerSecond;
inline constexpr uint64_t BurstPassiveDelay=3 * TimeUnitsPerSecond / 2;
enum class StaminaPenalty { None, ReducedCharge, DelayedPassive };
struct ChargePenalty {
    std::atomic<const void*> fighter{};
    std::atomic<uint64_t> until{};
};
inline std::array<ChargePenalty, ActorSlots> charge_penalties{};
inline std::array<std::atomic<unsigned>, ActorSlots> tag_attack_owner{};
inline std::array<std::atomic<const void*>, ActorSlots> opening_armor{};

inline bool OpeningNormal(int action) { return action == 23 || action == 35; }

template<class T> inline T Read(const void* object, size_t offset) {
    T value{};
    if (object) std::memcpy(&value, static_cast<const unsigned char*>(object) + offset, sizeof(value));
    return value;
}

template<class T> inline void Write(void* object, size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}

template<class Fn> inline auto Native(size_t address) { return JStarsGuest::Cast<Fn>(image + address); }

inline const void* Voltage() {
    if (!image) return nullptr;
    const auto* gauge = Read<const void*>(reinterpret_cast<const void*>(image), 0x7e5c18);
    return gauge && Read<uintptr_t>(gauge, 0) == image + 0x7b3570 ? gauge : nullptr;
}

inline int ActiveTeam() {
    const auto* gauge = Voltage();
    if (!gauge || Read<int>(gauge, 8) != 3) return -1;
    const int team = Read<int>(gauge, 0x10);
    using Active = int (__attribute__((sysv_abi)) *)(const void*, int);
    return static_cast<unsigned>(team) < 2 && Native<Active>(0x8f380)(gauge, team) ? team : -1;
}

inline Type ActorType(int actor, int team) {
    if (team < 0 || static_cast<unsigned>(actor) >= ActorSlots) return Type::None;
    using Descriptor = const void* (__attribute__((sysv_abi)) *)(int);
    const auto* selected = Native<Descriptor>(0x3ccb0)(actor);
    if (!selected || Read<int>(selected, 0) != team) return Type::None;
    const auto type = Read<int>(selected, 0x44);
    return static_cast<unsigned>(type) <= 2 ? static_cast<Type>(type) : Type::None;
}

inline Type ActiveType(int actor) {
    return static_cast<unsigned>(actor) < ActorSlots ? ActorType(actor, ActiveTeam()) : Type::None;
}

inline int FighterId(const void* fighter) {
    if (!image || Read<uintptr_t>(fighter, 0) != image + 0x7b1620) return -1;
    const auto* owner = Read<const void*>(fighter, 0x10);
    return owner ? Read<int>(owner, 8) : -1;
}

inline bool UltimateResponseLocked(int actor) {
    return static_cast<unsigned>(actor) < ActorSlots &&
        ultimate_response_until[actor].load(std::memory_order_relaxed) >
            battle_time.load(std::memory_order_relaxed);
}

inline bool FighterDamageContact(const void* hit, int victim) {
    if (!hit || static_cast<unsigned>(victim) >= ActorSlots || Read<int>(hit, 8) != victim)
        return false;
    const int type = Read<int>(hit, 0x0c);
    const int outcome = Read<int>(hit, 0x14);
    return (type == 0 || type == 1) && (outcome == 1 || outcome == 2);
}

// The tag roster publishes reserve ownership independent of local control.
inline bool (*tag_reserve_contact)(int){};
inline bool UltimateContact(const void* hit, int victim) {
    return FighterDamageContact(hit, victim) &&
        (Read<int>(hit, 0x84) == 108 || (delayed_ultimate_contact && delayed_ultimate_contact(hit)));
}

inline bool ReserveUltimateContact(const void* hit,int victim){
    return tag_reserve_contact && tag_reserve_contact(victim) && UltimateContact(hit,victim);
}
inline void RecordCombatResponseHit(int actor, const void* fighter, const void* hit, int source_character) {
    if (!fighter || !FighterDamageContact(hit, actor)) return;
    const int action = Read<int>(hit, 0x84);
    const bool ground_square = source_character == 13 && action >= 23 && action <= 25 && Read<int>(hit, 0x0c) == 0;
    const bool toriko_square = Read<int>(hit, 0x14) == 1 && Read<int>(hit, 0x18) == 3 &&
        (ground_square || (toriko_fourth_square && toriko_fourth_square(hit)));
    toriko_square_victim[actor].store(toriko_square ? fighter : nullptr, std::memory_order_relaxed);
    const auto nail = toriko_nail_contact ? toriko_nail_contact(hit) : TorikoNailResponse::None;
    toriko_nail_opening_victim[actor].store(nail == TorikoNailResponse::Opening ? fighter : nullptr,
                                          std::memory_order_relaxed);
    toriko_nail_follow_up_victim[actor].store(nail == TorikoNailResponse::FollowUp ? fighter : nullptr,
                                            std::memory_order_relaxed);
    if (UltimateContact(hit, actor)) {
        const auto expiry = battle_time.load(std::memory_order_relaxed) + UltimateResponseDuration;
        ultimate_response_until[actor].store(expiry, std::memory_order_relaxed);
    }
}

inline bool TorikoSquareHitstun(int actor, const void* fighter, int action) {
    return fighter && action >= 47 && action <= 59 &&
        static_cast<unsigned>(actor) < ActorSlots &&
        toriko_square_victim[actor].load(std::memory_order_relaxed) == fighter;
}

inline TorikoNailResponse TorikoNailHitstun(int actor, const void* fighter) {
    if (!fighter || static_cast<unsigned>(actor) >= ActorSlots) return TorikoNailResponse::None;
    if (toriko_nail_follow_up_victim[actor].load(std::memory_order_relaxed) == fighter)
        return TorikoNailResponse::FollowUp;
    if (toriko_nail_opening_victim[actor].load(std::memory_order_relaxed) == fighter)
        return TorikoNailResponse::Opening;
    return TorikoNailResponse::None;
}

inline void ClearTorikoResponseHit(int actor) {
    toriko_square_victim[actor].store(nullptr, std::memory_order_relaxed);
    toriko_nail_opening_victim[actor].store(nullptr, std::memory_order_relaxed);
    toriko_nail_follow_up_victim[actor].store(nullptr, std::memory_order_relaxed);
}

// The contact batch can reconcile existing gray health to current HP before
// it calls the native damage writer. Retain the ceiling across that call.
struct ContactHealth {
    const void* fighter{};
    int ceiling{};
};
inline thread_local ContactHealth contact_health;

inline ContactHealth CaptureContactHealth(const void* fighter) {
    if (ActiveType(FighterId(fighter)) != Type::Effort) return {};
    const int current = Read<int>(fighter, 0xac);
    const int ceiling = Read<int>(fighter, 0xb0);
    const int maximum = Read<int>(fighter, 0xb4);
    return current > 0 && current <= ceiling && ceiling <= maximum ? ContactHealth{fighter, ceiling}
                                                                    : ContactHealth{};
}

inline void RetainContactHealth(void* fighter) {
    if (contact_health.fighter != fighter) return;
    const int current = Read<int>(fighter, 0xac);
    const int ceiling = Read<int>(fighter, 0xb0);
    if (current > 0 && ceiling == current && contact_health.ceiling > ceiling &&
        contact_health.ceiling <= Read<int>(fighter, 0xb4))
        Write(fighter, 0xb0, contact_health.ceiling);
}

inline bool StaminaLocked(int actor) {
    return static_cast<unsigned>(actor) < ActorSlots &&
        no_stamina_until[actor].load(std::memory_order_relaxed) > battle_time.load(std::memory_order_relaxed);
}

inline uint64_t StartStaminaLock(int actor) {
    const auto now = battle_time.load(std::memory_order_relaxed);
    const auto expires = now + 3 * TimeUnitsPerSecond;
    auto& timer = no_stamina_until[actor];
    auto previous = timer.load(std::memory_order_relaxed);
    while (previous < expires && !timer.compare_exchange_weak(previous, expires,
            std::memory_order_relaxed)) {}
    return now;
}

inline void BeginChargePenalty(int actor, const void* fighter) {
    if (!fighter || static_cast<unsigned>(actor) >= ActorSlots || ActiveType(actor) == Type::Effort)
        return;
    auto& penalty = charge_penalties[actor];
    penalty.fighter.store(fighter, std::memory_order_relaxed);
    penalty.until.store(battle_time.load(std::memory_order_relaxed) + BurstChargeDuration,
                        std::memory_order_release);
}

inline StaminaPenalty StaminaBurstPenalty(int actor, const void* fighter) {
    if (!fighter || static_cast<unsigned>(actor) >= ActorSlots) return StaminaPenalty::None;
    const auto& penalty = charge_penalties[actor];
    const auto end = penalty.until.load(std::memory_order_acquire);
    const auto now = battle_time.load(std::memory_order_relaxed);
    if (end <= now || penalty.fighter.load(std::memory_order_relaxed) != fighter ||
        ActiveType(actor) == Type::Effort) return StaminaPenalty::None;
    return end - now > BurstChargeDuration - BurstPassiveDelay
        ? StaminaPenalty::DelayedPassive : StaminaPenalty::ReducedCharge;
}

inline void ResetChargePenalties() {
    for (auto& penalty : charge_penalties) {
        penalty.until.store(0, std::memory_order_relaxed);
        penalty.fighter.store(nullptr, std::memory_order_relaxed);
    }
    for (auto& expiry : ultimate_response_until) expiry.store(0, std::memory_order_relaxed);
    for (unsigned actor = 0; actor < ActorSlots; ++actor) ClearTorikoResponseHit(actor);
    round_generation.fetch_add(1, std::memory_order_release);
}

inline void ResetStaminaLocks() {
    ResetChargePenalties();
    for (auto& lock : no_stamina_until) lock.store(0, std::memory_order_relaxed);
    for (auto& owner : tag_attack_owner) owner.store(0, std::memory_order_relaxed);
    for (auto& armor : opening_armor) armor.store(nullptr, std::memory_order_relaxed);
    battle_time.store(0, std::memory_order_relaxed);
}

inline int ScaleDamage(int damage, int percent) {
    if (damage <= 0) return damage;
    const auto scaled = int64_t(damage) * percent / 100;
    return scaled < INT32_MAX ? static_cast<int>(scaled) : INT32_MAX;
}

inline void ApplyDefense(Type type, int& damage, int& permanent_damage) {
    if (type == Type::Effort) {
        damage = ScaleDamage(damage, 65);
        permanent_damage = 0;
    } else if (type == Type::Triumph) {
        damage = ScaleDamage(damage, 115);
        permanent_damage = ScaleDamage(permanent_damage, 115);
    }
}
}
