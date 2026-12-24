// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "effort_screen_shake.hpp"
#include "gallery_replay_input.hpp"
#include "replus_effort_action.hpp"
#include "replus_effort_strike.hpp"
#include "replus_effort_buckle.hpp"
#include "replus_effort_input.hpp"
#include "replus_limit_burst.hpp"

namespace JStarsEffortCounter {
using JStarsMotionProbe::Field;
inline bool enabled{};
inline uintptr_t base{};
inline JStarsTraining::EntryHook hit_queue_hook;
inline constexpr float UpPressThreshold = 0.45f;
inline constexpr float UpReleaseThreshold = 0.30f;
inline constexpr uint32_t SquareCommand = 1u << 4;
inline std::array<std::atomic<bool>, 2> physical_square;
inline bool (*training_input)(int){};
inline bool (*training_auto_counter)(int){};
inline void (*training_counter_used)(int){};
inline void ObservePad(int player, uint32_t sce_buttons) {
    if (static_cast<unsigned>(player) < physical_square.size())
        physical_square[player].store((sce_buttons & 0x8000u) != 0, std::memory_order_relaxed);
}
inline constexpr size_t HitRowSize = 0xd0;
inline constexpr size_t MaxPendingHits = 8;
inline constexpr size_t FighterSlots = JStarsMotionProbe::battle_entity_slots;
inline constexpr CounterMove Guard{1, 1, 1};
inline constexpr CounterMove GuardBreak{3, 1, 3};

struct Fighter {
    const void* component{};
    const void* input{};
    int controller{-1};
    uint32_t input_frame{};
    bool stick_up{};
    bool up{};
    bool square{};
    CounterInput chord;
};
struct Exchange {
    const void* defender{};
    const void* attacker{};
    CounterMove move;
    int target{-1};
    uint32_t triggered{};
    bool retaliating{};
    bool landed{};
};
inline thread_local std::array<Fighter, FighterSlots> fighters;
inline thread_local std::array<Exchange, FighterSlots> exchanges;
inline thread_local const void* scheduler_identity{};
inline thread_local uint64_t round_generation{};
inline thread_local bool in_battle{};
inline thread_local uint32_t frame{};
inline void (*previous_motion)(void*){};
inline void HoldCounterPosition(void* actor) {
    if (previous_motion) previous_motion(actor);
    JStarsEffortStrike::HoldPosition(actor);
}

inline bool Alive(const void* fighter) {
    return fighter && Field<int>(fighter, 0xac) > 0;
}

inline bool Valid(int id, const void* fighter) {
    return fighter && JStarsMotionProbe::FindFighterComponent(id) == fighter && Alive(fighter);
}

inline bool CanCounter(int id) {
    if (JStarsBurstTypes::UltimateResponseLocked(id) || !JStarsMotionProbe::Grounded(id)) return false;
    const auto* model = JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340);
    if (!model) return false;
    const int action = Field<int>(model, 0x594);
    return action != 49 && action != 50 && !(action >= 54 && action <= 59);
}

inline void ObserveFighterInput(const void* input) {
    if (!in_battle) return;
    const int id = Field<int>(input, 0x0c);
    if (static_cast<unsigned>(id) >= fighters.size()) return;
    auto& fighter = fighters[id];
    const bool training=training_input && training_input(id);
    const auto role=JStarsGalleryReplayInput::EffectiveRole(id,Field<int>(input,0x14),Field<int>(input,0x08));
    const int controller = training?1:role.device;
    const bool synchronized=JStarsGalleryReplayInput::SimulatedOnline() && JStarsNetworkInput::Human(role.route);
    if ((!training && !synchronized && role.route != 1) ||
        (!synchronized && static_cast<unsigned>(controller) >= 2)) {
        fighter = {};
        return;
    }
    const auto* component = JStarsMotionProbe::FindFighterComponent(id);
    if (!Alive(component)) {
        fighter = {};
        return;
    }
    if (fighter.component != component || fighter.input != input || fighter.controller != controller) {
        fighter = {};
        fighter.component = component;
        fighter.input = input;
        fighter.controller = controller;
        JStarsLatency::Record("effort_counter_input_bound", id, controller, frame);
    }
    const float left_y = Field<float>(input, 0x2ec);
    fighter.stick_up = left_y >= (fighter.stick_up ? UpReleaseThreshold : UpPressThreshold);
    const bool up = fighter.stick_up;
    // Confirm a physical face-button press independently of synthesized fighter
    // commands. Stick flicks and retained command bits cannot supply Square.
    const bool square = (training||synchronized)?(Field<uint32_t>(input,0x1c)&SquareCommand)!=0:
        JStarsGalleryReplayInput::Sample(id,JStarsGalleryReplayInput::Signal::EffortSquare,0,[&]{
            return physical_square[controller].load(std::memory_order_relaxed);
        })!=0;
    if (up != fighter.up || square != fighter.square)
        JStarsLatency::Record("effort_counter_input", id, frame, (up ? 1 : 0) | (square ? 2 : 0));
    if (!CanCounter(id)) fighter.chord = {};
    else if (fighter.chord.Sample(frame, up, square, JStarsRate::mode))
        JStarsLatency::Record("effort_counter_armed", id, frame, controller);
    fighter.up = up;
    fighter.square = square;
    fighter.input_frame = frame;
}

inline void BattleTick(const void* scheduler, bool active) {
    const auto generation = JStarsBurstTypes::round_generation.load(std::memory_order_acquire);
    if (scheduler != scheduler_identity || generation != round_generation) {
        scheduler_identity = scheduler;
        round_generation = generation;
        fighters = {};
        exchanges = {};
        JStarsEffortBuckle::Reset();
        JStarsEffortShake::Clear();
    }
    in_battle = active;
    if (!active) return;
    JStarsEffortBuckle::battle_frame = ++frame;
    for (size_t id = 0; id < exchanges.size(); ++id) {
        auto& exchange = exchanges[id];
        if (!exchange.defender) continue;
        if (!Valid(static_cast<int>(id), exchange.defender) ||
            !Valid(exchange.target, exchange.attacker) || frame - exchange.triggered > 120) {
            if (!exchange.retaliating && Valid(static_cast<int>(id), exchange.defender))
                JStarsEffortAction::ReleaseGuard(static_cast<int>(id));
            exchange = {};
            continue;
        }
        if (ExchangeAt(exchange.triggered, frame) != ExchangePhase::Retaliate) continue;
        if (!JStarsEffortAction::Start(exchange.target, GuardBreak) ||
            !JStarsEffortAction::Start(static_cast<int>(id), exchange.move)) {
            JStarsEffortAction::ReleaseGuard(static_cast<int>(id));
            exchange = {};
            continue;
        }
        // Resolve after native action entry, against the parried attacker.
        JStarsEffortStrike::Aim(static_cast<int>(id), exchange.target,
                               Field<int>(exchange.defender, 0x3c) == 16);
        exchange.retaliating = true;
        JStarsLatency::Record("effort_counter_retaliate", id, exchange.target, exchange.move.animation);
    }
}

inline const void* FrozenFighter(int id) {
    if (!in_battle || static_cast<unsigned>(id) >= exchanges.size()) return nullptr;
    for (size_t owner = 0; owner < exchanges.size(); ++owner) {
        const auto& exchange = exchanges[owner];
        if (!exchange.defender || frame - exchange.triggered >= FreezeFrames) continue;
        const auto* fighter = id == static_cast<int>(owner) ? exchange.defender
                            : id == exchange.target ? exchange.attacker : nullptr;
        if (fighter && Valid(id, fighter)) return fighter;
    }
    return nullptr;
}

inline bool Frozen(const void* node) {
    const auto* fighter = FrozenFighter(Field<int>(node, 8));
    return fighter && Field<const void*>(fighter, 0x10) == node;
}

inline bool AttackProtected(int receiver, const void* fighter) {
    return fighter && FrozenFighter(receiver) == fighter;
}

inline bool InParryExchange(int id) {
    for (size_t owner = 0; owner < exchanges.size(); ++owner) {
        const auto& exchange = exchanges[owner];
        if (exchange.defender && frame - exchange.triggered < FreezeFrames &&
            (id == static_cast<int>(owner) || id == exchange.target)) return true;
    }
    return false;
}

inline bool SuppressGameplayTrack(const void* track) {
    if (!in_battle || Field<uintptr_t>(track, 0) != base + 0x7b12a0) return false;
    const int id = Field<int>(track, 8);
    return JStarsEffortAction::OwnsRetaliation(id);
}

enum class StrikeFilter { Allowed, Action, Bone, GuardBypass, Distance };

inline StrikeFilter CheckCloseStrike(int source, int receiver, const void* hit) {
    const int action = Field<int>(hit, 0x84);
    const auto* metadata = Field<const void*>(hit, 0xa0);
    // Fighter-attached normals are a separate native collision route from effects
    // and projectiles. Keep defense-bypass records out even inside that route.
    if (action < 23 || action > 46) return StrikeFilter::Action;
    if (!metadata || Field<int16_t>(metadata, 0x06) < 0) return StrikeFilter::Bone;
    if (Field<uint8_t>(metadata, 0x3a) & 3) return StrikeFilter::GuardBypass;
    return JStarsLimitBurst::Near(source, receiver) ? StrikeFilter::Allowed : StrikeFilter::Distance;
}

inline const void* FrontBuckleReaction() {
    using Bank = const void* (__attribute__((sysv_abi)) *)(int);
    using Reaction = const void* (__attribute__((sysv_abi)) *)(const void*, int);
    const auto* bank = JStarsGuest::Cast<Bank>(base + 0x3e440)(0);
    const auto* record = bank ? JStarsGuest::Cast<Reaction>(base + 0x3e4c0)(bank, 3) : nullptr;
    return record && Field<int16_t>(record, 0) == JStarsEffortBuckle::Action ? record : nullptr;
}

inline bool KeepPendingHit(const void* fighter, int receiver, unsigned char* hit, bool ultimate_pending) {
    const int source = Field<int>(hit, 0);
    const int action = Field<int>(hit, 0x84);
    // Suppress queued attack contacts before native reaction and damage
    // selection, including contacts from another fighter or a spawned effect.
    if (AttackProtected(receiver, fighter)) return false;
    auto& input = fighters[receiver];
    const int type = Field<int>(hit, 0x0c);
    const int result = Field<int>(hit, 0x14);
    const int relation = Field<int>(hit, 0x18);
    const bool contact=type==0 && result==1 && relation==3 && Field<int>(hit,0x64)>0 &&
        Field<int>(hit,8)==receiver && static_cast<unsigned>(source)<fighters.size();
    const bool current_input = input.component == fighter && frame - input.input_frame <= 1;
    const bool training_counter = contact && training_auto_counter && training_auto_counter(receiver);
    const bool eligible = !ultimate_pending && (current_input || training_counter) && CanCounter(receiver);
    if(contact){
        JStarsLimitBurst::MarkTrainingContact(receiver);
        if(eligible && training_counter){
            // This is before native damage admission. CPU automation supplies
            // the complete real chord to the same detector used by a player;
            // normal counter eligibility, move routing and filters still apply.
            input.component=fighter;input.input_frame=frame;input.chord={};
            input.chord.Sample(frame-3,false,false,JStarsRate::mode);
            input.chord.Sample(frame-2,true,false,JStarsRate::mode);
            input.chord.Sample(frame-1,false,false,JStarsRate::mode);
            input.chord.Sample(frame,true,true,JStarsRate::mode);
            JStarsLatency::Record("training_effort_precontact_chord",receiver,source,frame);
        }
    }
    if (!eligible) input.chord = {};
    const bool armed = eligible && input.chord.Ready(frame, JStarsRate::mode);
    JStarsLatency::Record("effort_counter_contact", receiver, action, armed ? 2 : current_input ? 1 : 0);
    if (type != 0 || result != 1 || relation != 3 || Field<int>(hit, 0x64) <= 0 ||
        Field<int>(hit, 8) != receiver || static_cast<unsigned>(source) >= fighters.size()) {
        if (armed)
            JStarsLatency::Record("effort_counter_ineligible", receiver, action,
                                  type * 100 + result * 10 + relation);
        return true;
    }
    const auto* attacker = JStarsMotionProbe::FindFighterComponent(source);
    if (!Alive(attacker)) return true;

    auto& attack = exchanges[source];
    const bool retaliation = attack.retaliating && attack.defender == attacker &&
        attack.target == receiver && attack.attacker == fighter && action == JStarsEffortAction::RuntimeAction(attack.move) &&
        JStarsEffortAction::IsActive(source, action, attack.move.animation);
    if (retaliation && attack.landed) return false;
    if (armed &&
        !InParryExchange(source) && !InParryExchange(receiver)) {
        if (!retaliation) {
            const auto filter = CheckCloseStrike(source, receiver, hit);
            if (filter != StrikeFilter::Allowed) {
                JStarsLatency::Record("effort_counter_filtered", receiver, action, static_cast<int>(filter));
                return true;
            }
        }
        using Character = int (__attribute__((sysv_abi)) *)(int);
        const auto move = MoveFor(JStarsGuest::Cast<Character>(base + 0x3cd40)(receiver));
        if (JStarsEffortAction::Available(receiver, move) &&
            JStarsEffortAction::Available(source, GuardBreak) &&
            JStarsEffortAction::Start(receiver, Guard)) {
            input.chord.Consume();
            if (retaliation) attack = {};
            exchanges[receiver] = {fighter, attacker, move, source, frame};
            JStarsEffortShake::Trigger();
            if(training_auto_counter && training_auto_counter(receiver) && training_counter_used)training_counter_used(receiver);
            JStarsLatency::Record("effort_counter_parry", receiver, source, action);
            // The native collision producer has already marked the hitbox as spent.
            return false;
        }
        JStarsLatency::Record("effort_counter_route_rejected", receiver, move.action, frame);
    }
    if (retaliation) {
        const auto* reaction = FrontBuckleReaction();
        if (!reaction) return true;
        const int buckle = JStarsEffortBuckle::Action;
        const int first_edge = 0;
        std::memcpy(hit + 0x10, &buckle, sizeof(buckle));
        std::memcpy(hit + 0x60, &first_edge, sizeof(first_edge));
        std::memcpy(hit + 0x74, &first_edge, sizeof(first_edge));
        std::memcpy(hit + 0x98, &reaction, sizeof(reaction));
        JStarsEffortBuckle::Arm(receiver, source, fighter, frame);
        attack.landed = true;
        JStarsLatency::Record("effort_counter_buckle", receiver, source, buckle);
    }
    return true;
}

template<class Keep>
inline void FilterPendingHits(void* collision, Keep keep) {
    const int count = Field<int>(collision, 0x270);
    if (count <= 0 || static_cast<size_t>(count) > MaxPendingHits) return;
    auto* rows = static_cast<unsigned char*>(collision) + 0x280;
    int retained = 0;
    for (int i = 0; i < count; ++i) {
        auto* row = rows + i * HitRowSize;
        if (!keep(row)) continue;
        if (retained != i) std::memmove(rows + retained * HitRowSize, row, HitRowSize);
        ++retained;
    }
    if (retained != count)
        std::memcpy(static_cast<unsigned char*>(collision) + 0x270, &retained, sizeof(retained));
}

inline void ResolveHitQueue(void* collision) {
    using EntityId = int (__attribute__((sysv_abi)) *)(const void*);
    if (!in_battle || Field<uintptr_t>(collision, 0) != base + 0x7b1590 ||
        Field<int>(collision, 0x270) <= 0) return;
    const int receiver = JStarsGuest::Cast<EntityId>(base + 0x8a3a0)(collision);
    if (static_cast<unsigned>(receiver) >= fighters.size()) return;

    // Collision is actor component 13. Input, health and freeze state use
    // component 6. Join them through the owning actor before reading either.
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(receiver);
    if (!Alive(fighter) || Field<const void*>(collision, 0x10) != Field<const void*>(fighter, 0x10))
        return;
    // A queued cinematic contact may outlive a Tag handoff. Discard it
    // before native damage, reaction and KO bookkeeping see the reserve.
    if(JStarsBurstTypes::tag_reserve_contact && JStarsBurstTypes::tag_reserve_contact(receiver))
        FilterPendingHits(collision,[receiver](auto* hit){return !JStarsBurstTypes::ReserveUltimateContact(hit,receiver);});
    bool ultimate_pending = false;
    const int count = Field<int>(collision, 0x270);
    if (static_cast<size_t>(count) <= MaxPendingHits) {
        const auto* rows = static_cast<const unsigned char*>(collision) + 0x280;
        for (int i = 0; i < count; ++i) {
            const auto* hit = rows + i * HitRowSize;
            if (JStarsBurstTypes::UltimateContact(hit, receiver) && Field<int>(hit, 0x64) > 0) {
                ultimate_pending = true;
                break;
            }
        }
    }
    FilterPendingHits(collision, [fighter, receiver, ultimate_pending](auto* hit) {
        return KeepPendingHit(fighter, receiver, hit, ultimate_pending);
    });
}

inline void __attribute__((sysv_abi)) ResolvePendingHits(void* collision) {
    using Resolve = void (__attribute__((sysv_abi)) *)(void*);
    ResolveHitQueue(collision);
    JStarsGuest::Cast<Resolve>(hit_queue_hook.Original())(collision);
}

inline void Prepare(uintptr_t address, size_t size) {
    if (!enabled) return;
    base = address;
    JStarsEffortAction::Prepare(address, size);
    JStarsMotionProbe::replace_attack_record = &JStarsEffortStrike::AttackRecord;
    JStarsMotionProbe::after_action_phase = &JStarsEffortStrike::AfterPhase;
    previous_motion = JStarsMotionProbe::after_motion;
    JStarsMotionProbe::after_motion = &HoldCounterPosition;
    JStarsEffortBuckle::Prepare(address, size);
    JStarsLimitBurst::extra_freeze = &Frozen;
    JStarsLimitBurst::attack_protected = &AttackProtected;
    JStarsLimitBurst::suppress_extra_gameplay_track = &SuppressGameplayTrack;
    auto patch = hit_queue_hook.Prepare(address, size, 0x57870,
        JStarsMods::Hex("554889e541574156415541545350"),
        JStarsGuest::Address(&ResolvePendingHits));
    patch.owner = "replus:effort-counter-hit-queue";
    JStarsMods::plan.patches.push_back(std::move(patch));
}
}
