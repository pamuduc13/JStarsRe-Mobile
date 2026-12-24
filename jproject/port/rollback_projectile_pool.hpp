// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_snapshot.hpp"
#include <cstring>
#include <mutex>

namespace JStarsRollback {

struct ProjectilePoolEpisode {
    uintptr_t owner{},pool{},table{},nodes{};
    uint32_t count{};
    uint64_t generation{};
    std::array<uint8_t,32> family{};
    bool operator==(const ProjectilePoolEpisode&)const=default;
};

// Tracks the lifetimes observed by the pinned native owner hooks. A
// caller must still hold world exclusion before dereferencing an episode.
class ProjectilePoolEpisodes {
    std::mutex mutex_;
    std::array<ProjectilePoolEpisode,256> episodes_{};
    uint64_t generation_{};
    bool exhausted_{};
public:
    void Retire(uintptr_t owner){
        std::lock_guard lock(mutex_);
        for(auto& episode:episodes_)
            if(episode.owner==owner){episode={};break;}
    }
    void Publish(ProjectilePoolEpisode episode){
        std::lock_guard lock(mutex_);
        if(exhausted_||!episode.owner||!episode.pool||!episode.table||!episode.nodes||!episode.count)return;
        auto available=episodes_.end();
        for(auto row=episodes_.begin();row!=episodes_.end();++row){
            if(row->owner==episode.owner){exhausted_=true;return;}
            if(!row->owner&&available==episodes_.end())available=row;
        }
        if(generation_==UINT64_MAX||available==episodes_.end()){exhausted_=true;return;}
        episode.generation=++generation_;
        *available=episode;
    }
    void Identify(uintptr_t owner,std::array<uint8_t,32> family){
        const auto end=std::find(family.begin(),family.end(),0);
        if(end==family.begin()||end==family.end())return;
        std::fill(end,family.end(),0);
        std::lock_guard lock(mutex_);
        if(exhausted_||!owner)return;
        for(auto& episode:episodes_){
            if(episode.owner!=owner)continue;
            if(episode.family.front()&&episode.family!=family){
                exhausted_=true;
                return;
            }
            episode.family=family;
            return;
        }
    }
    std::optional<std::array<ProjectilePoolEpisode,256>> Published(){
        std::lock_guard lock(mutex_);
        if(exhausted_)return {};
        return episodes_;
    }
    std::optional<ProjectilePoolEpisode> Find(uintptr_t owner){
        std::lock_guard lock(mutex_);
        if(exhausted_||!owner)return {};
        for(const auto& episode:episodes_)if(episode.owner==owner)return episode;
        return {};
    }
    bool Live(const ProjectilePoolEpisode& expected){
        return Find(expected.owner)==expected;
    }
};

// The native 0x82520 owner allocates both the original projectiles and a
// separate node array. Activation and retirement move nodes between two
// lists. A schema must also capture the payload of each reusable projectile.
class ProjectilePoolDomain final : public StateDomain {
public:
    static constexpr size_t OwnerBytes=0x28, PoolBytes=0x50, NodeBytes=0x18, SlotBytes=0x360, MaxSlots=256;
    struct Binding {
        std::span<uint8_t> owner,pool,nodes;
        std::span<const uintptr_t> slots;
        std::array<uint8_t,32> family{};
    };
private:
    static constexpr size_t Active=0x8, Free=0x20;
    uint32_t id_,owner_slot_;
    uintptr_t image_;
    uint32_t native_actor_{};
    std::array<uint8_t,32> family_{};
    std::span<uint8_t> owner_,pool_,nodes_;
    std::vector<uintptr_t> slots_;
    std::function<bool()> live_;
    using Order=std::array<uint8_t,MaxSlots>;

    template<class T> static T Read(std::span<const uint8_t> bytes,size_t at) noexcept {
        T value;
        std::memcpy(&value,bytes.data()+at,sizeof(value));
        return value;
    }
    template<class T> static void Write(std::span<uint8_t> bytes,size_t at,T value) noexcept {
        std::memcpy(bytes.data()+at,&value,sizeof(value));
    }
    uintptr_t Node(size_t slot) const noexcept {
        return uintptr_t(nodes_.data())+slot*NodeBytes;
    }
    std::optional<uint8_t> Slot(uintptr_t node) const noexcept {
        const auto offset=node-uintptr_t(nodes_.data());
        if(offset>=nodes_.size()||offset%NodeBytes)return {};
        return static_cast<uint8_t>(offset/NodeBytes);
    }
    bool InspectChain(size_t list,std::span<uint8_t> order,std::array<bool,MaxSlots>& seen) const noexcept {
        // Native lists keep tail first, with the oldest node at +8.
        auto current=Read<uintptr_t>(pool_,list+8);
        uintptr_t previous=0;
        for(auto& item:order){
            const auto slot=Slot(current);
            if(!slot||seen[*slot]||Read<uintptr_t>(nodes_,*slot*NodeBytes+8)!=previous)return false;
            seen[*slot]=true;
            item=*slot;
            previous=current;
            current=Read<uintptr_t>(nodes_,*slot*NodeBytes);
        }
        return !current&&Read<uintptr_t>(pool_,list)==previous;
    }
    bool Inspect(Order& order,uint32_t& active) const noexcept {
        const auto slots=slots_.size();
        const auto table=Read<const uintptr_t*>(owner_,0x18);
        if(Read<uintptr_t>(owner_,0)!=image_+0x7b2de0||Read<uint32_t>(owner_,8)!=native_actor_||
           Read<const void*>(owner_,0x10)!=pool_.data()||Read<uint32_t>(owner_,0x20)!=slots*2+1||
           !table||Read<uintptr_t>(pool_,0)!=image_+0x7b2e60||
           Read<uint32_t>(pool_,0x38)!=slots||Read<const void*>(pool_,0x40)!=nodes_.data()||
           Read<uint32_t>(pool_,0x48)!=slots*2+1)return false;
        for(size_t slot=0;slot<slots;++slot){
            const auto address=slots_[slot];
            if(table[slot]!=address||Read<uintptr_t>(nodes_,slot*NodeBytes+0x10)!=address||
               Read<uintptr_t>({reinterpret_cast<const uint8_t*>(address),SlotBytes},0)!=image_+0x7b2d10)
                return false;
        }
        active=Read<uint32_t>(pool_,Active+0x10);
        if(active>slots||Read<uint32_t>(pool_,Free+0x10)!=slots-active)return false;
        std::array<bool,MaxSlots> seen{};
        return InspectChain(Active,std::span(order).first(active),seen)&&
               InspectChain(Free,std::span(order).subspan(active,slots-active),seen);
    }
    void RestoreChain(size_t list,std::span<const uint8_t> order) noexcept {
        Write(pool_,list,order.empty()?uintptr_t{}:Node(order.back()));
        Write(pool_,list+8,order.empty()?uintptr_t{}:Node(order.front()));
        Write(pool_,list+0x10,static_cast<uint32_t>(order.size()));
        for(size_t slot=0;slot<order.size();++slot){
            const auto offset=order[slot]*NodeBytes;
            Write(nodes_,offset,slot+1<order.size()?Node(order[slot+1]):uintptr_t{});
            Write(nodes_,offset+8,slot?Node(order[slot-1]):uintptr_t{});
        }
    }

public:
    // The witness covers every allocation and the native owner-to-table
    // publication. Pin the table address separately before following it.
    ProjectilePoolDomain(uint32_t id,uint32_t owner_slot,uintptr_t image,Binding binding,
                         std::function<bool()> live)
        :id_(id),owner_slot_(owner_slot),image_(image),family_(binding.family),owner_(binding.owner),pool_(binding.pool),nodes_(binding.nodes),
         live_(std::move(live)) {
        if(!id_||!image_||image_>UINTPTR_MAX-0x7b2e60||!live_||!live_()||
           owner_.size()!=OwnerBytes||pool_.size()!=PoolBytes||binding.slots.empty()||binding.slots.size()>MaxSlots||
           nodes_.size()!=NodeBytes*binding.slots.size())
            throw std::invalid_argument("native projectile-pool binding");
        const std::span<const uint8_t> table_bytes{reinterpret_cast<const uint8_t*>(binding.slots.data()),
                                                   binding.slots.size_bytes()};
        const std::array<std::span<const uint8_t>,4> ranges{owner_,pool_,nodes_,table_bytes};
        std::vector<std::pair<uintptr_t,uintptr_t>> occupied;
        occupied.reserve(ranges.size()+binding.slots.size());
        for(const auto range:ranges){
            const auto at=uintptr_t(range.data()),size=range.size();
            if(!at||at%alignof(uintptr_t)||size>UINTPTR_MAX-at)
                throw std::invalid_argument("native projectile-pool allocation extent");
            occupied.emplace_back(at,at+size);
        }
        table_=binding.slots.data();
        if(Read<const uintptr_t*>(owner_,0x18)!=table_)
            throw std::invalid_argument("native projectile-pool pointer table");
        slots_.assign(binding.slots.begin(),binding.slots.end());
        for(const auto address:slots_){
            if(!address||(address&15)||SlotBytes>UINTPTR_MAX-address)
                throw std::invalid_argument("native projectile-pool slot identity");
            occupied.emplace_back(address,address+SlotBytes);
        }
        std::sort(occupied.begin(),occupied.end());
        for(size_t n=1;n<occupied.size();++n)
            if(occupied[n-1].second>occupied[n].first)
                throw std::invalid_argument("native projectile-pool allocation alias");
        native_actor_=Read<uint32_t>(owner_,8);
        if(native_actor_>=24||!Stable())throw std::invalid_argument("native projectile-pool partition");
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return family_.front()?2:1;}
    size_t Size()const noexcept override{return 12+slots_.size()+(family_.front()?family_.size():0);}
    bool Stable()const noexcept override{
        try{
            if(!live_()||Read<const uintptr_t*>(owner_,0x18)!=table_)return false;
            Order order{};
            uint32_t active{};
            return Inspect(order,active);
        }catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes result;
        result.reserve(Size());
        AppendCapture(result);
        return result;
    }
    void AppendCapture(Bytes& result)const override{
        Order order{};
        uint32_t active{};
        if(!live_()||Read<const uintptr_t*>(owner_,0x18)!=table_||!Inspect(order,active))
            throw std::runtime_error("native projectile-pool binding changed");
        Put32(result,owner_slot_);
        Put32(result,static_cast<uint32_t>(slots_.size()));
        Put32(result,active);
        result.insert(result.end(),order.begin(),order.begin()+slots_.size());
        if(family_.front())result.insert(result.end(),family_.begin(),family_.end());
    }
    bool Validate(std::span<const uint8_t> bytes)const noexcept override{
        if(bytes.size()!=Size()||Get32(bytes)!=owner_slot_||Get32(bytes.subspan(4))!=slots_.size()||
           Get32(bytes.subspan(8))>slots_.size())return false;
        std::array<bool,MaxSlots> seen{};
        if(family_.front()&&!std::ranges::equal(bytes.last(family_.size()),family_))return false;
        for(const auto slot:bytes.subspan(12,slots_.size())){
            if(slot>=slots_.size()||seen[slot])return false;
            seen[slot]=true;
        }
        return true;
    }
    void Apply(std::span<const uint8_t> bytes)noexcept override{
        const auto active=Get32(bytes.subspan(8));
        const auto order=bytes.subspan(12,slots_.size());
        RestoreChain(Active,order.first(active));
        RestoreChain(Free,order.subspan(active));
    }
private:
    const uintptr_t* table_{};
};
}
