// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_collision_state.hpp"
#include "rollback_match_ownership.hpp"
#include "rollback_world_writers.hpp"

namespace JStarsRollback::LiveActionMotion {
using MatchOwnership::Health::Fetch;
using WorldWriters::Guard;

inline constexpr size_t ComponentSlot=4, ComponentType=0x7b13c0;
struct Episode {
    uintptr_t component{}, owner{}, address{}, type{};
    uint64_t generation{};
    uint32_t actor{};
    size_t extent{};
    bool operator==(const Episode&) const=default;
};

inline uintptr_t title{};
inline std::mutex motion_mutex;
inline std::array<Episode,24> live_motion{};
inline uint64_t next_generation{};

inline std::optional<Episode> Read(uintptr_t image,uintptr_t component) noexcept {
    Episode result;
    result.component=component;
    uintptr_t component_type{};
    uint32_t owner_actor{};
    if(!Fetch(component,0,component_type)||component_type!=image+ComponentType||
       !Fetch(component,0x10,result.owner)||!Fetch(component,0x28,result.address)||
       !Fetch(result.address,0,result.type)||
       !Fetch(result.owner,8,owner_actor)||!Fetch(result.address,8,result.actor)||
       result.actor!=owner_actor||result.actor>=live_motion.size())return {};
    const auto* layout=FindActionMotionLayout(image,result.type);
    if(!layout)return {};
    result.extent=layout->extent;
    return result;
}

inline void Retire(uintptr_t component) {
    std::lock_guard lock(motion_mutex);
    for(auto& entry:live_motion)
        if(entry.component==component)entry={};
}

inline std::optional<Episode> Find(uint32_t actor) {
    std::lock_guard lock(motion_mutex);
    if(actor>=live_motion.size()||!live_motion[actor].generation)return {};
    return live_motion[actor];
}

using Init=Guard<0x526c0,uintptr_t,void*,const void*>;
inline uintptr_t __attribute__((sysv_abi)) Publish(void* component,const void* descriptor){
    ActivityGate::NativeCall writer(world_access);
    Retire(uintptr_t(component));
    const auto result=Init::original(component,descriptor);
    if(!descriptor)return result;
    auto publication=Read(title,uintptr_t(component));
    if(!publication)return result;
    std::lock_guard lock(motion_mutex);
    if(next_generation==UINT64_MAX)return result;
    publication->generation=++next_generation;
    live_motion[publication->actor]=*publication;
    return result;
}

template<size_t Address>
inline void __attribute__((sysv_abi)) Destroy(void* component){
    ActivityGate::NativeCall writer(world_access);
    Retire(uintptr_t(component));
    Guard<Address,void,void*>::original(component);
}

template<size_t Address>
inline void PrepareDestructor(uintptr_t image,size_t size,const char* signature){
    const auto prefix=JStarsMods::Hex(signature);
    Bytes bridge(prefix.begin(),prefix.begin()+9);
    bridge.insert(bridge.end(),{0x48,0xb8});
    const uintptr_t type=image+ComponentType-0x10;
    const auto position=bridge.size();
    bridge.resize(position+sizeof(type));
    std::memcpy(bridge.data()+position,&type,sizeof(type));
    WorldWriters::Jump(bridge,image+Address+prefix.size());
    Guard<Address,void,void*>::PrepareRelocated(image,size,signature,"rollback:motion-owner-retire",
        std::move(bridge),&Destroy<Address>);
}

inline void Prepare(uintptr_t image,size_t size){
    title=image;
    Init::Prepare(image,size,"554889e5415741564154534989f74989fe","rollback:motion-owner-publish",&Publish);
    PrepareDestructor<0x52630>(image,size,"554889e553504889fb488d0570ed7500");
    PrepareDestructor<0x52680>(image,size,"554889e553504889fb488d0520ed7500");
    Guard<0x52720,int,void*,void*>::Prepare(image,size,"554889e54157415653504889f34989fe","rollback:motion-component-event");
    Guard<0x2b8f0,uintptr_t,void*,int>::Prepare(image,size,"554889e5415741564154534883ec40","rollback:motion-configuration");
    Guard<0x2d580,uintptr_t,void*,int>::Prepare(image,size,"554889e5415741564154534883ec30","rollback:motion-action-event");
    constexpr auto commit="554889e553504889fb8b7b08e8bfd90000";
    const auto prefix=JStarsMods::Hex(commit);
    Bytes bridge(prefix.begin(),prefix.begin()+12);
    bridge.insert(bridge.end(),{0xff,0x15,2,0,0,0,0xeb,8});
    const uintptr_t lookup=image+0x3b710;
    const auto position=bridge.size();
    bridge.resize(position+sizeof(lookup));
    std::memcpy(bridge.data()+position,&lookup,sizeof(lookup));
    WorldWriters::Jump(bridge,image+0x2dd40+prefix.size());
    Guard<0x2dd40,uintptr_t,void*>::PrepareRelocated(image,size,commit,"rollback:motion-action-commit",std::move(bridge));
#ifdef JSTARS_PRIVATE_ROLLBACK
    JStarsKnockback::checkpoint_tails=true;
#endif
}

// The enclosing roster lease supplies the currently reachable component
// table. This check distinguishes a reissued allocation at the same address.
inline std::unique_ptr<ActionMotionDomain> Bind(uint32_t id,uintptr_t image,unsigned hz,
        uintptr_t components,uintptr_t owner,uint32_t actor,unsigned role){
    if(image!=title||!world_access.HeldExclusivelyByCaller()||role>=24)return {};
    const auto original=Find(actor);
    uintptr_t component{};
    if(!original||owner!=original->owner||!Fetch(components,ComponentSlot*sizeof(uintptr_t),component)||
       component!=original->component)return {};
    const auto stable=[image,components,original=*original]{
        if(!world_access.HeldExclusivelyByCaller()||Find(original.actor)!=original)return false;
        uintptr_t current{};
        if(!Fetch(components,ComponentSlot*sizeof(uintptr_t),current)||current!=original.component)return false;
        auto binding=Read(image,current);
        if(!binding)return false;
        binding->generation=original.generation;
        return *binding==original;
    };
    auto& tail=JStarsKnockback::network_tails[actor];
    try{
        return std::make_unique<ActionMotionDomain>(id,reinterpret_cast<void*>(original->address),original->extent,
            tail,hz,image,stable,int(role));
    }catch(const std::invalid_argument&){return {};}
}
}
