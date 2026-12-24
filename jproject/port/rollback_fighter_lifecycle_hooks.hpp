// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "rollback_fighter_lifetime.hpp"
#include "rollback_health_hooks.hpp"
#include "rollback_sort_access.hpp"
#include <atomic>

namespace JStarsRollbackFighterLifecycleHooks {
enum class Kind : uint8_t { OwnerPublished, FighterPublished, FighterRetiring, OwnerRetiring };
struct Observation {
    Kind kind{};
    uint32_t actor{};
    uintptr_t registry{}, owner{}, fighter{};
    uint64_t owner_episode{}, fighter_episode{};
    uint32_t caller_return_rva{};
};
inline void (*observe)(const Observation&) noexcept{};
inline std::atomic<uint64_t> binding_rejections{}, episode_tracking_losses{};
inline std::atomic<uint64_t> non_primary_fighter_events{};

// Enabled only when the private battle backend owns the title's lifecycle
// hooks. Hold through the original routine, including indirect destructors.
struct RegistryActivity {
    JStarsRollback::ActivityGate gate;
    std::atomic<uint64_t> revision{1};
};
inline RegistryActivity* registry_activity{};
class RegistryMutation {
    std::optional<JStarsRollback::ActivityGate::NativeCall> guard_;
public:
    RegistryMutation() noexcept {
        if (auto* activity = registry_activity) {
            guard_.emplace(activity->gate);
            auto revision = activity->revision.load(std::memory_order_relaxed);
            while (revision != UINT64_MAX && !activity->revision.compare_exchange_weak(revision, revision + 1)) {}
        }
    }
};

namespace Detail {
using JStarsRollbackHealthHooks::Detail::Fetch;
using JStarsRollbackHealthHooks::Detail::FighterFactory;
using JStarsRollbackHealthHooks::Detail::FighterSlot;
using JStarsRollbackHealthHooks::Detail::FighterVtableRva;
using JStarsRollbackHealthHooks::Detail::EntityRegistryRva;
using Identity=JStarsRollbackHealthHooks::Detail::FighterIdentity;
using Witnesses = JStarsRollback::FighterLifetimeWitnesses;

constexpr size_t OwnerPublishEntry=0x8afb0, FighterPublishEntry=0x8b000;
constexpr size_t FighterRetireEntry=0x5eb40, OwnerRetireEntry=0x8a580;
constexpr uint32_t OwnerPublishCaller=0x38686, FighterPublishCaller=0x386cb;
constexpr uint32_t FighterRetireCaller=0x8aaa2, OwnerRetireCaller=0x8a906;
constexpr size_t OwnerVtableRva=0x7b34b0;
constexpr size_t JumpBytes=14;

using OwnerPublish=uintptr_t (__attribute__((sysv_abi)) *)(void*, int);
using FighterPublish=uintptr_t (__attribute__((sysv_abi)) *)(void*, int, int, const void*);
using FighterRetire=int (__attribute__((sysv_abi)) *)(void*);
using OwnerRetire=uintptr_t (__attribute__((sysv_abi)) *)(void*);

inline uintptr_t module_base{};
inline OwnerPublish original_owner_publish{};
inline FighterPublish original_fighter_publish{};
inline FighterRetire original_fighter_retire{};
inline OwnerRetire original_owner_retire{};

struct RegisteredSlot {
    uintptr_t table{}, owner{}, components{};
    uint32_t actor{};
};
struct Episode {
    uintptr_t registry{};
    std::optional<Witnesses::Owner> owner;
    std::optional<Witnesses::Fighter> fighter;
};
inline Witnesses witnesses;
inline std::array<Episode, Witnesses::ActorCapacity> episodes{};
inline SRWLOCK episode_guard=SRWLOCK_INIT;
inline std::atomic<bool> episodes_lost{};

inline void LoseEpisodes() noexcept {
    if(!episodes_lost.exchange(true,std::memory_order_release)) ++episode_tracking_losses;
}
inline void Reject() noexcept {
    ++binding_rejections;
    LoseEpisodes();
}

// Track observed episodes only. There is no interface to obtain a live pointer
// or to authorize a restore. Concurrent or contradictory witnesses end the
// episode claims for this process, while checked address records may continue.
inline void LabelEpisode(Observation& event,bool non_primary) noexcept {
    if(episodes_lost.load(std::memory_order_acquire))return;
    if(!TryAcquireSRWLockExclusive(&episode_guard)){
        LoseEpisodes();
        return;
    }
    struct Unlock { ~Unlock(){ReleaseSRWLockExclusive(&episode_guard);} } unlock;
    if(episodes_lost.load(std::memory_order_acquire))return;
    auto& entry=episodes[event.actor];
    if(event.kind==Kind::OwnerPublished){
        if(entry.owner || entry.fighter){LoseEpisodes();return;}
        entry.owner=witnesses.PublishOwner(event.actor,event.owner);
        if(!entry.owner){LoseEpisodes();return;}
        entry.registry=event.registry;
        event.owner_episode=entry.owner->generation;
        return;
    }
    if(!entry.owner)return; // A publication outside the pinned path is unknown.
    if(entry.registry!=event.registry || entry.owner->address!=event.owner){LoseEpisodes();return;}
    if(non_primary){
        // Slot six cannot simultaneously hold a primary and a non-primary
        // fighter. An unseen replacement therefore still breaks the ledger.
        if(entry.fighter)LoseEpisodes();
        return;
    }
    const auto owner_id=entry.owner->generation;
    switch(event.kind){
    case Kind::FighterPublished:
        if(entry.fighter){LoseEpisodes();return;}
        entry.fighter=witnesses.PublishFighter(*entry.owner,event.fighter);
        if(!entry.fighter){LoseEpisodes();return;}
        event.fighter_episode=entry.fighter->generation;
        break;
    case Kind::FighterRetiring:
        if(entry.fighter){
            if(entry.fighter->address!=event.fighter || !witnesses.RetireFighter(*entry.fighter)){
                LoseEpisodes();return;
            }
            event.fighter_episode=entry.fighter->generation;
            entry.fighter.reset();
        }
        break;
    case Kind::OwnerRetiring:
        if(entry.fighter || !witnesses.RetireOwner(*entry.owner)){LoseEpisodes();return;}
        entry={};
        break;
    case Kind::OwnerPublished:
        return;
    }
    event.owner_episode=owner_id;
}

inline void Report(Kind kind,uintptr_t registry,const RegisteredSlot& slot,uintptr_t fighter,
                   uint32_t caller,bool non_primary=false) noexcept {
    const auto sink=observe;
    if(!sink)return;
    Observation event{kind,slot.actor,registry,slot.owner,fighter,0,0,caller};
    LabelEpisode(event,non_primary);
    if(non_primary){
        ++non_primary_fighter_events;
        return;
    }
    if(episodes_lost.load(std::memory_order_acquire)) event.owner_episode=event.fighter_episode=0;
    sink(event);
}

inline bool ResolveSlot(uintptr_t registry,int actor,RegisteredSlot& slot) noexcept {
    uintptr_t current{};
    uint32_t capacity{};
    if(actor<0 || unsigned(actor)>=Witnesses::ActorCapacity ||
       !Fetch(module_base,EntityRegistryRva,current) || !current || current!=registry ||
       !Fetch(registry,0x98,capacity) || unsigned(actor)>=(capacity>>1) ||
       !Fetch(registry,0x90,slot.table) ||
       !Fetch(slot.table,sizeof(uintptr_t)*unsigned(actor),slot.owner))return false;
    slot.actor=static_cast<uint32_t>(actor);
    if(!slot.owner)return true;
    uintptr_t vtable{}, destructor{};
    uint32_t owner_actor{}, component_slots{};
    return Fetch(slot.owner,0,vtable) && vtable==module_base+OwnerVtableRva &&
           Fetch(vtable,8,destructor) && destructor==module_base+OwnerRetireEntry &&
           Fetch(slot.owner,8,owner_actor) && owner_actor==slot.actor &&
           Fetch(slot.owner,0x20,component_slots) && (component_slots>>1)>FighterSlot &&
           Fetch(slot.owner,0x18,slot.components) && slot.components;
}

inline bool MatchesFighter(const RegisteredSlot& owner,uintptr_t fighter,const Identity& identity) noexcept {
    uintptr_t slot{}, destructor{};
    return owner.owner && owner.components &&
           Fetch(owner.components,sizeof(uintptr_t)*FighterSlot,slot) && slot==fighter &&
           identity.vtable==module_base+FighterVtableRva &&
           identity.factory==FighterFactory && identity.owner==owner.owner && identity.self==fighter &&
           Fetch(identity.vtable,8,destructor) && destructor==module_base+0x5aba0;
}

inline bool RegisteredFighter(uintptr_t registry,uintptr_t fighter,bool& registered) noexcept {
    struct Links { uintptr_t first, last; uint32_t count; };
    uintptr_t table{};
    uint32_t capacity{};
    Links links{};
    if(!Fetch(registry,0x68,capacity) || (capacity>>1)<=FighterSlot ||
       !Fetch(registry,0x60,table) || !Fetch(table,FighterSlot*0x18,links) ||
       links.count>Witnesses::ActorCapacity*8 || fighter>UINTPTR_MAX-0x18) return false;
    const auto expected=fighter+0x18;
    auto node=links.first;
    unsigned matches{};
    uintptr_t previous{};
    for(uint32_t n=0;n<links.count;++n){
        if(!node)return false;
        // Each native intrusive node starts at fighter + 0x18.
        matches+=node==expected;
        previous=node;
        if(!Fetch(node,0,node))return false;
    }
    registered=matches==1;
    return !node && links.last==previous && matches<=1;
}

inline void ReportFighter(Kind kind,uintptr_t registry,const RegisteredSlot& slot,uintptr_t fighter,
                          const Identity& identity,uint32_t caller) noexcept {
    bool registered{};
    if(!MatchesFighter(slot,fighter,identity) || !RegisteredFighter(registry,fighter,registered) ||
       registered!=(kind==Kind::FighterPublished)){
        Reject();
        return;
    }
    // The native factory serves both primary and other roster ordinals. An
    // authenticated non-primary component is outside this observer's scope.
    Report(kind,registry,slot,fighter,caller,identity.ordinal!=0);
}

inline uintptr_t __attribute__((sysv_abi,noinline)) ObserveOwnerPublish(void* manager,int actor) {
    RegistryMutation mutation;
    if(!observe || uintptr_t(__builtin_return_address(0))!=module_base+OwnerPublishCaller ||
       actor<0 || unsigned(actor)>=Witnesses::ActorCapacity)
        return original_owner_publish(manager,actor);
    const auto registry=uintptr_t(manager);
    RegisteredSlot before{}, after{};
    const bool empty=ResolveSlot(registry,actor,before) && !before.owner;
    const auto result=original_owner_publish(manager,actor);
    if(!empty || !ResolveSlot(registry,actor,after) || !after.owner || before.table!=after.table)Reject();
    else Report(Kind::OwnerPublished,registry,after,0,OwnerPublishCaller);
    return result;
}

inline uintptr_t __attribute__((sysv_abi,noinline)) ObserveFighterPublish(void* manager,int factory,int actor,
                                                                         const void* descriptor) {
    RegistryMutation mutation;
    if(!observe || uintptr_t(__builtin_return_address(0))!=module_base+FighterPublishCaller ||
       factory!=int(FighterFactory) || actor<0 || unsigned(actor)>=Witnesses::ActorCapacity)
        return original_fighter_publish(manager,factory,actor,descriptor);
    const auto registry=uintptr_t(manager);
    RegisteredSlot before{}, after{};
    uintptr_t prior{}, fighter{};
    const bool empty=ResolveSlot(registry,actor,before) && before.owner &&
        Fetch(before.components,sizeof(uintptr_t)*FighterSlot,prior) && !prior;
    const auto result=original_fighter_publish(manager,factory,actor,descriptor);
    if(!empty || !ResolveSlot(registry,actor,after) || before.table!=after.table ||
       before.owner!=after.owner || before.components!=after.components ||
       !Fetch(after.components,sizeof(uintptr_t)*FighterSlot,fighter)){
        Reject();
    }else if(fighter){
        Identity identity{};
        if(!Fetch(fighter,0,identity))Reject();
        else ReportFighter(Kind::FighterPublished,registry,after,fighter,identity,FighterPublishCaller);
    }
    return result;
}

inline int __attribute__((sysv_abi,noinline)) ObserveFighterRetire(void* address) {
    RegistryMutation mutation;
    if(observe && uintptr_t(__builtin_return_address(0))==module_base+FighterRetireCaller){
        const auto fighter=uintptr_t(address);
        uintptr_t registry{};
        Identity identity{};
        int actor{};
        RegisteredSlot slot{};
        const bool have_owner=Fetch(fighter,0,identity) && Fetch(identity.owner,8,actor);
        if(have_owner && (actor<0 || unsigned(actor)>=Witnesses::ActorCapacity))
            return original_fighter_retire(address);
        if(have_owner && Fetch(module_base,EntityRegistryRva,registry) && ResolveSlot(registry,actor,slot) &&
           slot.owner==identity.owner){
            ReportFighter(Kind::FighterRetiring,registry,slot,fighter,identity,FighterRetireCaller);
        }else{
            Reject();
        }
    }
    return original_fighter_retire(address);
}

inline uintptr_t __attribute__((sysv_abi,noinline)) ObserveOwnerRetire(void* address) {
    RegistryMutation mutation;
    if(observe && uintptr_t(__builtin_return_address(0))==module_base+OwnerRetireCaller){
        const auto owner=uintptr_t(address);
        uintptr_t registry{};
        int actor{};
        RegisteredSlot slot{};
        const bool have_actor=Fetch(owner,8,actor);
        if(have_actor && (actor<0 || unsigned(actor)>=Witnesses::ActorCapacity))
            return original_owner_retire(address);
        if(have_actor && Fetch(module_base,EntityRegistryRva,registry) &&
           ResolveSlot(registry,actor,slot) && slot.owner==owner){
            // The component list has already been drained. Do not dereference
            // the contents of its still-published owner slot during retirement.
            Report(Kind::OwnerRetiring,registry,slot,0,OwnerRetireCaller);
        }else{
            Reject();
        }
    }
    return original_owner_retire(address);
}

inline void WriteJump(uint8_t* out,uintptr_t target){
    constexpr uint8_t bytes[]{0xff,0x25,0,0,0,0};
    std::memcpy(out,bytes,sizeof(bytes));
    std::memcpy(out+sizeof(bytes),&target,sizeof(target));
}
struct Pin {
    size_t rva;
    const char* bytes;
};
inline constexpr Pin Entries[]{
    {OwnerPublishEntry,"554889e54157415653504189f74989fe"},
    {FighterPublishEntry,"554889e541574156415541545350"},
    {FighterRetireEntry,"554889e54885ff7406488b07ff5008b8010000005dc3"},
    {OwnerRetireEntry,"554889e553504889fb488d05108f7200"},
};
inline constexpr Pin Callers[]{
    {OwnerPublishCaller-5,"e82a290500"},
    {FighterPublishCaller-5,"e835290500"},
    {FighterRetireCaller-2,"ffd0"},
    {OwnerRetireCaller-3,"ff5008"},
};
inline std::vector<uint8_t> Verify(uintptr_t base,size_t size,const Pin& pin){
    using JStarsMods::Require;
    const auto expected=JStarsMods::Hex(pin.bytes);
    Require(pin.rva<size && expected.size()<=size-pin.rva && expected.size()<=32,
            "fighter lifecycle pin outside native mapping");
    const auto* site=reinterpret_cast<const void*>(base+pin.rva);
    MEMORY_BASIC_INFORMATION region{};
    Require(VirtualQuery(site,&region,sizeof(region)) && region.State==MEM_COMMIT &&
            ((region.Protect&0xff)==PAGE_EXECUTE_READ || (region.Protect&0xff)==PAGE_EXECUTE_READWRITE ||
             (region.Protect&0xff)==PAGE_EXECUTE_WRITECOPY),"fighter lifecycle pin is not executable");
    std::array<uint8_t,32> storage{};
    // The verified title always maps these pins away from segment tails.
    Require(expected.size()<=region.RegionSize-(uintptr_t(site)-uintptr_t(region.BaseAddress)) &&
            Fetch(base,pin.rva,storage) && std::equal(expected.begin(),expected.end(),storage.begin()),
            "native fighter lifecycle instruction mismatch");
    return expected;
}
} // namespace Detail

inline void Prepare(uintptr_t base,size_t size){
    if(!observe)return;
    using namespace Detail;
    using JStarsMods::Require;
    Require(!module_base && base && size<=UINTPTR_MAX-base && size>=EntityRegistryRva+sizeof(uintptr_t),
            "invalid or repeated fighter lifecycle hook preparation");
    const auto check_overlap=[](size_t start,size_t bytes){
        const auto end=start+bytes;
        for(const auto& prior:JStarsMods::plan.patches)
            Require(!(prior.rva<end && (prior.rva>=start || prior.before.size()>start-prior.rva)),
                    "fighter lifecycle pin overlaps an existing patch");
    };
    for(const auto& pin:Callers)check_overlap(pin.rva,Verify(base,size,pin).size());
    const std::array<std::vector<uint8_t>,4> prefixes{
        Verify(base,size,Entries[0]),Verify(base,size,Entries[1]),Verify(base,size,Entries[2]),Verify(base,size,Entries[3])};
    const std::array<uintptr_t,4> callbacks{
        uintptr_t(&ObserveOwnerPublish),uintptr_t(&ObserveFighterPublish),uintptr_t(&ObserveFighterRetire),
        uintptr_t(&ObserveOwnerRetire)};
    constexpr std::array names{"owner-publish","fighter-publish","fighter-retire","owner-retire"};
    std::array<JStarsMods::Patch,4> patches{};
    for(size_t i=0;i<patches.size();++i){
        const auto start=Entries[i].rva;
        check_overlap(start,prefixes[i].size());
        std::vector<uint8_t> after(prefixes[i].size(),0x90);
        WriteJump(after.data(),callbacks[i]);
        patches[i]={std::string("diagnostic:fighter-lifecycle:")+names[i],start,prefixes[i],std::move(after)};
    }

    // The publication prefixes are position independent. The fighter deleter
    // is one closed body whose internal branches are retained. The owner
    // destructor's RIP-relative LEA is relocated to a MOV of the same address.
    constexpr size_t Stride=64;
    std::array<uint8_t,Stride*4> code{};
    for(size_t i=0;i<3;++i)
        std::memcpy(code.data()+Stride*i,prefixes[i].data(),prefixes[i].size());
    for(size_t i=0;i<2;++i)
        WriteJump(code.data()+Stride*i+prefixes[i].size(),base+Entries[i].rva+prefixes[i].size());
    constexpr size_t LeaOffset=9;
    auto* owner_code=code.data()+Stride*3;
    std::memcpy(owner_code,prefixes[3].data(),LeaOffset);
    constexpr uint8_t mov[]{0x48,0xb8};
    const auto owner_vtable_prefix=base+OwnerVtableRva-0x10;
    std::memcpy(owner_code+LeaOffset,mov,sizeof(mov));
    std::memcpy(owner_code+LeaOffset+sizeof(mov),&owner_vtable_prefix,sizeof(owner_vtable_prefix));
    WriteJump(owner_code+LeaOffset+sizeof(mov)+sizeof(owner_vtable_prefix),
              base+OwnerRetireEntry+prefixes[3].size());

    JStarsMods::plan.patches.reserve(JStarsMods::plan.patches.size()+patches.size());
    auto* code_page=static_cast<uint8_t*>(VirtualAlloc(nullptr,code.size(),MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    Require(code_page,"fighter lifecycle trampoline allocation failed");
    std::memcpy(code_page,code.data(),code.size());
    DWORD old{};
    if(!VirtualProtect(code_page,code.size(),PAGE_EXECUTE_READ,&old) ||
       !FlushInstructionCache(GetCurrentProcess(),code_page,code.size())){
        VirtualFree(code_page,0,MEM_RELEASE);
        throw std::runtime_error("fighter lifecycle trampoline sealing failed");
    }
    // Retain the trampolines for process lifetime.
    original_owner_publish=JStarsGuest::Cast<OwnerPublish>(code_page);
    original_fighter_publish=JStarsGuest::Cast<FighterPublish>(code_page+Stride);
    original_fighter_retire=JStarsGuest::Cast<FighterRetire>(code_page+Stride*2);
    original_owner_retire=JStarsGuest::Cast<OwnerRetire>(code_page+Stride*3);
    module_base=base;
    for(auto& patch:patches)JStarsMods::plan.patches.push_back(std::move(patch));
}
}
