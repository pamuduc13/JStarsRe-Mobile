// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_motion_probe.hpp"
#include <atomic>
#include <cmath>
#include <limits>

namespace JStarsNarutoCloneSpawn {
// Detached nodes deliberately do not occupy the four native roster ordinals.
// Those slots still belong to ordinary character/attack-animation helpers.
struct Source {
    void* manager{};
    int owner_actor{-1};const void* owner_node{};
    int source_actor{-1};const void* source_node{};
    const void* source_model{};const void* source_descriptor{};
};
enum class State {Empty,Ready,Retired,Quarantined};
enum class Status {
    Created,Reused,NotConfigured,Busy,InvalidSource,InvalidManager,Capacity,
    SlotOccupied,RegistryOccupied,OwnerCapacity,GenerationExhausted,AllocationFailed,
    ResourceRejected,NodeRejected,ComponentsRejected,OwnerRejected,ReuseRejected
};
struct Record {
    void* manager{};void* node{};void* model{};void* control{};void* resource{};
    const void* owner_node{};const void* source_node{};
    int actor{-1},owner{-1};uint64_t generation{};
    State state{State::Empty};
    JStarsMotionProbe::BattleActorDescriptor descriptor{};
};
struct Result {
    Status status{Status::NotConfigured};Record* record{};
    explicit operator bool()const noexcept{return status==Status::Created||status==Status::Reused;}
};
class Registry {
    static constexpr int Count=JStarsMotionProbe::battle_entity_slots;
    uintptr_t base_{};uint64_t next_generation_{};
    std::array<Record,Count> records_{};
    std::atomic_flag busy_=ATOMIC_FLAG_INIT;
    template<class T>static T Read(const void* p,size_t at){return JStarsMotionProbe::Field<T>(p,at);}
    template<class T>static void Write(void* p,size_t at,T value){std::memcpy(static_cast<uint8_t*>(p)+at,&value,sizeof(value));}
    template<class T>auto Function(size_t rva)const{return JStarsGuest::Cast<T>(base_+rva);}
    struct Guard {
        std::atomic_flag& flag;bool acquired;
        explicit Guard(std::atomic_flag& value):flag(value),acquired(!flag.test_and_set(std::memory_order_acquire)){}
        ~Guard(){if(acquired)flag.clear(std::memory_order_release);}
    };
    struct BindingGuard {
        const void* previous_record=JStarsMotionProbe::detached_model_record;
        bool previous_skipped=JStarsMotionProbe::detached_binding_skipped;
        explicit BindingGuard(void* resource){
            JStarsMotionProbe::detached_model_record=static_cast<uint8_t*>(resource)+0x2e8;
            JStarsMotionProbe::detached_binding_skipped=false;
        }
        bool Skipped()const{return JStarsMotionProbe::detached_binding_skipped;}
        ~BindingGuard(){
            JStarsMotionProbe::detached_model_record=previous_record;
            JStarsMotionProbe::detached_binding_skipped=previous_skipped;
        }
    };
    bool Manager(void* manager)const{
        return manager&&Read<void*>(reinterpret_cast<const void*>(base_+0x7e5bb8),0)==manager&&
            Read<uint32_t>(manager,0x98)==JStarsMotionProbe::battle_entity_capacity_tag&&
            Read<int>(manager,0x58)==26&&Read<void*>(manager,0x90);
    }
    bool SourceValid(const Source& source,size_t* model_slot=nullptr)const{
        if(!Manager(source.manager)||source.owner_actor<0||source.owner_actor>=Count||
           source.source_actor<0||source.source_actor>=Count||source.source_actor==source.owner_actor||
           !source.owner_node||!source.source_node||!source.source_model||!source.source_descriptor)return false;
        auto** nodes=Read<void**>(source.manager,0x90);
        if(nodes[source.owner_actor]!=source.owner_node||nodes[source.source_actor]!=source.source_node||
           Read<int>(source.owner_node,8)!=source.owner_actor||Read<int>(source.source_node,8)!=source.source_actor||
           Read<uint32_t>(source.source_node,0x20)!=53||Read<uint32_t>(source.owner_node,0x20)!=53)return false;
        auto** source_parts=Read<void**>(source.source_node,0x18);
        auto** owner_parts=Read<void**>(source.owner_node,0x18);
        if(!source_parts||!owner_parts||!source_parts[6]||!owner_parts[6]||
           Read<uintptr_t>(source_parts[6],0)!=base_+0x7b1620||
           Read<uintptr_t>(owner_parts[6],0)!=base_+0x7b1620||
           Read<const void*>(source_parts[6],0x10)!=source.source_node||
           Read<const void*>(owner_parts[6],0x10)!=source.owner_node||
           static_cast<const uint8_t*>(source_parts[6])+0x28!=source.source_descriptor||
           Read<int>(owner_parts[6],0x30)!=0||Read<int>(owner_parts[6],0x3c)!=4)return false;
        const auto* descriptor=source.source_descriptor;
        const int roster=Read<int>(descriptor,4);
        if(roster<0||roster>=JStarsMotionProbe::battle_roster_entries||
           Read<int>(owner_parts[6],0x2c)!=roster||Read<int>(owner_parts[6],0x28)!=Read<int>(descriptor,0)||
           Read<int>(descriptor,8)!=1||
           Read<int>(descriptor,0xc)!=1||Read<int>(descriptor,0x14)!=4||Read<int>(descriptor,0x34)!=-1)return false;
        using GetScene=void*(__attribute__((sysv_abi))*)();
        using GetRoster=void*(__attribute__((sysv_abi))*)(void*);
        auto* scene=Function<GetScene>(0xd3790)();
        auto* roster_state=scene?Function<GetRoster>(0xd3930)(scene):nullptr;
        const auto* entry=roster_state?Read<const void*>(roster_state,0x20+roster*8):nullptr;
        if(!entry||Read<const void*>(entry,8)!=source.owner_node||
           Read<const void*>(entry,0x10)!=source.source_node)return false;
        const auto found=std::find(source_parts,source_parts+26,source.source_model);
        if(found==source_parts+26||Read<uintptr_t>(source.source_model,0)!=base_+0x7b1340||
           Read<const void*>(source.source_model,0x10)!=source.source_node)return false;
        for(size_t at:{size_t{0x10},size_t{0x14}}){
            const float clock=Read<float>(source.source_node,at);
            if(!std::isfinite(clock)||clock<0)return false;
        }
        if(model_slot)*model_slot=size_t(found-source_parts);
        return true;
    }
    bool RecordValid(const Record& record)const{
        if(record.actor<0||record.actor>=Count||!Manager(record.manager)||!record.node||
           Read<void**>(record.manager,0x90)[record.actor]!=record.node||
           Read<int>(record.node,8)!=record.actor||Read<uint32_t>(record.node,0x20)!=53)return false;
        auto** parts=Read<void**>(record.node,0x18);
        return parts&&record.model&&record.control&&parts[0]&&parts[6]&&parts[16]==record.control&&
            Read<uintptr_t>(record.model,0)==base_+0x7b1340&&Read<const void*>(record.model,0x10)==record.node&&
            Read<uintptr_t>(record.control,0)==base_+0x7b2310&&Read<const void*>(record.control,0x10)==record.node&&
            Read<int>(record.control,0x28)==record.owner&&Read<uintptr_t>(parts[6],0)==base_+0x7b1620&&
            Read<const void*>(parts[6],0x10)==record.node&&Read<void*>(parts[6],0x50)==record.resource;
    }
    void CopyClock(Record& record,const Source& source){
        // +c is the clone's own hitstop/freeze gate and must remain independent.
        for(size_t at:{size_t{0x10},size_t{0x14}})Write(record.node,at,Read<float>(source.source_node,at));
    }
    void Initialize(Record& record){
        using Event=void(__attribute__((sysv_abi))*)(int,int,int,const void*,uintptr_t,uint64_t);
        using Unary=void(__attribute__((sysv_abi))*)(void*);
        Function<Event>(0x3c730)(0,-1,record.actor,nullptr,0,0);
        Function<Event>(0x3c730)(1,-1,record.actor,nullptr,0,0);
        Function<Unary>(0x769b0)(record.control);
    }
public:
    // Actor publication/reuse/cleanup belongs to the game's serialized lifecycle
    // caller. This guard prevents reentrancy, not a native-worker safety claim.
    bool Configure(uintptr_t base){
        if(!base)return false;
        Guard lock(busy_);if(!lock.acquired)return false;
        if(base_&&base_!=base)
            for(const auto& record:records_)if(record.state!=State::Empty)return false;
        base_=base;return true;
    }
    Record* Find(int actor)noexcept{return actor>=0&&actor<Count&&records_[actor].state!=State::Empty?&records_[actor]:nullptr;}
    const auto& Records()const noexcept{return records_;}
    Result Create(const Source& source){
        if(!base_)return {Status::NotConfigured};
        Guard lock(busy_);if(!lock.acquired)return {Status::Busy};
        if(!Manager(source.manager))return {Status::InvalidManager};
        // Preparation plus the title's completed patch transaction must precede
        // gameplay. Without this detour F760 can replace the native model key.
        if(!JStarsMotionProbe::model_binding_hook.Size()||!JStarsMotionProbe::model_binding_hook.Original())
            return {Status::NotConfigured};
        size_t model_slot{};if(!SourceValid(source,&model_slot))return {Status::InvalidSource};
        size_t owner_leases{};
        for(const auto& existing:records_)
            if(existing.state!=State::Empty&&existing.manager==source.manager&&existing.owner==source.owner_actor)
                ++owner_leases;
        // Native helper 1 is the first clone. Reserve at most two independent
        // resources for its owner, including retired/quarantined leases.
        if(owner_leases>=2)return {Status::OwnerCapacity};
        auto* frontier=reinterpret_cast<int*>(base_+0x7e53f0);const int actor=*frontier;
        if(actor<0||actor>=Count)return {Status::Capacity};
        auto** nodes=Read<void**>(source.manager,0x90);
        if(nodes[actor])return {Status::SlotOccupied};
        auto& record=records_[actor];if(record.state!=State::Empty)return {Status::RegistryOccupied};
        if(next_generation_==std::numeric_limits<uint64_t>::max())return {Status::GenerationExhausted};
        const auto* source_resource=Read<const uint8_t*>(source.source_descriptor,0x28);
        if(!source_resource||Read<uintptr_t>(source_resource,0)!=base_+0x7ad560||
           Read<int>(source_resource,0x2e4)!=1||Read<int>(source_resource,0x2f0)!=1)return {Status::InvalidSource};
        const auto* loader=Read<const void*>(source_resource,0x10);
        if(!loader||!Read<const void*>(loader,0x40))return {Status::InvalidSource};
        const float clock=Read<float>(source.source_node,0x10),scale=Read<float>(source.source_node,0x14);
        if(!std::isfinite(clock)||clock<0||!std::isfinite(scale)||scale<0)return {Status::InvalidSource};
        using Allocate=void*(__attribute__((sysv_abi))*)(size_t);
        using Init=void(__attribute__((sysv_abi))*)(void*,const void*);
        using Unary=void(__attribute__((sysv_abi))*)(void*);
        auto* resource=static_cast<uint8_t*>(Function<Allocate>(0x3e8fb0)(0x3a0));
        if(!resource)return {Status::AllocationFailed};
        if(resource==source_resource)return {Status::AllocationFailed}; // Never initialize/free borrowed storage.
        Function<Init>(0xf520)(resource,loader);
        Write(resource,0x2c0,Read<const void*>(source_resource,0x2c0));
        bool binding_skipped{};
        {
            const BindingGuard binding(resource);
            Function<Init>(0xf760)(resource,source_resource+0x2c8);
            binding_skipped=binding.Skipped();
        }
        auto* render_model=Read<void*>(resource,0x2e8);
        if(!render_model||render_model==Read<void*>(source_resource,0x2e8)||
           Read<int>(resource,0x2e4)!=1||Read<int>(resource,0x2f0)!=1||!binding_skipped){
            // Native 11100 destroys the model pointer at record+0. An invalid
            // alias is borrowed from the source and must not be destroyed.
            if(render_model&&render_model==Read<void*>(source_resource,0x2e8))
                Write(resource,0x2e8,static_cast<void*>(nullptr));
            Function<Unary>(0xf680)(resource);return {Status::ResourceRejected};
        }
        record={};record.manager=source.manager;record.owner=source.owner_actor;record.owner_node=source.owner_node;
        record.source_node=source.source_node;record.actor=actor;record.resource=resource;
        record.generation=++next_generation_;record.state=State::Quarantined;
        std::memcpy(record.descriptor.data(),source.source_descriptor,record.descriptor.size());
        Write(record.descriptor.data(),0x28,static_cast<const void*>(resource));
        // Reserve before native publication. Never rewind a published frontier;
        // failed nodes retain their resource until bulk component teardown.
        ++*frontier;
        using CreateNode=void(__attribute__((sysv_abi))*)(void*,int);
        using Register=void(__attribute__((sysv_abi))*)(void*,int,int,const void*);
        Function<CreateNode>(0x8afb0)(source.manager,actor);record.node=nodes[actor];
        if(!record.node||Read<int>(record.node,8)!=actor||Read<uint32_t>(record.node,0x20)!=53)
            return {Status::NodeRejected,&record};
        constexpr int factories[]{0,7,3,4,8,9,0xa,0xb,0x25,0x26,0x10,2,0xc,0xe,0x12,5,0x14,0x24};
        for(int factory:factories)Function<Register>(0x8b000)(source.manager,factory,actor,record.descriptor.data());
        auto** parts=Read<void**>(record.node,0x18);
        record.model=parts?parts[model_slot]:nullptr;record.control=parts?parts[16]:nullptr;
        if(!RecordValid(record))return {Status::ComponentsRejected,&record};
        Initialize(record);
        if(!RecordValid(record))return {Status::OwnerRejected,&record};
        CopyClock(record,source);record.state=State::Ready;return {Status::Created,&record};
    }
    bool MarkRetired(int actor,uint64_t generation)noexcept{
        auto* record=Find(actor);
        if(!record||record->generation!=generation||record->state!=State::Ready)return false;
        record->state=State::Retired;return true;
    }
    Record* FindRetired(const Source& source,bool(*can_reuse)(Record&)){
        if(!base_||!can_reuse||!SourceValid(source))return nullptr;
        for(auto& record:records_)
            if(record.state==State::Retired&&record.manager==source.manager&&record.owner==source.owner_actor&&
               record.owner_node==source.owner_node&&RecordValid(record)&&can_reuse(record))return &record;
        return nullptr;
    }
    Result Reuse(Record& record,uint64_t generation,const Source& source,bool(*can_reuse)(Record&)){
        if(!base_)return {Status::NotConfigured};
        Guard lock(busy_);if(!lock.acquired)return {Status::Busy};
        if(record.actor<0||record.actor>=Count||&records_[record.actor]!=&record||record.generation!=generation||
           record.state!=State::Retired||!can_reuse||!SourceValid(source)||record.manager!=source.manager||
           record.owner!=source.owner_actor||record.owner_node!=source.owner_node||!RecordValid(record)||!can_reuse(record))
            return {Status::ReuseRejected};
        if(next_generation_==std::numeric_limits<uint64_t>::max())return {Status::GenerationExhausted};
        record.state=State::Quarantined;record.generation=++next_generation_;record.source_node=source.source_node;
        Initialize(record);
        if(!RecordValid(record))return {Status::OwnerRejected,&record};
        CopyClock(record,source);record.state=State::Ready;return {Status::Reused,&record};
    }
    // Call ONLY after native 8a9d0 finished destroying this manager's components.
    // Retirement alone is insufficient: models can still reference resources.
    size_t AfterBattleDestroy(void* manager){
        if(!base_||!manager)return 0;
        Guard lock(busy_);if(!lock.acquired)return 0;
        using Destroy=void(__attribute__((sysv_abi))*)(void*);size_t released{};
        for(auto& record:records_)if(record.state!=State::Empty&&record.manager==manager){
            if(record.resource){Function<Destroy>(0xf680)(record.resource);++released;}
            record={};
        }
        return released;
    }
};
}
