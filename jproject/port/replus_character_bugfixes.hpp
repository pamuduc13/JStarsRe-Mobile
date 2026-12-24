// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "replus_ace_sasuke.hpp"
#include "replus_crumple.hpp"
#include "training_runtime.hpp"
#include <unordered_map>

namespace JStarsCharacterBugfixes {
using JStarsMotionProbe::Field;
inline uintptr_t image{};
inline void (*previous_projectile_start)(const void*,const void*){};
inline JStarsCrumple::EffectProducer previous_effect_contact{};
inline std::mutex shield_mutex;
struct ShieldCast { int owner; unsigned touches{}; };
inline std::unordered_map<const void*,ShieldCast> shields;

inline bool Fighter(int id,int character){
    using Character=int(__attribute__((sysv_abi))*)(int);
    return static_cast<unsigned>(id)<JStarsMotionProbe::battle_entity_slots &&
        JStarsGuest::Cast<Character>(image+0x3cd40)(id)==character;
}

inline uint64_t ProjectileHash(const void* record){
    return record?JStarsMotionProbe::SaikiAssetFingerprint(static_cast<const unsigned char*>(record),232):0;
}

inline bool Tagging(int actor){
    using namespace JStarsTraining::Live;
    return TagReserveSeat(actor) || TagSidestepDirection(actor)!=0 ||
        tag_no_push[0].load(std::memory_order_relaxed)==actor ||
        tag_no_push[1].load(std::memory_order_relaxed)==actor;
}

inline bool HeldMeteor(uint64_t hash){
    // Native PSY_BIT rows 0 and 3 orbit Saiki. Rows 1 and 2 are the fired
    // projectile and its impact.
    return hash==0x5ee0506aecf65cb7ULL || hash==0x246374b672974eceULL;
}

inline bool KeepMeteor(const void* projectile,const void* record){
    const int owner=Field<int>(projectile,8);
    return Tagging(owner) && Fighter(owner,33) && HeldMeteor(ProjectileHash(record));
}

inline bool RejectMeteorContact(const void* projectile,int target){
    const int owner=Field<int>(projectile,8);
    if((target!=owner && !Tagging(owner)) || !Fighter(owner,33))return false;
    const auto hash=ProjectileHash(Field<const void*>(projectile,0x38));
    if(HeldMeteor(hash))return true;
    return target==owner && (hash==0x5f8a3626578f6348ULL || hash==0x820dbbce2badd5a2ULL);
}

inline int ShieldDamage(int damage,unsigned touches){
    return damage>0?damage>>std::min(touches,31u):damage;
}

inline void Reset(){
    std::scoped_lock lock(shield_mutex);
    shields.clear();
}

inline void StartProjectile(const void* projectile,const void* record){
    if(previous_projectile_start)previous_projectile_start(projectile,record);
    const int owner=Field<int>(projectile,8);
    if(!Fighter(owner,16))return;
    const bool dankuu=ProjectileHash(record)==0xc219ebb8ff3a49b0ULL;
    std::scoped_lock lock(shield_mutex);
    shields.erase(projectile);
    if(dankuu && Field<int>(projectile,0x14)>=0)shields.emplace(projectile,ShieldCast{owner});
}

inline int ProduceContact(void* collision,void* hit,const void* point,const void* body,
                          const void* bank,JStarsCrumple::Produce original){
    const auto* projectile=body?Field<const void*>(body,0x28):nullptr;
    const auto* receiver=collision?Field<const void*>(collision,0x10):nullptr;
    const int target=receiver?Field<int>(receiver,8):-1;
    if(projectile && RejectMeteorContact(projectile,target))return 0;
    const int accepted=previous_effect_contact?previous_effect_contact(collision,hit,point,body,bank,original):
        original(collision,hit,point,body,bank);
    if(!accepted || !hit || !projectile || target<0 || Field<int>(projectile,0x270)!=90)return accepted;
    const int result=Field<int>(hit,0x14);
    if(result<1 || result>3)return accepted;
    const int owner=Field<int>(projectile,8);
    if(!Fighter(owner,16))return accepted;
    std::scoped_lock lock(shield_mutex);
    const auto cast=shields.find(projectile);
    if(cast==shields.end() || cast->second.owner!=owner)return accepted;
    cast->second.touches=std::min(cast->second.touches+1,31u);
    for(size_t offset:{0x64,0x68}){
        const int damage=ShieldDamage(Field<int>(hit,offset),cast->second.touches);
        std::memcpy(static_cast<unsigned char*>(hit)+offset,&damage,sizeof(damage));
    }
    return accepted;
}

inline struct StockRouteBridge {
    void* code{};
    ~StockRouteBridge(){if(code)VirtualFree(code,0,MEM_RELEASE);}
} stock_route_bridge;
inline int TagStockTeam(int actor,uint64_t roster){
    if(actor<0)return -1;
    const auto id=[roster](unsigned shift){return int((roster>>shift)&0xfff)-1;};
    if(actor==id(0)||actor==id(12))return 0;
    if(actor==id(24)||actor==id(36))return 1;
    return -1;
}
inline void* __attribute__((sysv_abi)) RouteTagStock(const void* fighter,int native_team){
    using Lookup=void*(__attribute__((sysv_abi))*)(int);
    const auto lookup=JStarsGuest::Cast<Lookup>(image+0x400f0);
    const int actor=JStarsBurstTypes::FighterId(fighter);
    const auto roster=JStarsTraining::Live::tag_active_pair.load(std::memory_order_relaxed);
    const int team=TagStockTeam(actor,roster);
    if(team<0)return lookup(native_team);
    // Native 400f0 returns the opposing team's earned-stock record. Pass
    // the defeated actor's canonical team, never the local control index.
    const bool reserve=JStarsTraining::Live::TagReserveSeat(actor);
    auto* result=reserve?nullptr:lookup(team);
    std::printf("JSTARS_TAG stock-route actor=%d team=%d native=%d reserve=%d prior=%d\n",
        actor,team,native_team,int(reserve),result?Field<int>(result,0x28):-1);
    return result;
}
inline void PrepareStockRoute(uintptr_t base){
    constexpr uintptr_t site=0x5b6cf,resume=0x5b6dd;
    const auto original=JStarsMods::Hex("418b3ee8194afeff4889c34885db");
    JStarsMods::Require(!stock_route_bridge.code && std::memcmp(reinterpret_cast<const void*>(base+site),original.data(),original.size())==0,
        "native KO stock route changed");
    // Original call passes fighter descriptor team. R12 owns the defeated
    // fighter, R14 its descriptor. Preserve the original RBX result and ZF.
    auto code=JStarsMods::Hex("4c89e7418b3648b80000000000000000ffd04889c34885dbff25000000000000000000000000");
    const auto callback=JStarsGuest::Address(&RouteTagStock),next=base+resume;
    std::memcpy(code.data()+8,&callback,8);std::memcpy(code.data()+30,&next,8);
    stock_route_bridge.code=VirtualAlloc(nullptr,code.size(),MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    JStarsMods::Require(stock_route_bridge.code,"stock route bridge allocation failed");
    std::memcpy(stock_route_bridge.code,code.data(),code.size());DWORD old{};
    JStarsMods::Require(VirtualProtect(stock_route_bridge.code,code.size(),PAGE_EXECUTE_READ,&old) &&
        FlushInstructionCache(GetCurrentProcess(),stock_route_bridge.code,code.size()),"stock route bridge sealing failed");
    auto patch=JStarsMods::Hex("ff25000000000000000000000000");
    std::memcpy(patch.data()+6,&stock_route_bridge.code,8);
    JStarsMods::plan.patches.push_back({"replus:tag-stock-attribution",site,original,std::move(patch)});
}
inline void Prepare(uintptr_t base){
    if(!JStarsMotionProbe::fast_r2_animations)return;
    image=base;
    JStarsBurstTypes::tag_reserve_contact=&JStarsTraining::Live::TagReserveSeat;
    PrepareStockRoute(base);
    previous_projectile_start=JStarsMotionProbe::observe_projectile_start;
    JStarsMotionProbe::observe_projectile_start=&StartProjectile;
    previous_effect_contact=JStarsCrumple::adjust_effect_contact;
    JStarsCrumple::adjust_effect_contact=&ProduceContact;
    JStarsCrumple::exclude_hidden_tag_contact=&JStarsTraining::Live::TagHiddenTrap;
    JStarsAceSasuke::keep_tagged_projectile=&KeepMeteor;
    JStarsAceSasuke::reject_character_projectile_contact=&RejectMeteorContact;
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&Reset),"shield contact reset registration failed");
}
}
