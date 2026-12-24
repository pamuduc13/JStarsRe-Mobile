// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_clock_hooks.hpp"
#include "rollback_world_writers.hpp"

namespace JStarsRollback {

struct LiveProjectilePools {
    struct ActiveBody {uint32_t slot;uintptr_t address;ProjectilePoolEpisode pool;uint32_t domain_id;};
    std::vector<std::unique_ptr<ProjectilePoolDomain>> domains;
    std::vector<ActiveBody> active;
    std::vector<ActiveBody> resident;
};

// The producer publishes one resident pool per native actor and authored
// factory name. Bind the original node lists in peer-independent order.
inline std::optional<LiveProjectilePools> BindLiveProjectilePools(uint32_t first_id,uintptr_t image,
        std::span<const unsigned> actors) {
    using Pool=ProjectilePoolDomain;
    using JStarsRollbackClockHooks::Detail::Fetch;
    using JStarsRollbackClockHooks::Detail::FetchBytes;
    using WorldWriters::projectile_episodes;
    constexpr size_t MaxPools=64;
    if(!first_id||first_id>UINT32_MAX-MaxPools||actors.empty()||actors.size()>24||
       !world_access.HeldExclusivelyByCaller())return {};
    uint32_t seen_actors{};
    for(const auto actor:actors){
        if(actor>=24||(seen_actors&(1u<<actor)))return {};
        seen_actors|=1u<<actor;
    }
    const auto published=projectile_episodes.Published();
    if(!published)return {};

    struct Candidate {unsigned role;ProjectilePoolEpisode episode;};
    std::vector<Candidate> candidates;
    for(const auto& episode:*published){
        if(!episode.owner)continue;
        unsigned actor{};
        if(!Fetch(episode.owner,8,actor))return {};
        const auto found=std::ranges::find(actors,actor);
        if(found==actors.end())continue;
        if(!episode.family.front()||candidates.size()==MaxPools)return {};
        candidates.push_back({unsigned(found-actors.begin()),episode});
    }
    const auto key=[](const Candidate& entry){return std::pair(entry.role,entry.episode.family);};
    std::ranges::sort(candidates,{},key);
    if(std::ranges::adjacent_find(candidates,{},key)!=candidates.end())return {};

    LiveProjectilePools result;
    for(const auto& [role,episode]:candidates){
        if(!episode.count||episode.count>Pool::MaxSlots)return {};
        std::array<uint8_t,Pool::OwnerBytes> owner_bytes;
        std::array<uint8_t,Pool::PoolBytes> pool_bytes;
        std::array<uint8_t,Pool::NodeBytes*Pool::MaxSlots> node_bytes;
        std::array<uintptr_t,Pool::MaxSlots> slots;
        const auto table_bytes=episode.count*sizeof(uintptr_t);
        const auto node_extent=episode.count*Pool::NodeBytes;
        if(!Fetch(episode.owner,0,owner_bytes)||!Fetch(episode.pool,0,pool_bytes)||
           !FetchBytes(episode.nodes,0,node_bytes.data(),node_extent)||
           !FetchBytes(episode.table,0,slots.data(),table_bytes))return {};
        for(const auto address:std::span(slots).first(episode.count)){
            uintptr_t vtable{};
            if(!Fetch(address,0,vtable)||vtable!=image+0x7b2d10)return {};
        }
        const auto span_at=[](uintptr_t at,size_t bytes){return std::span(reinterpret_cast<uint8_t*>(at),bytes);};
        const Pool::Binding binding{
            span_at(episode.owner,Pool::OwnerBytes),span_at(episode.pool,Pool::PoolBytes),
            span_at(episode.nodes,node_extent),{reinterpret_cast<const uintptr_t*>(episode.table),episode.count},
            episode.family};
        const auto leased=[episode]{
            return world_access.HeldExclusivelyByCaller()&&projectile_episodes.Live(episode);
        };
        try{
            auto domain=std::make_unique<Pool>(first_id+uint32_t(result.domains.size()),role,image,binding,leased);
            const auto state=domain->Capture();
            const auto count=Get32(std::span<const uint8_t>(state).subspan(8));
            const auto pool_index=uint32_t(result.domains.size());
            for(uint32_t row=0;row<episode.count;++row)
                result.resident.push_back({pool_index*uint32_t(Pool::MaxSlots)+row,slots[row],episode,domain->Id()});
            for(uint32_t n=0;n<count;++n){
                const uint32_t row=state[12+n];
                result.active.push_back({pool_index*uint32_t(Pool::MaxSlots)+row,slots[row],episode,domain->Id()});
            }
            result.domains.push_back(std::move(domain));
        }catch(const std::invalid_argument&){return {};}
        catch(const std::runtime_error&){return {};}
    }
    return result;
}
}
