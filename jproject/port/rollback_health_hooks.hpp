// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "rollback_clock_hooks.hpp"

namespace JStarsRollbackHealthHooks {

enum class Source : uint8_t { Damage, Recovery, Reconcile };

enum class Failure : uint8_t {
    None,
    Identity,
    ActorIndex,
    Scene,
    Registration,
    Roster,
    HealthFields,
    BindingChanged,
    HealthContract,
};

struct DamageOrigin {
    std::array<uint32_t, 8> returns{};
    unsigned count{};
    std::array<uint32_t, 3> message_header{};
    bool has_message{}, same_fighter{};
};

struct ContactTerm {
    int32_t source_slot{}, type{}, variant{}, hp{}, recoverable{}, stamina{};
    int32_t computed_hp{}, computed_recoverable{};
    uint32_t attack_scale{}, defense_scale{};
    bool scaled{};
};
struct ContactBatch {
    std::array<ContactTerm,8> terms{};
    uint32_t count{};
    int32_t hp_sum{}, recoverable_sum{}, stamina_debit{};
    std::array<int32_t,3> stamina_before{};
    bool observed{}, suppressed{}, spend_eligible{}, double_spend{};
    uintptr_t context{}, owner{};
    struct Survival {
        int32_t descriptor_guard{}, ignores_guard{}, mode{}, accumulated{};
        bool skill{}, observed{};
    } survival;
};
struct Step {
    // Native flag word, current HP, recoverable HP, maximum HP.
    std::array<uint32_t, 4> before{}, after{};
    uint32_t actor{}, team{};
    int32_t damage{}, recoverable_damage{}, result{};
    Failure failure{Failure::None};
    int32_t recovery_delta{};
    uint32_t caller_return_rva{};
    Source source{Source::Damage};
    DamageOrigin origin{};
    ContactBatch contacts{};
};

inline void (*observe)(const Step&) noexcept{};
inline void (*observe_fighter_ranges)(uintptr_t,uint32_t,uint32_t) noexcept{};
inline void (*describe_damage_message)(uintptr_t, DamageOrigin&) noexcept{};
inline void (*describe_contacts)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uintptr_t, ContactBatch&) noexcept{};

inline void Report(void (*observer)(const Step&) noexcept,uintptr_t fighter,const Step& step) noexcept {
    observer(step);
    if(step.failure==Failure::None && observe_fighter_ranges)
        observe_fighter_ranges(fighter,step.actor,step.team);
}

namespace Detail {

using JStarsRollbackClockHooks::Detail::Fetch;
using JStarsRollbackClockHooks::Detail::ClockVtableRva;
using JStarsRollbackClockHooks::Detail::MatchManagerRva;

inline constexpr size_t HealthRva = 0x5dfa0;
inline constexpr size_t FighterVtableRva = 0x7b1620;
inline constexpr size_t EntityRegistryRva = 0x7e5bb8;
inline constexpr uint32_t FighterFactory = 7;
inline constexpr size_t FighterSlot = 6;
inline JStarsTraining::EntryHook health_hook;
inline uintptr_t game_base{};
inline size_t game_extent{};

// Preserve only title-relative return addresses. Stop at a foreign frame or a
// broken frame-pointer chain. Omitted ancestors do not invalidate the HP call.
inline DamageOrigin DamageCaller(uintptr_t caller, uintptr_t frame, uintptr_t stack_start) noexcept {
    DamageOrigin origin{};
    while (caller > game_base && caller-game_base < game_extent && caller-game_base <= UINT32_MAX) {
        origin.returns[origin.count++] = static_cast<uint32_t>(caller-game_base);
        if (origin.count == origin.returns.size() || frame<=stack_start ||
            frame-stack_start>1024*1024 || frame%sizeof(uintptr_t)) break;
        std::array<uintptr_t,2> link{};
        if (!Fetch(frame,0,link)) break;
        caller=link[1];
        frame=link[0]>frame ? link[0] : 0;
    }
    return origin;
}

struct Binding {
    uintptr_t match_manager{}, scene{}, clock{}, teams{}, roster_record{};
    uintptr_t entity_registry{}, entities{}, owner{}, components{};
    uint32_t actor{}, team{}, roster{}, ordinal{}, character{}, roster_slot{};
    bool operator==(const Binding&) const = default;
};

struct Sample {
    Binding binding{};
    std::array<uint32_t, 4> health{};
};

struct FighterIdentity {
    uintptr_t vtable{};
    uint32_t factory{}, reserved{};
    uintptr_t owner{};
    uintptr_t reserved2{}, self{};
    uint32_t team{}, roster{}, ordinal{}, reserved3{}, reserved4{}, character{};
};
static_assert(sizeof(FighterIdentity) == 0x40 && offsetof(FighterIdentity, character) == 0x3c);

inline bool OwnsFighterVtable(uintptr_t base, const FighterIdentity& fighter) noexcept {
    // 8b000 records the factory number at +8. The slot comes from the
    // component's vtable in 8a660 and is a separate native identifier.
    if (fighter.vtable != base + FighterVtableRva || fighter.factory != FighterFactory) return false;
    uintptr_t slot{}, flags{}, getter{}, health{}, reconcile{};
    return Fetch(fighter.vtable, 0x20, slot) && slot == base + 0x52a520 &&
           Fetch(fighter.vtable, 0x30, flags) && flags == base + 0x52a540 &&
           Fetch(fighter.vtable, 0x98, getter) && getter == base + 0x5e090 &&
           Fetch(fighter.vtable, 0xb0, health) && health == base + HealthRva &&
           Fetch(fighter.vtable, 0xb8, reconcile) && reconcile == base + 0x5e070;
}

inline bool ResolveScene(uintptr_t base, Binding& binding) noexcept {
    // d3930 and d3ab0 use the override table first, then the primary scene.
    auto& b = binding;
    if (!Fetch(base, MatchManagerRva, b.match_manager) || !Fetch(b.match_manager, 8, b.scene))
        return false;
    if (!b.scene) {
        uintptr_t primary{};
        if (!Fetch(b.match_manager, 0, primary) || !Fetch(primary, 0x88, b.scene)) return false;
    }

    uintptr_t clock_vtable{};
    uint32_t clock_id{}, clock_active{};
    return Fetch(b.scene, 0x80, b.clock) &&
           Fetch(b.clock, 0, clock_vtable) && clock_vtable == base + ClockVtableRva &&
           Fetch(b.clock, 8, clock_id) && clock_id == 15 &&
           Fetch(b.clock, 0x10, clock_active) && clock_active &&
           Fetch(b.scene, 0x30, b.teams) && b.teams;
}

inline bool ResolveOwner(uintptr_t base, uintptr_t fighter, Binding& b) noexcept {
    // 8b0e0 resolves current component slot 6 of the registered entity.
    uint32_t registry_capacity{}, component_capacity{};
    uintptr_t node{}, component{};
    return Fetch(base, EntityRegistryRva, b.entity_registry) &&
           Fetch(b.entity_registry, 0x98, registry_capacity) && b.actor < (registry_capacity >> 1) &&
           Fetch(b.entity_registry, 0x90, b.entities) &&
           Fetch(b.entities, sizeof(uintptr_t) * b.actor, node) && node == b.owner &&
           Fetch(b.owner, 0x20, component_capacity) && (component_capacity >> 1) > FighterSlot &&
           Fetch(b.owner, 0x18, b.components) &&
           Fetch(b.components, sizeof(uintptr_t) * FighterSlot, component) && component == fighter;
}

inline bool ResolveRoster(Binding& b) noexcept {
    // 3cc50 -> 36f60 -> 8b810 provides the four native slots for the team.
    // 38810 resolves each roster record's ordinal-zero owner.
    std::array<int32_t, 4> slots{};
    if (!Fetch(b.teams, 0x8c + b.team * 0x40, slots)) return false;
    for (const auto slot : slots) {
        if (slot < 0 || slot >= 6) continue;
        uintptr_t record{}, owner{};
        if (!Fetch(b.teams, 0x20 + sizeof(uintptr_t) * slot, record)) return false;
        if (!record) continue;
        if (!Fetch(record, 8, owner)) return false;
        if (owner != b.owner) continue;
        if (b.roster_record) return false;
        b.roster_record = record;
        b.roster_slot = static_cast<uint32_t>(slot);
    }
    return b.roster_record != 0;
}

inline Failure Capture(uintptr_t base, uintptr_t address, Sample& sample) noexcept {
    FighterIdentity fighter{};
    if (!Fetch(address, 0, fighter) || fighter.self != address || fighter.team > 1 ||
        fighter.roster > 3 || fighter.ordinal != 0 || fighter.character > INT32_MAX ||
        !OwnsFighterVtable(base, fighter)) return Failure::Identity;

    auto& b = sample.binding;
    b.owner = fighter.owner;
    b.team = fighter.team;
    b.roster = fighter.roster;
    b.ordinal = fighter.ordinal;
    b.character = fighter.character;
    if (!Fetch(b.owner, 8, b.actor) || b.actor >= 24) return Failure::ActorIndex;
    if (!ResolveScene(base, b)) return Failure::Scene;
    if (!ResolveOwner(base, address, b)) return Failure::Registration;
    if (!ResolveRoster(b)) return Failure::Roster;

    std::array<uint32_t, 3> hp{};
    if (!Fetch(address, 0x80, sample.health[0]) || !Fetch(address, 0xac, hp) || !hp[2] ||
        hp[0] > INT32_MAX || hp[1] > INT32_MAX || hp[2] > INT32_MAX) return Failure::HealthFields;
    std::copy(hp.begin(), hp.end(), sample.health.begin() + 1);
    return Failure::None;
}

using Health = int32_t (__attribute__((sysv_abi)) *)(void*, int32_t, int32_t);

extern "C" inline __attribute__((sysv_abi,used,noinline)) int32_t JStarsObserveHealthWithCaller(
        void* fighter, int32_t damage, int32_t recoverable_damage, uintptr_t caller_frame, uintptr_t stack_start,
        uintptr_t contact_context) {
    const auto observer = observe;
    const auto original = JStarsGuest::Cast<Health>(health_hook.Original());
    if (!observer) return original(fighter, damage, recoverable_damage);

    const auto address = reinterpret_cast<uintptr_t>(fighter);
    Sample before{}, after{};
    Step step{};
    step.failure = Capture(game_base, address, before);
    step.damage = damage;
    step.recoverable_damage = recoverable_damage;
    if (step.failure == Failure::None) {
        step.origin = DamageCaller(reinterpret_cast<uintptr_t>(__builtin_return_address(0)),caller_frame,stack_start);
        if (describe_damage_message) describe_damage_message(address, step.origin);
        if (describe_contacts && step.origin.count && step.origin.returns[0] == 0x57d3f)
            describe_contacts(contact_context, address, before.binding.owner, caller_frame, stack_start, step.contacts);
    }
    step.result = original(fighter, damage, recoverable_damage);
    // The admitted native function only changes the two mutable HP fields.
    // A second checked lookup covers registration changes during the call, but
    // cannot prove allocator generations or synchronize other native workers.
    if (step.failure == Failure::None) {
        if (Capture(game_base, address, after) != Failure::None || before.binding != after.binding)
            step.failure = Failure::BindingChanged;
        else if (before.health[0] != after.health[0] || before.health[3] != after.health[3] ||
                 (step.result != 0 && step.result != 1))
            step.failure = Failure::HealthContract;
        else {
            step.before = before.health;
            step.after = after.health;
            step.actor = before.binding.actor;
            step.team = before.binding.team;
        }
    }
    Report(observer,address,step);
    return step.result;
}

// Preserve the guest frame pointer before the Windows compiler establishes
// its own frame. The original three arguments and return address stay in place.
inline __attribute__((sysv_abi,naked)) int32_t ObserveHealth(void*, int32_t, int32_t) {
    asm("movq %rbp, %rcx\n\t"
        "movq %rsp, %r8\n\t"
        "movq %r12, %r9\n\t"
        "jmp JStarsObserveHealthWithCaller");
}

} // namespace Detail

inline void Prepare(uintptr_t base, size_t size) {
    if (!observe) return;
    using namespace Detail;
    JStarsMods::Require(size >= MatchManagerRva + sizeof(uintptr_t) && base <= UINTPTR_MAX - size,
                       "native health globals outside image");
    for (const auto& patch : JStarsMods::plan.patches)
        JStarsMods::Require(patch.rva != HealthRva, "native health site already has a patch");
    const auto prefix = JStarsMods::Hex("554889e54156534889fb448b83ac000000");
    auto patch = health_hook.Prepare(base, size, HealthRva, prefix, uintptr_t(&ObserveHealth));
    patch.owner = "diagnostic:native-fighter-health-step";
    game_base = base;
    game_extent = size;
    JStarsMods::plan.patches.push_back(std::move(patch));
}

} // namespace JStarsRollbackHealthHooks
