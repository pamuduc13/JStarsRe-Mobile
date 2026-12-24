// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_effort_action.hpp"
#include "network_gameplay_input.hpp"

namespace JStarsLimitBurst {
using JStarsMotionProbe::Field;

inline constexpr uint32_t Chord = (1u << 7) | (1u << 8);
inline constexpr unsigned AuthoredFreezeFrames = 6;
inline constexpr int ChargeAction = 83;
inline constexpr int ChargeMaxClip = 15;
inline constexpr int StaminaCost = 50000;
inline constexpr float KnockbackSpeed = 30.f;
inline uintptr_t base{};
inline JStarsTraining::EntryHook entry_branch;
inline JStarsTraining::EntryHook gameplay_track;
inline unsigned updates_per_authored_frame{};
inline bool (*training_input)(int){};
inline bool (*training_auto_burst)(int){};
inline void (*training_burst_used)(int){};
inline std::array<bool,JStarsMotionProbe::battle_entity_slots> training_contacts;
inline void MarkTrainingContact(int id){
    if(unsigned(id)<training_contacts.size() && training_auto_burst && training_auto_burst(id))training_contacts[id]=true;
}
inline constexpr bool TrainingHitReaction(int action){return action>=47 && action<=59;}
inline constexpr bool FirstTrainingHitFrame(int previous,int current,bool new_contact){
    return TrainingHitReaction(current) && (!TrainingHitReaction(previous)||new_contact);
}
inline void (*previous_motion)(void*){};
inline bool (*extra_freeze)(const void*){};
inline bool (*attack_protected)(int, const void*){};
inline bool (*suppress_extra_gameplay_track)(const void*){};
inline std::array<int, 4> (*team_fighters)(int){};

inline bool CanGuardBurst(int attacker, int defender);

enum class Phase { Idle, ChargeQueued, ChargePlaying };

struct Target {
    const void* fighter{};
    int id{-1};
};

struct Burst {
    const void* actor{};
    void* fighter{};
    const void* charge_edge{};
    Phase phase{};
    unsigned elapsed_updates{};
    bool chord_down{};
    bool released{};
    std::array<Target, 2> targets{};
    const JStarsEffortAction::Graph* visual_graph{};
    const void* visual_runner{};
    const void* visual_stock{};
    bool visual_pending{};
    int last_action=-1;
};
inline thread_local std::array<Burst, JStarsMotionProbe::battle_entity_slots> bursts{};
inline thread_local uint64_t round_generation{};
inline thread_local std::deque<JStarsEffortAction::Graph> visual_graphs;
inline const void* (*previous_resource)(void*, const void*){};
inline bool (*previous_branch)(void*, const void*){};

inline JStarsEffortAction::Graph GintokiTaunt(std::span<const unsigned char> taunt,
                                           std::span<const unsigned char> charge) {
    auto graph = JStarsEffortAction::Isolate(taunt, {82, 1, 19}, -1, true);
    if (graph.bytes.empty() || !JStarsEffortAction::BindCarrier(graph, charge, ChargeAction)) return {};
    return graph;
}
inline bool VisualLoaded(const Burst& burst) {
    return burst.visual_graph && burst.visual_runner &&
        Field<const void*>(burst.visual_runner, 0x20) == burst.visual_graph->bytes.data() + 8;
}
inline const void* ReplaceResource(void* runner, const void* stock) {
    for (auto& burst : bursts) {
        if (!burst.visual_pending || burst.phase != Phase::ChargeQueued ||
            burst.visual_runner != runner || burst.visual_stock != stock) continue;
        burst.visual_pending = false;
        return burst.visual_graph->bytes.data();
    }
    return previous_resource ? previous_resource(runner, stock) : stock;
}
inline const void* BurstEntry(const void* resource, const Burst& burst) {
    if (!burst.visual_graph) return nullptr;
    return resource && Field<const void*>(resource, 0x10) == burst.visual_graph->bytes.data() + 8
        ? Field<const void*>(resource, 0x20) : nullptr;
}

inline bool InHitstun(int action) {
    // The native action banks distinguish grounded front/rear, heavy
    // front/rear and down-forward reactions from air, blow and fall.
    return action == 47 || action == 48 || (action >= 51 && action <= 53);
}

inline bool CanSpend(int current, int capacity, bool broken) {
    return !broken && capacity > 0 && capacity <= 200000 &&
           current <= capacity && current >= StaminaCost;
}

inline bool SpendStamina(void* fighter, int id) {
    const int stamina = Field<int>(fighter, 0xb8);
    if (!CanSpend(stamina, Field<int>(fighter, 0xbc), Field<uint8_t>(fighter, 0x80) & 0x40))
        return false;
    auto* data = static_cast<unsigned char*>(fighter);
    const int remaining = stamina - StaminaCost;
    // The native generic debit can double costs and reduce overcharge capacity.
    // This move has a fixed price and uses the native break bit on exhaustion.
    std::memcpy(data + 0xb8, &remaining, sizeof(remaining));
    if (remaining == 0) data[0x80] |= 0x40;
    JStarsLatency::Record("limit_burst_activated", id, stamina, remaining);
    return true;
}

inline bool PressedChord(uint32_t held, uint32_t pressed, bool was_down) {
    return !was_down && (held & Chord) == Chord && (pressed & Chord) != 0;
}

inline bool IsFreezeActive(unsigned updates, unsigned rate_multiplier) {
    return updates < AuthoredFreezeFrames * rate_multiplier;
}

inline const void* ChargeMaxEdge(const void* resource) {
    if (!resource) return nullptr;
    const auto* groups = Field<const unsigned char*>(resource, 0x10);
    const auto* edges = Field<const unsigned char*>(resource, 0x20);
    const auto* records = Field<const unsigned char*>(resource, 0x60);
    const auto* rows = Field<const void*>(resource, 0x50);
    const auto group_count = Field<uint32_t>(resource, 0x18) / 2;
    const auto edge_count = Field<uint32_t>(resource, 0x28) / 2;
    const auto record_count = Field<uint32_t>(resource, 0x68) / 2;
    if (!groups || !edges || !records || !rows || Field<uint32_t>(resource, 0x58) < 2 ||
        Field<int>(rows, 0) != ChargeAction || group_count > 255 ||
        edge_count > 1024 || record_count > 1024)
        return nullptr;
    for (unsigned index = 0; index < edge_count; ++index) {
        const auto* edge = edges + index * 8;
        const auto group = Field<uint8_t>(edge, 0);
        if (!group || group >= group_count || Field<uint8_t>(edge, 1) ||
            Field<uint16_t>(edge, 2) != 0xffff) continue;
        const auto* destination = groups + group * 8;
        const auto record = Field<uint16_t>(destination, 2);
        if (Field<uint16_t>(destination, 0) != 2 || record >= record_count) continue;
        const auto* pose = records + record * 60;
        // Naruto, Sasuke and Madara use phase 3 for their authored full charge.
        const auto phase = Field<int16_t>(pose, 4);
        if (Field<int16_t>(pose, 0) == ChargeMaxClip && (phase == 0 || phase == 3) &&
            Field<int16_t>(pose, 10) == -1) return edge;
    }
    return nullptr;
}

inline const void* ActorChargeMaxEdge(int id) {
    using Lookup = const void* (__attribute__((sysv_abi)) *)(const void*, int, int);
    using Asset = const void* (__attribute__((sysv_abi)) *)(const void*, int);
    using Parse = void (__attribute__((sysv_abi)) *)(void*, const void*);
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(base + 0x7e5bb8), 0);
    if (!manager || static_cast<unsigned>(id) >= (Field<uint32_t>(manager, 0x98) >> 1))
        return nullptr;
    const auto* model = JStarsGuest::Cast<Lookup>(base + 0x8b0e0)(manager, id, 3);
    if (!model || Field<uintptr_t>(model, 0) != base + 0x7b1340) return nullptr;
    const auto* asset = Field<Asset>(Field<const void*>(model, 0), 0x50)(model, ChargeAction);
    if (!asset || Field<uint32_t>(asset, 0) != 0x4f41464c) return nullptr;
    alignas(16) std::array<unsigned char, 0xc0> resource{};
    JStarsGuest::Cast<Parse>(base + 0x89090)(resource.data(), asset);
    return ChargeMaxEdge(resource.data());
}

inline void PlayGuardBreakSpark(int id, const void* fighter);

inline const void* __attribute__((sysv_abi)) SelectEntry(const void* context, int edge) {
    using Select = const void* (__attribute__((sysv_abi)) *)(const void*, int);
    if (Field<uintptr_t>(context, 0) == base + 0x7aef10) {
        const auto id = static_cast<unsigned>(Field<int>(context, 8));
        if (id < bursts.size()) {
            auto& burst = bursts[id];
            const auto* group = Field<const void*>(context, 0x38);
            if (burst.phase == Phase::ChargeQueued && group && burst.fighter &&
                Field<uint16_t>(group, 0) == 1 &&
                (burst.visual_graph ? BurstEntry(Field<const void*>(context, 0x30), burst) :
                    ChargeMaxEdge(Field<const void*>(context, 0x30))) == burst.charge_edge &&
                JStarsMotionProbe::FindFighterComponent(id) == burst.fighter &&
                Field<int>(burst.fighter, 0xac) > 0 && !JStarsBurstTypes::UltimateResponseLocked(id) &&
                SpendStamina(burst.fighter, id)) {
                burst.phase = Phase::ChargePlaying;
                burst.elapsed_updates = 0;
                JStarsBurstTypes::BeginChargePenalty(id, burst.fighter);
                PlayGuardBreakSpark(id, burst.fighter);
                JStarsLatency::Record("limit_burst_charge_entry", id, ChargeAction, ChargeMaxClip);
                return burst.charge_edge;
            }
        }
    }
    return JStarsGuest::Cast<Select>(entry_branch.Original())(context, edge);
}

inline void __attribute__((sysv_abi)) BindGameplayTrack(void* track, const void* asset) {
    using Bind = void (__attribute__((sysv_abi)) *)(void*, const void*);
    const auto id = static_cast<unsigned>(Field<int>(track, 8));
    if (id < bursts.size() && bursts[id].phase != Phase::Idle &&
        Field<uintptr_t>(track, 0) == base + 0x7b12a0) {
        const auto* presentation = static_cast<const unsigned char*>(track) - 0x1c0;
        if (Field<uintptr_t>(presentation, 0) == base + 0x7b1490 &&
            Field<int>(presentation, 0xb78) == static_cast<int>(id))
            asset = nullptr;
    }
    if (asset && suppress_extra_gameplay_track && suppress_extra_gameplay_track(track))
        asset = nullptr;
    JStarsGuest::Cast<Bind>(gameplay_track.Original())(track, asset);
}

inline bool Frozen(const void* node) {
    const int id = Field<int>(node, 8);
    for (size_t owner = 0; owner < bursts.size(); ++owner) {
        const auto& burst = bursts[owner];
        if (burst.phase != Phase::ChargePlaying ||
            !IsFreezeActive(burst.elapsed_updates, updates_per_authored_frame) ||
            !burst.fighter || !burst.actor) continue;
        for (const auto& target : burst.targets) {
            if (!target.fighter || target.id != id) continue;
            if (JStarsMotionProbe::FindFighterComponent(id) == target.fighter &&
                Field<const void*>(target.fighter, 0x10) == node &&
                JStarsMotionProbe::FindFighterComponent(static_cast<int>(owner)) == burst.fighter &&
                !CanGuardBurst(static_cast<int>(owner), id))
                return true;
        }
    }
    return false;
}

inline float __attribute__((sysv_abi)) MotionTimeScale(const void* node) {
    return Field<int>(node, 0xc) || Frozen(node) || (extra_freeze && extra_freeze(node))
               ? 0.f : Field<float>(node, 0x10);
}

inline float __attribute__((sysv_abi)) ModelTimeScale(const void* node) {
    return Field<int>(node, 0xc) || Frozen(node) || (extra_freeze && extra_freeze(node))
               ? 0.f : Field<float>(node, 0x14);
}

inline bool Near(int owner, int opponent) {
    alignas(16) JStarsMotionProbe::CloneTransform a{}, b{};
    return JStarsMotionProbe::ReadCloneTransform(owner, a) &&
        JStarsMotionProbe::ReadCloneTransform(opponent, b) &&
        std::hypot(a[12] - b[12], a[13] - b[13], a[14] - b[14]) <= 5.2f;
}

inline bool CanGuardBurst(int attacker, int defender) {
    const auto* collision = JStarsMotionProbe::LandingComponent(defender, 13, 0x7b1590);
    if (!collision || Field<int>(collision, 0x23c) != 1) return false;
    const auto* transform = JStarsMotionProbe::LandingComponent(defender, 0, 0x7b1840);
    if (!transform) return false;
    alignas(16) JStarsMotionProbe::CloneTransform source{}, target{};
    if (!JStarsMotionProbe::ReadCloneTransform(attacker, source) ||
        !JStarsMotionProbe::ReadCloneTransform(defender, target)) return false;
    using Forward = void (__attribute__((sysv_abi)) *)(const void*, float*);
    alignas(16) std::array<float, 4> forward{};
    JStarsGuest::Cast<Forward>(base + 0x62360)(transform, forward.data());
    const float x = source[12] - target[12], z = source[14] - target[14];
    const float length = std::hypot(x, z) * std::hypot(forward[0], forward[2]);
    const float dot = length > 0.f ? (x * forward[0] + z * forward[2]) / length : 0.f;
    using Guard = int (__attribute__((sysv_abi)) *)(const void*, int, int, int, float);
    // Melee lane, no unblockable metadata, standard directional checks.
    return JStarsGuest::Cast<Guard>(base + 0x59f20)(collision, 0, 0, 0, dot) == 1;
}

struct GuardBreakCue {
    int clip;
    int event;
    int slot;
    int effect;
};

inline const void* GuardTriangleSpark(const void* track, const GuardBreakCue& cue) {
    if (!track) return nullptr;
    const auto count = Field<uint32_t>(track, 0xc);
    if (!count || count > 64 || static_cast<unsigned>(cue.event) >= count) return nullptr;
    const auto* event = static_cast<const unsigned char*>(track) + 16 + cue.event * 24;
    const auto offset = Field<int32_t>(event, 0x14);
    // The validated cues are all 48-byte start payloads following the event table.
    if (Field<int16_t>(event, 4) != 0 || Field<int16_t>(event, 6) != cue.slot ||
        offset != 16 + static_cast<int>(count) * 24 + cue.event * 48 ||
        Field<int32_t>(track, offset) != cue.effect) return nullptr;
    return event;
}

inline void PlayCommonGuardBreakSpark(int id) {
    // Effect 0x3f is used on Guard + Triangle by Hiei and Lucky Man.
    // Attach it at the fighter root so the fallback needs no specific bone.
    const auto payload = JStarsMods::Hex(
        "3f000000010000000000000000000000000000000000000000000000000000000000803e6666e63fffffffffffffffff");
    alignas(16) std::array<unsigned char, 0x20> descriptor{};
    const auto* params = payload.data();
    std::memcpy(descriptor.data() + 0x18, &params, sizeof(params));
    using Event = void (__attribute__((sysv_abi)) *)(int, int, int, const void*, uintptr_t, uint64_t);
    JStarsGuest::Cast<Event>(base + 0x3c730)(0x29, id, id, descriptor.data(), 0, 0);
    JStarsLatency::Record("limit_burst_common_guard_break_spark", id, 0x3f, 0);
}

inline void PlayGuardBreakSpark(int id, const void* fighter) {
    using Character = int (__attribute__((sysv_abi)) *)(int);
    using Component = void* (__attribute__((sysv_abi)) *)(const void*, int, int);
    using Resource = const void* (__attribute__((sysv_abi)) *)(int);
    using Asset = const void* (__attribute__((sysv_abi)) *)(const void*, int);
    using DescribeEffect = void (__attribute__((sysv_abi)) *)(void*, const void*, const void*);
    using Event = void (__attribute__((sysv_abi)) *)(int, int, int, const void*, uintptr_t, uint64_t);
    using Admit = int (__attribute__((sysv_abi)) *)(void*, const void*);
    using Suppressed = int (__attribute__((sysv_abi)) *)(int);
    if (JStarsGuest::Cast<Suppressed>(base + 0x3ef50)(1)) return;
    GuardBreakCue cue{};
    switch (JStarsGuest::Cast<Character>(base + 0x3cd40)(id)) {
    case 12: cue = {323, 0, 5, 0x3f}; break;  // Hiei
    case 36: cue = {344, 1, 29, 0x120}; break; // Tsuna
    case 37: cue = {333, 0, 2, 0x3f}; break;  // Lucky Man
    default: PlayCommonGuardBreakSpark(id); return;
    }
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(base + 0x7e5bb8), 0);
    auto* presentation = JStarsGuest::Cast<Component>(base + 0x8b0e0)(manager, id, 2);
    if (!presentation || Field<uintptr_t>(presentation, 0) != base + 0x7b1490 ||
        Field<int>(presentation, 0xb78) != id ||
        Field<const void*>(presentation, 0x10) != Field<const void*>(fighter, 0x10)) return;
    const auto* bank = JStarsGuest::Cast<Resource>(base + 0x3cd90)(id);
    if (!bank || Field<const void*>(presentation, 0x50) != bank) return;
    const auto* donor = Field<Asset>(Field<const void*>(bank, 0), 0x50)(bank, cue.clip);
    const auto* event = GuardTriangleSpark(donor, cue);
    if (!event) return;
    auto* track = static_cast<unsigned char*>(presentation) + 0x908;
    if (Field<uintptr_t>(track, 0) != base + 0x7b1250 ||
        !JStarsGuest::Cast<Admit>(base + 0x4b480)(track, event)) return;
    // The native descriptor builder resolves the payload directly against
    // the authored clip. The zero-delay event consumes the descriptor synchronously.
    alignas(16) std::array<unsigned char, 0x20> descriptor{};
    JStarsGuest::Cast<DescribeEffect>(base + 0x361a0)(descriptor.data(), event, donor);
    JStarsGuest::Cast<Event>(base + 0x3c730)(0x29, id, id, descriptor.data(), 0, 0);
    JStarsLatency::Record("limit_burst_guard_break_spark", id, cue.clip, cue.effect);
}

inline void KnockAway(int attacker, const Target& target) {
    if (!target.fighter || JStarsMotionProbe::FindFighterComponent(target.id) != target.fighter ||
        Field<int>(target.fighter, 0xac) <= 0 ||
        (attack_protected && attack_protected(target.id, target.fighter)) || !Near(attacker, target.id)) return;
    if (CanGuardBurst(attacker, target.id)) {
        JStarsLatency::Record("limit_burst_guarded", attacker, target.id);
        return;
    }
    const auto* row = JStarsMotionProbe::NativeActionRow(target.id, 56);
    if (!row) return;
    alignas(16) std::array<unsigned char, 0xa0> descriptor{};
    JStarsMotionProbe::DescribeActorAction(descriptor.data(), target.id, 0, row);
    const auto write = [&](size_t offset, auto value) {
        std::memcpy(descriptor.data() + offset, &value, sizeof(value));
    };
    // Use Zero Break's reaction data with a 25% reduction to the
    // launch velocity. Keep the angle, reaction timers and native decay.
    // Native motion requires the hit-reaction marker before it initializes
    // launch velocity. A bare action descriptor only plays the tumble.
    write(0x10, 1);
    write(0x20, attacker);
    write(0x24, KnockbackSpeed);
    write(0x28, 1.f);
    write(0x2c, 20);
    write(0x30, 0.f);
    write(0x34, 5.f);
    write(0x38, 20);
    using Event = void (__attribute__((sysv_abi)) *)(int, int, int, const void*, uintptr_t, uint64_t);
    JStarsGuest::Cast<Event>(base + 0x3c730)(0x17, target.id, target.id, descriptor.data(), 0, 0);
    JStarsLatency::Record("limit_burst_knockback", attacker, target.id, 56);
}

inline bool CompleteVisual(void* runner, const void* edge) {
    if (previous_branch && previous_branch(runner, edge)) return true;
    const auto* context = edge ? Field<const void*>(runner, 0xd0) : nullptr;
    if (!context || Field<uintptr_t>(context, 0) != base + 0x7aef10) return false;
    const auto id = static_cast<unsigned>(Field<int>(context, 8));
    if (id >= bursts.size()) return false;
    auto& burst = bursts[id];
    if (burst.phase != Phase::ChargePlaying || burst.visual_runner != runner || !VisualLoaded(burst) ||
        edge != burst.visual_graph->bytes.data() + burst.visual_graph->terminal ||
        JStarsMotionProbe::FindFighterComponent(id) != burst.fighter) return false;
    if (!burst.released) for (const auto& target : burst.targets) KnockAway(id, target);
    burst.released = true;
    burst.phase = Phase::Idle;
    burst.targets = {};
    if (const auto* neutral = JStarsMotionProbe::NativeActionRow(id, 0))
        JStarsMotionProbe::DispatchActorAction(id, 0, neutral);
    return true;
}

inline void Tick(void* actor) {
    if (previous_motion) previous_motion(actor);
    const auto generation = JStarsBurstTypes::round_generation.load(std::memory_order_acquire);
    if (generation != round_generation) {
        round_generation = generation;
        bursts = {};
        training_contacts = {};
    }
    const auto id = static_cast<unsigned>(Field<int>(actor, 8));
    if (id >= bursts.size()) return;
    auto& burst = bursts[id];
    auto* fighter = const_cast<void*>(JStarsMotionProbe::FindFighterComponent(id));
    if (burst.actor != actor || burst.fighter != fighter) burst = {actor, fighter};
    if (!fighter || Field<int>(fighter, 0xac) <= 0) {
        burst = {};
        training_contacts[id]=false;
        JStarsBurstTypes::ClearTorikoResponseHit(id);
        return;
    }
    const int action=Field<int>(actor,0xb4);
    if (TrainingHitReaction(burst.last_action) && !TrainingHitReaction(action))
        JStarsBurstTypes::ClearTorikoResponseHit(id);
    const bool first_hit_frame=FirstTrainingHitFrame(burst.last_action,action,std::exchange(training_contacts[id],false));
    burst.last_action=action;
    const auto* input = JStarsMotionProbe::LocalBattleInput(id);
    const auto role=input?JStarsGalleryReplayInput::EffectiveRole(id,Field<int>(input,0x214),Field<int>(input,0x208)):
        JStarsGalleryReplayInput::Role{};
    const bool human = input && (JStarsGalleryReplayInput::Human(role.route,JStarsGalleryReplayInput::SimulatedOnline()) ||
        (training_input && training_input(id)));
    const auto held = human ? Field<uint32_t>(input, 0x21c) : 0;
    const auto pressed = human ? Field<uint32_t>(input, 0x224) : 0;
    const bool automatic=first_hit_frame && training_auto_burst && training_auto_burst(id);
    const bool fresh = PressedChord(held, pressed, burst.chord_down) || automatic;
    burst.chord_down = (held & Chord) == Chord;
    if (burst.phase != Phase::Idle) {
        ++burst.elapsed_updates;
        if (burst.phase == Phase::ChargePlaying && !burst.released &&
            !IsFreezeActive(burst.elapsed_updates, updates_per_authored_frame)) {
            burst.released = true;
            for (const auto& target : burst.targets) KnockAway(id, target);
        }
        if ((burst.released && Field<int>(actor, 0xb4) != ChargeAction) ||
            (burst.phase == Phase::ChargeQueued &&
             burst.elapsed_updates > 15 * updates_per_authored_frame)) {
            burst.phase = Phase::Idle;
            burst.targets = {};
        }
        return;
    }
    if (!fresh || JStarsBurstTypes::UltimateResponseLocked(id)) return;
    using JStarsBurstTypes::TorikoNailResponse;
    const auto nail = JStarsBurstTypes::TorikoNailHitstun(id, fighter);
    if (nail == TorikoNailResponse::FollowUp ||
        !(InHitstun(action) || (automatic && TrainingHitReaction(action)) ||
          (nail == TorikoNailResponse::Opening && TrainingHitReaction(action)) ||
          JStarsBurstTypes::TorikoSquareHitstun(id, fighter, action))) return;
    const int stamina = Field<int>(fighter, 0xb8);
    if (!CanSpend(stamina, Field<int>(fighter, 0xbc), Field<uint8_t>(fighter, 0x80) & 0x40))
        return;
    const auto left = team_fighters(0), right = team_fighters(1);
    const auto on_team = [id](const auto& team) {
        return team[0] == static_cast<int>(id) || team[1] == static_cast<int>(id);
    };
    if (on_team(left) == on_team(right)) return;
    const auto* row = JStarsMotionProbe::NativeActionRow(id, ChargeAction);
    const void* edge = nullptr;
    burst.visual_graph = nullptr;
    burst.visual_runner = nullptr;
    burst.visual_stock = nullptr;
    burst.visual_pending = false;
    if (Field<int>(fighter, 0x3c) == 28) {
        const void* runner = nullptr;
        const auto charge = JStarsEffortAction::StockAsset(id, ChargeAction, &runner);
        auto graph = GintokiTaunt(JStarsEffortAction::StockAsset(id, 82), charge);
        if (graph.bytes.empty()) return;
        const auto found = std::find_if(visual_graphs.begin(), visual_graphs.end(), [&](const auto& g) {
            return g.bytes == graph.bytes;
        });
        if (found == visual_graphs.end()) { visual_graphs.push_back(std::move(graph));burst.visual_graph = &visual_graphs.back(); }
        else burst.visual_graph = &*found;
        JStarsEffortAction::Tables tables;
        if (!JStarsEffortAction::SplitTables(burst.visual_graph->bytes, tables)) return;
        edge = tables[1].data();
        burst.visual_runner = runner;
        burst.visual_stock = charge.data();
        burst.visual_pending = true;
    } else edge = ActorChargeMaxEdge(id);
    if (!row || !edge) return;
    const auto& opponents = on_team(left) ? right : left;
    for (size_t i = 0; i < burst.targets.size(); ++i) {
        const int target = opponents[i];
        const auto* opponent = JStarsMotionProbe::FindFighterComponent(target);
        if (opponent && Field<int>(opponent, 0xac) > 0 && Near(id, target))
            burst.targets[i] = {opponent, target};
    }
    burst.charge_edge = edge;
    burst.phase = Phase::ChargeQueued;
    burst.elapsed_updates = 0;
    burst.released = false;
    if(automatic && training_burst_used)training_burst_used(id);
    JStarsMotionProbe::DispatchActorAction(id, 0, row);
}

inline void Prepare(uintptr_t address, size_t size, int fps,
                    std::array<int, 4> (*teams)(int)) {
    if (!JStarsMotionProbe::fast_r2_animations) return;
    base = address;
    JStarsEffortAction::Prepare(address, size);
    previous_resource = JStarsMotionProbe::replace_action_resource;
    JStarsMotionProbe::replace_action_resource = &ReplaceResource;
    previous_branch = JStarsEffortAction::additional_branch;
    JStarsEffortAction::additional_branch = &CompleteVisual;
    team_fighters = teams;
    updates_per_authored_frame = static_cast<unsigned>(fps / 30);
    previous_motion = JStarsMotionProbe::after_motion;
    JStarsMotionProbe::after_motion = &Tick;
    auto& patches = JStarsMods::plan.patches;
    const auto add = [&](auto& hook, size_t rva, const char* prefix, uintptr_t callback) {
        auto patch = hook.Prepare(base, size, rva, JStarsMods::Hex(prefix), callback);
        patch.owner = "replus:limit-burst";
        patches.push_back(std::move(patch));
    };
    const auto replace_leaf = [&](size_t rva, const char* body, uintptr_t callback) {
        auto before = JStarsMods::Hex(body);
        std::vector<unsigned char> after(before.size(), 0);
        after[0] = 0xff;
        after[1] = 0x25;
        std::memcpy(after.data() + 6, &callback, sizeof(callback));
        patches.push_back({"replus:limit-burst-freeze", rva, std::move(before), std::move(after)});
    };
    add(entry_branch, 0x89fe0, "554889e541574156534883ec184189f6",
        JStarsGuest::Address(&SelectEntry));
    add(gameplay_track, 0x4ccb0, "554889e54156534989f64889fbc78348060000000080bf",
        JStarsGuest::Address(&BindGameplayTrack));
    replace_leaf(0x8a640, "837f0c00c5f857c07505c5fa104710c3",
                 JStarsGuest::Address(&MotionTimeScale));
    replace_leaf(0x8a650, "837f0c00c5f857c07505c5fa104714c3",
                 JStarsGuest::Address(&ModelTimeScale));
}
}
