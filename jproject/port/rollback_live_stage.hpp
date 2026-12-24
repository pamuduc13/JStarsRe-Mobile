// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_native_stage_graph.hpp"
#include "rollback_stage_actor_pose.hpp"
#include "rollback_stage_actor_queue.hpp"
#include "rollback_world_writers.hpp"

namespace JStarsRollback::LiveStage {
using WorldWriters::Guard;
using JStarsRollbackClockHooks::Detail::Fetch;
using MapLoad=void (__attribute__((sysv_abi)) *)(void*,const void*);
using BindWorld=void (__attribute__((sysv_abi)) *)(void*);

struct Episode {
    uintptr_t world{},managers{};
    uint64_t generation{};
    uint32_t map{};
    bool operator==(const Episode&)const=default;
};
inline constexpr uintptr_t WorldVtable=0x7cf1f0;
inline uintptr_t title{};
inline std::mutex ledger_mutex;
inline Episode published;
struct Mutation {
    Episode prior;
    uint64_t generation{};
    unsigned writers{};
};
inline Mutation pending;
inline uint64_t generation{},map_generation{};
inline int loading_map=-1;

inline void Load(void* loader,const void* request,MapLoad original){
    ActivityGate::NativeCall writer(world_access);
    int map=-1;
    Fetch(uintptr_t(request),0,map);
    {
        std::lock_guard lock(ledger_mutex);
        published={};
        pending={};
        if(generation!=UINT64_MAX)++generation;
        map_generation=generation;
        loading_map=map;
    }
    original(loader,request);
}

inline void Publish(void* world,BindWorld original){
    ActivityGate::NativeCall writer(world_access);
    uint64_t map_token{};
    {
        std::lock_guard lock(ledger_mutex);
        map_token=map_generation;
    }
    original(world);
    std::lock_guard lock(ledger_mutex);
    if(map_token!=map_generation||loading_map<0||generation==UINT64_MAX)return;
    uintptr_t table{},managers{};
    if(!Fetch(uintptr_t(world),0,table)||table!=title+WorldVtable||!Fetch(uintptr_t(world),0x91d0,managers))return;
    pending={};
    published={uintptr_t(world),managers,++generation,uint32_t(loading_map)};
}

class GraphMutation {
    uint64_t token_{};
public:
    explicit GraphMutation(uintptr_t world){
        std::lock_guard lock(ledger_mutex);
        const auto owner=pending.writers?pending.prior.world:published.world;
        if(!owner||(world&&world!=owner))return;
        if(generation==UINT64_MAX||pending.writers==UINT32_MAX){
            pending={};
            published={};
            return;
        }
        if(!pending.writers)pending={std::exchange(published,Episode{}),++generation,0};
        ++pending.writers;
        token_=pending.generation;
    }
    GraphMutation(const GraphMutation&)=delete;
    ~GraphMutation(){
        std::lock_guard lock(ledger_mutex);
        // A new map publication or actual world retirement clears this
        // transaction. A nested registry writer only delays its completion.
        if(!token_||pending.generation!=token_||!pending.writers||--pending.writers)return;
        const auto mutation=std::exchange(pending,Mutation{});
        const auto& old=mutation.prior;
        if(generation==UINT64_MAX)return;
        uintptr_t type{},managers{};
        if(Fetch(old.world,0,type)&&type==title+WorldVtable&&Fetch(old.world,0x91d0,managers))
            published={old.world,managers,mutation.generation,old.map};
    }
};
inline Episode Current(){
    std::lock_guard lock(ledger_mutex);
    return published;
}

inline void __attribute__((sysv_abi)) BindVanilla(void* world){
    Publish(world,Guard<0x235070,void,void*>::original);
}
inline uintptr_t __attribute__((sysv_abi)) RegisterManager(void* world,void* manager){
    ActivityGate::NativeCall writer(world_access);
    const GraphMutation mutation{uintptr_t(world)};
    return Guard<0x234c50,uintptr_t,void*,void*>::original(world,manager);
}
inline void __attribute__((sysv_abi)) RetireManager(void* world,void* manager){
    ActivityGate::NativeCall writer(world_access);
    const GraphMutation mutation{uintptr_t(world)};
    Guard<0x234e10,void,void*,void*>::original(world,manager);
}
inline void __attribute__((sysv_abi)) Retire(void* world){
    ActivityGate::NativeCall writer(world_access);
    {
        std::lock_guard lock(ledger_mutex);
        const auto address=uintptr_t(world);
        if(address&&address==(pending.writers?pending.prior.world:published.world)){
            pending={};
            published={};
            if(generation!=UINT64_MAX)++generation;
        }
    }
    Guard<0x235eb0,void,void*>::original(world);
}

inline void RetireBreakActor(void* actor,BindWorld retire){
    ActivityGate::NativeCall writer(world_access);
    uintptr_t table{};
    uint32_t state{};
    if(Fetch(uintptr_t(actor),0,table)&&(table==title+0x7ce090||table==title+0x7ce130)&&
       Fetch(uintptr_t(actor),0x140,state)&&state){
        // The pinned phase-one callback only resets the actor pose and
        // moves a queue row; with no models it does not alter scene topology.
        if(state==1&&ResidentBreakRetirement(title,uintptr_t(actor))){
            retire(actor);
            return;
        }
        const GraphMutation mutation{0};
        retire(actor);
    }else retire(actor);
}

inline void Prepare(uintptr_t image,size_t size,bool has_world_bind){
    title=image;
    Guard<0x2180d0,void,void*,int>::Prepare(image,size,"554889e54157415653504989fe4183be4001000000",
        "rollback:stage-actor-activation");
    Guard<0x217fb0,void,void*>::Prepare(image,size,"554889e553504889fb83bb4001000002",
        "rollback:stage-actor-pose");
    if(!has_world_bind)Guard<0x235070,void,void*>::Prepare(image,size,"554889e541574156415541545350",
        "rollback:stage-world-publication",&BindVanilla);
    Guard<0x234c50,uintptr_t,void*,void*>::Prepare(image,size,"554889e54157415653504989f74989fe",
        "rollback:stage-manager-registration",&RegisterManager);
    Guard<0x234e10,void,void*,void*>::Prepare(image,size,"554889e5415741564155415453504989f4",
        "rollback:stage-manager-retirement",&RetireManager);
    Guard<0x235eb0,void,void*>::Prepare(image,size,"554889e5415741564155415453504989fe",
        "rollback:stage-world-retirement",&Retire);
}

// The title iterates these holders in 235070, and 216ef0/216f00 read
// their compact object table. Read the same entries without a guest call
// while the scheduler and world writers are excluded.
inline std::optional<std::vector<uintptr_t>> Roots(const Episode& episode,std::vector<uintptr_t>* moving=nullptr,
        std::vector<uintptr_t>* breakables=nullptr){
    constexpr size_t MaxManagers=256,MaxObjects=8192,MaxActorGroups=32;
    std::unordered_set<uintptr_t> nodes,groups;
    std::vector<uintptr_t> roots;
    size_t object_count{};
    for(auto node=episode.managers;node;){
        if(nodes.size()==MaxManagers||!nodes.insert(node).second)return {};
        std::array<uintptr_t,2> entry{};
        uintptr_t registry{},objects{};
        uint32_t count{};
        if(!Fetch(node,8,entry)||!Fetch(entry[1],0,registry)||!registry||
           !Fetch(registry,0x38,count)||count>MaxObjects-object_count||!Fetch(registry,0x40,objects)||
           (count&&!objects))return {};
        node=entry[0];
        object_count+=count;
        for(size_t i=0;i<count;++i){
            uintptr_t actor{},table{},link{};
            if(!Fetch(objects,i*0x18+0x10,actor))return {};
            if(!actor)continue;
            if(!Fetch(actor,0,table))return {};
            if(table!=title+0x7ce090&&table!=title+0x7ce130)continue;
            if(breakables&&table==title+0x7ce090)breakables->push_back(actor);
            if(moving&&table==title+0x7ce090){
                uint32_t phase{};
                if(!Fetch(actor,0x140,phase))return {};
                if(phase==2)moving->push_back(actor);
            }
            if(!Fetch(actor,0x2c8,link))return {};
            for(size_t j=0;link;++j){
                std::array<uintptr_t,2> member{};
                if(j==MaxActorGroups||!Fetch(link,8,member))return {};
                link=member[0];
                if(!member[1]||!groups.insert(member[1]).second)continue;
                if(roots.size()==StageCollisionDomain::MaxGroups)return {};
                roots.push_back(member[1]);
            }
        }
    }
    return roots;
}

inline std::unique_ptr<StageCollisionDomain> Bind(uint32_t id,uintptr_t image,
        std::unique_ptr<StageActorPoseDomain>* poses=nullptr,uint32_t pose_id=0,
        std::vector<std::unique_ptr<StateDomain>>* queues=nullptr){
    if(poses)poses->reset();
    if(image!=title||!world_access.HeldExclusivelyByCaller())return {};
    const auto stamp=Current();
    const auto live=[stamp]{
        uintptr_t table{},managers{};
        return world_access.HeldExclusivelyByCaller()&&stamp.generation&&stamp==Current()&&
            Fetch(stamp.world,0,table)&&table==title+WorldVtable&&
            Fetch(stamp.world,0x91d0,managers)&&managers==stamp.managers;
    };
    if(!live())return {};
    std::vector<uintptr_t> moving;
    std::vector<uintptr_t> breakables;
    const auto roots=Roots(stamp,poses?&moving:nullptr,queues?&breakables:nullptr);
    if(!roots||roots->empty())return {};
    auto collision=BindNativeStageGraph(id,stamp.map,image,*roots,live);
    if(poses&&collision&&!moving.empty()){
        try{
            *poses=std::make_unique<StageActorPoseDomain>(pose_id,stamp.map,image,moving,*collision,live);
        }catch(const std::invalid_argument&){
            // Unsupported pose ownership leaves the collision graph usable
            // for partial capture. It cannot authorize a whole-battle restore.
        }
    }
    if(queues&&collision){
        struct ResidentQueue {uintptr_t address;std::vector<uintptr_t> actors;};
        std::vector<ResidentQueue> pools;
        constexpr uint32_t FirstQueue=40,QueueLimit=24;
        for(const auto actor:breakables){
            uintptr_t holder{},pool{};
            if(!Fetch(actor,0x158,holder)||!Fetch(holder,8,pool)||!pool)continue;
            const auto found=std::ranges::find(pools,pool,&ResidentQueue::address);
            if(found!=pools.end())found->actors.push_back(actor);
            else if(pools.size()<QueueLimit)pools.push_back({pool,{actor}});
        }
        for(size_t n=0;n<pools.size();++n){
            auto& pool=pools[n];
            try{
                queues->push_back(std::make_unique<StageActorQueueDomain>(FirstQueue+uint32_t(n),stamp.map,image,
                    pool.address,std::move(pool.actors),live));
            }catch(const std::invalid_argument&){
                // Other queue layouts and mixed actor phases are diagnostic gaps.
            }
        }
    }
    return collision;
}
}
