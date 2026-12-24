// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_clock_hooks.hpp"
#include "rollback_particle_clock_state.hpp"
#include "rollback_sort_access.hpp"

namespace JStarsRollbackParticle {
using JStarsRollbackClockHooks::Detail::Fetch;
using JStarsRollbackClockHooks::Detail::FetchBytes;

struct PrimaryParticleArena {
    static constexpr size_t RowSize=0x100;
    struct Queue {
        uintptr_t head{},tail{};
        uint32_t count{};
    };
    struct Chain {
        uintptr_t emitter{};
        std::vector<uint32_t> slots;
    };
    OwnerEpisode owner;
    uint32_t active{};
    std::vector<Lifetime::Slot> ownership;
    std::vector<Chain> chains;
    JStarsRollback::Bytes rows;

    uintptr_t Word(size_t slot,size_t offset) const noexcept {
        uintptr_t result{};
        std::memcpy(&result,rows.data()+slot*RowSize+offset,sizeof(result));
        return result;
    }
};

inline bool OwnsParticleArena() noexcept {
    return JStarsRollback::world_access.HeldExclusivelyByCaller()&&
           JStarsRollback::worker_access.HeldExclusivelyByCaller();
}

// The owning arena and emitter queues are mutable only outside this lease.
// The caller also keeps the native scheduler joined while using this view.
inline std::optional<PrimaryParticleArena> ReadPrimaryParticleArena(Lifetime& lifetime,uintptr_t address){
    using Arena=PrimaryParticleArena;
    if(!OwnsParticleArena())return {};
    const auto bound=lifetime.OwnerFor(address);
    if(!bound)return {};

    Arena::Queue free{};
    uintptr_t pool{};
    uint32_t capacity{};
    std::array<uintptr_t,3> starts{};
    if(!Fetch(address,0x40,pool)||pool!=bound->pool||
       !Fetch(address,0x48,capacity)||capacity!=bound->capacity||
       !Fetch(address,0xa0,free)||free.count>capacity||!Fetch(address,0xe8,starts)||
       !Resolve(bound->worker,{bound->worker.generation,starts,capacity}))return {};

    Arena result;
    result.owner=*bound;
    result.active=capacity-free.count;
    result.ownership.resize(capacity);
    if(!lifetime.CopySlots(address,bound->worker.generation,result.ownership))return {};
    result.rows.resize(capacity*Arena::RowSize);
    if(!FetchBytes(pool,0,result.rows.data(),result.rows.size()))return {};
    std::vector<bool> seen(capacity);
    const auto inspect=[&](const Arena::Queue& queue,uintptr_t emitter){
        auto& chain=result.chains.emplace_back(Arena::Chain{emitter,{}});
        chain.slots.reserve(queue.count);
        uintptr_t previous{};
        auto node=queue.head;
        for(uint32_t n=0;n<queue.count;++n){
            const auto delta=node-pool;
            const auto slot=delta/Arena::RowSize;
            if(delta%Arena::RowSize||slot>=capacity||seen[slot]||result.Word(slot,0)!=previous||
               bool(result.ownership[slot].generation)!=bool(emitter)||result.ownership[slot].emitter!=emitter)
                return false;
            seen[slot]=true;
            chain.slots.push_back(static_cast<uint32_t>(slot));
            previous=node;
            node=result.Word(slot,8);
        }
        return !node&&previous==queue.tail;
    };
    if(!inspect(free,0))return {};
    for(size_t slot=0;slot<capacity;++slot){
        if(!seen[slot]){
            const auto emitter=result.ownership[slot].emitter;
            Arena::Queue active{};
            if(!emitter||!Fetch(emitter,0x1a0,active)||!active.count||active.count>result.active||
               !inspect(active,emitter)||!seen[slot])return {};
        }
        for(size_t index=0;index<starts.size();++index)
            if(result.Word(slot,0xd0+index*8)!=starts[index]+slot*Strides[index])return {};
    }
    return result;
}

struct ArenaObservation {
    uint32_t active{}, emitters{};
    uint64_t topology{}, clocks{};
};

inline std::optional<ArenaObservation> ObserveArena(Lifetime& lifetime,uintptr_t address) {
    using namespace JStarsRollback;
    const auto arena=ReadPrimaryParticleArena(lifetime,address);
    if(!arena)return {};
    ArenaObservation result{arena->active,uint32_t(arena->chains.size()-1)};
    Bytes topology;
    topology.reserve((arena->owner.capacity+arena->chains.size()+1)*4);
    Put32(topology,arena->owner.capacity);
    for(const auto& chain:arena->chains){
        Put32(topology,static_cast<uint32_t>(chain.slots.size()));
        for(const auto slot:chain.slots)Put32(topology,slot);
    }

    Bytes clocks;
    if(arena->active){
        Bytes state(arena->owner.capacity*Strides[2]);
        if(!FetchBytes(arena->owner.worker.arrays[2].begin,0,state.data(),state.size()))return {};
        clocks.reserve(arena->active*20);
        for(size_t slot=0;slot<arena->ownership.size();++slot){
            if(!arena->ownership[slot].generation)continue;
            Put32(clocks,static_cast<uint32_t>(slot));
            const auto values=std::span<const uint8_t>(state).subspan(slot*Strides[2]+0x64,16);
            for(size_t n=0;n<values.size();n+=sizeof(uint32_t)){
                uint32_t value{};
                std::memcpy(&value,values.data()+n,sizeof(value));
                if(!std::isfinite(std::bit_cast<float>(value)))return {};
                Put32(clocks,value);
            }
        }
    }
    result.topology=Checksum(topology);
    result.clocks=Checksum(clocks);
    return result;
}
}
