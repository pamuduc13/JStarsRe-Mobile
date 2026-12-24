// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_effort_action.hpp"
#include "replus_toguro.hpp"
#include "replus_voltage.hpp"
#include "yusuke_recovery_data.hpp"

namespace JStarsYusukeRecovery {
inline const void* (*previous_resource)(void*,const void*){};
inline constexpr int Character=10, Recovery=64, UltimateForm=1;
inline constexpr uint8_t TransformPending=0x02, UltimateBlocked=0x04;
inline constexpr uintptr_t ActionVtable=0x7af3d0, FormVtable=0x7b1920;
inline constexpr size_t ActiveForm=0x3f0;
inline constexpr std::array actions{0,10,64,65};
inline std::array<std::vector<unsigned char>,actions.size()> graphs;
inline std::array<std::once_flag,actions.size()> built_graphs;
inline JStarsTraining::EntryHook transform_hook, expiry_hook, ultimate_ready_hook, appearance_hook;
inline JStarsTraining::EntryHook cinematic_preload_hook;
inline uintptr_t image{};
using Lookup=const void* (__attribute__((sysv_abi)) *)(int);
using Query=int (__attribute__((sysv_abi)) *)(int);
using Phase=void (__attribute__((sysv_abi)) *)(void*,int);
using BindAppearance=void (__attribute__((sysv_abi)) *)(void*,int);
using JStarsBurstTypes::Write;

struct EntryHealth {
    const void* fighter{};
    uint64_t round{};
    int health{}, recoverable{};
    bool ultimate_was_blocked{};
};
inline std::array<EntryHealth,JStarsBurstTypes::ActorSlots> entry_health;

struct RetainedVisual {
    std::atomic<void*> appearance{};
    std::atomic<const void*> model{};
    std::atomic<uint64_t> round{};
};
inline std::array<RetainedVisual,JStarsBurstTypes::ActorSlots> retained_visuals;
inline std::atomic<uint32_t> retained_actors{};
inline thread_local void* keep_visual_for{};

template<class T> inline auto Native(size_t rva) {return JStarsGuest::Cast<T>(image+rva);}

inline uint64_t Round() {
    return JStarsBurstTypes::round_generation.load(std::memory_order_acquire);
}
inline void* RetainedAppearance(int id) {
    if(static_cast<unsigned>(id)>=retained_visuals.size() ||
       !(retained_actors.load(std::memory_order_acquire)&(uint32_t{1}<<id)))return nullptr;
    const auto& visual=retained_visuals[id];
    return visual.round.load(std::memory_order_acquire)==Round() ?
        visual.appearance.load(std::memory_order_acquire) : nullptr;
}
inline bool RetainsAwakenedAppearance(int id) {
    return RetainedAppearance(id)!=nullptr;
}
inline bool RetainsExternalAppearance(const void* appearance) {
    if(!appearance)return false;
    auto actors=retained_actors.load(std::memory_order_acquire);
    while(actors) {
        if(RetainedAppearance(std::countr_zero(actors))==appearance)return true;
        actors&=actors-1;
    }
    return false;
}
inline bool RetainsAwakenedModel(const void* model) {
    if(!model)return false;
    const auto round=Round();
    auto actors=retained_actors.load(std::memory_order_acquire);
    while(actors) {
        const auto id=std::countr_zero(actors);
        const auto& visual=retained_visuals[id];
        if(visual.round.load(std::memory_order_acquire)==round &&
           visual.model.load(std::memory_order_acquire)==model &&
           (retained_actors.load(std::memory_order_acquire)&(uint32_t{1}<<id)) && Round()==round)
            return true;
        actors&=actors-1;
    }
    return false;
}
inline void ClearRetained(int id) {
    const auto mask=~(uint32_t{1}<<id);
    retained_actors.fetch_and(mask,std::memory_order_acq_rel);
    auto& visual=retained_visuals[id];
    visual.appearance.store(nullptr,std::memory_order_release);
    visual.model.store(nullptr,std::memory_order_release);
}
inline void ResetRetained() {
    retained_actors.store(0,std::memory_order_release);
}
inline void* Fighter(int id) {
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
    return Read<int>(fighter,0x3c)==Character ? const_cast<void*>(fighter) : nullptr;
}
inline bool LiveFighter(const void* fighter) {
    return Read<int>(fighter,0xac)>0 && !(Read<uint8_t>(fighter,0x80)&0x20);
}
inline bool ActiveFor(int id) {
    const auto* gauge=JStarsBurstTypes::Voltage();
    if(!gauge)return false;
    using Active=int (__attribute__((sysv_abi)) *)(const void*,int);
    const int team=Native<Query>(0x3ff80)(id);
    return static_cast<unsigned>(team)<2 && Native<Active>(0x8f380)(gauge,team);
}
inline bool Awakened(int id) {
    return Native<Lookup>(0x3cd90)(id) && Native<Query>(0x3ce50)(id)==UltimateForm;
}
inline void RestoreHealth(void* fighter,const EntryHealth& entry) {
    const int maximum=Read<int>(fighter,0xb4);
    if(maximum<=0 || entry.health<=0)return;
    Write(fighter,0xac,std::min(entry.health,maximum));
    Write(fighter,0xb0,std::clamp(entry.recoverable,std::min(entry.health,maximum),maximum));
}

inline void __attribute__((sysv_abi)) Transform(void* actor,int phase) {
    const auto original=JStarsGuest::Cast<Phase>(transform_hook.Original());
    if(phase!=12 || Read<uintptr_t>(actor,0)!=image+ActionVtable)return original(actor,phase);
    const int id=Read<int>(actor,8);
    auto* fighter=Fighter(id);
    const auto flags=Read<uint8_t>(fighter,0x82);
    if(!LiveFighter(fighter) || !(flags&TransformPending) || !ActiveFor(id))
        return original(actor,phase);
    auto& entry=entry_health[id];
    entry={fighter,Round(),Read<int>(fighter,0xac),Read<int>(fighter,0xb0),bool(flags&UltimateBlocked)};
    // Native finalization updates the form, flags and stamina. Its health
    // ratio is zero for Yusuke, so retain the HP present before finalization.
    original(actor,phase);
    RestoreHealth(fighter,entry);
}

inline void __attribute__((sysv_abi)) InstallAppearance(void* appearance,int requested) {
    if(requested==0 && appearance && appearance==keep_visual_for) {
        // The native form getter reads this field. The remainder of the
        // appearance setter selects and binds the visual resources.
        Write(appearance,ActiveForm,0);
        return;
    }
    JStarsGuest::Cast<BindAppearance>(appearance_hook.Original())(appearance,requested);
}

inline void ChangeForm(void* form,int requested,int mode,JStarsToguro::FormSetter original) {
    // The native form setter accepts -1 as a no-op. Movement and other
    // actions can request no form change while the depowered model is live.
    if(requested==-1 || Read<uintptr_t>(form,0)!=image+FormVtable)
        return original(form,requested,mode);
    using Entity=int (__attribute__((sysv_abi)) *)(const void*);
    const int id=Native<Entity>(0x8a3a0)(form);
    if(static_cast<unsigned>(id)>=entry_health.size())return original(form,requested,mode);
    auto* fighter=Fighter(id);
    if(!fighter)return original(form,requested,mode);
    if(requested!=0) {
        ClearRetained(id);
        return original(form,requested,mode);
    }
    auto& entry=entry_health[id];
    const auto round=Round();
    if(ActiveFor(id))return original(form,requested,mode);
    auto* appearance=Read<void*>(form,0x28);
    const bool keep=LiveFighter(fighter) && appearance &&
        appearance==Native<Lookup>(0x3cd90)(id) && Read<int>(appearance,ActiveForm)==UltimateForm;
    auto* previous=std::exchange(keep_visual_for,keep?appearance:nullptr);
    original(form,requested,mode);
    keep_visual_for=previous;
    if(Round()!=round || Fighter(id)!=fighter || Awakened(id))return;

    if(keep && LiveFighter(fighter)) {
        auto& visual=retained_visuals[id];
        visual.model.store(Native<Lookup>(0x3cf10)(id),std::memory_order_release);
        visual.appearance.store(appearance,std::memory_order_release);
        visual.round.store(round,std::memory_order_release);
        retained_actors.fetch_or(uint32_t{1}<<id,std::memory_order_release);
    }
    if(entry.fighter==fighter && entry.round==round) {
        if(LiveFighter(fighter))RestoreHealth(fighter,entry);
        if(!entry.ultimate_was_blocked)
            Write(fighter,0x82,uint8_t(Read<uint8_t>(fighter,0x82)&~UltimateBlocked));
        entry={};
    }
}

inline void __attribute__((sysv_abi)) LoadBurstModels(void* cinema) {
    using LoadModels=void (__attribute__((sysv_abi)) *)(void*);
    const auto original=JStarsGuest::Cast<LoadModels>(cinematic_preload_hook.Original());
    if(!retained_actors.load(std::memory_order_acquire))return original(cinema);

    using Manager=void* (__attribute__((sysv_abi)) *)();
    using Release=void (__attribute__((sysv_abi)) *)(void*,int);
    using Request=void (__attribute__((sysv_abi)) *)(void*,int,const void*,int);
    auto* manager=Native<Manager>(0x3c710)();
    // The native preloader resolves the two cinematic actors and requests one
    // external asset pack per slot. Its unconditional unload invalidates the
    // retained model before an identical request can complete.
    for(int slot:{0,1}) {
        const int seat=Read<int>(cinema,0x30+sizeof(int)*slot);
        const auto* component=Native<Lookup>(0x3b920)(seat);
        if(!component)continue;
        using ComponentData=const void* (__attribute__((sysv_abi)) *)(const void*);
        const auto table=Read<const void*>(component,0);
        const auto* data=Read<ComponentData>(table,0x28)(component);
        const int asset=Read<int>(data,0x14);
        const auto* next_appearance=Read<const void*>(data,0x28);
        const auto* next_owner=Read<const void*>(next_appearance,0x10);
        const auto* pack=Read<const void*>(manager,0x68+sizeof(void*)*slot);
        const size_t record=0x28*slot;
        const bool same_pack=Read<int>(manager,record+0x18)==asset &&
            Read<int>(manager,record+0x20)==0 && Read<int>(manager,record+0x2c)==3 &&
            Read<int>(pack,4)!=0 && Read<const void*>(pack,0x138)==next_owner;
        bool keep=false;
        auto actors=retained_actors.load(std::memory_order_acquire);
        while(pack && actors) {
            const int id=std::countr_zero(actors);
            actors&=actors-1;
            auto* appearance=RetainedAppearance(id);
            if(!appearance || appearance!=Native<Lookup>(0x3cd90)(id))continue;
            const auto* owner=Read<const void*>(appearance,0x10);
            if(!owner || Read<const void*>(owner,0xd8)!=pack ||
               Read<int>(appearance,ActiveForm)!=0 || Read<int>(appearance,0x3f4)<100)
                continue;
            if(appearance==next_appearance && same_pack) {
                keep=true;
            } else {
                // The incoming cinematic really needs this shared slot. The
                // actor must have a valid base model before native teardown.
                JStarsGuest::Cast<BindAppearance>(appearance_hook.Original())(appearance,0);
                ClearRetained(id);
            }
        }
        if(!keep)Native<Release>(0xd31d0)(manager,slot);
        Native<Request>(0xd30c0)(manager,asset,next_owner,slot);
    }
}

inline void __attribute__((sysv_abi)) ActorPhase(void* actor,int phase) {
    // The stock Yusuke override first runs this shared update, then
    // separately forces action 130 when Victory Burst runs out.
    Native<Phase>(0x2d580)(actor,phase);
    if(phase!=10 || Read<uintptr_t>(actor,0)!=image+ActionVtable)return;
    const int id=Read<int>(actor,8);
    const auto* fighter=Fighter(id);
    if(!fighter)return;
    auto* appearance=RetainedAppearance(id);
    if(!appearance) {
        // The stock form timer also waits for an action-event latch. It can
        // remain unset after a cancelled pose, so check the gauge directly.
        if(LiveFighter(fighter) && Awakened(id) && !ActiveFor(id)) {
            const auto* form=JStarsMotionProbe::LandingComponent(id,18,FormVtable);
            const auto* owner=Read<const void*>(form,0x28);
            if(owner && owner==Native<Lookup>(0x3cd90)(id))
                Native<JStarsToguro::FormSetter>(0x63030)(const_cast<void*>(form),0,0);
        }
        return;
    }
    if(appearance!=Native<Lookup>(0x3cd90)(id) || Read<int>(appearance,ActiveForm)!=0) {
        ClearRetained(id);
        return;
    }
    if(Read<uint8_t>(fighter,0x80)&0x20) {
        ClearRetained(id);
        // The gameplay reset and form-change event already ran at expiry.
        // Rebind the now-depowered actor's base visual on a real KO.
        JStarsGuest::Cast<BindAppearance>(appearance_hook.Original())(appearance,0);
        return;
    }
    // Resolve through the owned appearance on the simulation thread. Native
    // model work can change its drawable without changing the actor's form.
    const auto* model=Read<int>(appearance,0x3f4)>=100 ? Native<Lookup>(0x3cf10)(id) : nullptr;
    auto& published=retained_visuals[id].model;
    if(published.load(std::memory_order_relaxed)!=model)
        published.store(model,std::memory_order_release);
}

inline void __attribute__((sysv_abi)) Expiry(void* actor,int phase) {
    if(phase==12 && Read<uintptr_t>(actor,0)==image+ActionVtable && Read<int>(actor,0xb0)==1) {
        const int id=Read<int>(actor,8);
        if(Fighter(id) && !ActiveFor(id)) {
            // Stock reversion is driven by the form component. Omit only
            // the expiry event's deliberate lethal damage and score award.
            Native<Phase>(0x30870)(actor,phase);
            return;
        }
    }
    JStarsGuest::Cast<Phase>(expiry_hook.Original())(actor,phase);
}

inline int __attribute__((sysv_abi)) UltimateReady(void* fighter) {
    using Ready=int (__attribute__((sysv_abi)) *)(void*);
    const auto original=JStarsGuest::Cast<Ready>(ultimate_ready_hook.Original());
    const auto flags=Read<uint8_t>(fighter,0x82);
    const int id=JStarsBurstTypes::FighterId(fighter);
    if(!(flags&UltimateBlocked) || Read<int>(fighter,0x3c)!=Character || Fighter(id)!=fighter ||
       !ActiveFor(id) || !Awakened(id))return original(fighter);
    const auto& entry=entry_health[id];
    if(entry.fighter!=fighter || entry.round!=Round() || entry.ultimate_was_blocked)
        return original(fighter);
    Write(fighter,0x82,uint8_t(flags&~UltimateBlocked));
    const int ready=original(fighter);
    Write(fighter,0x82,uint8_t(Read<uint8_t>(fighter,0x82)|UltimateBlocked));
    return ready;
}

inline const void* Resource(void* runner,const void* stock) {
    const auto* inherited=previous_resource?previous_resource(runner,stock):stock;
    if(inherited!=stock || !stock || !runner)return inherited;
    using JStarsMotionProbe::Field;
    const auto groups=Field<uint32_t>(stock,4);
    if(Field<uint32_t>(stock,0)!=0x4f41464c || (groups!=3 && groups!=6 && groups!=8 && groups!=11))
        return inherited;
    // This callback belongs to the embedded action runner, not an effect model.
    if(reinterpret_cast<uintptr_t>(runner)<0x7c0)return inherited;
    const auto* model=reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(runner)-0x7c0);
    const auto base=JStarsMotionProbe::guest_base;
    uintptr_t vtable{};SIZE_T got{};
    if(!ReadProcessMemory(GetCurrentProcess(),model,&vtable,sizeof(vtable),&got) ||
       got!=sizeof(vtable) || vtable!=base+0x7b1340)return inherited;
    using Entity=int(__attribute__((sysv_abi))*)(const void*);
    const int id=JStarsGuest::Cast<Entity>(base+0x8a3a0)(model);
    if(id<0 || id>=JStarsMotionProbe::battle_entity_slots)return inherited;
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
    if(!fighter || Field<int>(fighter,0x3c)!=Character)return inherited;
    for(size_t index=0;index<actions.size();++index){
        const int action=actions[index];
        const void* owner=nullptr;
        const auto asset=JStarsEffortAction::StockAsset(id,action,&owner);
        if(owner!=runner || asset.data()!=stock)continue;
        auto& graph=graphs[index];
        std::call_once(built_graphs[index],[&]{
            graph=action>=Recovery?Correct(Character,action,asset):AllowAwakenedUltimate(action,asset);
        });
        if(!graph.empty())return graph.data();
    }
    return inherited;
}
inline void Prepare(uintptr_t base,size_t size){
    if(!JStarsMotionProbe::fast_r2_animations)return;
    image=base;
    previous_resource=JStarsMotionProbe::replace_action_resource;
    JStarsMotionProbe::replace_action_resource=&Resource;
    JStarsToguro::around_form_change=&ChangeForm;
    JStarsVoltage::retained_appearance=&RetainsExternalAppearance;
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&ResetRetained),"Yusuke visual reset registration");
    const auto add=[&](JStarsTraining::EntryHook& hook,size_t rva,const char* bytes,uintptr_t callback) {
        auto patch=hook.Prepare(base,size,rva,JStarsMods::Hex(bytes),callback);
        patch.owner="replus:yusuke-victory-burst-awakening";
        JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(transform_hook,0x28c10,"554889e54157415641545389f34989fc",JStarsGuest::Address(&Transform));
    add(expiry_hook,0x28b70,"554889e541574156535089f34989ff",JStarsGuest::Address(&Expiry));
    add(ultimate_ready_hook,0x5dd10,"554889e54156534889fb488b03be12000000",JStarsGuest::Address(&UltimateReady));
    add(appearance_hook,0x123d0,"554889e54157415641554154534883ec18",JStarsGuest::Address(&InstallAppearance));
    add(cinematic_preload_hook,0x8ded0,"554889e54157415653508b5f30448b7734",JStarsGuest::Address(&LoadBurstModels));
    auto phase=JStarsMods::Hex("ff25000000000000000000000000909090");
    const auto callback=JStarsGuest::Address(&ActorPhase);
    std::memcpy(phase.data()+6,&callback,sizeof(callback));
    JStarsMods::plan.patches.push_back({"replus:yusuke-no-expiry-fall",0x28af0,
        JStarsMods::Hex("554889e541565389f34989fee87f4a0000"),std::move(phase)});
}
}
