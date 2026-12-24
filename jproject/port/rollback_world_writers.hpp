// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "rollback_action_lifetime.hpp"
#include "rollback_clock_hooks.hpp"
#include "rollback_effect_pool_state.hpp"
#include "rollback_particle_lifetime.hpp"
#include "rollback_projectile_flight_state.hpp"
#include "rollback_projectile_pool.hpp"
#include "rollback_worker_hooks.hpp"
#include <utility>

namespace JStarsRollback::WorldWriters {

namespace Code=JStarsRollbackWorkerHooks::Detail;
using JStarsMods::Hex;
inline ProjectilePoolEpisodes projectile_episodes;
inline ActionContextEpisodes action_episodes;
inline ProjectileEffectEpisodes effect_episodes;
inline EffectPoolLifetime effect_pools;
inline JStarsRollbackParticle::Lifetime particle_episodes;
inline uintptr_t action_image{};
inline uintptr_t effect_image{};

// Each original routine runs with the shared side held through all indirect
// calls and writes. These private hooks cover the audited writer families.
// Independent flight, stage-geometry and FX owners still need their fences.
template<size_t Address,class Result,class... Args>
struct Guard {
    using Function=Result (__attribute__((sysv_abi)) *)(Args...);
    inline static Function original{};
    static Result __attribute__((sysv_abi)) Run(Args... args){
        ActivityGate::NativeCall access(world_access);
        return original(args...);
    }
    static void Add(JStarsMods::Patch patch,Code::Bridge bridge){
        JStarsMods::Require(!original,"private world writer already installed");
        JStarsMods::plan.patches.push_back(std::move(patch));
        original=JStarsGuest::Cast<Function>(bridge.release());
    }
    static void Prepare(uintptr_t base,size_t size,const char* prefix,const char* owner,Function callback=&Run){
        auto [patch,bridge]=Code::PrepareSubmit(base,size,Address,prefix,Hex(prefix).size(),
                                                reinterpret_cast<uintptr_t>(callback),owner);
        Add(std::move(patch),std::move(bridge));
    }
    static void PrepareRelocated(uintptr_t base,size_t size,const char* prefix,const char* owner,Bytes bridge,
                                 Function callback=&Run){
        auto before=Hex(prefix);
        Code::RequireCode(base,size,Address,before);
        Bytes after(before.size(),0x90);
        Code::WriteJump(after.data(),uintptr_t(callback));
        Add({owner,Address,std::move(before),std::move(after)},Code::SealCode(bridge));
    }
};

using ConfigureGuard=Guard<0x82520,void,void*,void*,int>;
using CreateProjectilePool=Guard<0x83640,void*,void*,const void*>;

inline void __attribute__((sysv_abi)) ConfigurePool(void* owner,void* prototype,int count){
    ActivityGate::NativeCall access(world_access);
    const auto identity=reinterpret_cast<uintptr_t>(owner);
    projectile_episodes.Retire(identity);
    ConfigureGuard::original(owner,prototype,count);
    if(count<1||unsigned(count)>ProjectilePoolDomain::MaxSlots)return;
    using Code::CopyField;
    const auto pool=CopyField<uintptr_t>(owner,0x10), table=CopyField<uintptr_t>(owner,0x18);
    if(!pool||!table||CopyField<uint32_t>(owner,0x20)!=2u*count+1)return;
    auto* allocation=reinterpret_cast<void*>(pool);
    const auto nodes=CopyField<uintptr_t>(allocation,0x40);
    if(CopyField<uint32_t>(allocation,0x38)!=unsigned(count))return;
    projectile_episodes.Publish({identity,pool,table,nodes,static_cast<uint32_t>(count)});
}

inline void* __attribute__((sysv_abi)) ConstructProjectilePool(void* factory,const void* descriptor){
    ActivityGate::NativeCall access(world_access);
    auto* owner=CreateProjectilePool::original(factory,descriptor);
    if(owner&&descriptor){
        // The native factory reads capacity at descriptor + 0x20.
        // The 32 preceding bytes hold the prototype name used by its lookup.
        std::array<uint8_t,32> name{};
        std::memcpy(name.data(),descriptor,name.size());
        projectile_episodes.Identify(uintptr_t(owner),name);
    }
    return owner;
}

template<size_t Address>
inline void __attribute__((sysv_abi)) RetirePool(void* owner){
    ActivityGate::NativeCall access(world_access);
    projectile_episodes.Retire(reinterpret_cast<uintptr_t>(owner));
    Guard<Address,void,void*>::original(owner);
}

inline void Jump(Bytes& code,uintptr_t target){
    auto at=code.size();
    code.resize(at+Code::JumpSize);
    Code::WriteJump(code.data()+at,target);
}

template<size_t Address>
inline void PrepareDestructor(uintptr_t base,size_t size,const char* prefix){
    const auto original=Hex(prefix);
    Bytes bridge(original.begin(),original.begin()+13);
    bridge.insert(bridge.end(),{0x48,0xb8});
    const auto position=bridge.size();
    const auto vtable=base+0x7b2dd0;
    bridge.resize(position+sizeof(vtable));
    std::memcpy(bridge.data()+position,&vtable,sizeof(vtable));
    Jump(bridge,base+Address+original.size());
    Guard<Address,void,void*>::PrepareRelocated(base,size,prefix,"rollback:projectile-pool-retire",std::move(bridge),
                                               &RetirePool<Address>);
}

inline void PrepareProjectileFactory(uintptr_t base,size_t size){
    CreateProjectilePool::Prepare(base,size,"554889e5415741564154534889f34989fe",
        "rollback:projectile-pool-family",&ConstructProjectilePool);
}

inline void PrepareProjectile(uintptr_t base,size_t size,bool install_child=true){
    constexpr auto reset="554889e553504c8b57104d85d20f84c7000000";
    const auto original=Hex(reset);
    Bytes bridge(original.begin(),original.begin()+13);
    bridge.insert(bridge.end(),{0x74,Code::JumpSize});
    Jump(bridge,base+0x82700+original.size());
    Jump(bridge,base+0x827da);
    Guard<0x82700,void,void*>::PrepareRelocated(base,size,reset,"rollback:projectile-pool-reset",std::move(bridge));
    PrepareDestructor<0x82480>(base,size,"554889e54157415653504989fe488d053c097300");
    PrepareDestructor<0x823e0>(base,size,"554889e54157415653504989fe488d05dc097300");
    Guard<0x7e660,void,void*>::Prepare(base,size,"554889e553504889fb8b7b14c5f857c0","rollback:projectile-return");
    ConfigureGuard::Prepare(base,size,"554889e54157415641554154534883ec18","rollback:projectile-pool-configure",&ConfigurePool);
    Guard<0x827f0,void,void*,int>::Prepare(base,size,"554889e541574156415541545350","rollback:projectile-pool-tick");
    Guard<0x82900,void,void*>::Prepare(base,size,"554889e541574156415541545350","rollback:projectile-pool-collision");
    Guard<0x829c0,void,void*,const void*,int>::Prepare(base,size,"554889e54157415653504189d74889f3","rollback:projectile-pool-dispatch");
    if(install_child)
        Guard<0x82aa0,void,void*,const void*,const void*>::Prepare(base,size,"554889e54157415641554154534881ec48010000","rollback:projectile-pool-child");
    Guard<0x82c60,void*,void*,const void*,const void*,int>::Prepare(base,size,"554889e541574156415541545350","rollback:projectile-pool-attach");
    Guard<0x82f00,void*,void*,int,const void*,const void*,int,int>::Prepare(base,size,"554889e541574156415541545350","rollback:projectile-pool-spawn");
    Guard<0x83150,void,void*,const void*>::Prepare(base,size,"554889e54156534989f6488b4710","rollback:projectile-pool-contact");
    Guard<0x831a0,void,void*>::Prepare(base,size,"554889e55350488b4710488b5808","rollback:projectile-pool-cleanup");
    Guard<0x831e0,void,void*,const void*>::Prepare(base,size,"554889e54156534989f641837e0c00","rollback:projectile-pool-event");
    Guard<0x83230,void,void*,int>::Prepare(base,size,"554889e54156534189f6488b4710","rollback:projectile-pool-target");
}

using EffectBind=Guard<0x244db0,void,int,const void*,void*>;
using EffectPoolConstruct=Guard<0x249780,uintptr_t,void*>;

inline void __attribute__((sysv_abi)) BindProjectileEffect(int index,const void* callback,void* body){
    ActivityGate::NativeCall access(world_access);
    using Code::CopyField;
    const auto* root=*reinterpret_cast<void***>(effect_image+0x7f2008);
    auto* pool=root?static_cast<uint8_t*>(*root):nullptr;
    auto* effect=pool&&index>=0&&index<128?pool+size_t(index)*ProjectileFlightDomain::EffectBytes:nullptr;
    if(effect)effect_episodes.RetireEffect(uintptr_t(effect));
    EffectBind::original(index,callback,body);
    if(!effect||!body||uintptr_t(callback)!=effect_image+0x7e970||
       CopyField<uintptr_t>(body,0)!=effect_image+0x7b2d10||CopyField<int>(body,0x14)!=index||
       CopyField<uintptr_t>(effect,0)!=effect_image+0x7cfb40||CopyField<int>(effect,0xd8)!=index||
       CopyField<uint32_t>(effect,0x388)!=1)return;
    const auto definition=CopyField<uintptr_t>(body,0x38);
    std::array<uint8_t,ProjectileFlightDomain::DefinitionBytes> authored{};
    const bool readable=JStarsRollbackClockHooks::Detail::Fetch(definition,0,authored);
    effect_episodes.Publish(uintptr_t(pool),uintptr_t(effect),uintptr_t(body),
        readable?definition:0,readable?Checksum(authored):0);
}

template<size_t Address>
inline uintptr_t __attribute__((sysv_abi)) ResetEffectPool(void* pool){
    ActivityGate::NativeCall access(world_access);
    const auto address=uintptr_t(pool);
    const bool was_published=effect_pools.Retire(address);
    effect_episodes.RetirePool(address);
    const auto result=Guard<Address,uintptr_t,void*>::original(pool);
    if constexpr(Address==0x249c80)
        if(was_published)effect_pools.Publish(address);
    return result;
}

inline uintptr_t __attribute__((sysv_abi)) ConstructEffectPool(void* pool){
    ActivityGate::NativeCall access(world_access);
    const auto address=uintptr_t(pool);
    effect_pools.Retire(address);
    effect_episodes.RetirePool(address);
    const auto result=EffectPoolConstruct::original(pool);
    effect_pools.Publish(address);
    return result;
}

template<size_t Address>
inline uintptr_t __attribute__((sysv_abi)) TransferEffect(void* pool,void* effect){
    ActivityGate::NativeCall access(world_access);
    if(effect)effect_episodes.RetireEffect(uintptr_t(effect));
    return Guard<Address,uintptr_t,void*,void*>::original(pool,effect);
}

template<size_t Address>
inline uintptr_t __attribute__((sysv_abi)) ResetEffectRow(void* effect){
    ActivityGate::NativeCall access(world_access);
    effect_episodes.RetireEffect(uintptr_t(effect));
    return Guard<Address,uintptr_t,void*>::original(effect);
}

inline void PrepareProjectileFlight(uintptr_t base,size_t size,bool install_tick=true){
    effect_image=base;
    if(install_tick)
        Guard<0x7ec20,void,void*,int>::Prepare(base,size,"554889e54157415641554154534881ecc8000000",
                                             "rollback:projectile-flight");
    EffectPoolConstruct::Prepare(base,size,"554889e54156534989fe31db0f1f4000",
                                 "rollback:effect-pool-publish",&ConstructEffectPool);
    Guard<0x249410,void,void*,float>::Prepare(base,size,"554889e541574156534883ec184989ff",
                                             "rollback:effect-flight");
    EffectBind::Prepare(base,size,"554889e54157415653504989d64989f789fb","rollback:effect-callback",&BindProjectileEffect);
    Guard<0x249e90,uintptr_t,void*,void*>::Prepare(base,size,"488d86c00000004885f6480f44c6",
                                                 "rollback:effect-free",&TransferEffect<0x249e90>);
    Guard<0x249f40,uintptr_t,void*,void*>::Prepare(base,size,"488d86c00000004885f6480f44c6",
                                                 "rollback:effect-active",&TransferEffect<0x249f40>);
    Guard<0x247e20,uintptr_t,void*>::Prepare(base,size,"554889e553504889fbc7830001000000000000",
                                            "rollback:effect-reset",&ResetEffectRow<0x247e20>);
    Guard<0x249b30,uintptr_t,void*>::Prepare(base,size,"554889e54157415653504989fe41c78610c8010000000000",
                                            "rollback:effect-pool-retire",&ResetEffectPool<0x249b30>);
    Guard<0x249c80,uintptr_t,void*>::Prepare(base,size,"554889e54157415653504989ff41c78710c8010000000000",
                                            "rollback:effect-pool-reset",&ResetEffectPool<0x249c80>);
    // The normal effect factory updates both queues inline. Its cull path
    // can reset a prior occupant before publishing the replacement.
    Guard<0x24abd0,int,void*,const void*,const void*,const void*,int,int,int,int,int,float,float>::Prepare(
        base,size,"554889e54157415641554154534883ec58","rollback:effect-allocate");
    constexpr auto effect_cleanup="554889e54156534889fbe8717b1d00";
    const auto cleanup=Hex(effect_cleanup);
    Bytes cleanup_bridge(cleanup.begin(),cleanup.begin()+10);
    // Rebuild the relative CALL without moving its target or overwriting RAX.
    cleanup_bridge.insert(cleanup_bridge.end(),{0xff,0x15,0x02,0x00,0x00,0x00,0xeb,0x08});
    const auto target=base+0x420d20;
    const auto at=cleanup_bridge.size();
    cleanup_bridge.resize(at+sizeof(target));
    std::memcpy(cleanup_bridge.data()+at,&target,sizeof(target));
    Jump(cleanup_bridge,base+0x2491a0+cleanup.size());
    Guard<0x2491a0,uintptr_t,void*>::PrepareRelocated(base,size,effect_cleanup,"rollback:effect-release",
                                                      std::move(cleanup_bridge),&ResetEffectRow<0x2491a0>);
}

using ParticleSetup=Guard<0x41f010,uintptr_t,void*>;
using ParticleTeardown=Guard<0x4200f0,uintptr_t,void*>;
using EmitterTick=Guard<0x429310,void,void*,const void*,float>;
using EmitterCleanup=Guard<0x4289d0,void,void*>;
inline thread_local uintptr_t active_emitter{};
inline uintptr_t particle_image{};

class EmitterScope {
    uintptr_t previous_;
public:
    explicit EmitterScope(void* emitter)noexcept:previous_(std::exchange(active_emitter,uintptr_t(emitter))){}
    EmitterScope(const EmitterScope&)=delete;
    ~EmitterScope(){active_emitter=previous_;}
};

inline void __attribute__((sysv_abi)) TickEmitter(void* emitter,const void* transform,float step){
    ActivityGate::NativeCall access(world_access);
    EmitterScope scope(emitter);
    using Code::CopyField;
    const auto owner=CopyField<uintptr_t>(reinterpret_cast<const void*>(particle_image),0x8214a8);
    try{
        particle_episodes.ObserveEmitter(owner,uintptr_t(emitter),CopyField<uintptr_t>(emitter,0x20),
            CopyField<uintptr_t>(emitter,0x190));
    }catch(...){particle_episodes.RetireEmitter(uintptr_t(emitter));}
    EmitterTick::original(emitter,transform,step);
}

inline void __attribute__((sysv_abi)) ResetEmitterQueues(void* emitter){
    ActivityGate::NativeCall access(world_access);
    particle_episodes.RetireEmitter(uintptr_t(emitter));
    EmitterCleanup::original(emitter);
}

using ParticleAcquire=Guard<0x41fa90,void*,void*>;
using ParticleRelease=Guard<0x41fbe0,void,void*,void*>;

inline uintptr_t __attribute__((sysv_abi)) SetupParticles(void* owner){
    ActivityGate::NativeCall access(world_access);
    particle_episodes.Retire(uintptr_t(owner));
    const auto result=ParticleSetup::original(owner);
    using Code::CopyField;
    particle_episodes.Publish(uintptr_t(owner),CopyField<uintptr_t>(owner,0x40),CopyField<uint32_t>(owner,0x48),
        {CopyField<uintptr_t>(owner,0xe8),CopyField<uintptr_t>(owner,0xf0),CopyField<uintptr_t>(owner,0xf8)});
    return result;
}

inline uintptr_t __attribute__((sysv_abi)) TeardownParticles(void* owner){
    ActivityGate::NativeCall access(world_access);
    particle_episodes.Retire(uintptr_t(owner));
    return ParticleTeardown::original(owner);
}

inline void* __attribute__((sysv_abi)) AcquireParticle(void* owner){
    ActivityGate::NativeCall access(world_access);
    auto* row=ParticleAcquire::original(owner);
    particle_episodes.Acquire(uintptr_t(owner),uintptr_t(row),active_emitter);
    return row;
}

inline void __attribute__((sysv_abi)) ReleaseParticle(void* owner,void* row){
    ActivityGate::NativeCall access(world_access);
    particle_episodes.Release(uintptr_t(owner),uintptr_t(row));
    ParticleRelease::original(owner,row);
}

inline void PrepareEmitterQueues(uintptr_t base,size_t size){
    particle_image=base;
    EmitterTick::Prepare(base,size,"554889e54156534883ec104989f64889fb","rollback:particle-emitter-tick",&TickEmitter);
    EmitterCleanup::Prepare(base,size,"554889e5415741564154534989fe","rollback:particle-emitter-cleanup",&ResetEmitterQueues);
}

inline void PrepareParticles(uintptr_t base,size_t size){
    ParticleSetup::Prepare(base,size,"554889e54157415641554154534883ec28","rollback:particle-owner-publish",&SetupParticles);
    ParticleTeardown::Prepare(base,size,"554889e54157415653504989fe498b7e10","rollback:particle-owner-retire",&TeardownParticles);
    const auto split=[&](const char* prefix,size_t next,size_t address,size_t empty){
        const auto original=Hex(prefix);
        Bytes bridge(original.begin(),original.begin()+next-2);
        bridge.insert(bridge.end(),{0x74,static_cast<uint8_t>(Code::JumpSize+original.size()-next)});
        bridge.insert(bridge.end(),original.begin()+next,original.end());
        Jump(bridge,base+address+original.size());
        Jump(bridge,base+empty);
        return bridge;
    };
    constexpr auto acquire="488b87a00000004885c0743f488b08";
    ParticleAcquire::PrepareRelocated(base,size,acquire,"rollback:particle-slot-acquire",
                                      split(acquire,12,0x41fa90,0x41fadb),&AcquireParticle);
    constexpr auto release="4883bfa0000000007424488b87a8000000";
    ParticleRelease::PrepareRelocated(base,size,release,"rollback:particle-slot-release",
                                      split(release,10,0x41fbe0,0x41fc0e),&ReleaseParticle);
}

inline void PrepareStageCollision(uintptr_t base,size_t size){
    constexpr auto defaults="897768c36666662e0f1f840000000000";
    Guard<0x23ffe0,void,void*,int>::PrepareRelocated(base,size,defaults,"rollback:stage-collision-default",Hex(defaults));
    constexpr auto state="89776c488b87b0000000eb340f1f4000";
    const auto original=Hex(state);
    Bytes bridge(original.begin(),original.begin()+10);
    Jump(bridge,base+0x240030);
    Guard<0x23fff0,void,void*,int>::PrepareRelocated(base,size,state,"rollback:stage-collision-state",std::move(bridge));
    Guard<0x3d8460,void,void*>::Prepare(base,size,"554889e54157415641554154534881eca8000000",
                                       "rollback:stage-collision-refit");
}

using ActionPublish = Guard<0x898d0,void*,void*,int>;

inline void* __attribute__((sysv_abi)) PublishAction(void* runner,int actor){
    ActivityGate::NativeCall access(world_access);
    const auto id=uintptr_t(runner);
    action_episodes.RetireRunner(id);
    auto* result=ActionPublish::original(runner,actor);
    using Code::CopyField;
    const auto table=CopyField<uintptr_t>(runner,0);
    const bool animation=table==action_image+0x7aeea0;
    if(!animation&&table!=action_image+0x7aedd0)return result;
    auto* context=CopyField<void*>(runner,0xd0);
    const auto context_table=action_image+(animation?0x7aef10:0x7aee40);
    if(!context||CopyField<uintptr_t>(context,0)!=context_table||CopyField<int>(context,8)!=actor)return result;
    action_episodes.Publish(id,uintptr_t(context),CopyField<uintptr_t>(context,0x40));
    return result;
}

template<size_t Address>
inline uintptr_t __attribute__((sysv_abi)) RetireAction(void* object){
    ActivityGate::NativeCall access(world_access);
    if constexpr(Address==0x89880)action_episodes.RetireRunner(uintptr_t(object));
    else action_episodes.RetireContext(uintptr_t(object));
    return Guard<Address,uintptr_t,void*>::original(object);
}

template<size_t Address>
inline void PrepareActionDestructor(uintptr_t base,size_t size,const char* prefix,uintptr_t table){
    const auto original=Hex(prefix);
    Bytes bridge(original.begin(),original.begin()+9);
    bridge.insert(bridge.end(),{0x48,0xb8});
    const auto at=bridge.size();
    bridge.resize(at+sizeof(table));
    std::memcpy(bridge.data()+at,&table,sizeof(table));
    Jump(bridge,base+Address+original.size());
    Guard<Address,uintptr_t,void*>::PrepareRelocated(base,size,prefix,"rollback:action-context-retire",
                                                   std::move(bridge),&RetireAction<Address>);
}

inline void PrepareActionContexts(uintptr_t base,size_t size){
    ActionPublish::Prepare(base,size,"554889e54156534189f64889fb488b03","rollback:action-context-publish",&PublishAction);
    PrepareActionDestructor<0x89880>(base,size,"554889e553504889fb488d05c09a7200",base+0x7b3350);
    PrepareActionDestructor<0x89de0>(base,size,"554889e553504889fb488d05d0957200",base+0x7b33c0);
    action_image=base;
}
}
