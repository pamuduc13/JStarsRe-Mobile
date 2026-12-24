// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_effort_buckle.hpp"
#include "replus_effort_strike.hpp"
#include "tag_battle.hpp"
#include <cstdlib>

namespace JStarsCrumple {
using JStarsMotionProbe::Field;
inline uintptr_t base{};
inline JStarsTraining::EntryHook fighter_contact_hook, effect_contact_hook, reaction_hook;
inline std::atomic<bool> reported{};
inline std::atomic<bool> killua_reported{};
inline const bool trace_reactions = [] {
    const auto* value = std::getenv("JSTARS_REACTION_TRACE");
    return value && value[0] == '1' && value[1] == '\0';
}();
inline std::atomic<unsigned> traced_contacts{};
struct Contact {
    const void* collision{};
    const void* hit{};
    int source{-1};
    int action{-1};
    uint8_t protection_bypass{};
    int effort_defender{-1};
    int reaction{-1};
    int defense{-1};
    int native_result{-1};
    int native_action{-1};
    bool effort_armor{};
};
inline thread_local Contact contact;
using Produce = int (__attribute__((sysv_abi)) *)(void*,void*,const void*,const void*,const void*);
using EffectProducer = int (*)(void*,void*,const void*,const void*,const void*,Produce);
inline EffectProducer adjust_effect_contact{};
inline bool (*exclude_hidden_tag_contact)(int){};
inline bool (*adjust_effect_reaction)(void*,void*,int,int,int,int,int,
                                     JStarsMotionProbe::ReactionBuilder){};
inline bool (*previous_selected_action)(const void*, void*){};

inline bool NeedsGroundCrumpleRepair(int character) {
    return character == 37 || character == 38; // Luckyman and Taro
}

inline bool PreserveGroundCrumple(const void* model, void* descriptor) {
    if (previous_selected_action && previous_selected_action(model, descriptor)) return true;
    if (!JStarsMotionProbe::fast_r2_animations || Field<int>(descriptor, 4) != 22 ||
        Field<uintptr_t>(model, 0) != base + 0x7b1340) return false;
    const int action = Field<int>(model, 0x594);
    if (action != 53 && action != 130) return false;
    const auto* context = Field<const void*>(model, 0x890);
    if (!context || Field<uintptr_t>(context, 0) != base + 0x7aef10) return false;
    const int id = Field<int>(context, 8);
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    if (!fighter || Field<int>(fighter, 0xac) <= 0 ||
        Field<const void*>(fighter, 0x10) != Field<const void*>(model, 0x10)) return false;
    const int character = Field<int>(fighter, 0x3c);
    if (character != 12 && character != 32 && !NeedsGroundCrumpleRepair(character)) return false;
    const auto buckle = JStarsEffortBuckle::Find(Field<const void*>(context, 0x30), action, true);
    if (!buckle.record || Field<const void*>(context, 0x50) != buckle.record) return false;
    using Elapsed = float (__attribute__((sysv_abi)) *)(const void*);
    const float elapsed = JStarsGuest::Cast<Elapsed>(base + 0x2f2c50)(
        static_cast<const unsigned char*>(context) + 0x10);
    // Grounded physics can request landing before the kneeling animation
    // finishes. Use the receiver's front or rear kneeling record and timer.
    const bool wait = std::isfinite(elapsed) && elapsed >= 0.f &&
        elapsed < buckle.exit_arguments[0] / 30.f;
    if (wait) JStarsLatency::Record("crumple_early_landing_blocked", id, action,
                                  std::bit_cast<uint32_t>(elapsed));
    return wait;
}

inline bool NormalAction(int action) { return action >= 23 && action <= 46; }
inline bool StandingReaction(int action) {
    return action == 47 || action == 48 || action == 51 || action == 52 ||
           action == 132 || action == 133;
}
inline const void* InitialCrumpleRecord(const void* resource, int action) {
    if (action == 53 || action == 130)
        return JStarsEffortBuckle::Find(resource, action, true).record;
    if (!resource || action < 66 || action > 68) return nullptr;
    const auto* row = Field<const void*>(resource, 0x50);
    const auto* groups = Field<const unsigned char*>(resource, 0x10);
    const auto* edges = Field<const unsigned char*>(resource, 0x20);
    const auto* records = Field<const unsigned char*>(resource, 0x60);
    if (!row || !groups || !edges || !records || Field<uint32_t>(resource, 0x58) != 2 ||
        Field<int>(row, 0) != action || Field<uint32_t>(resource, 0x18) < 4 ||
        Field<uint16_t>(groups, 0) != 1 || Field<uint16_t>(groups, 6) != 1) return nullptr;
    const auto edge = Field<uint16_t>(groups, 4);
    if (edge >= Field<uint32_t>(resource, 0x28) / 2) return nullptr;
    const auto* entry = edges + edge * 8;
    const auto group = Field<uint8_t>(entry, 0);
    if (!group || group >= Field<uint32_t>(resource, 0x18) / 2 ||
        Field<uint8_t>(entry, 1) || Field<uint16_t>(entry, 6)) return nullptr;
    const auto* phase = groups + group * 8;
    const auto index = Field<uint16_t>(phase, 2);
    return Field<uint16_t>(phase, 0) == 2 && index < Field<uint32_t>(resource, 0x68) / 2
        ? records + index * 60 : nullptr;
}
inline bool BeforeDown(const void* collision) {
    if (!collision || Field<uintptr_t>(collision, 0) != base + 0x7b1590) return false;
    const auto* owner = Field<const void*>(collision, 0x10);
    if (!owner) return false;
    const int id = Field<int>(owner, 8);
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    const auto* model = JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340);
    if (!fighter || Field<int>(fighter, 0xac) <= 0 || !model ||
        Field<const void*>(model, 0x10) != owner) return false;
    const int action = Field<int>(model, 0x594);
    if (action != 53 && action != 130 && (action < 66 || action > 68)) return false;
    const auto* context = Field<const void*>(model, 0x890);
    if (!context || Field<uintptr_t>(context, 0) != base + 0x7aef10 ||
        Field<int>(context, 8) != id) return false;
    const auto* initial = InitialCrumpleRecord(Field<const void*>(context, 0x30), action);
    if (!initial) return false;
    const auto* resource = Field<const void*>(context, 0x30);
    const auto* records = Field<const unsigned char*>(resource, 0x60);
    const auto current = reinterpret_cast<uintptr_t>(Field<const void*>(context, 0x50));
    const auto start = reinterpret_cast<uintptr_t>(records);
    const auto count = Field<uint32_t>(resource, 0x68) / 2;
    // down_forward is the falling transition, still part of this crumple
    // action. Keep it interruptible. Floor bounce (61/62), Down (60), landing
    // and recovery are separate actions and fail the action-family gate above.
    return current >= start && (current - start) / 60 < count && (current - start) % 60 == 0;
}

inline void TraceContact(bool effect, const void* hit, int defender, JStarsBurstTypes::Type type) {
    constexpr unsigned limit = 4096;
    if (traced_contacts.load(std::memory_order_relaxed) >= limit) return;
    const unsigned index = traced_contacts.fetch_add(1, std::memory_order_relaxed);
    if (index >= limit) return;
    const auto* source = JStarsMotionProbe::FindFighterComponent(contact.source);
    const auto* target = JStarsMotionProbe::FindFighterComponent(defender);
    const auto* model = JStarsMotionProbe::LandingComponent(defender, 3, 0x7b1340);
    std::fprintf(stderr, "JSTARS_REACTION contact=%u effect=%d source=%d fighter=%d attack=%d target=%d defender=%d "
        "current=%d burst_type=%d reaction=%d defense=%d native=%d:%d resolved=%d:%d effort_armor=%d\n",
        index, int(effect), contact.source, source ? Field<int>(source, 0x3c) : -1, contact.action,
        defender, target ? Field<int>(target, 0x3c) : -1, model ? Field<int>(model, 0x594) : -1,
        int(type), contact.reaction, contact.defense, contact.native_result, contact.native_action,
        Field<int>(hit, 0x14), Field<int>(hit, 0x10), int(contact.effort_armor));
}

inline int ProduceContact(JStarsTraining::EntryHook& hook, bool effect, void* collision,
                         void* hit, const void* point, const void* body, const void* bank) {
    struct Restore {
        Contact previous = contact;
        ~Restore() { contact = previous; }
    } restore;
    contact = {};
    int defender=-1;
    if((JStarsBurstTypes::image || trace_reactions || exclude_hidden_tag_contact) && collision &&
       Field<uintptr_t>(collision,0)==base+0x7b1590){
        const auto* owner=Field<const void*>(collision,0x10);
        if(owner)defender=Field<int>(owner,8);
    }
    if(exclude_hidden_tag_contact && exclude_hidden_tag_contact(defender))return 0;
    const auto type = JStarsBurstTypes::ActiveType(defender);
    const bool effort = type == JStarsBurstTypes::Type::Effort;
    if (JStarsMotionProbe::fast_r2_animations && body) {
        const auto* instance = Field<const void*>(body, 0x28);
        if (instance) {
            // Read the action captured when this hitbox/effect was created.
            // The attacker may already have advanced to another action.
            const int action = Field<int>(instance, effect ? 0x270 : 0x1a0);
            const int source = Field<int>(body, 8);
            if(action==108 && JStarsBurstTypes::tag_reserve_contact && JStarsBurstTypes::tag_reserve_contact(defender))return 0;
            if (static_cast<unsigned>(source) < JStarsMotionProbe::battle_entity_slots) {
                const auto* record=effort?Field<const void*>(instance,effect?0x38:0x48):nullptr;
                contact = {collision,hit,source,action,JStarsBurstTypes::Read<uint8_t>(record,effect?0xb8:0x3a),
                           effort ? defender : -1};
            }
        }
    }
    const auto original = JStarsGuest::Cast<Produce>(hook.Original());
    const int result=effect && adjust_effect_contact?
        adjust_effect_contact(collision,hit,point,body,bank,original):original(collision,hit,point,body,bank);
    // Delayed cinematic effects can carry a different action ID. The
    // production ultimate classifier recognises those authored contacts.
    if(result && JStarsBurstTypes::ReserveUltimateContact(hit,defender))return 0;
    if(effort && result && Field<int>(hit,0x14)==3){
        for(size_t offset:{0x64,0x68,0x6c,0x70})JStarsBurstTypes::Write(hit,offset,0);
    }
    if (trace_reactions && result && contact.reaction >= 0) TraceContact(effect, hit, defender, type);
    return result;
}
inline int __attribute__((sysv_abi)) FighterContact(void* collision, void* hit,
        const void* point, const void* body, const void* bank) {
    return ProduceContact(fighter_contact_hook, false, collision, hit, point, body, bank);
}
inline int __attribute__((sysv_abi)) EffectContact(void* collision, void* hit,
        const void* point, const void* body, const void* bank) {
    return ProduceContact(effect_contact_hook, true, collision, hit, point, body, bank);
}

inline bool RestoreGroundCrumple(void* collision, void* hit, int source, int reaction,
        int defense, int rear, int flags, JStarsMotionProbe::ReactionBuilder original) {
    // Repair Gon's grounded third Square against Koro, and genuine grounded
    // crumple contacts, including specials, that use Luckyman's or Taro's protection bank.
    // Do not change existing crumple cancels, guards, armor, launches or Down.
    if (!JStarsMotionProbe::fast_r2_animations || reaction != 3 || defense != 0 ||
        contact.collision != collision || contact.hit != hit || contact.source != source ||
        (Field<int>(hit, 0x14) != 1 && Field<int>(hit, 0x14) != 2)) return false;
    const int resolved = Field<int>(hit, 0x10);
    if (resolved != -1 && resolved != 0 && !StandingReaction(resolved)) return false;
    const auto* attacker = JStarsMotionProbe::FindFighterComponent(source);
    const auto* owner = Field<const void*>(collision, 0x10);
    const int receiver = owner ? Field<int>(owner, 8) : -1;
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(receiver);
    const auto* physics = JStarsMotionProbe::LandingComponent(receiver, 9, 0x7b1780);
    const auto* model = JStarsMotionProbe::LandingComponent(receiver, 3, 0x7b1340);
    const bool koro=attacker && Field<int>(attacker,0x3c)==17 && contact.action==25 && fighter && Field<int>(fighter,0x3c)==32;
    const int character = fighter ? Field<int>(fighter, 0x3c) : -1;
    if (!attacker || (!koro && !NeedsGroundCrumpleRepair(character)) ||
        Field<int>(fighter, 0xac) <= 0 || !physics || !model)
        return false;
    const int action = Field<int>(model, 0x594);
    if ((action >= 56 && action <= 65) || action == 49 || action == 50 || BeforeDown(collision)) return false;
    using Flag = int (__attribute__((sysv_abi)) *)(const void*, int);
    using Bank = const void* (__attribute__((sysv_abi)) *)(int);
    if (JStarsGuest::Cast<Flag>(base + 0x608d0)(physics, 2) != 1) return false;
    if (Field<int>(hit, 0x10) == 53 || Field<int>(hit, 0x10) == 130) return false;
    const auto* standing = JStarsGuest::Cast<Bank>(base + 0x3e440)(0);
    if (!standing) return false;
    alignas(16) std::array<unsigned char, 0xd0> candidate{};
    std::memcpy(candidate.data(), hit, candidate.size());
    original(collision, candidate.data(), source, 3, 0, 0, rear, standing, flags);
    const int rebuilt = Field<int>(candidate.data(), 0x10);
    if ((rebuilt != 53 && rebuilt != 130) || Field<int>(candidate.data(), 0x14) != 1) return false;
    std::memcpy(hit, candidate.data(), candidate.size());
    JStarsLatency::Record(koro ? "gon_third_square_koro_crumple" :
        character == 37 ? "luckyman_ground_crumple" : "taro_ground_crumple", source, receiver, rebuilt);
    return true;
}

inline bool RepairGokuAirSquare(void* collision, void* hit, int source, int reaction, int defense, int rear,
                               int flags, JStarsMotionProbe::ReactionBuilder original) {
    if (!JStarsMotionProbe::fast_r2_animations || contact.collision != collision || contact.hit != hit ||
        contact.source != source || contact.action != 46 || (reaction != 6 && reaction != 9)) return false;
    const auto* attacker = JStarsMotionProbe::FindFighterComponent(source);
    if (!attacker || Field<int>(attacker, 0x3c) != 7) return false;
    if (defense != 0 || Field<int>(hit, 0x14) != 1) return true;

    // Air Square adds crumple on a fresh grounded hit. Keep the native
    // reaction and trajectory on airborne targets and re-hits.
    const auto* owner = Field<const void*>(collision, 0x10);
    const int target = owner ? Field<int>(owner, 8) : -1;
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(target);
    const auto* model = JStarsMotionProbe::LandingComponent(target, 3, 0x7b1340);
    if (!fighter || !model || Field<int>(fighter, 0xac) <= 0 ||
        Field<const void*>(model, 0x10) != owner || JStarsTag::IsHitReaction(Field<int>(model, 0x594))) return true;
    const auto* physics = JStarsMotionProbe::LandingComponent(target, 9, 0x7b1780);
    using Flag = int (__attribute__((sysv_abi)) *)(const void*, int);
    if (!physics || Field<const void*>(physics, 0x10) != owner ||
        JStarsGuest::Cast<Flag>(base + 0x608d0)(physics, 2) != 1) return true;

    using Bank = const void* (__attribute__((sysv_abi)) *)(int);
    const auto* standing = JStarsGuest::Cast<Bank>(base + 0x3e440)(0);
    if (!standing) return true;
    alignas(16) std::array<unsigned char, 0xd0> candidate{};
    std::memcpy(candidate.data(), hit, candidate.size());
    original(collision, candidate.data(), source, 3, 0, 0, rear, standing, flags);
    const int result = Field<int>(candidate.data(), 0x10);
    if ((result == 53 || result == 130) && Field<int>(candidate.data(), 0x14) == 1)
        std::memcpy(hit, candidate.data(), candidate.size());
    return true;
}

inline void GokuAirSquareMotion(void* descriptor, const void* hit) {
    const int reaction = Field<int>(hit,0x10);
    if ((reaction != 53 && reaction != 130) || Field<int>(hit,0x84) != 46 ||
        Field<int>(hit,0xc) != 0 || Field<int>(hit,0x14) != 1) return;
    const auto* record = Field<const void*>(hit,0xa0);
    const int kind = record ? Field<int8_t>(record,0x39) : 0;
    if (kind != 6 && kind != 9) return;
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(Field<int>(descriptor,0x20));
    if (!fighter || Field<int>(fighter,0x3c) != 7) return;
    // The native descriptor can retain the original downward impulse even
    // after the contact has been resolved through the standing crumple bank.
    JStarsBurstTypes::Write(descriptor,0x24,0.f);
    JStarsBurstTypes::Write(descriptor,0x30,0.f);
    JStarsLatency::Record("goku_air_square_crumple",Field<int>(descriptor,0x20),reaction);
}

inline void RepairReaction(void* collision, void* hit, int source, int reaction, int defense,
        int alternate, int rear, const void* bank, int flags, JStarsMotionProbe::ReactionBuilder original) {
    if(JStarsMotionProbe::adjust_clone_reaction)
        JStarsMotionProbe::adjust_clone_reaction(collision,hit,source,reaction,defense,alternate,rear,bank,flags,original);
    if (adjust_effect_reaction &&
        adjust_effect_reaction(collision,hit,source,defense,alternate,rear,flags,original)) return;
    if (RepairGokuAirSquare(collision, hit, source, reaction, defense, rear, flags, original)) return;
    if (RestoreGroundCrumple(collision, hit, source, reaction, defense, rear, flags, original)) return;
    // Killua's aerial Square can reach the damage-only reaction route. Use
    // the attack captured by the contacting hitbox, even if Killua has landed
    // by this point. Repair only an otherwise unguarded ground hit with no
    // reaction; retain native launch, air, armor and guard behavior.
    const auto* attacker=JStarsMotionProbe::fast_r2_animations && contact.collision==collision &&
        contact.hit==hit && contact.source==source && contact.action==44 && defense==0 &&
        alternate==0 && Field<int>(hit,0x10)==-1 &&
        (Field<int>(hit,0x14)==1 || Field<int>(hit,0x14)==2)
        ? JStarsMotionProbe::FindFighterComponent(source):nullptr;
    if(attacker && Field<int>(attacker,0x3c)==18){
        const auto* owner=Field<const void*>(collision,0x10);
        const int target=owner?Field<int>(owner,8):-1;
        const auto* target_model=JStarsMotionProbe::LandingComponent(target,3,0x7b1340);
        const int target_action=target_model?Field<int>(target_model,0x594):-1;
        if(target_model && target_action!=60 && target_action!=61 && target_action!=62 &&
           target_action!=63 && target_action!=64 && target_action!=65){
            using Bank=const void*(__attribute__((sysv_abi))*)(int);
            const auto* standing=JStarsGuest::Cast<Bank>(base+0x3e440)(0);
            if(standing){
                alignas(16) std::array<unsigned char,0xd0> candidate{};
                std::memcpy(candidate.data(),hit,candidate.size());
                original(collision,candidate.data(),source,1,0,0,rear,standing,flags);
                if(StandingReaction(Field<int>(candidate.data(),0x10)) && Field<int>(candidate.data(),0x14)==1){
                    std::memcpy(hit,candidate.data(),candidate.size());
                    JStarsLatency::Record("killua_air_square_hitstun",source,reaction,Field<int>(hit,0x10));
                    if(!killua_reported.exchange(true,std::memory_order_relaxed))
                        std::fputs("JSTARS_KILLUA aerial Square restored native standing hitstun\n",stderr);
                }
            }
        }
    }
    if (JStarsLatency::enabled.load(std::memory_order_relaxed) &&
        contact.collision == collision && contact.hit == hit) {
        const auto* owner = Field<const void*>(collision, 0x10);
        const int id = owner ? Field<int>(owner, 8) : -1;
        const auto* model = JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340);
        JStarsLatency::Record("crumple_contact", id, model ? Field<int>(model, 0x594) : -1,
                              defense * 100 + Field<int>(hit, 0x14));
        JStarsLatency::Record("crumple_reaction", id, reaction, Field<int>(hit, 0x10));
    }
    if (!JStarsMotionProbe::fast_r2_animations || (defense != 0 && defense != 2) ||
        contact.collision != collision || contact.hit != hit || contact.source != source ||
        !NormalAction(contact.action) || !BeforeDown(collision)) return;
    if (defense == 0 && StandingReaction(Field<int>(hit, 0x10))) return;
    // Class 2 produces result 5 (armor), skipping the producer's damage and
    // reaction route. Rebuild this one contact through native class 0 before
    // that producer resumes. Do not alter any persistent defense flags.
    alignas(16) std::array<unsigned char, 0xd0> candidate{};
    std::memcpy(candidate.data(), hit, candidate.size());
    using ReactionBank = const void* (__attribute__((sysv_abi)) *)(int);
    const auto* standing_bank = JStarsGuest::Cast<ReactionBank>(base + 0x3e440)(0);
    if (!standing_bank) return;
    const int original_action = Field<int>(hit, 0x10);
    if (original_action != -1 && !StandingReaction(original_action) &&
        original_action != 49 && original_action != 50 && original_action != 53 &&
        original_action != 130 && (original_action < 66 || original_action > 68)) return;
    // Crumple can retain the native airborne selector while visibly kneeling.
    // Select the standing table for this confirmed pre-Down phase only.
    // The crumple protection bank can map a weak hit to -1 even with defense
    // class 0. Reusing that bank preserves result 2 (damage, no reaction).
    original(collision, candidate.data(), source, reaction, 0, 0, rear, standing_bank, flags);
    int action = Field<int>(candidate.data(), 0x10);
    if (action == 53 || action == 130 || (action >= 66 && action <= 68)) {
        // A normal that would renew crumple instead starts light standing
        // hitstun. Native front/rear routing still selects the receiver's clip.
        // Native reaction type 1 is standing light hitstun; type 0 is empty.
        original(collision, candidate.data(), source, 1, 0, 0, rear, standing_bank, flags);
        action = Field<int>(candidate.data(), 0x10);
    }
    if (!StandingReaction(action) || Field<int>(candidate.data(), 0x14) != 1) return;
    std::memcpy(hit, candidate.data(), candidate.size());
    JStarsLatency::Record("crumple_promoted", source, contact.action, action);
    if (!reported.exchange(true, std::memory_order_relaxed))
        std::fputs("JSTARS_CRUMPLE normal contact restored standing hitstun before Down\n", stderr);
}

inline bool SquareOrTriangle(int action) {
    return (action >= 23 && action <= 28) || (action >= 35 && action <= 40) ||
           (action >= 44 && action <= 46);
}

inline void ApplyOpeningArmor(void* hit, int reaction, int defense) {
    using namespace JStarsBurstTypes;
    if (defense != 0 || Field<int>(hit, 0x14) != 1) return;
    auto& armed = opening_armor[contact.effort_defender];
    const auto* model = armed.load(std::memory_order_relaxed);
    if (!model || model != JStarsMotionProbe::LandingComponent(contact.effort_defender, 3, 0x7b1340) ||
        !OpeningNormal(Field<int>(model, 0x594))) return;
    const int action = Field<int>(hit, 0x10);
    const bool grounded_reaction = StandingReaction(action) || action == 53 || action == 130 ||
                                   (action >= 66 && action <= 68);
    const bool absorb = SquareOrTriangle(contact.action) && !(contact.protection_bypass & 3) &&
                        reaction != 0x1a && grounded_reaction;
    // A real interrupt also closes the opener before later contacts in the
    // same collision batch reach this fighter.
    if (!armed.compare_exchange_strong(model, nullptr, std::memory_order_relaxed) || !absorb) return;
    // The absorbed hit still runs through the native gray-health writer.
    Write(hit, 0x10, -1);
    Write(hit, 0x14, 2);
    if (trace_reactions) contact.effort_armor = true;
}

inline void __attribute__((sysv_abi)) BuildReaction(void* collision, void* hit, int source,
        int reaction, int defense, int alternate, int rear, const void* bank, int flags) {
    const auto original = reinterpret_cast<JStarsMotionProbe::ReactionBuilder>(reaction_hook.Original());
    original(collision, hit, source, reaction, defense, alternate, rear, bank, flags);
    const bool current = contact.collision == collision && contact.hit == hit && contact.source == source;
    if (trace_reactions && current) {
        contact.reaction = reaction;
        contact.defense = defense;
        contact.native_result = Field<int>(hit, 0x14);
        contact.native_action = Field<int>(hit, 0x10);
    }
    RepairReaction(collision, hit, source, reaction, defense, alternate, rear, bank, flags, original);
    if (current && contact.effort_defender >= 0) ApplyOpeningArmor(hit, reaction, defense);
}

inline void Prepare(uintptr_t address, size_t size) {
    if (!JStarsMotionProbe::fast_r2_animations) return;
    base = address;
    // The normal grab repair also applies when optional Effort Counter input
    // is disabled. The shared branch hook is installed only once.
    JStarsMotionProbe::defer_action_branch = &JStarsEffortStrike::DeferKoroGrabBranch;
    previous_selected_action = JStarsMotionProbe::intercept_selected_action;
    JStarsMotionProbe::intercept_selected_action = &PreserveGroundCrumple;
    JStarsMotionProbe::adjust_hit_motion = &GokuAirSquareMotion;
    auto add = [&](JStarsTraining::EntryHook& hook, size_t rva, const char* prefix, uintptr_t callback) {
        auto patch = hook.Prepare(address, size, rva, JStarsMods::Hex(prefix), callback);
        patch.owner = "replus:crumple-normal-hitstun";
        JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(fighter_contact_hook, 0x58d50, "554889e54157415641554154534881ecb8000000",
        JStarsGuest::Address(&FighterContact));
    add(effect_contact_hook, 0x59480, "554889e54157415641554154534881ecf8000000",
        JStarsGuest::Address(&EffectContact));
    add(reaction_hook, 0x59ff0, "554889e54157415641554154534883ec18",
        JStarsGuest::Address(&BuildReaction));
}
}
