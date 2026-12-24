// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_match_ownership.hpp"
#include "rollback_live_projectiles.hpp"
#include "rollback_pending_contacts.hpp"
#include <map>

namespace JStarsRollback::LiveContacts {
using Link=PendingContacts::Link;
using Binding=PendingContacts::Binding;
using Projectile=LiveProjectilePools::ActiveBody;
using MatchOwnership::Health::Fetch;
using JStarsRollbackClockHooks::Detail::FetchBytes;

inline constexpr size_t Slot=13, Vtable=0x7b1590, Callback=0x5a2a0;
inline uintptr_t title{};

inline uintptr_t Context(uintptr_t image,uintptr_t owner,uintptr_t components) noexcept {
    uintptr_t context{},table{},storage{},bound{};
    uint32_t slots{};
    return Fetch(owner,0x18,storage)&&storage==components&&
        Fetch(owner,0x20,slots)&&(slots>>1)>Slot&&
        Fetch(components,Slot*sizeof(uintptr_t),context)&&Fetch(context,0,table)&&table==image+Vtable&&
        Fetch(context,0x10,bound)&&bound==owner?context:0;
}

// These authored rows use packed scalar layouts. Keep an aligned copy so a
// queue restored after an attack ended does not borrow its source asset.
// The reaction table has 12-byte rows, and 3f460 selects a 48-byte action
// entry. The melee producer reads the 0xa0-byte descriptor and the effect
// producer uses the same 0xe8-byte definition as projectile flight.
class Resources {
    static constexpr size_t MaxRows=4096;
    using Key=std::pair<Link,uint32_t>;
    struct alignas(16) Row {std::array<uint8_t,ProjectileFlightDomain::DefinitionBytes> bytes{};};
    std::map<Key,std::unique_ptr<Row>> rows_;

    static size_t Extent(Link kind) noexcept {
        switch(kind){
        case Link::Reaction:return 0x0c;
        case Link::Melee:return 0xa0;
        case Link::Effect:return ProjectileFlightDomain::DefinitionBytes;
        case Link::Attacker:return 0x30;
        default:return 0;
        }
    }
public:
    std::optional<Binding> Pin(Link kind,uintptr_t address){
        // In the runtime all access is serialized by the exclusive world lease.
        const auto extent=Extent(kind);
        if(!extent)return {};
        Row candidate;
        if(!FetchBytes(address,0,candidate.bytes.data(),extent))return {};
        const auto hash=Checksum(std::span(candidate.bytes).first(extent));
        uint32_t key=uint32_t(hash^(hash>>32));
        if(!key)key=1;
        const auto entry=rows_.find({kind,key});
        if(entry!=rows_.end()){
            if(entry->second->bytes!=candidate.bytes)return {};
            return Binding{kind,key,address,uintptr_t(entry->second->bytes.data())};
        }
        if(rows_.size()==MaxRows)return {};
        const auto saved=rows_.emplace(Key{kind,key},std::make_unique<Row>(candidate));
        return Binding{kind,key,address,uintptr_t(saved.first->second->bytes.data())};
    }
};
inline Resources resources;

// Only bindings seen in the two currently owned contact contexts belong to
// this checkpoint schema. The copies outlive the schema and all retained
// native queues that refer to them.
class History {
    using Roster=std::array<MatchOwnership::Participant,2>;
    Roster players_{};
    std::array<uintptr_t,2> contexts_{};
    std::vector<Binding> known_;

public:
    void Use(const Roster& players,const std::array<uintptr_t,2>& contexts){
        if(players==players_&&contexts==contexts_)return;
        players_=players;
        contexts_=contexts;
        known_.clear();
    }

    std::optional<std::vector<Binding>> Resolve(uintptr_t image,
            std::span<const uint8_t> context,std::span<const Projectile> projectiles){
        auto bindings=known_;
        const auto read=[&](Link kind,uintptr_t address){
            if(std::ranges::any_of(bindings,[&](const Binding& row){return row.kind==kind&&row.address==address;}))
                return true;
            if(kind==Link::Projectile){
                const auto slot=std::ranges::find(projectiles,address,&Projectile::address);
                if(slot==projectiles.end()||!WorldWriters::projectile_episodes.Live(slot->pool))return false;
                bindings.push_back({kind,slot->slot+1,address});
                return true;
            }
            if(kind==Link::Callback){
                if(address!=image+Callback)return false;
                bindings.push_back({kind,1,address});
                return true;
            }
            auto row=resources.Pin(kind,address);
            if(!row)return false;
            if(std::ranges::none_of(known_,[&](const Binding& known){
                return known.kind==kind&&known.key==row->key;
            })){
                const auto copy=row->Destination();
                known_.push_back({kind,row->key,copy});
            }
            bindings.push_back(*row);
            return true;
        };
        if(!PendingContacts::VisitLinks(context,read))return {};
        for(const auto& row:projectiles){
            if(std::ranges::none_of(bindings,[&](const Binding& prior){
                return prior.kind==Link::Projectile&&prior.key==row.slot+1;
            }))bindings.push_back({Link::Projectile,row.slot+1,row.address});
        }
        if(std::ranges::none_of(bindings,[](const Binding& row){return row.kind==Link::Callback;}))
            bindings.push_back({Link::Callback,1,image+Callback});
        return bindings;
    }
};
inline thread_local History history;

inline std::optional<std::array<std::unique_ptr<PendingContacts>,2>> Bind(uint32_t first_id,uintptr_t image,
        const MatchOwnership::RegistryView& lease,std::span<const Projectile> projectiles){
    if(!first_id||first_id==UINT32_MAX||!image||image!=title||!world_access.HeldExclusivelyByCaller())return {};
    const auto& players=lease.Get().players;
    std::array<uintptr_t,2> contexts{};
    std::array<int,2> actors{};
    std::array<unsigned,2> roster{};
    for(size_t slot=0;slot<players.size();++slot){
        const auto& fighter=players[slot].binding;
        contexts[slot]=Context(image,fighter.owner,fighter.components);
        uint32_t native_roster{};
        if(!Fetch(contexts[slot],0x2c,native_roster)||native_roster!=fighter.roster_slot)return {};
        actors[slot]=int(fighter.actor);
        roster[slot]=fighter.roster_slot;
    }
    if(contexts[0]==contexts[1])return {};
    history.Use(players,contexts);
    std::array<std::unique_ptr<PendingContacts>,2> result;
    for(size_t slot=0;slot<players.size();++slot){
        std::array<uint8_t,PendingContacts::LiveContextBytes> data;
        if(!Fetch(contexts[slot],0,data))return {};
        auto links=history.Resolve(image,data,projectiles);
        if(!links)return {};
        const auto live=[image,address=contexts[slot],fighter=players[slot].binding]{
            return world_access.HeldExclusivelyByCaller()&&Context(image,fighter.owner,fighter.components)==address;
        };
        auto domain=std::make_unique<PendingContacts>(first_id+uint32_t(slot),
            std::span(reinterpret_cast<uint8_t*>(contexts[slot]),data.size()),actors,*links,live,true,roster);
        result[slot]=std::move(domain);
    }
    return result;
}

inline void Prepare(uintptr_t image,size_t size){
    using WorldWriters::Guard;
    title=image;
    Guard<0x56450,uintptr_t,void*>::Prepare(image,size,"554889e541574156534883ec184889fb",
        "rollback:contact-owner-initialize");
    Guard<0x56780,uintptr_t,void*,void*>::Prepare(image,size,"554889e541574156415541545350",
        "rollback:contact-message");
    Guard<0x57390,uintptr_t,void*>::Prepare(image,size,"554889e553504889fb83bb7002000000",
        "rollback:contact-filter-and-grabs");
    Guard<0x573e0,uintptr_t,void*>::Prepare(image,size,"554889e553504889fb83bb7002000000",
        "rollback:contact-priority");
    Guard<0x57420,uintptr_t,void*>::Prepare(image,size,"554889e54156534889fb83bb7002000000",
        "rollback:contact-consume");
    Guard<0x58c90,uintptr_t,void*,void*,void*>::Prepare(image,size,"554889e541574156415541545350",
        "rollback:contact-append");
}
}
