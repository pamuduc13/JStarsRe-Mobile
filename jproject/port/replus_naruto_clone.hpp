// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_motion_probe.hpp"
#include "replus_auxiliary.hpp"
#include "replus_clone_relations.hpp"
#include "naruto_clone_combat.hpp"
#include "naruto_clone_spawn.hpp"
#include "naruto_clone_effects.hpp"
#include "naruto_clone_animation.hpp"
#include "training_runtime.hpp"
#include <span>
#include <utility>

namespace JStarsNarutoClone {
// Native Naruto remains the default. Only an explicitly selected, offline
// clone-development candidate may opt in before hook preparation.
inline bool development_enabled = false;
inline bool persist_after_combo{};
inline JStarsTraining::EntryHook retire_hook;
inline JStarsTraining::EntryHook damage_hook, targets_hook, proximity_hook;
inline JStarsTraining::EntryHook body_hook;
inline JStarsTraining::EntryHook attack_command_hook;
inline JStarsTraining::EntryHook receiving_volume_hook;
inline JStarsTraining::EntryHook helper_hit_effects_hook;
inline JStarsTraining::EntryHook helper_movement_hook;
inline JStarsTraining::EntryHook ai_events_hook, ai_remove_hook, next_hit_event_hook;
inline thread_local void* ai_event_consumer{};
inline constexpr bool passive_test = false;
inline size_t maximum_per_owner = 1;
inline JStarsTraining::EntryHook marker_init_hook, marker_draw_hook, marker_destroy_hook;
inline uintptr_t guest_base{};

using JStarsMotionProbe::Field;
template<class T> inline void Store(void* object, size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}
inline constexpr size_t ActorCount = JStarsMotionProbe::battle_entity_slots;
struct Owner {
    const void* node{};
    void* model{};
    bool summon{};
    uint64_t cast{}, admitted_cast{};
    bool pending{}, observed_summon{}, extra_requested{};
};
struct Clone {
    const void* node{};
    const void* owner_node{};
    void* model{};
    void* control{};
    int owner{-1};
    bool alive{};
    JStarsNarutoCloneCombat::Controller combat;
    uint64_t generation{};
    bool combo_finished{}, retreat{}, retreat_started{};
    uint64_t spawn_generation{};
    bool borrowed_animation{};
};
inline JStarsNarutoCloneSpawn::Registry spawn_registry;
inline thread_local const JStarsNarutoCloneSpawn::Record* starting_clone{};
inline uint64_t next_clone_generation{};
inline thread_local bool requesting_clone_action{};
inline std::array<Owner, ActorCount> owners{};
inline std::array<Clone, ActorCount> clones{};
struct HitParticipant {
    void* ai{};
    const void* node{};
};
inline std::array<HitParticipant, ActorCount> hit_participants{};
inline unsigned hit_reports{}, reaction_reports{};

inline void* AiRegistry() {
    using Get = void*(__attribute__((sysv_abi)) *)();
    auto* state = JStarsGuest::Cast<Get>(guest_base + 0x72f0)();
    return state ? Field<void*>(state, 8) : nullptr;
}
template<class Visitor> inline void VisitAi(void* registry, Visitor&& visit) {
    auto* link = registry ? Field<void*>(registry, 0) : nullptr;
    for (unsigned n = 0; link && n < ActorCount; ++n) {
        auto* ai = Field<void*>(link, 0x10);
        if (!ai) break;
        auto* next = Field<void*>(ai, 0x10);
        visit(ai);
        link = next;
    }
}
inline void RefreshParticipant(int id) {
    auto* ai = hit_participants[id].ai;
    if (!ai) return;
    using Transform = int(__attribute__((sysv_abi)) *)(void*, int);
    alignas(16) float matrix[16]{};
    if (JStarsGuest::Cast<Transform>(guest_base + 0x3d0e0)(matrix, id)) {
        std::memcpy(static_cast<unsigned char*>(ai) + 0xc0, matrix + 12, 16);
        std::memcpy(static_cast<unsigned char*>(ai) + 0xd0, matrix + 12, 16);
    }
}
inline void ClearHitParticipants() {
    auto* registry = AiRegistry();
    VisitAi(registry, [&](void* ai) {
        for (const auto& participant : hit_participants)
            if (participant.ai) JStarsCloneRelations::Remove(guest_base, ai, participant.ai);
    });
    for (auto& participant : hit_participants) {
        if (!participant.ai) continue;
        // Native bulk AI destruction (c230) can precede battle teardown and
        // bypass c720. Do not search outgoing/cross-proxy records: their target
        // descriptors may already be freed. Native 9c90 frees its own list via
        // c0e0 without dereferencing any target, in either destruction order.
        JStarsCloneRelations::Destroy(guest_base, participant.ai);
        participant = {};
    }
}
inline bool AttachHitParticipant(int id, int owner, const void* node, int team) {
    auto& participant = hit_participants[id];
    if (participant.ai && participant.node != node) return false;
    auto* registry = AiRegistry();
    void* owner_ai{};
    VisitAi(registry, [&](void* ai) {
        if (JStarsCloneRelations::Actor(ai) == owner) owner_ai = ai;
    });
    if (!owner_ai) return false;
    auto* ai = participant.ai ? participant.ai : JStarsCloneRelations::Create(guest_base, registry, owner_ai, id, team);
    if (!ai) return false;
    participant = {ai, node};
    bool ready = JStarsCloneRelations::Ensure(guest_base, ai, ai);
    VisitAi(registry, [&](void* other) {
        ready = JStarsCloneRelations::Ensure(guest_base, other, ai) && ready;
        ready = JStarsCloneRelations::Ensure(guest_base, ai, other) && ready;
    });
    for (const auto& other : hit_participants) {
        if (!other.ai || other.ai == ai) continue;
        ready = JStarsCloneRelations::Ensure(guest_base, other.ai, ai) && ready;
        ready = JStarsCloneRelations::Ensure(guest_base, ai, other.ai) && ready;
    }
    RefreshParticipant(id);
    std::fprintf(stderr, "JSTARS_CLONE_RELATIONS actor=%d owner=%d identity=%d ready=%d\n",
        id, owner, Field<int>(ai, 0x20), int(ready));
    return ready;
}
inline void __attribute__((sysv_abi)) AiEvents(void* ai) {
    for (int id = 0; id < int(ActorCount); ++id) {
        auto* participant = hit_participants[id].ai;
        if (!participant) continue;
        RefreshParticipant(id);
        // Newly admitted native CPUs also need reciprocal records. Keep retired
        // entries until battle teardown so already-published hits remain valid.
        JStarsCloneRelations::Ensure(guest_base, ai, participant);
        JStarsCloneRelations::Ensure(guest_base, participant, ai);
    }
    using Think = void(__attribute__((sysv_abi)) *)(void*);
    const auto previous = std::exchange(ai_event_consumer, ai);
    const auto original=ai_events_hook.Original()?ai_events_hook.Original():
        JStarsTraining::Live::tag_cpu_events_hook.Original();
    JStarsGuest::Cast<Think>(original)(ai);
    ai_event_consumer = previous;
}
inline int __attribute__((sysv_abi)) NextHitEvent(void* manager, void* output, int actor, int index) {
    using Next = int(__attribute__((sysv_abi)) *)(void*, void*, int, int);
    const int result = JStarsGuest::Cast<Next>(next_hit_event_hook.Original())(manager, output, actor, index);
    if (!result && ai_event_consumer && JStarsCloneRelations::Actor(ai_event_consumer) == actor) {
        // 9f60 finishes consuming this AI's queue before scoring its targets.
        // Keep every queued event, then exclude vanished clones from scoring.
        // The next think may temporarily restore a record if another late hit
        // needs it. Merely setting HP to zero does not exclude a scored target.
        for (int id = 0; id < int(ActorCount); ++id)
            if (hit_participants[id].ai && !clones[id].alive)
                JStarsCloneRelations::Remove(guest_base, ai_event_consumer, hit_participants[id].ai);
    }
    return result;
}
inline int __attribute__((sysv_abi)) AiRemove(void* registry, int slot) {
    VisitAi(registry, [&](void* removed) {
        if (Field<int>(removed, 0x28) != slot) return;
        for (const auto& participant : hit_participants) {
            if (!participant.ai) continue;
            JStarsCloneRelations::Remove(guest_base, removed, participant.ai);
            JStarsCloneRelations::Remove(guest_base, participant.ai, removed);
        }
    });
    using Remove = int(__attribute__((sysv_abi)) *)(void*, int);
    return JStarsGuest::Cast<Remove>(ai_remove_hook.Original())(registry, slot);
}
inline thread_local int pending_owner{-1};
inline thread_local bool forcing_retirement{};
inline std::array<bool, ActorCount> admission_reported{};
inline std::array<bool, ActorCount> target_reported{}, body_reported{};
inline std::array<bool, ActorCount> receiving_reported{};

inline void* Fighter(int id) {
    return const_cast<void*>(JStarsMotionProbe::FindFighterComponent(id));
}
inline bool Primary(const void* fighter) {
    if (!fighter || Field<int>(fighter, 0x30) != 0 || Field<int>(fighter, 0x3c) != 4) return false;
    const int roster = Field<int>(fighter, 0x2c);
    // Native battle order is red fighters 0/1, blue fighters 2/3,
    // then red/blue L2 Assists 4/5 (not Character Select's visual order).
    return roster >= 0 && roster < 4;
}
inline constexpr int Team(int roster) {
    return roster == 0 || roster == 1 || roster == 4 ? 0 :
           roster == 2 || roster == 3 || roster == 5 ? 1 : -1;
}
inline bool Broken(const void* fighter) {
    return !fighter || Field<int>(fighter, 0xac) <= 0 || Field<int>(fighter,0xb8)<=0 ||
        (Field<uint8_t>(fighter, 0x80) & 0x40);
}
inline int CloneHealth(int owner_maximum) {
    return owner_maximum > 0 ? std::max(1, owner_maximum / 10) : 0;
}
inline void* CloneControl(const void* node) {
    if (!node) return nullptr;
    const auto count = Field<uint32_t>(node, 0x20) >> 1;
    const auto* components = Field<const void*>(node, 0x18);
    if (!components || count > 64) return nullptr;
    for (uint32_t i = 0; i < count; ++i) {
        auto* component = Field<void*>(components, i * sizeof(void*));
        // Naruto's authored helper ordinal 1 has kind 1: factory 0x14,
        // controller 7b2310 (confirmed by the live summon trace). Ordinal 2
        // has kind 0 / 7b2210; the experimental extra actor uses 7b2190.
        // All three share the verified owner/active/native-retirement layout.
        const auto type = component ? Field<uintptr_t>(component, 0) : 0;
        if (component && (type == guest_base + 0x7b2310 || type == guest_base + 0x7b2210 ||
                          type == guest_base + 0x7b2190) &&
            Field<const void*>(component, 0x10) == node) return component;
    }
    return nullptr;
}
inline bool Owned(int id) {
    if (static_cast<unsigned>(id) >= ActorCount) return false;
    const auto& clone = clones[id];
    if (!clone.alive || static_cast<unsigned>(clone.owner) >= ActorCount) return false;
    const auto* fighter = Fighter(id);
    const auto* owner = Fighter(clone.owner);
    return fighter && owner && Field<const void*>(fighter, 0x10) == clone.node &&
        Field<const void*>(owner, 0x10) == clone.owner_node && Primary(owner);
}
inline void TargetFlags(void* fighter, bool hidden) {
    // Native combat-target and candidate-list exclusion bits only. Never copy
    // the primary's flags, health, controller, roster identity or stock count.
    auto bits = Field<uint8_t>(fighter, 0x81);
    bits = hidden ? uint8_t(bits | 0x60) : uint8_t(bits & ~0x60);
    Store(fighter, 0x81, bits);
}
inline void ForgetRecovery(int id);
inline void DespawnSmoke(int id) {
    // Match the live kind-1 helper controller's native 76ee0/event-1d path.
    // Its standalone effect 122 includes the authored disappearance effect
    // resources. The primary animation's FEFF type-19 payload addresses a
    // different effect bank and cannot substitute for this helper effect.
    using Construct = void (__attribute__((sysv_abi)) *)(void*);
    using Position = int (__attribute__((sysv_abi)) *)(void*,int);
    using Effect = int (__attribute__((sysv_abi)) *)(int,int,void*,void*);
    alignas(16) std::array<unsigned char,0x90> request{};
    JStarsGuest::Cast<Construct>(guest_base + 0x36280)(request.data());
    if (!JStarsGuest::Cast<Position>(guest_base + 0x3d1d0)(request.data(),id)) return;
    const int effect = JStarsGuest::Cast<Effect>(guest_base + 0x3e820)(id,0x122,request.data(),nullptr);
    JStarsLatency::Record("naruto_clone_despawn_smoke",id,0x122,effect);
}
inline void Despawn(int id, const char* reason) {
    if (static_cast<unsigned>(id) >= ActorCount) return;
    auto& clone = clones[id];
    if (!clone.alive) return;
    const bool valid = Owned(id);
    clone.alive = false; // Close resurrection/targeting before native events.
    clone.combat.Unbind();clone.combo_finished=false;clone.retreat=false;
    ForgetRecovery(id);
    if (valid) {
        auto* fighter = Fighter(id);
        TargetFlags(fighter, true);
        // Retain the participant for queued contacts. NextHitEvent removes its
        // scoring record only after each AI has consumed its outstanding hits.
        Store(fighter, 0xac, 0);
        Store(fighter, 0xb0, 0);
        const bool previous = std::exchange(forcing_retirement, true);
        reinterpret_cast<JStarsMotionProbe::Update>(retire_hook.Original())(clone.control);
        forcing_retirement = previous;
        // Native retirement's 0x19 event stops existing effects; it does not
        // produce smoke. Emit afterward, while this actor/transform still
        // exists, so cleanup cannot cancel the new disappearance puff.
        DespawnSmoke(id);
    }
    if(clone.spawn_generation)spawn_registry.MarkRetired(id,clone.spawn_generation);
    JStarsLatency::Record(reason, id, clone.owner, 0);
}
inline bool Healthy(int id) {
    if (!Owned(id)) return false;
    if (Broken(Fighter(clones[id].owner))) {
        const int owner = clones[id].owner;
        owners[owner].summon = false;
        owners[owner].pending=owners[owner].extra_requested=false;
        for (int i = 0; i < int(ActorCount); ++i)
            if (clones[i].owner == owner) Despawn(i, "naruto_clone_owner_break");
        return false;
    }
    if (Field<int>(Fighter(id), 0xac) <= 0) {
        Despawn(id, "naruto_clone_health_depleted");
        return false;
    }
    return true;
}
inline bool PersistentControl(const void* control){
    const auto* node=control?Field<const void*>(control,0x10):nullptr;
    const int id=node?Field<int>(node,8):-1;
    // A newly constructed detached model can replace its empty startup runner
    // before admission publishes health/targeting. Protect only that validated
    // lease's transition, not arbitrary inactive or ordinary helper actors.
    if(starting_clone && starting_clone->state==JStarsNarutoCloneSpawn::State::Ready &&
       starting_clone->control==control && starting_clone->node==node && starting_clone->actor==id &&
       static_cast<unsigned>(starting_clone->owner)<ActorCount &&
       owners[starting_clone->owner].pending && !Broken(Fighter(starting_clone->owner)))return true;
    // This is an event filter, not a health update. Calling Healthy here can
    // retire all clones and emit their puffs, then return false and let the
    // outer native handler emit another puff for the same departure.
    return Owned(id) && clones[id].control==control && clones[id].node==node;
}
inline int ModelAction(const void* model) {
    const auto* context=model?Field<const void*>(model,0x890):nullptr;
    if(!context || Field<uintptr_t>(context,0)!=guest_base+0x7aef10)return -1;
    const auto* resource=Field<const void*>(context,0x30);
    const auto* action=resource?Field<const void*>(resource,0x50):nullptr;
    return action?Field<int>(action,0):-1;
}
inline void __attribute__((sysv_abi)) HelperHitEffects(void* control) {
    const auto* node=Field<const void*>(control,0x10);
    const int id=node?Field<int>(node,8):-1;
    if(static_cast<unsigned>(id)<ActorCount && clones[id].control==control && clones[id].node==node){
        // 773d0 is the helper-only one-hit disappearance handler. Native
        // Fighter damage/reactions already run independently. Let health,
        // rather than any single contact, own the persistent clone's smoke.
        if(Healthy(id) || (!clones[id].alive && Field<int>(control,0x34)==0))return;
    }
    reinterpret_cast<JStarsMotionProbe::Update>(helper_hit_effects_hook.Original())(control);
}
inline void __attribute__((sysv_abi)) HelperMovement(void* control) {
    const auto* node=Field<const void*>(control,0x10);
    const int id=node?Field<int>(node,8):-1;
    // Owner movement must not overwrite a native knockback/down reaction or
    // the clone's retreat. Helper action 89 still mirrors the owner's stick.
    if(Healthy(id) && clones[id].control==control && ModelAction(clones[id].model)!=89)return;
    reinterpret_cast<JStarsMotionProbe::Update>(helper_movement_hook.Original())(control);
}
inline bool ManualAction(const void* descriptor) {
    return descriptor && Field<int>(descriptor, 0) == 0 &&
        Field<int>(descriptor, 4) == 89 && Field<int>(descriptor, 0x20) == -1 &&
        !(Field<uint32_t>(descriptor, 0x70) & 2);
}
inline bool AttachHurtbox(int id,void* fighter,const void* node) {
    auto* components=Field<void**>(node,0x18);
    const auto count=Field<unsigned>(node,0x20)>>1;
    if(!components || count<=17)return false;
    if(!components[17]) {
        using Register=void(__attribute__((sysv_abi))*)(void*,int,int,const void*);
        auto* manager=Field<void*>(reinterpret_cast<const void*>(guest_base+0x7e5bb8),0);
        if(!manager)return false;
        // Factory 1c is omitted by native helper creation. It builds the
        // bone-derived receiving volume/broadphase record for this actor.
        JStarsGuest::Cast<Register>(guest_base+0x8b000)(manager,0x1c,id,
            static_cast<unsigned char*>(fighter)+0x28);
        // Registration may grow the component vector.
        components=Field<void**>(node,0x18);
    }
    return components[17] && Field<uintptr_t>(components[17],0)==guest_base+0x7b2020 &&
           Field<const void*>(components[17],0x10)==node;
}
inline bool ReactionAction(int action) {
    return action==0 || action==22 || (action>=47 && action<=81) ||
        action==130 || action==132 || action==133;
}
inline bool SummonContext(const void* model,int animation);
inline bool RejectBorrowedAction(void* model,const void* descriptor) {
    if(requesting_clone_action || !model || !descriptor ||
       Field<uintptr_t>(model,0)!=guest_base+0x7b1340 || Field<int>(descriptor,0)!=0)return false;
    const auto* node=Field<const void*>(model,0x10);
    const int id=node?Field<int>(node,8):-1;
    if(!Healthy(id) || clones[id].model!=model)return false;
    // Persistent combat helpers own their action cycle. Primary move helpers
    // keep the native command path; requests cannot borrow this living actor
    // for Rasengan/other owner attacks or interrupt its damage reaction.
    const int action=Field<int>(descriptor,4);
    const int current=ModelAction(model);
    auto& owner=owners[clones[id].owner];
    if(action==89 && ManualAction(descriptor) && owner.pending &&
       owner.summon && (pending_owner==clones[id].owner || SummonContext(owner.model,346))){
        owner.extra_requested=true;
        return true; // A new cast must not reset an existing clone's combo.
    }
    if(action==89 && ReactionAction(current) && current!=0)return true;
    return !ReactionAction(action) && action!=89;
}
inline const void* InheritReaction(void* model,const void* descriptor,void* output) {
    const auto* node=model?Field<const void*>(model,0x10):nullptr;
    const int id=node?Field<int>(node,8):-1;
    if(!descriptor || !Healthy(id) || clones[id].model!=model)return descriptor;
    const int action=Field<int>(descriptor,4);
    if(Field<int>(descriptor,0)==0 && (ReactionAction(action) || action==89 ||
       (requesting_clone_action && action==16)))
        clones[id].borrowed_animation=action!=89;
    if(!ReactionAction(action) || Field<int>(descriptor,0)!=0)return descriptor;
    std::memcpy(output,descriptor,0xa0);
    // Native 35140 requires an active descriptor as well as the source flag.
    // Setting bit 2 alone silently leaves 51c40 using the helper's own bank.
    if(!Field<int>(output,0x10))Store(output,0x10,1);
    Store(output,0x20,clones[id].owner);
    Store(output,0x70,Field<unsigned>(output,0x70)|2u);
    if (reaction_reports++ < 64)
        std::fprintf(stderr, "JSTARS_CLONE_REACTION actor=%d owner=%d action=%d\n", id, clones[id].owner, action);
    return output;
}
inline const void* AnimationOwnerResource(const void* resource){
    for(int id=0;id<int(ActorCount);++id){
        const auto& clone=clones[id];
        if(!clone.borrowed_animation || !Owned(id) || Field<const void*>(clone.model,0x50)!=resource)continue;
        const auto* owner_model=owners[clone.owner].model;
        if(owner_model && Field<const void*>(owner_model,0x10)==clone.owner_node)
            return Field<const void*>(owner_model,0x50);
    }
    return nullptr;
}
inline bool SummonContext(const void* model,int animation){
    if(!model || Field<uintptr_t>(model,0)!=guest_base+0x7b1340)return false;
    const auto* context=Field<const void*>(model,0x890);
    if(!context || Field<uintptr_t>(context,0)!=guest_base+0x7aef10)return false;
    const auto* resource=Field<const void*>(context,0x30);
    const auto* action=resource?Field<const void*>(resource,0x50):nullptr;
    const auto* record=Field<const void*>(context,0x50);
    return action && record && Field<int>(action,0)==89 && Field<int16_t>(record,0)==animation;
}
inline void OpenCast(int id,const void* node,void* model){
    auto& owner=owners[id];
    if(owner.node!=node)owner={};
    owner.node=node;owner.model=model;
    if(owner.cast==std::numeric_limits<uint64_t>::max())return;
    ++owner.cast;owner.pending=true;owner.summon=true;owner.extra_requested=false;
}
inline int BeginStart(void* model, const void* descriptor) {
    const int previous = pending_owner;
    if (!ManualAction(descriptor) || Field<uintptr_t>(model, 0) != guest_base + 0x7b1340)
        return previous;
    const auto* node = Field<const void*>(model, 0x10);
    if (!node) return previous;
    const int id = Field<int>(node, 8);
    const auto* fighter = Fighter(id);
    if (static_cast<unsigned>(id) < ActorCount && Primary(fighter) && !Broken(fighter) &&
        Field<const void*>(fighter, 0x10) == node) {
        if(pending_owner!=id)OpenCast(id,node,model);
        pending_owner = id;
    }
    return previous;
}
inline void EndStart(void* model, const void* descriptor, int result, int previous) {
    const auto* node = Field<const void*>(model, 0x10);
    const int id = node ? Field<int>(node, 8) : -1;
    if (static_cast<unsigned>(id) < ActorCount && owners[id].model == model &&
        ManualAction(descriptor) && pending_owner == id) {
        // Native 51c40 starts the requested runner unconditionally. Its return
        // reports immediate vs blend/update execution, not success/failure.
        // A zero must not retire helpers admitted during the nested start.
        if(!owners[id].summon)std::fprintf(stderr,"JSTARS_NARUTO_CLONE explicit summon owner=%d native_return=%d\n",id,result);
        owners[id].summon = true;
        owners[id].observed_summon=true;
    }
    pending_owner = previous;
}
inline bool Admit(void* model, const void* context, const void* descriptor) {
    if (!ManualAction(descriptor)) return false;
    const int id = Field<int>(context, 8);
    if (static_cast<unsigned>(id) >= ActorCount) return false;
    auto* fighter = Fighter(id);
    const auto* node = Field<const void*>(model, 0x10);
    if (!fighter || Field<const void*>(fighter, 0x10) != node ||
        Field<int>(fighter, 0x30) < 1 || Field<int>(fighter, 0x30) > 3 || Field<int>(fighter, 0x3c) != 4) return false;
    if (Owned(id)) return Healthy(id); // Animation restarts must never heal.
    auto* control = CloneControl(node);
    if (!control || Field<int>(control,0x34)!=1) return false;
    const int owner = Field<int>(control, 0x28);
    if (static_cast<unsigned>(owner) >= ActorCount) return false;
    auto* primary = Fighter(owner);
    if (!Primary(primary) || Broken(primary) || owners[owner].node != Field<const void*>(primary, 0x10))
        return false;
    // Temporary helpers also run action 89 / clip 307. Only the primary's
    // explicit summon transaction (clip 346) grants persistence and health.
    const auto* owner_context = owners[owner].model ? Field<const void*>(owners[owner].model, 0x890) : nullptr;
    const auto* owner_record = owner_context ? Field<const void*>(owner_context, 0x50) : nullptr;
    const bool manual = owners[owner].summon && owner_record && Field<int16_t>(owner_record, 0) == 346;
    if (pending_owner != owner && !manual) return false;
    if(!owners[owner].pending || owners[owner].admitted_cast==owners[owner].cast)return false;
    const int maximum = CloneHealth(Field<int>(primary, 0xb4));
    if (!maximum) return false;
    size_t active_count{};
    for (int other = 0; other < int(ActorCount); ++other)
        if (other != id && clones[other].owner == owner && Owned(other)) ++active_count;
    if (active_count >= maximum_per_owner) return false;
    // Establish the hit-event dependencies before exposing this helper's body.
    // The original failed prototype added only the receiving volume.
    if(!AttachHurtbox(id,fighter,node))return false;
    if(!AttachHitParticipant(id,owner,node,Field<int>(fighter,0x28)))return false;
    if(next_clone_generation==std::numeric_limits<uint64_t>::max())return false;
    clones[id] = {node, Field<const void*>(primary, 0x10), model, control, owner, true};
    clones[id].generation=++next_clone_generation;
    clones[id].combat.Bind(clones[id].generation);
    if(const auto* record=spawn_registry.Find(id))clones[id].spawn_generation=record->generation;
    const std::array<int, 3> hp{maximum, maximum, maximum};
    std::memcpy(static_cast<unsigned char*>(fighter) + 0xac, hp.data(), sizeof(hp));
    TargetFlags(fighter, false);
    owners[owner].admitted_cast=owners[owner].cast;
    owners[owner].pending=owners[owner].extra_requested=false;
    // The normal helper first-display handler also retires on contact. Its
    // persistent replacement owns each new lifetime's puff explicitly.
    DespawnSmoke(id);
    Store(control,0x40,0);
    std::fprintf(stderr,"JSTARS_NARUTO_CLONE admitted actor=%d owner=%d hp=%d control=%zx\n",id,owner,maximum,
                 size_t(Field<uintptr_t>(control,0)-guest_base));
    const auto* components=Field<const void*>(node,0x18);
    const auto count=Field<unsigned>(node,0x20)>>1;
    for(unsigned slot=0;components && slot<count && slot<64;++slot){
        const auto* part=Field<const void*>(components,slot*sizeof(void*));
        if(part)std::fprintf(stderr,"JSTARS_CLONE_COMPONENT actor=%d slot=%u type=%zx\n",id,slot,size_t(Field<uintptr_t>(part,0)-guest_base));
    }
    JStarsLatency::Record("naruto_clone_manual_summon", id, owner, maximum);
    return true;
}
inline void ReconcileSummon(void* model){
    const auto* node=model?Field<const void*>(model,0x10):nullptr;
    const int id=node?Field<int>(node,8):-1;
    if(static_cast<unsigned>(id)>=ActorCount)return;
    auto* fighter=Fighter(id);
    if(!fighter || Field<const void*>(fighter,0x10)!=node)return;
    // A primary's authored summon clip is unique to deliberate Up+Circle.
    // Observe its actual execution, including native zero-return blend starts.
    if(Primary(fighter) && !Broken(fighter) && SummonContext(model,346)){
        if(owners[id].node!=node || !owners[id].observed_summon)OpenCast(id,node,model);
        owners[id].observed_summon=true;
    }else if(Primary(fighter)){
        owners[id].observed_summon=false;owners[id].summon=false;
        if(!owners[id].extra_requested)owners[id].pending=false;
    }else if(!Owned(id) && SummonContext(model,307)){
        alignas(16) unsigned char descriptor[0xa0]{};
        Store(descriptor,4,89);Store(descriptor,0x20,-1);
        Admit(model,Field<const void*>(model,0x890),descriptor);
    }
}
inline void __attribute__((sysv_abi)) BodyUpdate(void* body,const void* animation){
    using Update=void(__attribute__((sysv_abi))*)(void*,const void*);
    const auto* node=Field<const void*>(body,0x10);
    const int id=node?Field<int>(node,8):-1;
    const bool clone=Healthy(id) && clones[id].node==node;
    // 54190's helper-body gate (54331..54348) suppresses the native body
    // packet when +a4 is set and descriptor 34710 identifies a helper. Keep
    // the helper identity/stock routing; admit its existing body for this call.
    const int excluded=Field<int>(body,0xa4);
    const int suppressed=Field<int>(body,0xb90);
    if(clone && !body_reported[id]) {
        body_reported[id]=true;
        std::fprintf(stderr,"JSTARS_CLONE_BODY actor=%d excluded=%d b80=%d b90=%d flags80=%x flags81=%x\n",id,excluded,
            Field<int>(body,0xb80),Field<int>(body,0xb90),Field<unsigned char>(Fighter(id),0x80),Field<unsigned char>(Fighter(id),0x81));
    }
    if(clone){Store(body,0xa4,0);Store(body,0xb90,0);TargetFlags(Fighter(id),false);}
    JStarsGuest::Cast<Update>(body_hook.Original())(body,animation);
    if(clone){Store(body,0xa4,excluded);Store(body,0xb90,suppressed);}
}
inline bool Damage(void* fighter, int damage, int recoverable, JStarsAuxiliary::Damage original, int& result) {
    if (!fighter || Field<uintptr_t>(fighter, 0) != guest_base + 0x7b1620) return false;
    const auto* node = Field<const void*>(fighter, 0x10);
    const int id = node ? Field<int>(node, 8) : -1;
    if (!Owned(id) || clones[id].node != node) return false;
    const int before = Field<int>(fighter, 0xac);
    const int native_result = original(fighter, damage, recoverable);
    if (hit_reports++ < 64)
        std::fprintf(stderr, "JSTARS_CLONE_HIT actor=%d owner=%d damage=%d hp_before=%d hp_after=%d native_ko=%d\n",
            id, clones[id].owner, damage, before, Field<int>(fighter, 0xac), native_result);
    Healthy(id);
    // A defeated auxiliary retires through its native smoke/visibility path;
    // it must never return a main-roster KO to the caller's stock processor.
    result = 0;
    return true;
}
inline void __attribute__((sysv_abi)) ReceivingVolume(void* receiver,void* fighter) {
    using Build=void(__attribute__((sysv_abi))*)(void*,void*);
    const auto* node=Field<const void*>(receiver,0x10);
    const int id=node?Field<int>(node,8):-1;
    const bool owned=Healthy(id) && Fighter(id)==fighter;
    const int ordinal=Field<int>(receiver,0x30);
    // 56f64 calls 34710 on receiver+28 and otherwise returns before any
    // receiving geometry is registered. Only this private collision descriptor
    // needs regular-fighter classification; the fighter/roster remains a helper.
    if(owned)Store(receiver,0x30,0);
    JStarsGuest::Cast<Build>(receiving_volume_hook.Original())(receiver,fighter);
    if(owned){
        Store(receiver,0x30,ordinal);
        if(!receiving_reported[id]){
            receiving_reported[id]=true;
            std::fprintf(stderr,"JSTARS_CLONE_RECEIVING actor=%d helper_ordinal=%d node_flags=%x fighter_flags82=%x\n",
                id,ordinal,Field<unsigned>(node,0xc),Field<unsigned char>(fighter,0x82));
        }
    }
}
// Target lists own eight preallocated nodes and records. Append only to their
// native free list; never allocate a target, rewrite a roster slot or displace
// an existing target. Native pruning, sorting and right-stick selection follow.
inline bool AppendTarget(void* component, int id, float distance) {
    auto* head = Field<void*>(component, 0x1f8);
    for (int n = 0; head && n < 8; ++n, head = Field<void*>(head, 8)) {
        const auto* record = Field<const void*>(head, 0x10);
        if (record && Field<int>(record, 0) == id) return true;
    }
    auto* free = Field<void*>(component, 0x210);
    auto* record = free ? Field<void*>(free, 0x10) : nullptr;
    if (!record || Field<int>(component, 0x220) <= 0 ||
        Field<int>(component, 0x208) >= 8 || !std::isfinite(distance)) return false;
    auto* next = Field<void*>(free, 0);
    Store(component, 0x210, next);
    if (next) Store<void*>(next, 8, nullptr);
    else Store<void*>(component, 0x218, nullptr);
    Store(component, 0x220, Field<int>(component, 0x220) - 1);
    auto* tail = Field<void*>(component, 0x200);
    Store(free, 0, tail);
    Store<void*>(free, 8, nullptr);
    if (tail) Store(tail, 8, free);
    else Store(component, 0x1f8, free);
    Store(component, 0x200, free);
    Store(component, 0x208, Field<int>(component, 0x208) + 1);
    // Preserve the native polymorphic selection timer at record +0x18.
    Store(record, 0, id); Store(record, 4, distance); Store(record, 8, distance);
    Store(record, 0xc, 0); Store(record, 0x10, 1); Store(record, 0x14, 0);
    return true;
}
inline void __attribute__((sysv_abi)) Targets(void* component) {
    reinterpret_cast<JStarsMotionProbe::Update>(targets_hook.Original())(component);
    const auto* node = Field<const void*>(component, 0x10);
    const int source = node ? Field<int>(node, 8) : -1;
    const auto* fighter = Fighter(source);
    if (!fighter) return;
    const int roster = Field<int>(fighter, 0x2c);
    if (roster < 0 || roster >= 6) return;
    alignas(16) JStarsMotionProbe::CloneTransform from{}, to{};
    bool position{};
    for (int id = 0; id < int(ActorCount); ++id) {
        if (!Healthy(id) || id == source) continue;
        const int other = Field<int>(Fighter(clones[id].owner), 0x28);
        const int team = Field<int>(fighter,0x28);
        if (other<0 || other>1 || team<0 || team>1 || other==team) continue;
        if (!position) position = JStarsMotionProbe::ReadCloneTransform(source, from);
        if (!position || !JStarsMotionProbe::ReadCloneTransform(id, to)) continue;
        float distance{};
        for (int axis = 12; axis < 15; ++axis) distance += (to[axis] - from[axis]) * (to[axis] - from[axis]);
        const bool appended=AppendTarget(component, id, std::sqrt(distance));
        if(static_cast<unsigned>(source)<ActorCount && !target_reported[source]) {
            target_reported[source]=true;
            std::fprintf(stderr,"JSTARS_CLONE_TARGET source=%d clone=%d appended=%d count=%d flags80=%x flags81=%x distance=%.2f\n",
                source,id,appended,Field<int>(component,0x208),Field<unsigned char>(Fighter(id),0x80),
                Field<unsigned char>(Fighter(id),0x81),std::sqrt(distance));
        }
    }
}

struct ProximitySet {
    alignas(16) std::array<unsigned char,4+ActorCount*24> data{};
};
inline thread_local std::array<ProximitySet,ActorCount> proximity_sets;
inline const void* MergeProximity(const void* original,int source){
    const auto* fighter=Fighter(source);
    if(!original || !fighter || static_cast<unsigned>(source)>=ActorCount)return original;
    const int count=Field<int>(original,0),team=Field<int>(fighter,0x28);
    if(count<0 || count>int(ActorCount) || team<0)return original;
    auto& result=proximity_sets[source].data;
    std::memcpy(result.data(),original,4+size_t(count)*24);
    int total=count;
    alignas(16) JStarsMotionProbe::CloneTransform from{},to{};
    bool have_position=false;
    for(int id=0;id<int(ActorCount) && total<int(ActorCount);++id){
        if(!Healthy(id) || Field<int>(Fighter(clones[id].owner),0x28)==team)continue;
        bool present=false;
        for(int n=0;n<total;++n)present|=Field<int>(result.data(),4+n*24)==id;
        if(present)continue;
        if(!have_position)have_position=JStarsMotionProbe::ReadCloneTransform(source,from);
        if(!have_position || !JStarsMotionProbe::ReadCloneTransform(id,to))continue;
        float squared=0;
        for(int axis=12;axis<15;++axis)squared+=(to[axis]-from[axis])*(to[axis]-from[axis]);
        auto* row=result.data()+4+total*24;
        std::memset(row,0,24);Store(row,0,id);Store(row,4,std::sqrt(squared));
        // Native proximity's present/eligible bit. The subsequent native
        // selection list and lock predicates still own target acquisition.
        Store(row,0xc,1);++total;
    }
    Store(result.data(),0,total);
    return total==count?original:result.data();
}
inline const void* __attribute__((sysv_abi)) Proximity(void* manager,int source){
    using Get=const void*(__attribute__((sysv_abi))*)(void*,int);
    const auto* original=JStarsGuest::Cast<Get>(proximity_hook.Original())(manager,source);
    const auto caller=reinterpret_cast<uintptr_t>(__builtin_return_address(0))-guest_base;
    return caller==0x6949a || caller==0x6988e?MergeProximity(original,source):original;
}
inline void FinisherReaction(void* collision,void* hit,int source,int,int defense,int alternate,
        int rear,const void*,int flags,JStarsMotionProbe::ReactionBuilder build){
    // Native helper finishers can produce damage without a lasting reaction.
    // Rebuild only this owned ground-combo contact through the resident normal
    // standing bank. Its full authored reaction parameters remain native;
    // primary Naruto, guarding/armored targets and launch reactions are intact.
    if(defense!=0 || alternate!=0 || !Healthy(source))return;
    const auto* context=Field<const void*>(clones[source].model,0x890);
    const auto* resource=context?Field<const void*>(context,0x30):nullptr;
    const auto* action=resource?Field<const void*>(resource,0x50):nullptr;
    const auto* record=context?Field<const void*>(context,0x50):nullptr;
    if(!action || !record || Field<int>(action,0)!=89 || Field<int16_t>(record,0)!=89)return;
    const int native=Field<int>(hit,0x10);
    if(native!=-1 && native!=47 && native!=48 && native!=51 && native!=52 && native!=132 && native!=133)return;
    using Bank=const void*(__attribute__((sysv_abi))*)(int);
    const auto* standing=JStarsGuest::Cast<Bank>(guest_base+0x3e440)(0);
    if(!standing)return;
    alignas(16) std::array<unsigned char,0xd0> candidate{};
    std::memcpy(candidate.data(),hit,candidate.size());
    build(collision,candidate.data(),source,1,0,0,rear,standing,flags);
    const int result=Field<int>(candidate.data(),0x10);
    if((result==47 || result==48 || result==51 || result==52 || result==132 || result==133) &&
       Field<int>(candidate.data(),0x14)==1){
        std::memcpy(hit,candidate.data(),candidate.size());
        JStarsLatency::Record("naruto_clone_finisher_standing_hitstun",source,native,result);
    }
}

// Each clone gets an independent instance of the game's overhead health widget,
// initialized from the current HUD's native resources. No primary/partner gauge
// is borrowed. Native projection and rendering handle both camera views and IR.
struct MarkerResources {
    void* owner{};
    alignas(16) std::array<unsigned char, 0x30> descriptor{};
    std::array<void*, ActorCount> widgets{};
    int team{-1};
};
inline std::array<MarkerResources, 2> marker_resources{};
struct MarkerBinding {
    void* widget{};
    int view{};
    std::array<unsigned char,0x30> descriptor{};
};
inline std::vector<MarkerBinding> marker_bindings;
inline void ReleaseMarkers(MarkerResources& view) {
    using Destroy = void (__attribute__((sysv_abi)) *)(void*);
    const auto widgets = std::exchange(view.widgets, {});
    for (auto* widget : widgets)
        if (widget) JStarsGuest::Cast<Destroy>(guest_base + 0xbad40)(widget);
}
inline void ClearMarkers() {
    // Preserve the resource descriptor when the native HUD survives a rematch.
    for (auto& view : marker_resources) ReleaseMarkers(view);
}
inline void __attribute__((sysv_abi)) MarkerDestroy(void* widget) {
    // The native deleting destructor delegates here before releasing resource
    // contexts. Retire dependent widgets before their HUD resource owner.
    using Destroy = void (__attribute__((sysv_abi)) *)(void*);
    for (auto& view : marker_resources) if (view.owner == widget) {
        const auto widgets = view.widgets;
        view = {}; // Nested auxiliary destructors cannot recurse into this owner.
        for (auto* owned : widgets)
            if (owned) JStarsGuest::Cast<Destroy>(guest_base + 0xbad40)(owned);
    }
    std::erase_if(marker_bindings,[&](const auto& binding){return binding.widget==widget;});
    JStarsGuest::Cast<Destroy>(marker_destroy_hook.Original())(widget);
}
inline void BindMarker(void* widget,const void* descriptor,int view){
    if(!descriptor || static_cast<unsigned>(view)>=marker_resources.size())return;
    auto& resources=marker_resources[view];
    if(resources.owner==widget){ReleaseMarkers(resources);resources={};}
    std::erase_if(marker_bindings,[&](const auto& binding){return binding.widget==widget;});
    MarkerBinding binding{widget,view};std::memcpy(binding.descriptor.data(),descriptor,binding.descriptor.size());
    marker_bindings.push_back(binding);
}
inline bool SelectMarkerOwner(void* widget,int view){
    if(static_cast<unsigned>(view)>=marker_resources.size())return false;
    auto& resources=marker_resources[view];
    const auto ready=[](const void* candidate){
        return candidate && Field<int>(candidate,0x28)>=2 && Field<int>(candidate,0x458)!=0;
    };
    if(!ready(widget))return false;
    if(!resources.owner || !ready(resources.owner)){
        const auto found=std::find_if(marker_bindings.begin(),marker_bindings.end(),[&](const auto& binding){
            return binding.widget==widget && binding.view==view;
        });
        if(found==marker_bindings.end())return false;
        if(resources.owner && resources.descriptor!=found->descriptor)ReleaseMarkers(resources);
        resources.owner=widget;resources.descriptor=found->descriptor;
    }
    return resources.owner==widget;
}
inline void __attribute__((sysv_abi)) MarkerInit(void* widget, const void* descriptor) {
    using Init = void (__attribute__((sysv_abi)) *)(void*, const void*);
    const int view = Field<int>(widget, 0x48);
    JStarsGuest::Cast<Init>(marker_init_hook.Original())(widget, descriptor);
    BindMarker(widget,descriptor,view);
}
inline bool MarkerSnapshot(int id, std::span<unsigned char, 0x60> snapshot, int view_team = -1) {
    if (!Healthy(id)) return false;
    const auto* fighter = Fighter(id);
    const auto* owner = Fighter(clones[id].owner);
    const int roster = Field<int>(owner, 0x2c), team = Team(roster);
    if (roster < 0 || roster >= 4 || team < 0) return false;
    std::fill(snapshot.begin(), snapshot.end(), 0);
    // Exactly the six meter accessors used by native 3A60E..3A695. Health
    // uses current/max/recoverable order and native display units. Supplying
    // stamina's real maximum also prevents 0/0 in the native widget update.
    using Meter = int (__attribute__((sysv_abi)) *)(const void*);
    constexpr std::array<size_t,6> meters{0x5e090,0x5e0d0,0x5e0b0,0x5e140,0x5e1a0,0x5e160};
    for(size_t i=0;i<meters.size();++i)
        Store(snapshot.data(),i*sizeof(float),float(JStarsGuest::Cast<Meter>(guest_base+meters[i])(fighter)));
    if(Field<float>(snapshot.data(),4)<=0 || Field<float>(snapshot.data(),0x10)<=0)return false;
    using Bone = void (__attribute__((sysv_abi)) *)(void*, int, int);
    alignas(16) std::array<float,4> position{};
    JStarsGuest::Cast<Bone>(guest_base+0x3dff0)(position.data(),id,7);
    if(!std::all_of(position.begin(),position.end(),[](float f){return std::isfinite(f);}))return false;
    std::memcpy(snapshot.data() + 0x20, position.data(), sizeof(position));
    Store(snapshot.data(), 0x30, 0.5f); Store(snapshot.data(), 0x34, 50.f);
    Store(snapshot.data(), 0x38, 1);
    Store(snapshot.data(), 0x3c, int((Field<uint8_t>(fighter,0x80)&0x10)!=0));
    // Native styles 0..2 are friendly, 3..5 opposing. A persistent clone
    // looks like a teammate in its owner's view and an enemy in the other.
    Store(snapshot.data(), 0x44, view_team<0 || view_team==team ? 1 : 3);
    Store(snapshot.data(), 0x48, roster); // Owner's localized Naruto name.
    return true;
}
inline void __attribute__((sysv_abi)) MarkerDraw(void* widget) {
    using Unary = void (__attribute__((sysv_abi)) *)(void*);
    const auto draw = JStarsGuest::Cast<Unary>(marker_draw_hook.Original());
    draw(widget);
    const int view = Field<int>(widget, 0x48);
    if (static_cast<unsigned>(view) >= marker_resources.size()) return;
    auto& resources = marker_resources[view];
    if (!SelectMarkerOwner(widget,view)) return;
    const int name_slot=Field<int>(widget,0x468),style=Field<int>(widget,0x464);
    const int native_team=Team(name_slot);
    if(native_team>=0 && style>=0 && style<6)
        resources.team=style<3 ? native_team : 1-native_team;
    if(resources.team<0)return;
    for (int id = 0; id < int(ActorCount); ++id) {
        alignas(16) std::array<unsigned char, 0x60> snapshot{};
        if (!MarkerSnapshot(id, snapshot,resources.team)) continue;
        auto*& marker = resources.widgets[id];
        if (!marker) {
            using Allocate = void* (__attribute__((sysv_abi)) *)(size_t);
            using Construct = void (__attribute__((sysv_abi)) *)(void*, int);
            using Init = void (__attribute__((sysv_abi)) *)(void*, const void*);
            marker = JStarsGuest::Cast<Allocate>(guest_base + 0x3e8fb0)(0x4e0);
            if (!marker) continue;
            JStarsGuest::Cast<Construct>(guest_base + 0xbaad0)(marker, view);
            JStarsGuest::Cast<Init>(marker_init_hook.Original())(marker, resources.descriptor.data());
            // Native state 1 starts this overhead widget's opening label and
            // advances to state 3. Jumping straight to 3 leaves frame zero.
            Store(marker, 0x28, 1);
            std::fprintf(stderr,"JSTARS_NARUTO_CLONE health widget actor=%d view=%d\n",id,view);
        }
        using Snapshot = void (__attribute__((sysv_abi)) *)(void*, const void*);
        JStarsGuest::Cast<Snapshot>(guest_base + 0xbbb90)(marker, snapshot.data());
        // The native source widget captured this view's world camera in pass
        // 7. Its draw has since restored renderer state; querying the renderer
        // now would copy the HUD's orthographic camera and clip the clone.
        std::memcpy(static_cast<unsigned char*>(marker)+0x480,
                    static_cast<const unsigned char*>(widget)+0x480,0x40);
        JStarsGuest::Cast<Unary>(guest_base + 0xbb310)(marker);
        draw(marker);
    }
}
inline int __attribute__((sysv_abi)) StandaloneDamage(void* fighter, int damage, int recoverable) {
    auto original = reinterpret_cast<JStarsAuxiliary::Damage>(damage_hook.Original());
    int result{};
    return Damage(fighter, damage, recoverable, original, result) ? result : original(fighter, damage, recoverable);
}

struct AssistedExit {
    int action, subtype, animation;
    uint32_t groups, branches, records, terminal;
};

inline constexpr AssistedExit assisted_exits[] = {
    {29, 2, 102, 4, 4, 3, 3},
    {37, 34, 126, 6, 7, 5, 4},
    {40, 34, 135, 4, 4, 3, 3},
    {44, 33, 147, 9, 9, 8, 3},
    {45, 33, 150, 4, 4, 3, 3},
    {131, 34, 310, 4, 4, 3, 3},
};

inline const AssistedExit* AssistedCloneRecovery(const void* context) {
    using JStarsMotionProbe::Field;
    if (!context || Field<uintptr_t>(context, 0) != guest_base + 0x7aef10) return nullptr;
    const auto* resource = Field<const void*>(context, 0x30);
    if (!resource || Field<uint32_t>(resource, 0x58) != 2) return nullptr;
    const auto* action = Field<const void*>(resource, 0x50);
    const auto* groups = Field<const unsigned char*>(resource, 0x10);
    const auto* branches = Field<const unsigned char*>(resource, 0x20);
    const auto* records = Field<const unsigned char*>(resource, 0x60);
    if (!action || !groups || !branches || !records) return nullptr;
    const int id = Field<int32_t>(action, 0);
    const int subtype = Field<int32_t>(action, 4);
    for (const auto& exit : assisted_exits) {
        if (id == exit.action && subtype == exit.subtype &&
            Field<uint32_t>(resource, 0x18) == exit.groups * 2 &&
            Field<uint32_t>(resource, 0x28) == exit.branches * 2 &&
            Field<uint32_t>(resource, 0x68) == exit.records * 2 &&
            Field<const void*>(context, 0x38) == groups + 3 * 8 &&
            Field<const void*>(context, 0x50) == records + 2 * 0x3c &&
            Field<int16_t>(records + 2 * 0x3c, 0) == exit.animation &&
            Field<uint64_t>(branches + exit.terminal * 8, 0) == 0x0001000200000000ULL)
            return &exit;
    }
    return nullptr;
}

struct RecoveryObservation {
    const void* actor{};
    const AssistedExit* exit{};
};
inline thread_local RecoveryObservation recovery_by_actor[64]{};
struct SummonRestart {
    const void* model{};
    const void* actor{};
    const AssistedExit* exit{};
};
inline thread_local SummonRestart restart_by_actor[64]{};
inline void ForgetRecovery(int id) {
    if (static_cast<unsigned>(id) < std::size(restart_by_actor)) {
        restart_by_actor[id] = {};
        recovery_by_actor[id] = {};
    }
}
inline void Reset(void*) {
    ClearMarkers();
    ClearHitParticipants();
    owners = {}; clones = {}; admission_reported = {}; target_reported={};body_reported={};receiving_reported={};pending_owner = -1;
    for (int i = 0; i < int(std::size(restart_by_actor)); ++i) ForgetRecovery(i);
    hit_reports = reaction_reports = 0;
}
inline void ReleaseCloneResources(void* manager){spawn_registry.AfterBattleDestroy(manager);}
inline JStarsNarutoCloneSpawn::Source NativeCloneSource(int owner){
    using Source=JStarsNarutoCloneSpawn::Source;
    if(static_cast<unsigned>(owner)>=ActorCount || !Primary(Fighter(owner)))return {};
    auto* primary=Fighter(owner);
    using GetScene=void*(__attribute__((sysv_abi))*)();
    using GetRoster=void*(__attribute__((sysv_abi))*)(void*);
    auto* scene=JStarsGuest::Cast<GetScene>(guest_base+0xd3790)();
    const auto* roster=scene?JStarsGuest::Cast<GetRoster>(guest_base+0xd3930)(scene):nullptr;
    const int index=Field<int>(primary,0x2c);
    const auto* entry=roster?Field<const void*>(roster,0x20+index*8):nullptr;
    const auto* node=entry?Field<const void*>(entry,0x10):nullptr;
    if(!node || Field<const void*>(entry,8)!=Field<const void*>(primary,0x10))return {};
    const int actor=Field<int>(node,8);
    const auto* fighter=Fighter(actor);
    const auto count=Field<unsigned>(node,0x20)>>1;
    const auto* parts=Field<const void*>(node,0x18);
    if(!fighter || !parts || count>64 || Field<const void*>(fighter,0x10)!=node ||
       Field<int>(fighter,0x30)!=1)return {};
    for(unsigned i=0;i<count;++i){
        const auto* part=Field<const void*>(parts,i*8);
        if(part && Field<uintptr_t>(part,0)==guest_base+0x7b1340)
            return Source{Field<void*>(reinterpret_cast<const void*>(guest_base+0x7e5bb8),0),owner,
                Field<const void*>(primary,0x10),actor,node,part,static_cast<const unsigned char*>(fighter)+0x28};
    }
    return {};
}
inline bool ReusableClone(JStarsNarutoCloneSpawn::Record& record){
    if(record.actor<0 || record.actor>=int(ActorCount) || clones[record.actor].alive ||
       Field<int>(record.control,0x34)!=0)return false;
    using Get=void*(__attribute__((sysv_abi))*)();
    const auto* state=JStarsGuest::Cast<Get>(guest_base+0x72f0)();
    const auto* pool=state?Field<const unsigned char*>(state,0x20):nullptr;
    if(!pool)return false;
    const auto count=Field<unsigned>(pool,0xc28);
    auto* link=Field<const unsigned char*>(pool,0xc18);
    if(count>64)return false;
    const void* previous{};
    for(unsigned i=0;i<count;++i){
        const auto address=reinterpret_cast<uintptr_t>(link),begin=reinterpret_cast<uintptr_t>(pool);
        if(!link || address<begin || address-begin>=64*0x30 || (address-begin)%0x30 ||
           Field<const void*>(link,0)!=previous)return false;
        if(Field<int>(link,0x1c)==record.actor || Field<int>(link,0x20)==record.actor)return false;
        previous=link;link=Field<const unsigned char*>(link,8);
    }
    return !link && Field<const void*>(pool,0xc20)==previous;
}
inline void PlaceNewClone(int actor,int owner){
    using Transform=int(__attribute__((sysv_abi))*)(void*,int);
    using Get=void*(__attribute__((sysv_abi))*)(int);
    using Position=void(__attribute__((sysv_abi))*)(void*,const float*);
    alignas(16) float matrix[16]{};
    if(!JStarsGuest::Cast<Transform>(guest_base+0x3d0e0)(matrix,owner))return;
    auto* component=JStarsGuest::Cast<Get>(guest_base+0x3b710)(actor);
    if(!component || Field<uintptr_t>(component,0)!=guest_base+0x7b1840)return;
    unsigned count{};for(int id=0;id<int(ActorCount);++id)if(id!=actor && clones[id].owner==owner && Owned(id))++count;
    const float length=std::hypot(matrix[0],matrix[2]);
    if(!(length>0.f) || !std::isfinite(length))return;
    const float offset=count%2 ? -1.5f : 1.5f;
    alignas(16) float position[]{matrix[12]+matrix[0]*offset/length,matrix[13],
        matrix[14]+matrix[2]*offset/length,matrix[15]};
    JStarsGuest::Cast<Position>(guest_base+0x52a6f0)(component,position);
}
inline void SpawnPendingClone(int owner){
    auto& cast=owners[owner];
    if(maximum_per_owner<=1 || !cast.pending || Broken(Fighter(owner)))return;
    JStarsNarutoCloneSpawn::Source source{};
    // Native summon FEFF fires its first helper event at authored frame 10.
    // Some native paths skip that command when helper 1 is already active.
    // Observe the same simulation clock as the action, never input/wall time.
    if(!cast.extra_requested && SummonContext(cast.model,346)){
        const auto* context=Field<const unsigned char*>(cast.model,0x890);
        using Elapsed=float(__attribute__((sysv_abi))*)(const void*);
        const float seconds=JStarsGuest::Cast<Elapsed>(guest_base+0x2f2c50)(context+0x10);
        if(std::isfinite(seconds) && seconds>=10.f/30.f){
            source=NativeCloneSource(owner);
            if(Owned(source.source_actor))cast.extra_requested=true;
        }
    }
    if(!cast.extra_requested)return;
    cast.extra_requested=false; // At most one allocation attempt for this cast.
    size_t count{};for(int id=0;id<int(ActorCount);++id)if(clones[id].owner==owner && Owned(id))++count;
    if(count>=maximum_per_owner){cast.pending=false;return;}
    if(!source.source_node)source=NativeCloneSource(owner);
    if(!source.source_node){cast.pending=false;return;}
    auto* retired=spawn_registry.FindRetired(source,&ReusableClone);
    auto result=retired?spawn_registry.Reuse(*retired,retired->generation,source,&ReusableClone):spawn_registry.Create(source);
    if(!result){
        cast.pending=false;
        std::fprintf(stderr,"JSTARS_CLONE_SPAWN rejected owner=%d status=%d\n",owner,int(result.status));return;
    }
    auto& record=*result.record;
    PlaceNewClone(record.actor,owner);
    alignas(16) std::array<unsigned char,0xa0> descriptor{};
    Store(descriptor.data(),4,89);Store(descriptor.data(),0x20,-1);
    const int previous=std::exchange(pending_owner,owner);
    const auto* previous_start=std::exchange(starting_clone,&record);
    JStarsMotionProbe::StartModelAction(record.model,descriptor.data());
    starting_clone=previous_start;
    pending_owner=previous;
    if(!Owned(record.actor)){
        const bool forced=std::exchange(forcing_retirement,true);
        reinterpret_cast<JStarsMotionProbe::Update>(retire_hook.Original())(record.control);
        forcing_retirement=forced;
        spawn_registry.MarkRetired(record.actor,record.generation);cast.pending=false;
    }
}
inline void SyncDetachedClocks(int owner){
    for(const auto& record:spawn_registry.Records()){
        if(record.owner!=owner || record.state!=JStarsNarutoCloneSpawn::State::Ready || !Owned(record.actor))continue;
        for(size_t at:{size_t{0x10},size_t{0x14}}){
            const float value=Field<float>(record.source_node,at);
            if(std::isfinite(value)&&value>=0)Store(record.node,at,value);
        }
    }
}
inline void UpdateCombat(void* model);

inline void ObserveSummon(void* model, const void* context, const void* descriptor) {
    if (!Admit(model, context, descriptor)) {
        const int id = context ? Field<int>(context,8) : -1;
        if(ManualAction(descriptor) && static_cast<unsigned>(id)<ActorCount){
            const auto* node=model?Field<const void*>(model,0x10):nullptr;
            auto* control=CloneControl(node);
            const int owner=control?Field<int>(control,0x28):-1;
            if(static_cast<unsigned>(owner)<ActorCount && Primary(Fighter(owner)) &&
               Broken(Fighter(owner)) && Field<int>(control,0x34)==1){
                // The summon itself can spend the owner's final stamina before
                // admission. Retire this just-created helper as well as older
                // persistent clones; do not leave an untracked native attacker.
                const bool previous=std::exchange(forcing_retirement,true);
                reinterpret_cast<JStarsMotionProbe::Update>(retire_hook.Original())(control);
                forcing_retirement=previous;
                DespawnSmoke(id);
            }
        }
        if (static_cast<unsigned>(id)<ActorCount && !admission_reported[id]) {
            admission_reported[id]=true;
            const auto* fighter=Fighter(id);
            const auto* node=model?Field<const void*>(model,0x10):nullptr;
            const auto* components=node?Field<const void*>(node,0x18):nullptr;
            const auto count=node?Field<uint32_t>(node,0x20)>>1:0;
            const auto* control=components && count>16?Field<const void*>(components,16*sizeof(void*)):nullptr;
            std::fprintf(stderr,"JSTARS_NARUTO_CLONE admission_pending actor=%d ordinal=%d character=%d control=%zx active=%d owner=%d descriptor_flags=%x\n",
                id,fighter?Field<int>(fighter,0x30):-1,fighter?Field<int>(fighter,0x3c):-1,
                control?size_t(Field<uintptr_t>(control,0)-guest_base):0,
                control?Field<int>(control,0x34):-1,control?Field<int>(control,0x28):-1,
                descriptor?Field<unsigned>(descriptor,0x70):0);
        }
        return;
    }
    using JStarsMotionProbe::Field;
    const auto id = Field<uint32_t>(context, 8);
    const auto* actor = Field<const void*>(model, 0x10);
    if (!actor || id >= std::size(restart_by_actor) || Field<uint32_t>(actor, 8) != id ||
        Field<int32_t>(descriptor, 0) != 0 || Field<int32_t>(descriptor, 4) != 89 ||
        Field<int32_t>(descriptor, 0x20) != -1 || (Field<uint32_t>(descriptor, 0x70) & 2))
        return;
    restart_by_actor[id] = {model, actor, nullptr};
}

inline void RestartStoppedClone(void* model) {
    ReconcileSummon(model);
    using JStarsMotionProbe::Field;
    using Start = int (__attribute__((sysv_abi)) *)(void*, const void*);
    const auto* actor = Field<const void*>(model, 0x10);
    if (!actor) return;
    const auto id = Field<uint32_t>(actor, 8);
    if (id >= std::size(restart_by_actor)) return;
    if (id < ActorCount && owners[id].node == actor) {
        auto* primary = Fighter(int(id));
        if (Broken(primary)) {
            owners[id].summon = false;
            owners[id].pending=owners[id].extra_requested=false;
            for (int i = 0; i < int(ActorCount); ++i)
                if (clones[i].owner == int(id)) Despawn(i, "naruto_clone_owner_break");
        }else{
            SyncDetachedClocks(int(id));
            SpawnPendingClone(int(id));
        }
    }
    if (!Healthy(int(id))) return;
    TargetFlags(Fighter(int(id)),false);
    UpdateCombat(model);
    auto& restart = restart_by_actor[id];
    if (!restart.exit || restart.model != model || restart.actor != actor) return;
    const auto* runner = static_cast<const unsigned char*>(model) + 0x7c0;
    if (Field<uint32_t>(runner, 0xe0) != 255 || !(Field<uint8_t>(runner, 8) & 1)) return;
    const auto* exit = restart.exit;
    restart.exit = nullptr;
    if (AssistedCloneRecovery(Field<const void*>(runner, 0xd0)) != exit) return;

    // The native model starter consumes these scalar descriptor fields.
    // Replay only the observed local action on this existing model.
    alignas(16) int32_t descriptor[0xa0 / sizeof(int32_t)]{};
    descriptor[1] = 89;
    descriptor[0x20 / sizeof(int32_t)] = -1;
    const auto result = JStarsGuest::Cast<Start>(JStarsMotionProbe::model_action_hook.Original())(
        model, descriptor);
    if (result || SummonContext(model,307)) JStarsMotionProbe::ScheduleSecondClonePlacement(static_cast<int>(id));
    JStarsLatency::Record("naruto_clone_native_restart", id, 89, result);
}

inline void ObserveRecovery(const void* actor, const void* context) {
    using JStarsMotionProbe::Field;
    const auto id = Field<uint32_t>(context, 8);
    if (!actor || !Healthy(int(id)) || id >= std::size(recovery_by_actor) || Field<uint32_t>(actor, 8) != id)
        return;
    const auto* exit = AssistedCloneRecovery(context);
    recovery_by_actor[id] = exit
        ? RecoveryObservation{actor, exit} : RecoveryObservation{};
}

inline void __attribute__((sysv_abi)) Retire(void* component) {
    using JStarsMotionProbe::Field;
    using Original = void (__attribute__((sysv_abi)) *)(void*);
    const auto* actor = Field<const void*>(component, 0x10);
    if (!forcing_retirement && actor && Field<int32_t>(component, 0x34) == 1) {
        const auto id = Field<uint32_t>(actor, 8);
        if (Healthy(int(id)) && clones[id].control == component && id < std::size(recovery_by_actor)) {
            const auto& recovery = recovery_by_actor[id];
            auto& restart = restart_by_actor[id];
            // The same native context must still be at its verified terminal
            // record. Trace timestamps are optional and zero in ordinary play.
            const auto* context = restart.model ? Field<const void*>(restart.model, 0x890) : nullptr;
            if (restart.actor == actor && recovery.actor == actor && recovery.exit &&
                AssistedCloneRecovery(context) == recovery.exit) {
                JStarsLatency::Record("naruto_clone_retire_held", id, recovery.exit->action,
                                      recovery.exit->animation);
                restart.exit = recovery.exit;
            }
            return; // Live explicitly summoned clones survive native helper exits.
        }
    }
    JStarsGuest::Cast<Original>(retire_hook.Original())(component);
}
inline void __attribute__((sysv_abi)) AttackCommand(void* control,int action,int variant,float time) {
    const auto* node=Field<const void*>(control,0x10);
    const int id=node?Field<int>(node,8):-1;
    // The persistent actor keeps its own three-hit graph. Other helpers still
    // answer these owner-move commands normally, including Rasengan helpers.
    if(Healthy(id) && clones[id].control==control){
        auto& owner=owners[clones[id].owner];
        if(owner.pending && owner.summon && (pending_owner==clones[id].owner ||
           SummonContext(owner.model,346)))owner.extra_requested=true;
        return;
    }
    using Command=void(__attribute__((sysv_abi))*)(void*,int,int,float);
    JStarsGuest::Cast<Command>(attack_command_hook.Original())(control,action,variant,time);
}
inline void Prepare(uintptr_t base, size_t size) {
    if (!development_enabled || !persist_after_combo) return;
    guest_base = base;
    spawn_registry.Configure(base);
    JStarsNarutoCloneEffects::Prepare(base,size,&PersistentControl);
    JStarsMotionProbe::persistent_clone_hooks = true;
    JStarsMotionProbe::independent_clone_resources=maximum_per_owner>1;
    JStarsMotionProbe::before_model_start = &BeginStart;
    JStarsMotionProbe::clone_reaction_descriptor = &InheritReaction;
    JStarsMotionProbe::reject_clone_model_action = &RejectBorrowedAction;
    JStarsMotionProbe::after_model_start = &EndStart;
    JStarsMotionProbe::before_battle_destroy = &Reset;
    JStarsMotionProbe::after_battle_destroy = &ReleaseCloneResources;
    JStarsMotionProbe::persistent_clone = &Owned;
    JStarsMotionProbe::adjust_clone_reaction = &FinisherReaction;
    JStarsAuxiliary::damage = &Damage;
    JStarsMotionProbe::observe_model_action = &ObserveRecovery;
    JStarsMotionProbe::observe_model_start = &ObserveSummon;
    JStarsMotionProbe::after_model_tick = &RestartStoppedClone;
    auto patch = retire_hook.Prepare(base, size, 0x769f0,
        JStarsMods::Hex("554889e54156534889fb837b3400"), JStarsGuest::Address(&Retire));
    patch.owner = "replus:explicit-shadow-clone-retirement";
    auto& patches = JStarsMods::plan.patches;
    patches.insert(std::lower_bound(patches.begin(), patches.end(), patch.rva,
        [](const auto& existing, size_t rva) { return existing.rva < rva; }), std::move(patch));
    if (!JStarsAuxiliary::damage_routed) {
        auto damage = damage_hook.Prepare(base, size, 0x5dfa0,
            JStarsMods::Hex("554889e54156534889fb448b83ac000000"), JStarsGuest::Address(&StandaloneDamage));
        damage.owner = "replus:shadow-clone-health";
        patches.insert(std::lower_bound(patches.begin(), patches.end(), damage.rva,
            [](const auto& p, size_t rva) { return p.rva < rva; }), std::move(damage));
    }
    const auto add = [&](JStarsTraining::EntryHook& hook, size_t rva, const char* bytes, uintptr_t callback) {
        auto p = hook.Prepare(base, size, rva, JStarsMods::Hex(bytes), callback);
        p.owner = "replus:shadow-clone-combat-and-health-markers";
        patches.insert(std::lower_bound(patches.begin(), patches.end(), rva,
            [](const auto& item, size_t where) { return item.rva < where; }), std::move(p));
    };
    JStarsNarutoCloneAnimation::owner_resource_for=&AnimationOwnerResource;
    JStarsNarutoCloneAnimation::Prepare(base,add);
    add(targets_hook, 0x69380, "554889e54157415641554154534883ec58", JStarsGuest::Address(&Targets));
    add(proximity_hook, 0x4f660, "448b8f183b000041ffc931c04531c0", JStarsGuest::Address(&Proximity));
    add(body_hook, 0x54190, "554889e54157415641554154534883ec58", JStarsGuest::Address(&BodyUpdate));
    add(receiving_volume_hook,0x56f30,"554889e54157415641554154534883ec78",JStarsGuest::Address(&ReceivingVolume));
    if(JStarsTraining::Live::tag_cpu_events_hook.Original())
        JStarsTraining::Live::tag_cpu_events_override=reinterpret_cast<JStarsTraining::Live::TagAiUpdate>(&AiEvents);
    else add(ai_events_hook,0x9f60,"554889e54157415641554154534883ec58",JStarsGuest::Address(&AiEvents));
    add(ai_remove_hook,0xc720,"554889e54157415653504989fe31c0",JStarsGuest::Address(&AiRemove));
    add(next_hit_event_hook,0x9700,"488bbf180c000031c04885ff742d",JStarsGuest::Address(&NextHitEvent));
    add(attack_command_hook,0x77590,"554889e5415741565350c5fa1145e4",JStarsGuest::Address(&AttackCommand));
    add(helper_hit_effects_hook,0x773d0,"554889e54157415641554154534881ecb8000000",JStarsGuest::Address(&HelperHitEffects));
    add(helper_movement_hook,0x77040,"554889e5415741564154534881ecc0000000",JStarsGuest::Address(&HelperMovement));
    add(marker_init_hook, 0xbae20, "554889e54157415641554154534883ec18", JStarsGuest::Address(&MarkerInit));
    add(marker_draw_hook, 0xbb830, "554889e54157415641554154534883ec38", JStarsGuest::Address(&MarkerDraw));
    add(marker_destroy_hook, 0xbad60, "554889e54156534889fb488d051ff96f00", JStarsGuest::Address(&MarkerDestroy));
}

inline void TraceBorrowedCloneExit(const void* context, const void* selected) {
    using JStarsMotionProbe::Field;
    if (!JStarsMotionProbe::enabled || !context || !selected ||
        Field<uint64_t>(selected, 0) != 0x0001000200000000ULL)
        return;
    const auto* resource = Field<const void*>(context, 0x30);
    const auto* record = Field<const void*>(context, 0x50);
    if (!resource || !record || Field<uint32_t>(resource, 0x58) != 2)
        return;
    const auto* action = Field<const void*>(resource, 0x50);
    if (!action) return;
    const int id = Field<int>(action, 0);
    const int animation = Field<int16_t>(record, 0);
    if ((id == 29 && animation == 102) || (id == 37 && animation == 126) ||
        (id == 40 && animation == 135) || (id == 44 && animation == 147) ||
        (id == 45 && animation == 150) || (id == 131 && animation == 310))
        JStarsLatency::Record("naruto_clone_assisted_action_exit", Field<int>(context, 8),
                              id, animation);
}

inline const void* IdleBranch(const void* context, const void* selected) {
    using JStarsMotionProbe::Field;
    if (!context || !selected) return selected;
    const auto* resource = Field<const void*>(context, 0x30);
    if (!resource || Field<uint32_t>(resource, 0x18) != 28 * 2 ||
        Field<uint32_t>(resource, 0x28) != 59 * 2 ||
        Field<uint32_t>(resource, 0x68) != 26 * 2)
        return selected;
    const auto* groups = Field<const unsigned char*>(resource, 0x10);
    const auto* branches = Field<const unsigned char*>(resource, 0x20);
    const auto* records = Field<const unsigned char*>(resource, 0x60);
    if (!groups || !branches || !records) return selected;
    const auto* header=Field<const void*>(resource,0x50);
    if(!header || Field<int>(header,0)!=89)return selected;
    const auto* idle = branches + 50 * 8;
    if (Field<uint64_t>(idle, 0) != 0x00010037ffff0003ULL ||
        Field<uint64_t>(groups + 3 * 8, 0) != 0x0005000a00020002ULL ||
        Field<int16_t>(records + 20 * 0x3c, 0) != 307)
        return selected;

    // Only the explicitly owned summon uses this test policy. Keep native
    // summon, locomotion, hit reactions and disappearance; redirect its own
    // combo entrances/continuations to the existing standard-idle branch.
    if(passive_test && Healthy(Field<int>(context,8))) {
        const auto target=Field<uint8_t>(selected,0);
        if((target>=4 && target<=10) || target==24)return idle;
    }
    const int actor=Field<int>(context,8);
    if(Healthy(actor)){
        auto& clone=clones[actor];
        const bool cooling=clone.combat.CurrentPhase()==JStarsNarutoCloneCombat::Phase::Cooldown || clone.retreat;
        const auto target=Field<uint8_t>(selected,0);
        // Keep cmd-20 owner locomotion (groups 1/2/3/18). Exclude attacks,
        // mode-7 homing runs and the locked-target approach family while idle
        // on cooldown. Redirect only a native-selected edge, not the frame clock.
        if(cooling && ((target>=4 && target<=10) || (target>=13 && target<=15) ||
                       target==19 || target==20 || (target>=24 && target<=27))){
            using Input=void*(__attribute__((sysv_abi))*)(int);
            using Held=int(__attribute__((sysv_abi))*)(void*,int);
            auto* input=JStarsGuest::Cast<Input>(guest_base+0x3b7d0)(clone.owner);
            const auto table=input?Field<uintptr_t>(input,0):0;
            const auto held=table?Field<uintptr_t>(reinterpret_cast<const void*>(table),0x30):0;
            const bool owner_moving=held && JStarsGuest::Cast<Held>(held)(input,20);
            const auto* current=Field<const void*>(context,0x38);
            if(current==groups+1*8){
                using End=int(__attribute__((sysv_abi))*)(void*,const void*,int,const void*);
                const bool ended=JStarsGuest::Cast<End>(guest_base+0x260b0)(nullptr,context,0,nullptr);
                return ended?branches+3*8:nullptr;
            }
            if(current==groups+2*8)return owner_moving?nullptr:branches+5*8;
            // Locked-target branch priority must not consume the independent
            // cmd-20 owner movement edge. At rest, leave the idle loop running.
            return owner_moving?branches+11*8:(current==groups+3*8?nullptr:idle);
        }
    }

    // Each of these attack records has a single native exit to group 0.
    // Reuse the existing idle branch only after that exit was selected.
    struct AttackExit {
        int group, record, branch;
        int16_t animation;
        uint64_t expected_branch;
    };
    constexpr AttackExit exits[] = {
        {9, 8, 20, 89, 0x0001001200000000ULL},
        {10, 9, 21, 90, 0x0001001300000000ULL},
        {24, 22, 52, 86, 0x0001003900000000ULL},
    };
    const auto* current_group = Field<const void*>(context, 0x38);
    const auto* current_record = Field<const void*>(context, 0x50);
    for (const auto& exit : exits) {
        if (selected == branches + exit.branch * 8 &&
            current_group == groups + exit.group * 8 &&
            current_record == records + exit.record * 0x3c &&
            Field<int16_t>(current_record, 0) == exit.animation &&
            Field<uint64_t>(selected, 0) == exit.expected_branch)
        {
            auto& clone=clones[Field<int>(context,8)];
            if(exit.group==9){
                clone.combat.ObserveNativeComboStarted(clone.generation);
                clone.combo_finished=true;
            }
            return idle;
        }
    }
    return selected;
}
inline const void* KeepAfterCombo(const void* context, const void* selected) {
    return context && Healthy(Field<int>(context, 8)) ? IdleBranch(context, selected) : selected;
}

inline uint32_t RetreatDirection(const void* context) {
    if(!context || Field<uintptr_t>(context,0)!=guest_base+0x7aef10)return 0;
    const int id=Field<int>(context,8);
    const auto* resource=Field<const void*>(context,0x30);
    const auto* action=resource?Field<const void*>(resource,0x50):nullptr;
    return action && Field<int>(action,0)==16 && Healthy(id) && clones[id].retreat?2u:0u;
}
inline bool StartCombatAction(int id,int action) {
    if(!Healthy(id))return false;
    auto& clone=clones[id];
    alignas(16) std::array<unsigned char,0xa0> descriptor{};
    Store(descriptor.data(),4,action);Store(descriptor.data(),0x10,1);
    Store(descriptor.data(),0x20,action==16?clone.owner:-1);
    if(action==16)Store(descriptor.data(),0x70,2u);
    const bool previous=std::exchange(requesting_clone_action,true);
    JStarsMotionProbe::StartModelAction(clone.model,descriptor.data());
    requesting_clone_action=previous;
    // The native return is immediate-vs-blend, not a success boolean.
    return ModelAction(clone.model)==action;
}
inline void UpdateCombat(void* model) {
    using namespace JStarsNarutoCloneCombat;
    const auto* node=model?Field<const void*>(model,0x10):nullptr;
    const int id=node?Field<int>(node,8):-1;
    if(!Healthy(id) || clones[id].model!=model)return;
    auto& clone=clones[id];
    const int action=ModelAction(model);
    NativeState state=NativeState::Recovery;
    if(ReactionAction(action) && action!=0)state=NativeState::Hitstun;
    else if(action==16 && clone.retreat)state=NativeState::Retreat;
    else if(action==0)state=NativeState::Neutral;
    else if(action==89){
        state=NativeState::Neutral;
        const auto* context=Field<const void*>(model,0x890);
        const auto* resource=Field<const void*>(context,0x30);
        const auto* groups=resource?Field<const unsigned char*>(resource,0x10):nullptr;
        const auto* current=Field<const void*>(context,0x38);
        if(groups)for(unsigned group=4;group<=10;++group)if(current==groups+group*8){
            state=NativeState::Attack;
            clone.combat.ObserveNativeComboStarted(clone.generation);break;
        }
    }
    // Native 8a640 supplies the same actor scale to the model runner. Its
    // +0xc gate is hitstop/pause, and +0x10 is the in-game time multiplier.
    const float scale=Field<int>(node,0xc)==0?Field<float>(node,0x10):0.f;
    const bool advanced=std::isfinite(scale) && scale>0.f;
    JStarsNarutoCloneCombat::Input input;input.native=state;input.simulation_advanced=advanced;
    input.authored_units=advanced?double(scale)*30./double(JStarsRate::mode):0.;
    input.combo_finished=clone.combo_finished;
    const auto decision=clone.combat.Tick(clone.generation,input);
    if(!advanced)return;
    clone.combo_finished=false;
    if(decision.request_backstep)clone.retreat=true;
    const auto* runner=static_cast<const unsigned char*>(model)+0x7c0;
    const bool retreat_finished=action==16 && clone.retreat_started &&
        Field<uint32_t>(runner,0xe0)==255 && (Field<uint8_t>(runner,8)&1);
    if(action==0 || retreat_finished){
        if(clone.retreat_started){clone.retreat=false;clone.retreat_started=false;}
        StartCombatAction(id,89);
    }else if(action==89 && state==NativeState::Neutral && clone.retreat && !clone.retreat_started){
        clone.retreat_started=StartCombatAction(id,16);
        if(clone.retreat_started)JStarsLatency::Record("naruto_clone_combo_retreat",id,clone.owner,150);
    }
}
}
