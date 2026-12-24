// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_clock_hooks.hpp"
#include "rollback_pending_contacts.hpp"
#include "rollback_world_writers.hpp"

namespace JStarsRollback::LiveGrabs {
inline constexpr size_t RegistryGlobal=0x7e53a0, RegistryVtable=0x7b0cf0;
inline std::atomic<uint64_t> generation{};
inline uintptr_t title{};

inline uintptr_t Registry(uintptr_t image) noexcept {
    uintptr_t current{},table{};
    using JStarsRollbackClockHooks::Detail::Fetch;
    return Fetch(image,RegistryGlobal,current)&&Fetch(current,0,table)&&table==image+RegistryVtable?current:0;
}

using WorldWriters::Guard;
template<size_t Address>
inline void __attribute__((sysv_abi)) RegistryLifetime(){
    ActivityGate::NativeCall writer(world_access);
    const auto prior=Registry(title);
    if constexpr(Address==0x34130){if(prior)generation.fetch_add(1);}
    Guard<Address,void>::original();
    if constexpr(Address==0x340f0){if(!prior&&Registry(title))generation.fetch_add(1);}
}

template<size_t Address>
inline void PrepareLifetime(uintptr_t image,size_t size,const char* prefix){
    const auto before=JStarsMods::Hex(prefix);
    Bytes bridge(before.begin(),before.begin()+6);
    bridge.insert(bridge.end(),{0x48,0xbb}); // Load the original RIP-relative owner slot into RBX.
    const auto position=bridge.size();
    const uintptr_t global=image+RegistryGlobal;
    bridge.resize(position+sizeof(global));
    std::memcpy(bridge.data()+position,&global,sizeof(global));
    bridge.insert(bridge.end(),before.begin()+13,before.end());
    WorldWriters::Jump(bridge,image+Address+before.size());
    Guard<Address,void>::PrepareRelocated(image,size,prefix,"rollback:grab-registry-lifetime",std::move(bridge),&RegistryLifetime<Address>);
}

inline void Prepare(uintptr_t image,size_t size){
    title=image;
    PrepareLifetime<0x340f0>(image,size,"554889e55350488d1da3127b0048833b00");
    PrepareLifetime<0x34130>(image,size,"554889e55350488d1d63127b00488b3b");
    Guard<0x33df0,void,void*>::Prepare(image,size,"48c787201c0000ffffffff48c787181c0000ffffffff",
        "rollback:grab-registry-clear");
    constexpr auto set="4863c6899487101c0000c30f1f440000";
    Guard<0x33ff0,void,void*,int,int>::PrepareRelocated(image,size,set,"rollback:grab-registry-claim",JStarsMods::Hex(set));
}

inline std::unique_ptr<ContactGrabRegistry> Bind(uint32_t id,uintptr_t image,std::span<const unsigned> slots){
    if(!world_access.HeldExclusivelyByCaller()||title!=image||slots.empty())return {};
    const auto address=Registry(image);
    const auto epoch=generation.load();
    std::array<uint32_t,ContactGrabRegistry::Slots> rows{};
    if(!epoch||!JStarsRollbackClockHooks::Detail::Fetch(address,ContactGrabRegistry::Offset,rows))return {};
    const auto owned=[image,address,epoch]{
        return world_access.HeldExclusivelyByCaller()&&generation.load()==epoch&&Registry(image)==address;
    };
    return std::make_unique<ContactGrabRegistry>(id,
        std::span(reinterpret_cast<uint8_t*>(address),ContactGrabRegistry::Extent),owned,slots);
}
}
