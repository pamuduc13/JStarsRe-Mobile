// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include <numbers>
#include "replus_justaway.hpp"
#include "replus_dash.hpp"

namespace JStarsAceSasuke {
using JStarsMotionProbe::Field;
using Vector=std::array<float,4>;
using Lookup=const void*(__attribute__((sysv_abi))*)(int);
using Character=int(__attribute__((sysv_abi))*)(int);
using Elapsed=float(__attribute__((sysv_abi))*)(const void*);
using SetFloat=void(__attribute__((sysv_abi))*)(int,float);
using SetVector=void(__attribute__((sysv_abi))*)(int,const float*);
inline constexpr int Ace=1,Sasuke=5,FireFist=89,Ultimate=108,FireBullets=111;
inline constexpr float FistCommit=12.f/60.f,FistTapLaunch=39.f/60.f;
inline constexpr float FistTapRecovery=(107.f-39.f)/60.f;
inline constexpr unsigned BurnFrames=280;
inline constexpr int UltimateDamage=124500*5/4;
inline constexpr int BurnDamage=10000;
inline uintptr_t image{};
inline JStarsTraining::EntryHook projectile_spawn,projectile_phase,projectile_update,projectile_contact;
inline void (*before_track)(const void*,const void*){};
inline float (*before_scale)(const void*){},(*before_clock)(const void*){};
inline void (*before_motion)(void*){};
inline void (*before_battle_tick)(const void*,bool){};
inline void (*before_tag_reset)(){};

template<class T> auto Native(uintptr_t rva){return JStarsGuest::Cast<T>(image+rva);}
template<class T> void Put(void* object,size_t offset,T value){
    std::memcpy(static_cast<unsigned char*>(object)+offset,&value,sizeof(value));
}

enum class FistMode {None,Undecided,Tap,Held};
struct Cast {
    const void* fighter{};
    const void* context{};
    const void* pose{};
    FistMode fist{};
    bool ultimate_active{};
    uint32_t paid_victims{};
    float startup_scale=1.f,scale=1.f;
};
struct Slot {
    std::mutex mutex;
    Cast cast;
    std::atomic<const void*> animation{};
};
inline std::array<Slot,JStarsMotionProbe::battle_entity_slots> slots;
inline std::atomic<uint32_t> ultimate_start_mask{};

struct Burn {
    const void* fighter{};
    const void* flame{};
    unsigned ticks{};
    int attack_owner{-1};
};
inline std::array<Burn,JStarsMotionProbe::battle_entity_slots> burns;
inline std::mutex burn_mutex;
inline std::atomic<uint32_t> active_burns{};

inline void ResetBurns(){
    std::scoped_lock lock(burn_mutex);
    burns={};
    active_burns=0;
}

inline void ResetTag(){
    ResetBurns();
    if(before_tag_reset)before_tag_reset();
}

inline int Action(const void* context){
    const auto* graph=Field<const void*>(context,0x30);
    const auto* row=graph?Field<const void*>(graph,0x50):nullptr;
    return row?Field<int>(row,0):-1;
}

inline void StartUltimate(Cast& cast,const void* fighter,int id){
    if(cast.fighter!=fighter){cast={};cast.fighter=fighter;}
    if(cast.ultimate_active)return;
    cast.ultimate_active=true;
    cast.paid_victims=0;
    ultimate_start_mask.fetch_or(1u<<id,std::memory_order_relaxed);
}

inline void (*reset_extra_character_state)(){};
inline void Reset(){
    if(reset_extra_character_state)reset_extra_character_state();
    ResetBurns();
    ultimate_start_mask=0;
    for(auto& slot:slots){
        std::scoped_lock lock(slot.mutex);
        slot.cast={};
        slot.animation=nullptr;
    }
}

inline bool HeldCircle(int id){
    const auto* input=JStarsMotionProbe::LocalBattleInput(id);
    // The battle input cache contains the synchronized Circle command and
    // its Up/Down variants, even when the player's stick changes direction.
    return input && Field<int>(input,0x20c)==id &&
        (Field<uint32_t>(input,0x21c)&((1u<<17)|(1u<<18)|(1u<<19)));
}

inline float TapStartup(float seconds,float rate){
    const float target=FistTapLaunch-seconds;
    const float native=62.f/(60.f*rate)-seconds;
    return target>0.f && native>0.f?native/target:1.f;
}

inline float TapRecovery(int clip){
    // The same recovery budget covers the 46+50 ground and 46+10 air clips.
    // Air Fire Fist can still transition into the ordinary landing animation.
    return (clip>=314?56.f:96.f)/(60.f*FistTapRecovery);
}

inline void Track(const void* runner,const void* context){
    if(before_track)before_track(runner,context);
    const auto id=static_cast<unsigned>(Field<int>(context,8));
    if(id>=slots.size())return;
    const auto* model=static_cast<const unsigned char*>(runner)-0x7c0;
    const int action=Action(context);
    auto& slot=slots[id];
    if(action!=FireFist && action!=Ultimate && !slot.animation.load(std::memory_order_relaxed)){
        // Ultimate latches the startup edge independently of the animation
        // pointer. Non-ultimate phase changes clear the edge on the actor tick.
        return;
    }
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
    if(!fighter || Field<int>(fighter,0x3c)!=Ace ||
       JStarsMotionProbe::LandingComponent(id,3,0x7b1340)!=model)return;
    const auto* pose=Field<const void*>(context,0x50);
    const int clip=pose?Field<int16_t>(pose,0):-1;
    std::scoped_lock lock(slot.mutex);
    auto& cast=slot.cast;
    if(cast.fighter!=fighter){cast={};cast.fighter=fighter;}
    if(action==Ultimate && clip==365)StartUltimate(cast,fighter,id);
    cast.scale=1.f;
    if(action!=FireFist || clip<310 || clip>315){
        cast.fist=FistMode::None;
        cast.pose=nullptr;
        slot.animation=nullptr;
        return;
    }
    const bool startup=clip==310 || clip==313;
    if(startup && (cast.context!=context || cast.pose!=pose || cast.fist==FistMode::None)){
        cast.fist=FistMode::Undecided;
        cast.startup_scale=1.f;
    }
    cast.context=context;
    cast.pose=pose;
    if(startup && cast.fist==FistMode::Undecided){
        const float seconds=Native<Elapsed>(0x2f2c50)(static_cast<const unsigned char*>(context)+0x10);
        if(seconds+0.00001f>=FistCommit){
            cast.fist=FistMode::Held;
        }else if(!HeldCircle(id)){
            cast.fist=FistMode::Tap;
            cast.startup_scale=TapStartup(seconds,Field<float>(pose,20));
        }
        if(cast.fist!=FistMode::Undecided)
            std::printf("JSTARS_COMBAT ace-fire-fist actor=%u route=%s mode=%s startup_rate=%.3f\n",
                id,clip==313?"air":"ground",cast.fist==FistMode::Held?"hold":"tap",cast.startup_scale);
    }
    if(cast.fist==FistMode::Tap)cast.scale=startup?cast.startup_scale:TapRecovery(clip);
    using State=const void*(__attribute__((sysv_abi))*)(const void*);
    const auto* animation=Native<Lookup>(0x3cec0)(id);
    slot.animation=animation?Native<State>(0x321ef0)(animation):nullptr;
}

inline float AnimationScale(const void* state){
    const float inherited=before_scale?before_scale(state):1.f;
    if(!state)return inherited;
    for(auto& slot:slots){
        if(slot.animation.load(std::memory_order_relaxed)!=state)continue;
        std::scoped_lock lock(slot.mutex);
        if(slot.animation!=state)continue;
        const auto& cast=slot.cast;
        return cast.pose==Field<const void*>(cast.context,0x50)?inherited*cast.scale:inherited;
    }
    return inherited;
}

inline float ClockScale(const void* context){
    const float inherited=before_clock?before_clock(context):1.f;
    if(Field<uintptr_t>(context,0)!=image+0x7aef10)return inherited;
    const auto id=static_cast<unsigned>(Field<int>(context,8));
    if(id>=slots.size() || !slots[id].animation.load(std::memory_order_relaxed))return inherited;
    auto& slot=slots[id];
    std::scoped_lock lock(slot.mutex);
    const auto& cast=slot.cast;
    return cast.context==context && cast.pose==Field<const void*>(context,0x50)?
        inherited*cast.scale:inherited;
}

inline bool ChargedFist(int id){
    if(static_cast<unsigned>(id)>=slots.size())return false;
    auto& slot=slots[id];
    std::scoped_lock lock(slot.mutex);
    if(slot.cast.fist!=FistMode::Held)return false;
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
    const auto* context=slot.cast.context;
    return fighter && fighter==slot.cast.fighter && context && Action(context)==FireFist;
}

inline bool IsUltimateImpact(const void* hit){
    if(Field<int>(hit,0x84)==Ultimate)return true;
    if(Field<int>(hit,0x0c)!=1)return false;
    const auto* row=Field<const unsigned char*>(hit,0xa8);
    if(!row)return false;
    // The native cinematic can publish its projectiles after selecting a
    // different action phase. Identify only Ace's authored damaging rows.
    switch(JStarsMotionProbe::SaikiAssetFingerprint(row,232)){
    case 0xe3f59a8d3c5799c0ULL: case 0x9eda1ef329da151fULL:
    case 0x1b30961711c5cc58ULL: case 0xd585f6e271b149fdULL:
    case 0x3c3e07da85462c32ULL: case 0xc98019e3c79d8bbfULL:
    case 0x5e01fa57680b535eULL: case 0x726cb83b2fec4977ULL:
        return true;
    default:return false;
    }
}

inline bool IsDelayedAceUltimate(const void* hit) {
    if (Field<int>(hit, 0x0c) != 1) return false;
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(Field<int>(hit, 0));
    return fighter && Field<int>(fighter, 0x3c) == Ace && IsUltimateImpact(hit);
}

inline void NormalizeUltimate(int& damage,int& recoverable,const void* hit,const void* victim){
    if(damage<=0 || Field<int>(hit,0x14)!=1)return;
    const int source=Field<int>(hit,0);
    if(static_cast<unsigned>(source)>=slots.size())return;
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(source);
    if(!fighter || Field<int>(fighter,0x3c)!=Ace || !IsUltimateImpact(hit) || !victim ||
       Field<uintptr_t>(victim,0)!=image+0x7b1620)return;
    const auto* owner=Field<const void*>(victim,0x10);
    const auto target=static_cast<unsigned>(owner?Field<int>(owner,8):-1);
    const int base_damage=Field<int>(hit,0x64);
    if(target>=slots.size() || base_damage<=0)return;
    auto& slot=slots[source];
    std::scoped_lock lock(slot.mutex);
    if(JStarsMotionProbe::FindFighterComponent(target)!=victim)return;
    // Projectile damage may be resolved before this worker observes Ace's
    // startup pose. Keep one budget per cast even when that frame is missed.
    if(slot.cast.fighter!=fighter){slot.cast={};slot.cast.fighter=fighter;}
    if(!slot.cast.ultimate_active && Native<Character>(0x3fbe0)(source)==Ultimate)
        StartUltimate(slot.cast,fighter,source);
    const uint32_t mask=1u<<target;
    if(slot.cast.paid_victims&mask){
        damage=0;recoverable=0;
        return;
    }
    slot.cast.paid_victims|=mask;
    // Use this target's native damage modifier. The confirmed 30 Hz complete
    // hit is 120,000 + 3 x 1,500 before the requested 25% bonus.
    const auto reference=int64_t(base_damage)*100;
    damage=static_cast<int>(int64_t(damage)*UltimateDamage/reference);
    recoverable=std::min(damage,static_cast<int>(int64_t(recoverable)*UltimateDamage/reference));
    std::printf("JSTARS_COMBAT ace-ultimate actor=%d target=%u authored=%d damage=%d\n",
                source,target,base_damage,damage);
    JStarsLatency::Record("ace_ultimate_damage",source,target,damage);
}

inline int TagCaller(int id){
    return JStarsJustaway::ActiveTagFighter(id,
        JStarsTraining::Live::tag_active_pair.load(std::memory_order_relaxed));
}

inline void FaceFireBullets(void* actor){
    if(before_motion)before_motion(actor);
    const int action=Field<int>(actor,0xb4);
    const int id=Field<int>(actor,8);
    if(action!=Ultimate && static_cast<unsigned>(id)<slots.size() &&
       (ultimate_start_mask.load(std::memory_order_relaxed)&(1u<<id))){
        auto& slot=slots[id];
        std::scoped_lock lock(slot.mutex);
        slot.cast.ultimate_active=false;
        ultimate_start_mask.fetch_and(~(1u<<id),std::memory_order_relaxed);
    }
    if(action!=FireBullets)return;
    const int caller=TagCaller(id);
    if(caller<0 || caller==id || Native<Character>(0x3cd40)(id)!=Ace)return;
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
    if(!fighter)return;
    const int target=JStarsJustaway::AimTarget(id,Field<int>(fighter,0x28),FireBullets,-1);
    auto* transform=const_cast<void*>(JStarsMotionProbe::LandingComponent(id,0,0x7b1840));
    if(!transform || target<0)return;
    alignas(16) Vector point{};
    using Position=int(__attribute__((sysv_abi))*)(float*,int);
    if(!Native<Position>(0x3d1d0)(point.data(),target))return;
    const auto position=Field<Vector>(transform,0x90);
    alignas(16) auto angles=Field<Vector>(transform,0xc0);
    const float x=point[0]-position[0],z=point[2]-position[2];
    const float step=Field<float>(actor,0xbe4);
    if(!std::isfinite(x) || !std::isfinite(z) || !std::isfinite(angles[1]) ||
       !(std::hypot(x,z)>.01f) || !(step>0.f && step<=.1f))return;
    constexpr float pi=std::numbers::pi_v<float>;
    const float delta=std::remainder(std::atan2(x,z)-angles[1],2*pi);
    const float limit=3*pi*step;
    angles[1]+=std::clamp(delta,-limit,limit);
    using Rotation=void(__attribute__((sysv_abi))*)(void*,const float*);
    Native<Rotation>(0x625b0)(transform,angles.data());
}

using ProjectileRow=std::array<unsigned char,232>;
enum class RowKind {Fist,BurnStartup,BurnDamage};
struct Tuning {
    uint64_t fingerprint;
    RowKind kind;
    ProjectileRow copy{};
    std::once_flag ready;
};
inline Tuning tuning[]{
    {0x7e5e99c93b9b15bULL,RowKind::Fist}, // 20: ground launch
    {0x4a5ca35a9cead033ULL,RowKind::Fist},
    {0x9fce928b762c424aULL,RowKind::Fist},
    {0x623489a85f967018ULL,RowKind::Fist},
    {0x72e38c4408130832ULL,RowKind::Fist},
    {0x3190d26fc4b8279aULL,RowKind::Fist}, // 25: air launch
    {0xb72853262a06f69aULL,RowKind::Fist},
    {0xac45089847a39013ULL,RowKind::Fist},
    {0x1988efed69fceaddULL,RowKind::Fist},
    {0xdd662117a8ebaeabULL,RowKind::Fist},
    {0x567bee7f9b87d835ULL,RowKind::Fist}, // 55: alternate grounded route
    {0x61a2f06946be5b93ULL,RowKind::Fist},
    {0x241dd3122d7002ceULL,RowKind::Fist},
    {0x16572834cd6d55e9ULL,RowKind::BurnStartup},
    {0xde85a2e12a055d6cULL,RowKind::BurnDamage},
};

inline Tuning* FindTuning(const void* record,RowKind kind){
    if(!record || Field<int16_t>(record,2)!=(kind==RowKind::Fist?12:13))return nullptr;
    const auto hash=JStarsMotionProbe::SaikiAssetFingerprint(
        static_cast<const unsigned char*>(record),ProjectileRow{}.size());
    for(auto& entry:tuning)if(entry.kind==kind && entry.fingerprint==hash)return &entry;
    return nullptr;
}

inline bool IsCopy(const void* record,RowKind kind){
    for(const auto& entry:tuning)if(entry.kind==kind && record==entry.copy.data())return true;
    return false;
}

inline ProjectileRow Tune(const void* original,RowKind kind){
    ProjectileRow result;
    std::memcpy(result.data(),original,result.size());
    if(kind==RowKind::Fist){
        // The native sweep multiplies its length by +8c. Scale the two shape
        // dimensions and keep that ratio so the sweep scales only once.
        for(size_t field:{0x84u,0x88u})
            Put(result.data(),field,2.f*Field<float>(original,field));
        const auto damage=Field<int16_t>(original,0x9c);
        Put(result.data(),0x9c,static_cast<int16_t>(damage*3/2));
    }else{
        // Both ignition phases can make first contact. Keep the native
        // effect attached through the phase change and let the burn own HP ticks.
        Put(result.data(),0x3a,int16_t{2});
        if(kind==RowKind::BurnStartup)
            Put(result.data(),0xe6,uint8_t(Field<uint8_t>(original,0xe6)|4));
    }
    return result;
}

inline const void* Replacement(const void* original,RowKind kind){
    auto* entry=FindTuning(original,kind);
    if(!entry)return original;
    std::call_once(entry->ready,[&]{entry->copy=Tune(original,kind);});
    return entry->copy.data();
}

inline const void* StartRecord(const void* projectile,const void* record){
    const int effect=Field<int16_t>(record,2);
    if(effect!=12 && effect!=13)return record;
    const int id=Field<int>(projectile,8);
    if(static_cast<unsigned>(id)>=slots.size())return record;
    if(effect==12 && ChargedFist(id)){
        const auto* charged=Replacement(record,RowKind::Fist);
        if(charged!=record)std::printf("JSTARS_COMBAT ace-fire-fist-projectile actor=%d authored=%d charged=%d\n",
            id,Field<int16_t>(record,0x9c),Field<int16_t>(charged,0x9c));
        return charged;
    }
    if(effect==13 && TagCaller(id)>=0 && TagCaller(id)!=id && Native<Character>(0x3cd40)(id)==Sasuke){
        // The row itself identifies the native assist. The current model
        // action can change before deferred projectile creation is delivered.
        const auto* intro=Replacement(record,RowKind::BurnStartup);
        const auto* result=intro!=record?intro:Replacement(record,RowKind::BurnDamage);
        if(result!=record)std::printf("JSTARS_COMBAT sasuke-ignition actor=%d\n",id);
        return result;
    }
    return record;
}

inline bool IsBurn(const void* projectile){
    const auto* row=Field<const void*>(projectile,0x38);
    return IsCopy(row,RowKind::BurnStartup) || IsCopy(row,RowKind::BurnDamage);
}

inline int BurnVictim(const void* projectile){
    return Field<int>(projectile,0x258)>=0?Field<int>(projectile,0x254):-1;
}

inline int __attribute__((sysv_abi)) ChangeRecord(void* projectile,const void* record){
    using Change=int(__attribute__((sysv_abi))*)(void*,const void*);
    const auto* previous=Field<const void*>(projectile,0x38);
    if(IsCopy(previous,RowKind::Fist))record=Replacement(record,RowKind::Fist);
    if(IsBurn(projectile))record=Replacement(record,RowKind::BurnDamage);
    return JStarsGuest::Cast<Change>(projectile_phase.Original())(projectile,record);
}

inline void (*adjust_spawn_packet)(void*,const void*,const void*,const void*){};
inline int __attribute__((sysv_abi)) Spawn(void* packet,void* control,const void* record,
                                          const void* transform,const void* parent){
    using SpawnFn=int(__attribute__((sysv_abi))*)(void*,void*,const void*,const void*,const void*);
    const int result=JStarsGuest::Cast<SpawnFn>(projectile_spawn.Original())(
        packet,control,record,transform,parent);
    if(result<0 || !transform)return result;
    if(adjust_spawn_packet)adjust_spawn_packet(packet,record,transform,parent);
    if(!FindTuning(record,RowKind::Fist))return result;
    using Entity=int(__attribute__((sysv_abi))*)(const void*);
    if((parent && IsCopy(Field<const void*>(parent,0x38),RowKind::Fist)) ||
       ChargedFist(Native<Entity>(0x8a3a0)(transform))){
        // 3e820 passes this scale to the native effect constructor.
        Put(packet,0x60,2.f*Field<float>(packet,0x60));
    }
    return result;
}

inline void ArmBurn(const void* projectile,int target){
    if(static_cast<unsigned>(target)>=burns.size())return;
    const auto* victim=JStarsMotionProbe::FindFighterComponent(target);
    if(!victim || Field<int>(victim,0xac)<=0)return;
    const int source=Field<int>(projectile,8);
    {
        std::scoped_lock lock(burn_mutex);
        burns[target]={victim,projectile,0,TagCaller(source)};
        active_burns.fetch_or(1u<<target,std::memory_order_relaxed);
    }
    std::printf("JSTARS_COMBAT sasuke-burn-started actor=%d target=%d frames30=%u\n",source,target,BurnFrames);
    JStarsLatency::Record("sasuke_amaterasu_attached",source,target,BurnFrames);
}

inline bool OwnsFlame(int target,const void* projectile){
    if(static_cast<unsigned>(target)>=burns.size())return false;
    std::scoped_lock lock(burn_mutex);
    return burns[target].flame==projectile;
}

inline void __attribute__((sysv_abi)) Contact(void* receiver,const void* moving,const void* other){
    auto* projectile=Field<void*>(moving,0x28);
    const bool ignition=projectile && IsBurn(projectile) && BurnVictim(projectile)<0;
    using ContactFn=void(__attribute__((sysv_abi))*)(void*,const void*,const void*);
    JStarsGuest::Cast<ContactFn>(projectile_contact.Original())(receiver,moving,other);
    if(ignition)ArmBurn(projectile,BurnVictim(projectile));
}

inline bool (*keep_tagged_projectile)(const void*,const void*){};
inline bool (*reject_character_projectile_contact)(const void*,int){};

inline void __attribute__((sysv_abi)) RetireWithOwner(void* projectile){
    const auto* record=Field<const void*>(projectile,0x38);
    if(!record || Field<int>(projectile,0x1c)!=0 || Field<int>(projectile,0x14)<0)return;
    if(IsBurn(projectile) && OwnsFlame(BurnVictim(projectile),projectile))return;
    if(keep_tagged_projectile && keep_tagged_projectile(projectile,record))return;
    if((Field<uint8_t>(record,0xe4)&0x10) || Field<int>(projectile,0x18)!=0)
        Put(projectile,0x20,1);
}

inline int __attribute__((sysv_abi)) RejectRepeat(const void* projectile,int candidate){
    if(reject_character_projectile_contact && reject_character_projectile_contact(projectile,candidate))return 1;
    // Keep the native permanent repeat entry for this victim so the first
    // hit can finish resolving even if its attachment was published first.
    if(IsBurn(projectile)){
        const int victim=BurnVictim(projectile);
        if(victim>=0 && victim!=candidate)return 1;
    }
    using Contains=int(__attribute__((sysv_abi))*)(const void*,int);
    return Native<Contains>(0x33a60)(static_cast<const unsigned char*>(projectile)+0x150,candidate);
}

inline void TrackFireBullet(void* projectile,const void* record){
    const int effect=Field<int>(projectile,0x14);
    if(effect<0 || Field<int16_t>(record,2)!=11 || Field<float>(record,0xc)<=0.f ||
       Field<int>(projectile,0x270)!=FireBullets || Field<int>(projectile,0x2c)!=0 ||
       Field<int>(projectile,0x1c)!=0)return;
    const int id=Field<int>(projectile,8);
    const int caller=TagCaller(id);
    if(caller<0 || caller==id || Native<Character>(0x3cd40)(id)!=Ace)return;
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
    if(!fighter)return;
    const int target=JStarsJustaway::AimTarget(id,Field<int>(fighter,0x28),FireBullets,
        Field<int>(projectile,0xc));
    Put(projectile,0x10,target);
    Native<SetFloat>(0x245190)(effect,target>=0?240.f:0.f);
}

inline void AdvanceBurns(unsigned hz){
    const uint32_t active=active_burns.load(std::memory_order_relaxed);
    if(!active)return;
    const unsigned duration=BurnFrames*hz/30;
    for(unsigned target=0;target<burns.size();++target){
        const uint32_t mask=1u<<target;
        if(!(active&mask))continue;
        auto* victim=const_cast<void*>(JStarsMotionProbe::FindFighterComponent(target));
        unsigned second{};
        int owner=-1;
        {
            std::scoped_lock lock(burn_mutex);
            auto& burn=burns[target];
            if(!victim || burn.fighter!=victim || Field<int>(victim,0xac)<=0 || ++burn.ticks>=duration){
                burn={};
                active_burns.fetch_and(~mask,std::memory_order_relaxed);
                continue;
            }
            if(burn.ticks%hz==0){second=burn.ticks/hz;owner=burn.attack_owner;}
        }
        if(!second)continue;
        // Target-owned damage survives projectile retirement and uses the
        // native health path without a second collision or hit reaction.
        using Damage=int(__attribute__((sysv_abi))*)(void*,int,int);
        const int previous=Field<int>(victim,0xac);
        const int amount=JStarsBurstTypes::ActiveType(owner)==JStarsBurstTypes::Type::Triumph?
            JStarsBurstTypes::ScaleDamage(BurnDamage,125):BurnDamage;
        Native<Damage>(0x5dfa0)(victim,amount,amount);
        std::printf("JSTARS_COMBAT sasuke-burn-tick target=%u second=%u hp=%d->%d\n",
            target,second,previous,Field<int>(victim,0xac));
    }
}

inline void BattleTick(const void* scheduler,bool active){
    if(before_battle_tick)before_battle_tick(scheduler,active);
    if(active)AdvanceBurns(JStarsRate::mode);
}

inline void (*before_projectile_tick)(void*,const void*){};
using NativeProjectileTick=void(__attribute__((sysv_abi))*)(void*,int);
inline void (*observe_projectile_tick)(void*,int,NativeProjectileTick){};
inline void __attribute__((sysv_abi)) TickProjectileBody(void* projectile,int advance){
    const auto original=JStarsGuest::Cast<NativeProjectileTick>(projectile_update.Original());
    const auto* record=Field<const void*>(projectile,0x38);
    if(!advance || !record){original(projectile,advance);return;}
    if(before_projectile_tick)before_projectile_tick(projectile,record);
    TrackFireBullet(projectile,record);
    const int target=IsBurn(projectile)?BurnVictim(projectile):-1;
    if(target>=0 && !OwnsFlame(target,projectile))Put(projectile,0x20,1);
    original(projectile,advance);
}
inline void __attribute__((sysv_abi)) TickProjectile(void* projectile,int advance){
    if(observe_projectile_tick)observe_projectile_tick(projectile,advance,&TickProjectileBody);
    else TickProjectileBody(projectile,advance);
}

inline void Prepare(uintptr_t base,size_t size){
    if(!JStarsMotionProbe::fast_r2_animations)return;
    image=base;
    using namespace JStarsMotionProbe;
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&Reset),"Ace combat reset registration");
    before_track=track_extra_animation;track_extra_animation=&Track;
    before_scale=extra_animation_scale;extra_animation_scale=&AnimationScale;
    before_clock=action_clock_scale;action_clock_scale=&ClockScale;
    before_motion=after_motion;after_motion=&FaceFireBullets;
    before_battle_tick=JStarsTraining::Live::observe_battle_tick;
    JStarsTraining::Live::observe_battle_tick=&BattleTick;
    before_tag_reset=JStarsTraining::Live::reset_tag_assists;
    JStarsTraining::Live::reset_tag_assists=&ResetTag;
    replace_projectile_record=&StartRecord;
    adjust_resolved_damage=&NormalizeUltimate;
    JStarsBurstTypes::delayed_ultimate_contact = &IsDelayedAceUltimate;
    const auto add=[&](JStarsTraining::EntryHook& hook,size_t rva,const char* expected,uintptr_t callback){
        auto patch=hook.Prepare(base,size,rva,JStarsMods::Hex(expected),callback);
        patch.owner="replus:ace-and-sasuke";
        JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(projectile_spawn,0x41590,"554889e54157415641554154534881ecd8080000",
        JStarsGuest::Address(&Spawn));
    add(projectile_phase,0x81870,"554889e54157415641554154534881ece8070000",
        JStarsGuest::Address(&ChangeRecord));
    add(projectile_contact,0x80b80,"554889e54157415641554154534881ece8000000",
        JStarsGuest::Address(&Contact));
    add(projectile_update,0x7ec20,"554889e54157415641554154534881ecc8000000",
        JStarsGuest::Address(&TickProjectile));
    const auto replace=[](size_t rva,const char* prefix,uintptr_t callback){
        auto expected=JStarsMods::Hex(prefix);
        auto bytes=JStarsMods::Hex("ff25000000000000000000000000");
        bytes.resize(expected.size(),0x90);
        std::memcpy(bytes.data()+6,&callback,sizeof(callback));
        JStarsMods::plan.patches.push_back({"replus:amaterasu-target-and-lifetime",rva,
            std::move(expected),std::move(bytes)});
    };
    // These are whole native leaf functions. No relative branch is relocated.
    replace(0x81520,"488b47384885c07422837f1c00751c837f14007816",JStarsGuest::Address(&RetireWithOwner));
    replace(0x81550,"4881c750010000e90425fbff0f1f4000",JStarsGuest::Address(&RejectRepeat));
}
}
