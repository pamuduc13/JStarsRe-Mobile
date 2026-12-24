// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "character_charge.hpp"

namespace JStarsNube {
using JStarsMotionProbe::Field;
inline uintptr_t base{};
inline JStarsTraining::EntryHook damage_batch;
inline void (*previous_hit)(void*,int,const void*,void*){};
inline void (*previous_motion)(void*){};
constexpr float AuraRadius=8.f;
struct DrainClock {const void* source{};std::array<float,JStarsMotionProbe::battle_entity_slots> remainder{};};
inline thread_local std::array<DrainClock,JStarsMotionProbe::battle_entity_slots> drain_clocks{};
struct Share {int64_t hp{},stamina{};const void* fighter{};};
struct Batch {
    void* collision{};void* victim{};int hp{},stamina{};
    int64_t total_hp{},total_stamina{};
    std::array<Share,JStarsMotionProbe::battle_entity_slots> shares{};
};
inline thread_local Batch* current{};
inline bool StealingAttack(int action){return action==89 || action==131;}
inline void Resolved(void* receiver,int damage,const void* hit,void* fighter){
    if(previous_hit)previous_hit(receiver,damage,hit,fighter);
    if(!current || current->collision!=receiver || current->victim!=fighter || !hit)return;
    const int hp=std::max(0,damage),stamina=std::max(0,Field<int>(hit,0x70));
    current->total_hp+=hp;current->total_stamina+=stamina;
    const int id=Field<int>(hit,4),result=Field<int>(hit,0x14);
    if(unsigned(id)>=current->shares.size() || (result!=1 && result!=2) ||
       !StealingAttack(Field<int>(hit,0x84)))return;
    const auto* source=JStarsMotionProbe::FindFighterComponent(id);
    if(!source || source==fighter || Field<int>(source,0x3c)!=41 || Field<int>(source,0xac)<=0)return;
    auto& share=current->shares[id];share.fighter=source;share.hp+=hp;share.stamina+=stamina;
}
inline int Attributed(int lost,int64_t contribution,int64_t total){
    return lost>0 && contribution>0 && total>0?int(int64_t(lost)*contribution/total):0;
}
inline void Credit(void* fighter,int hp,int stamina){
    if(Field<int>(fighter,0xac)<=0)return;
    const int maximum=Field<int>(fighter,0xb4),health=Field<int>(fighter,0xac);
    if(hp>0 && maximum>=health && maximum<=10000000){
        const int next=std::min(maximum,health+hp);
        std::memcpy(static_cast<unsigned char*>(fighter)+0xac,&next,4);
        const int recoverable=std::min(maximum,std::max(next,Field<int>(fighter,0xb0)+next-health));
        std::memcpy(static_cast<unsigned char*>(fighter)+0xb0,&recoverable,4);
    }
    const int value=Field<int>(fighter,0xb8),capacity=Field<int>(fighter,0xbc);
    using Maximum=int(__attribute__((sysv_abi))*)(const void*);
    const int limit=JStarsGuest::Cast<Maximum>(base+0x5e1b0)(fighter);
    if(stamina>0 && value>=0 && value<=capacity && capacity<=limit && limit<=200000 &&
       !JStarsBurstTypes::StaminaLocked(JStarsBurstTypes::FighterId(fighter))){
        const int next=std::min(limit,value+stamina);
        const std::array values{next,std::max(capacity,next)};
        std::memcpy(static_cast<unsigned char*>(fighter)+0xb8,values.data(),sizeof(values));
    }
}
inline void Finish(Batch& batch){
    const int lost_hp=std::max(0,batch.hp-Field<int>(batch.victim,0xac));
    const int lost_stamina=std::max(0,batch.stamina-Field<int>(batch.victim,0xb8));
    for(size_t id=0;id<batch.shares.size();++id){
        const auto& share=batch.shares[id];
        if(!share.fighter || JStarsMotionProbe::FindFighterComponent(int(id))!=share.fighter)continue;
        const int heal=Attributed(lost_hp,share.hp,batch.total_hp)/2;
        const int stolen=Attributed(lost_stamina,share.stamina,batch.total_stamina);
        Credit(const_cast<void*>(share.fighter),heal,stolen);
        if(heal || stolen)JStarsLatency::Record("nube_attack_theft",int(id),heal,stolen);
    }
}
inline void __attribute__((sysv_abi)) DamageBatch(void* collision,void* fighter){
    using Resolve=void(__attribute__((sysv_abi))*)(void*,void*);
    if(!fighter || Field<uintptr_t>(fighter,0)!=base+0x7b1620){
        JStarsGuest::Cast<Resolve>(damage_batch.Original())(collision,fighter);return;
    }
    Batch batch;batch.collision=collision;batch.victim=fighter;
    batch.hp=Field<int>(fighter,0xac);batch.stamina=Field<int>(fighter,0xb8);
    struct Restore {
        Batch* previous = current;
        JStarsBurstTypes::ContactHealth previous_health = JStarsBurstTypes::contact_health;
        ~Restore() {
            current = previous;
            JStarsBurstTypes::contact_health = previous_health;
        }
    } restore;
    current=&batch;
    JStarsBurstTypes::contact_health = JStarsBurstTypes::CaptureContactHealth(fighter);
    JStarsGuest::Cast<Resolve>(damage_batch.Original())(collision,fighter);
    Finish(batch);
}
inline void Aura(void* actor){
    if(previous_motion)previous_motion(actor);
    if(Field<int>(actor,0xb4)!=83)return;
    const int id=Field<int>(actor,8);
    const auto* source=JStarsMotionProbe::FindFighterComponent(id);
    if(!source || Field<int>(source,0x3c)!=41)return;
    const auto* model=JStarsMotionProbe::LandingComponent(id,3,0x7b1340);
    const auto* context=model?Field<const void*>(model,0x890):nullptr;
    if(!JStarsCharacterCharge::ActualCharge(id,context,41))return;
    const float step=Field<float>(actor,0xbe4);
    if(!(step>0.f && step<=.1f))return;
    auto& clock=drain_clocks[id];
    if(clock.source!=source){clock={};clock.source=source;}
    alignas(16) JStarsMotionProbe::CloneTransform position{};
    if(!JStarsMotionProbe::ReadCloneTransform(id,position))return;
    const auto one=JStarsTraining::Live::TeamFighters(0),two=JStarsTraining::Live::TeamFighters(1);
    const auto in=[id](const auto& team){return std::find(team.begin(),team.end(),id)!=team.end();};
    if(!in(one) && !in(two))return;
    const auto& enemies=in(one)?two:one;
    for(size_t slot=0;slot<2;++slot){
        const int target=enemies[slot];
        if(unsigned(target)>=clock.remainder.size())continue;
        bool suspended=false;
        for(const auto& team:JStarsTraining::Live::tag_teams)if(team.suspended_actor==target)suspended=true;
        if(suspended)continue;
        const auto* victim=JStarsMotionProbe::FindFighterComponent(target);
        if(!victim || Field<int>(victim,0xac)<=0 || (Field<uint8_t>(victim,0x80)&0x40))continue;
        alignas(16) JStarsMotionProbe::CloneTransform p{};
        if(!JStarsMotionProbe::ReadCloneTransform(target,p) || std::hypot(p[12]-position[12],p[13]-position[13],p[14]-position[14])>AuraRadius)continue;
        const auto rates=JStarsTraining::Live::NativeIdleStaminaRates(target);
        const float accrued=clock.remainder[target]+rates[0]*30.f*step;
        const int drain=int(accrued);clock.remainder[target]=accrued-drain;
        if(drain<=0)continue;
        using Debit=void(__attribute__((sysv_abi))*)(void*,int,int);
        JStarsGuest::Cast<Debit>(base+0x5e290)(const_cast<void*>(victim),drain,0);
    }
}
inline void Prepare(uintptr_t address,size_t size){
    if(!JStarsMotionProbe::fast_r2_animations)return;
    base=address;
    previous_hit=JStarsMotionProbe::resolved_hit;JStarsMotionProbe::resolved_hit=&Resolved;
    previous_motion=JStarsMotionProbe::after_motion;JStarsMotionProbe::after_motion=&Aura;
    auto patch=damage_batch.Prepare(address,size,0x57a50,JStarsMods::Hex("554889e54157415641554154534883ec48"),JStarsGuest::Address(&DamageBatch));
    patch.owner="replus:nube-actual-resource-theft";JStarsMods::plan.patches.push_back(std::move(patch));
}
}
