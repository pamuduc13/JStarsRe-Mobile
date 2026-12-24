// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_live_effect_pool.hpp"
#include "rollback_projectile_pool.hpp"
#include "rollback_projectile_schedule_state.hpp"
#include "rollback_projectile_repeat_state.hpp"
#include <bitset>

namespace JStarsRollback {

// Native flight, delayed spawns and repeat-hit state are validated and
// restored as a single projectile slot. The schema orders by logical slot,
// independent of the current order of the pool's active list.
class LiveProjectileFlight final : public StateDomain {
    std::unique_ptr<ProjectileFlightDomain> flight_;
    std::unique_ptr<ProjectileScheduleDomain> schedule_;
    std::unique_ptr<ProjectileRepeatDomain> repeat_;
    uint32_t effect_index_;
public:
    LiveProjectileFlight(std::unique_ptr<ProjectileFlightDomain> flight,
                         std::unique_ptr<ProjectileScheduleDomain> schedule,
                         std::unique_ptr<ProjectileRepeatDomain> repeat,uint32_t effect_index)
        :flight_(std::move(flight)),schedule_(std::move(schedule)),repeat_(std::move(repeat)),effect_index_(effect_index){}
    uint32_t EffectIndex() const noexcept{return effect_index_;}
    uint32_t Id() const noexcept override{return flight_->Id();}
    uint32_t Version() const noexcept override{return 2;}
    size_t Size() const noexcept override{return flight_->Size()+schedule_->Size()+repeat_->Size()+4;}
    bool Stable() const noexcept override{return flight_->Stable()&&schedule_->Stable()&&repeat_->Stable();}
    Bytes Capture() const override{
        Bytes bytes;
        bytes.reserve(Size());
        AppendCapture(bytes);
        return bytes;
    }
    void AppendCapture(Bytes& bytes) const override{
        flight_->AppendCapture(bytes);
        schedule_->AppendCapture(bytes);
        repeat_->AppendCapture(bytes);
        Put32(bytes,effect_index_);
    }
    bool Validate(std::span<const uint8_t> bytes) const noexcept override{
        return bytes.size()==Size()&&flight_->Validate(bytes.first(flight_->Size()))&&
            schedule_->Validate(bytes.subspan(flight_->Size(),schedule_->Size()))&&
            repeat_->Validate(bytes.subspan(flight_->Size()+schedule_->Size(),repeat_->Size()))&&
            Get32(bytes.last(4))==effect_index_;
    }
    void Apply(std::span<const uint8_t> bytes) noexcept override{
        flight_->Apply(bytes.first(flight_->Size()));
        schedule_->Apply(bytes.subspan(flight_->Size(),schedule_->Size()));
        repeat_->Apply(bytes.subspan(flight_->Size()+schedule_->Size(),repeat_->Size()));
    }
};

struct ProjectileFrameClaim {
    uint32_t projectile_pool, flight, logical_slot, effect_index;
};

inline bool ValidateProjectileFrameLinks(StateRecords records,uint32_t effect_pool,
                                         std::span<const ProjectileFrameClaim> claims) noexcept{
    const auto effects=records.Find(effect_pool);
    if(effects.size()<8)return false;
    const auto active_effects=Get32(effects.subspan(4));
    if(active_effects>EffectPoolPartition::MaxRows||active_effects>effects.size()-8)return false;
    std::bitset<EffectPoolPartition::MaxRows> active,claimed;
    for(const auto slot:effects.subspan(8,active_effects)){
        if(slot>=active.size()||active[slot])return false;
        active.set(slot);
    }
    for(const auto& claim:claims){
        if(claim.effect_index>=active.size()||!active[claim.effect_index]||claimed[claim.effect_index])return false;
        const auto pool=records.Find(claim.projectile_pool);
        const auto flight=records.Find(claim.flight);
        if(pool.size()<12||flight.size()<8||Get32(flight)!=claim.logical_slot||
           Get32(flight.last(4))!=claim.effect_index)return false;
        const auto active_projectiles=Get32(pool.subspan(8));
        if(active_projectiles>ProjectilePoolDomain::MaxSlots||active_projectiles>pool.size()-12)return false;
        const auto slots=pool.subspan(12,active_projectiles);
        const auto row=claim.logical_slot%ProjectilePoolDomain::MaxSlots;
        if(std::ranges::find(slots,row)==slots.end())return false;
        claimed.set(claim.effect_index);
    }
    return true;
}

// Both the resident projectile slot and its current effect row must still
// belong to the original recorded spawn. A reused effect row has a distinct
// episode even when the projectile manager keeps the allocation resident.
inline std::optional<LiveProjectileFlight> BindLiveProjectileFlight(uint32_t first_id,uintptr_t image,
        uint32_t logical_slot,uintptr_t body,std::span<const int> actors,std::function<bool()> resident) {
    using Flight=ProjectileFlightDomain;
    using JStarsRollbackClockHooks::Detail::Fetch;
    using WorldWriters::effect_pools;
    using WorldWriters::effect_episodes;
    if(!first_id||first_id>UINT32_MAX-2||!world_access.HeldExclusivelyByCaller()||!resident||!resident())return {};
    const auto effect_pool=PublishedBattleEffectPool(image);
    const auto pool_episode=effect_pools.Find(effect_pool);
    int index{};
    if(!pool_episode||!Fetch(body,0x14,index)||index<0||index>=int(EffectPoolPartition::MaxRows))return {};
    const auto effect=effect_pool+size_t(index)*Flight::EffectBytes;
    const auto original=effect_episodes.Find(effect);
    if(!original||original->pool!=effect_pool||original->projectile!=body||!original->definition)return {};
    const auto owned=[image,episode=*pool_episode,reference=*original,resident=std::move(resident)]{
        if(!world_access.HeldExclusivelyByCaller()||!resident()||
           PublishedBattleEffectPool(image)!=episode.pool||effect_pools.Find(episode.pool)!=episode||
           !effect_episodes.Live(reference))return false;
        uintptr_t definition{};
        std::array<uint8_t,Flight::DefinitionBytes> authored{};
        return Fetch(reference.projectile,0x38,definition)&&definition==reference.definition&&
            Fetch(definition,0,authored)&&Checksum(authored)==reference.definition_key;
    };
    if(!owned())return {};
    const auto body_bytes=std::span(reinterpret_cast<uint8_t*>(body),Flight::BodyBytes);
    const auto effect_bytes=std::span(reinterpret_cast<uint8_t*>(effect),Flight::EffectBytes);
    const auto definition=std::span(reinterpret_cast<const uint8_t*>(original->definition),Flight::DefinitionBytes);
    try{
        return LiveProjectileFlight{
            std::make_unique<Flight>(first_id,logical_slot,image,body_bytes,effect_bytes,definition,owned,actors),
            std::make_unique<ProjectileScheduleDomain>(first_id+1,logical_slot,image,body_bytes,owned),
            std::make_unique<ProjectileRepeatDomain>(first_id+2,logical_slot,image,
                body_bytes.subspan(0x150,ProjectileRepeatDomain::Extent),owned,actors),uint32_t(index)};
    }catch(const std::invalid_argument&){return {};}
}
}
