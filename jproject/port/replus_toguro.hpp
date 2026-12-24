// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "character_charge.hpp"
#include "replus_dash.hpp"
#include "replus_effort_action.hpp"

namespace JStarsToguro {
using JStarsMotionProbe::Field;
using JStarsEffortAction::Edge;
using JStarsEffortAction::Group;
using Lookup = const void* (__attribute__((sysv_abi)) *)(int);
using Query = int (__attribute__((sysv_abi)) *)(int);
inline constexpr int Character = 11, Charge = 83, Awakening = 108;
inline constexpr int UltimateForm = 1, FullStamina = 200000, StaminaTick = FullStamina / 10;
inline constexpr int Slots = JStarsMotionProbe::battle_entity_slots;

inline uintptr_t base{};
template<class Function> inline auto Native(uintptr_t offset) {
    return JStarsGuest::Cast<Function>(base + offset);
}

struct Actor {
    const void* fighter{};
    const void* transforming{};
    bool awakening_owned{};
    int stamina_remainder{};
};
inline std::array<Actor, Slots> actors;
inline decltype(JStarsTraining::Live::stamina_rate_filter) previous_rates{};
inline decltype(JStarsTraining::Live::observe_stamina_tick) previous_stamina_tick{};
inline decltype(JStarsMotionProbe::replace_action_resource) previous_resource{};
inline decltype(JStarsMotionProbe::resolved_hit) previous_hit{};
inline decltype(JStarsMotionProbe::select_character_branch) previous_branch{};
inline decltype(JStarsMotionProbe::after_action_phase) previous_phase{};
inline JStarsTraining::EntryHook set_form_hook;

inline const void* Fighter(int id) {
    const auto* fighter = unsigned(id) < Slots ? JStarsMotionProbe::FindFighterComponent(id) : nullptr;
    return fighter && Field<int>(fighter, 0x3c) == Character ? fighter : nullptr;
}
inline const void* Model(int id) {
    return JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340);
}
inline Actor& State(int id, const void* fighter) {
    auto& state = actors[id];
    if (state.fighter != fighter) state = {fighter};
    return state;
}
inline bool Awakened(int id) {
    return Native<Lookup>(0x3cd90)(id) && Native<Query>(0x3ce50)(id) == UltimateForm;
}
inline int Action(const void* context) {
    if (!context || Field<uintptr_t>(context, 0) != base + 0x7aef10) return -1;
    const auto* resource = Field<const void*>(context, 0x30);
    const auto* action = resource ? Field<const void*>(resource, 0x50) : nullptr;
    return action ? Field<int>(action, 0) : -1;
}
inline int Clip(const void* context) {
    const auto* pose = Field<const void*>(context, 0x50);
    return pose ? Field<int16_t>(pose, 0) : -1;
}
inline int ChargeRate(int rate, int health, int maximum) {
    if (rate <= 0 || maximum <= 0) return rate;
    const int64_t damage = maximum - std::clamp(health, 0, maximum);
    const int64_t falloff = 3LL * maximum;
    return int(std::min<int64_t>(INT32_MAX,
        rate + (int64_t(rate) * std::min(4 * damage, falloff)) / (2 * falloff)));
}
inline int HitStamina(int& remainder) {
    const int numerator = 2 * StaminaTick + remainder;
    remainder = numerator % 3;
    return numerator / 3;
}
inline void Rates(const void* fighter, std::array<int, 3>& rates) {
    if (previous_rates) previous_rates(fighter, rates);
    if (Field<int>(fighter, 0x3c) != Character || Field<int>(fighter, 0xac) <= 0) return;
    const int id = JStarsBurstTypes::FighterId(fighter);
    if (Fighter(id) != fighter || Native<Query>(0x3fbe0)(id) != Charge) return;
    for (size_t i = 0; i < 2; ++i)
        rates[i] = ChargeRate(rates[i], Field<int>(fighter, 0xac), Field<int>(fighter, 0xb4));
}
inline bool StaminaBroken(const void* fighter) {
    return (Field<uint8_t>(fighter, 0x80) & 0x40) != 0;
}

inline void Hit(void* receiver, int damage, const void* hit, void* victim) {
    if (previous_hit) previous_hit(receiver, damage, hit, victim);
    if (damage <= 0 || !hit || !victim) return;
    const int outcome = Field<int>(hit, 0x14);
    if (outcome != 1 && outcome != 2) return;
    // The resolver receives the struck fighter directly. The contact record
    // carries attack ownership, which can differ from the victim or projectile.
    const int id = JStarsBurstTypes::FighterId(victim);
    const int source = Field<int>(hit, 4);
    if (Fighter(id) != victim || unsigned(source) >= Slots || source == id ||
        Field<int>(victim, 0xac) <= 0 || StaminaBroken(victim) || JStarsBurstTypes::StaminaLocked(id)) return;
    const int current = Field<int>(victim, 0xb8), capacity = Field<int>(victim, 0xbc);
    if (current < 0 || current > capacity || capacity > FullStamina || current == FullStamina) return;
    const int next = std::min(FullStamina, current + HitStamina(State(id, victim).stamina_remainder));
    const std::array gauge{next, std::max(capacity, next)};
    std::memcpy(static_cast<unsigned char*>(victim) + 0xb8, gauge.data(), sizeof(gauge));
    JStarsLatency::Record("toguro_hit_stamina", id, next - current, next);
}

inline const void* FormComponent(int id) {
    const auto* form = JStarsMotionProbe::LandingComponent(id, 18, 0x7b1920);
    if (!form) return nullptr;
    const auto* appearance = Native<Lookup>(0x3cd90)(id);
    return appearance && Field<const void*>(form, 0x28) == appearance ? form : nullptr;
}
using FormSetter = void (__attribute__((sysv_abi)) *)(void*, int, int);
inline void (*around_form_change)(void*,int,int,FormSetter){};
inline bool KeepForm(const Actor& state, const void* fighter) {
    return state.fighter == fighter && (state.awakening_owned || state.transforming) &&
        Field<int>(fighter, 0xac) > 0 && !StaminaBroken(fighter);
}
inline void __attribute__((sysv_abi)) FilterForm(void* form, int requested, int mode) {
    using Entity = int (__attribute__((sysv_abi)) *)(const void*);
    if (requested == 0 && Field<uintptr_t>(form, 0) == base + 0x7b1920) {
        const int id = Native<Entity>(0x8a3a0)(form);
        if (const auto* fighter = Fighter(id); fighter && KeepForm(actors[id], fighter))
            return;
    }
    const auto original=JStarsGuest::Cast<FormSetter>(set_form_hook.Original());
    if(around_form_change)around_form_change(form,requested,mode,original);
    else original(form,requested,mode);
}
inline void ObserveStamina(void* fighter) {
    if (previous_stamina_tick) previous_stamina_tick(fighter);
    if (Field<int>(fighter, 0x3c) != Character) return;
    const int id = JStarsBurstTypes::FighterId(fighter);
    if (Fighter(id) != fighter) return;
    auto& state = State(id, fighter);
    if (!state.awakening_owned) return;
    const auto* form = FormComponent(id);
    if (KeepForm(state, fighter)) {
        // An appearance reload during a tag rebind can bypass the native
        // form setter. Preserve the earned form across the rebind.
        if (form && !Awakened(id))
            Native<FormSetter>(0x63030)(const_cast<void*>(form), UltimateForm, 0);
        return;
    }
    state.awakening_owned = false;
    state.transforming = nullptr;
    if (form) Native<FormSetter>(0x63030)(const_cast<void*>(form), 0, 0);
    JStarsLatency::Record("toguro_awakening_end", id, Field<int>(fighter, 0xb8),
                          Field<uint8_t>(fighter, 0x80) & 0x40);
}

inline constexpr size_t StockChargeSize = 584, AwakeningSize = 1728;
inline constexpr uint64_t StockChargeHash = 0x0250c8aca3d25601ULL;
inline constexpr uint64_t AwakeningHash = 0x386a8e2c6a0e5659ULL;
inline constexpr uint8_t AwakeningGroup = 4;
inline constexpr int TransformIn = 16, Transform = 17, TransformOut = 18;
inline constexpr Edge AwakeningEntry{AwakeningGroup, 0, JStarsEffortAction::LocalEdge, 0, 0};
inline constexpr uint16_t ChargeMaxGroup = 2;
inline std::vector<unsigned char> charge_graph;
inline std::once_flag charge_graph_built;
inline std::atomic<const unsigned char*> charge_groups{};

inline bool Authored(std::span<const unsigned char> bytes, size_t size, uint64_t hash) {
    return bytes.size() >= size && JStarsMotionProbe::SaikiAssetFingerprint(bytes.data(), size) == hash;
}
inline std::vector<unsigned char> BuildCharge(std::span<const unsigned char> charge,
                                              std::span<const unsigned char> awakening) {
    using namespace JStarsEffortAction;
    Tables stock{}, donor{};
    if (!Authored(charge, StockChargeSize, StockChargeHash) || !Authored(awakening, AwakeningSize, AwakeningHash) ||
        !SplitTables(charge.first(StockChargeSize), stock) || !SplitTables(awakening.first(AwakeningSize), donor))
        return {};

    std::array<std::vector<unsigned char>, Widths.size()> tables;
    for (size_t i = 0; i < tables.size(); ++i)
        tables[i].assign(stock[i].begin(), stock[i].end());
    const auto charge_max = Field<Group>(stock[0].data(), ChargeMaxGroup * sizeof(Group));
    const auto exit = Field<Edge>(stock[1].data(), charge_max.first_edge * sizeof(Edge));
    for (unsigned phase = 0; phase < 3; ++phase) {
        // Only the transform poses from action108. Retain their authored
        // animation, form cue, effect/camera events, and charge voice.
        const auto donor_group = Field<Group>(donor[0].data(), (7 + phase) * sizeof(Group));
        const auto* source_pose = donor[5].data() + donor_group.record * Widths[5];
        std::array<unsigned char, 60> pose;
        std::memcpy(pose.data(), source_pose, pose.size());
        for (size_t table = 6; table < tables.size(); ++table) {
            const size_t field = 0x28 + (table - 6) * 4;
            const auto count = Field<uint16_t>(pose.data(), field + 2);
            const auto first = Field<uint16_t>(pose.data(), field) * Widths[table];
            const auto entry = donor[table].subspan(first, count * Widths[table]);
            const auto index = static_cast<uint16_t>(tables[table].size() / Widths[table]);
            std::memcpy(pose.data() + field, &index, sizeof(index));
            tables[table].insert(tables[table].end(), entry.begin(), entry.end());
        }
        const auto record = static_cast<uint16_t>(tables[5].size() / Widths[5]);
        const auto edge_index = static_cast<uint16_t>(tables[1].size() / sizeof(Edge));
        Append(tables[0], Group{2, record, edge_index, 1});
        Append(tables[5], pose);
        auto edge = exit;
        if (phase < 2) {
            edge.group = static_cast<uint8_t>(AwakeningGroup + phase + 1);
            edge.selector = 0;
            edge.link = LocalEdge;
        }
        Append(tables[1], edge);
    }

    std::vector<unsigned char> result;
    Append(result, Signature);
    for (size_t i = 0; i < tables.size(); ++i) {
        Append(result, static_cast<uint32_t>(tables[i].size() / Widths[i]));
        result.insert(result.end(), tables[i].begin(), tables[i].end());
    }
    return result;
}
inline const void* ReplaceResource(void* runner, const void* stock) {
    const auto* inherited = previous_resource ? previous_resource(runner, stock) : stock;
    if (!runner || !stock || inherited != stock ||
        Field<uint32_t>(stock, 0) != JStarsEffortAction::Signature ||
        Field<uint32_t>(stock, 4) != 4) return inherited;
    const auto* model = static_cast<const unsigned char*>(runner) - 0x7c0;
    if (Field<uintptr_t>(model, 0) != base + 0x7b1340) return inherited;
    const auto* owner = Field<const void*>(model, 0x10);
    const int id = owner ? Field<int>(owner, 8) : -1;
    if (!Fighter(id) || Model(id) != model ||
        JStarsLimitBurst::bursts[id].phase != JStarsLimitBurst::Phase::Idle) return inherited;
    MEMORY_BASIC_INFORMATION memory{};
    if (!VirtualQuery(stock, &memory, sizeof(memory)) || memory.State != MEM_COMMIT ||
        (memory.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return inherited;
    const size_t offset = uintptr_t(stock) - uintptr_t(memory.BaseAddress);
    if (memory.RegionSize - offset < StockChargeSize) return inherited;
    const std::span source{static_cast<const unsigned char*>(stock), StockChargeSize};
    if (!Authored(source, StockChargeSize, StockChargeHash)) return inherited;
    const auto donor = JStarsEffortAction::StockAsset(id, Awakening);
    if (!Authored(donor, AwakeningSize, AwakeningHash)) return inherited;
    std::call_once(charge_graph_built, [&] {
        charge_graph = BuildCharge(source, donor);
        if (!charge_graph.empty()) charge_groups.store(charge_graph.data() + 8, std::memory_order_release);
    });
    return charge_graph.empty() ? inherited : charge_graph.data();
}

inline bool ChargeGraph(const void* context) {
    if (Action(context) != Charge) return false;
    const auto* groups = charge_groups.load(std::memory_order_acquire);
    return groups && Field<const void*>(Field<const void*>(context, 0x30), 0x10) == groups;
}

inline bool CanAwaken(int id, const void* fighter) {
    return Field<int>(fighter, 0xb8) >= FullStamina &&
        Field<int>(fighter, 0xbc) >= FullStamina && Field<int>(fighter, 0xac) > 0 &&
        !StaminaBroken(fighter) && JStarsLimitBurst::bursts[id].phase == JStarsLimitBurst::Phase::Idle &&
        !JStarsBurstTypes::StaminaLocked(id) && !Awakened(id) && FormComponent(id);
}

inline const void* SelectAwakening(const void* context, const void* selected) {
    if (previous_branch) selected = previous_branch(context, selected);
    if (!ChargeGraph(context)) return selected;
    const int clip = Clip(context);
    if (clip != 14 && clip != 15) return selected;
    const int id = Field<int>(context, 8);
    const auto* fighter = Fighter(id);
    if (!fighter || !CanAwaken(id, fighter)) return selected;
    auto& state = State(id, fighter);
    if (state.awakening_owned) return selected;
    // Branch inside the running charge action. The stock Ultimate has its own
    // eligibility and exit rules, which do not apply to a full Level 2 charge.
    state.transforming = context;
    return &AwakeningEntry;
}

inline void Phase(void* runner, const void* previous) {
    if (previous_phase) previous_phase(runner, previous);
    const int id = Field<int>(previous, 8);
    const auto* fighter = Fighter(id);
    const auto* model = fighter ? Model(id) : nullptr;
    if (!model || runner != static_cast<const unsigned char*>(model) + 0x7c0) return;
    auto& state = State(id, fighter);
    if (!state.transforming) return;
    const auto* context = Field<const void*>(runner, 0xd0);
    if (context != state.transforming || !ChargeGraph(context)) {
        state.transforming = nullptr;
        return;
    }
    const int clip = Clip(context);
    if (clip == 14 || clip == 15) return;
    if (clip < TransformIn || clip > TransformOut) {
        state.transforming = nullptr;
        return;
    }
    if (clip != Transform || state.awakening_owned || !KeepForm(state, fighter)) return;
    const auto* form = FormComponent(id);
    if (!form) return;
    state.awakening_owned = true;
    if (!Awakened(id)) Native<FormSetter>(0x63030)(const_cast<void*>(form), UltimateForm, 0);
    JStarsLatency::Record("toguro_charge_awakening", id, UltimateForm, FullStamina);
}

inline float LocomotionScale(const void* actor) {
    const int action = Field<int>(actor, 0xb4);
    const int clip = Field<int>(actor, 0x158);
    const bool skid = action == 0 && (clip == 40 || clip == 43);
    const bool locomotion = (action >= 8 && action <= 13) || (action >= 16 && action <= 20);
    if (!(skid || locomotion)) return 1.f;
    const int id = Field<int>(actor, 8);
    return Fighter(id) && Awakened(id) ? 1.15f : 1.f;
}
inline void Reset() {
    actors = {};
}
inline void Prepare(uintptr_t address, size_t size) {
    using namespace JStarsMotionProbe;
    if (!fast_r2_animations) return;
    base = address;
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&Reset), "Toguro battle reset registration");
    previous_rates = std::exchange(JStarsTraining::Live::stamina_rate_filter, &Rates);
    previous_stamina_tick = std::exchange(JStarsTraining::Live::observe_stamina_tick, &ObserveStamina);
    previous_resource = std::exchange(replace_action_resource, &ReplaceResource);
    auto patch = set_form_hook.Prepare(address, size, 0x63030,
        JStarsMods::Hex("554889e54157415641554154534883ec28"), uintptr_t(&FilterForm));
    patch.owner = "replus:toguro-earned-awakening";
    JStarsMods::plan.patches.push_back(std::move(patch));
    previous_hit = std::exchange(resolved_hit, &Hit);
    previous_branch = std::exchange(select_character_branch, &SelectAwakening);
    previous_phase = std::exchange(after_action_phase, &Phase);
    JStarsReplus::locomotion_scale = &LocomotionScale;
}
}
