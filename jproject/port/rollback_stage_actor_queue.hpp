// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_clock_hooks.hpp"
#include "rollback_stage_collision_state.hpp"
#include <bitset>
#include <unordered_map>

namespace JStarsRollback {

inline bool ResidentBreakRetirement(uintptr_t image,uintptr_t actor) noexcept{
    using JStarsRollbackClockHooks::Detail::Fetch;
    uintptr_t type{},controller{},table{},retire{},visibility{};
    std::array<uintptr_t,3> models{};
    return Fetch(actor,0,type)&&type==image+0x7ce090&&
        Fetch(type,0x50,visibility)&&visibility==image+0x217f40&&
        Fetch(actor,0x160,controller)&&controller==image+0x7f1cd8&&
        Fetch(controller,0,table)&&table==image+0x7ce040&&
        Fetch(table,8,retire)&&retire==image+0x215cb0&&
        Fetch(actor,0x290,models)&&models==std::array<uintptr_t,3>{};
}

// Resident native breakable queue. Activation moves a free node to active;
// retirement appends it back to free and leaves its old owner in the row.
// Slot order, including free-row ownership, is needed for the next activation.
class StageActorQueueDomain final : public StateDomain {
    static constexpr size_t Active=8,Free=0x20,RowSize=0x18;
    static constexpr uint32_t Unowned=UINT32_MAX,MaxRows=512,MaxActors=8192;
    static constexpr size_t PoseWords=49,ActorBytes=(4+PoseWords)*4;
    struct Row {uint32_t slot,actor;};
    struct Partition {
        std::array<Row,MaxRows> rows{};
        uint32_t active{};
    };
    uint32_t id_,map_,capacity_{};
    uintptr_t image_,queue_,rows_{};
    std::vector<uintptr_t> actors_,holders_;
    std::unordered_map<uintptr_t,uint32_t> actor_slots_;
    std::function<bool()> live_;

    uintptr_t Node(uint32_t slot)const noexcept{return rows_+size_t(slot)*RowSize;}
    template<class T> static void Write(uintptr_t address,size_t offset,T data)noexcept{
        std::memcpy(reinterpret_cast<void*>(address+offset),&data,sizeof(data));
    }
    bool Inspect(Partition& partition)const noexcept{
        using JStarsRollbackClockHooks::Detail::Fetch;
        uintptr_t type{},rows{};
        uint32_t size{},sentinel{},free{};
        if(!Fetch(queue_,0,type)||type!=image_+0x7ce240||!Fetch(queue_,0x38,size)||size!=capacity_||
           !Fetch(queue_,0x40,rows)||rows!=rows_||!Fetch(queue_,0x48,sentinel)||sentinel!=capacity_*2+1||
           !Fetch(queue_,0x18,partition.active)||partition.active>capacity_||
           !Fetch(queue_,0x30,free)||free!=capacity_-partition.active)return false;
        std::bitset<MaxRows> seen;
        const auto scan=[&](size_t offset,std::span<Row> slots){
            uintptr_t head{},tail{},previous{};
            if(!Fetch(queue_,offset,head)||!Fetch(queue_,offset+8,tail))return false;
            for(auto& slot:slots){
                const auto delta=head-rows_;
                if(delta%RowSize||delta/RowSize>=capacity_||seen[delta/RowSize])return false;
                std::array<uintptr_t,3> fields{};
                if(!Fetch(head,0,fields)||fields[0]!=previous)return false;
                const auto owner=actor_slots_.find(fields[2]);
                if(fields[2]&&owner==actor_slots_.end())return false;
                slot={uint32_t(delta/RowSize),fields[2]?owner->second:Unowned};
                seen.set(slot.slot);
                previous=head;
                head=fields[1];
            }
            return !head&&previous==tail;
        };
        const auto slots=std::span(partition.rows).first(capacity_);
        return scan(Active,slots.first(partition.active))&&scan(Free,slots.subspan(partition.active));
    }
    static bool Consistent(std::span<const Row> active,std::span<const uint32_t> phases)noexcept{
        std::bitset<MaxActors> linked;
        for(const auto& row:active){
            if(row.actor>=phases.size()||linked[row.actor]||phases[row.actor]!=1)return false;
            linked.set(row.actor);
        }
        for(size_t index=0;index<phases.size();++index)
            if(phases[index]!=uint32_t(linked[index]))return false;
        return true;
    }
    bool ActorPhase(size_t index,uint32_t& phase)const noexcept{
        using JStarsRollbackClockHooks::Detail::Fetch;
        uintptr_t holder{},queue{};
        uint32_t reserved{};
        return ResidentBreakRetirement(image_,actors_[index])&&
            Fetch(actors_[index],0x158,holder)&&holder==holders_[index]&&
            Fetch(holder,8,queue)&&queue==queue_&&
            Fetch(actors_[index],0x140,phase)&&phase<=1&&
            Fetch(actors_[index],0x144,reserved)&&!reserved;
    }

public:
    StageActorQueueDomain(uint32_t id,uint32_t map,uintptr_t image,uintptr_t queue,
                          std::vector<uintptr_t> actors,std::function<bool()> live)
        :id_(id),map_(map),image_(image),queue_(queue),actors_(std::move(actors)),live_(std::move(live)){
        using JStarsRollbackClockHooks::Detail::Fetch;
        if(!id_||!image_||!live_||!live_()||actors_.empty()||actors_.size()>MaxActors||
           !Fetch(queue_,0x38,capacity_)||!capacity_||capacity_>MaxRows||!Fetch(queue_,0x40,rows_))
            throw std::invalid_argument("stage breakable queue extent");
        // Every mutable range must have exactly one owner in the checkpoint.
        std::vector<std::pair<uintptr_t,uintptr_t>> ranges;
        ranges.reserve(actors_.size()+2);
        const auto own=[&](uintptr_t address,size_t size){
            if(!address||size>UINTPTR_MAX-address)throw std::invalid_argument("stage queue range");
            ranges.emplace_back(address,address+size);
        };
        own(queue_,0x50);
        own(rows_,capacity_*RowSize);
        holders_.reserve(actors_.size());
        for(size_t n=0;n<actors_.size();++n){
            uintptr_t holder{};
            if(!actor_slots_.emplace(actors_[n],uint32_t(n)).second||!Fetch(actors_[n],0x158,holder))
                throw std::invalid_argument("stage breakable queue actor");
            if(actors_[n]>UINTPTR_MAX-0x1c4)throw std::invalid_argument("stage queue actor extent");
            own(actors_[n]+0x10,0xc4);
            own(actors_[n]+0x140,0x84);
            holders_.push_back(holder);
        }
        std::ranges::sort(ranges);
        for(size_t n=1;n<ranges.size();++n)
            if(ranges[n-1].second>ranges[n].first)throw std::invalid_argument("stage queue allocation alias");
        if(!Stable())throw std::invalid_argument("stage breakable queue ownership");
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 2;}
    size_t Size()const noexcept override{return 16+capacity_*8+actors_.size()*ActorBytes;}
    bool Stable()const noexcept override{
        try{
            if(!live_()||!StageCollisionDomain::Writable(queue_,0x50)||
               !StageCollisionDomain::Writable(rows_,capacity_*RowSize))return false;
            Partition partition;
            if(!Inspect(partition))return false;
            std::array<uint32_t,MaxActors> phases;
            for(size_t n=0;n<actors_.size();++n)
                if(!ActorPhase(n,phases[n])||!StageCollisionDomain::Writable(actors_[n]+0x140,0x84)||
                   !StageCollisionDomain::Writable(actors_[n]+0x10,0xc4))return false;
            return Consistent(std::span(partition.rows).first(partition.active),std::span(phases).first(actors_.size()));
        }catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes bytes;
        bytes.reserve(Size());
        AppendCapture(bytes);
        return bytes;
    }
    void AppendCapture(Bytes& bytes)const override{
        using JStarsRollbackClockHooks::Detail::Fetch;
        Partition partition;
        if(!Inspect(partition))throw std::runtime_error("stage breakable queue changed");
        Put32(bytes,map_);
        Put32(bytes,capacity_);
        Put32(bytes,static_cast<uint32_t>(actors_.size()));
        Put32(bytes,partition.active);
        for(const auto& row:std::span(partition.rows).first(capacity_)){
            Put32(bytes,row.slot);
            Put32(bytes,row.actor);
        }
        for(size_t n=0;n<actors_.size();++n){
            uint32_t phase{},reaction{},entry{},visible{};
            std::array<uint32_t,PoseWords> pose{};
            if(!ActorPhase(n,phase)||!Fetch(actors_[n],0x1ac,reaction)||!Fetch(actors_[n],0x1c0,entry)||
               !Fetch(actors_[n],0x1b8,visible)||!Fetch(actors_[n],0x10,pose))
                throw std::runtime_error("stage breakable actor changed");
            Put32(bytes,phase);
            Put32(bytes,reaction);
            Put32(bytes,entry);
            Put32(bytes,visible);
            for(const auto word:pose)Put32(bytes,word);
        }
    }
    bool Validate(std::span<const uint8_t> bytes)const noexcept override{
        if(bytes.size()!=Size()||Get32(bytes)!=map_||Get32(bytes.subspan(4))!=capacity_||
           Get32(bytes.subspan(8))!=actors_.size())return false;
        const auto active=Get32(bytes.subspan(12));
        if(active>capacity_)return false;
        std::array<Row,MaxRows> rows;
        std::bitset<MaxRows> seen;
        size_t at=16;
        for(auto& row:std::span(rows).first(capacity_)){
            row={Get32(bytes.subspan(at)),Get32(bytes.subspan(at+4))};
            if(row.slot>=capacity_||seen[row.slot]||(row.actor!=Unowned&&row.actor>=actors_.size()))return false;
            seen.set(row.slot);
            at+=8;
        }
        std::array<uint32_t,MaxActors> phases;
        for(size_t n=0;n<actors_.size();++n,at+=ActorBytes){
            const auto record=bytes.subspan(at,ActorBytes);
            phases[n]=Get32(record);
            if(Get32(record.subspan(12))>1||Get32(record.last(4))>1)return false;
            for(size_t word=0;word<PoseWords-1;++word)
                if((Get32(record.subspan(16+word*4))&0x7f800000)==0x7f800000)return false;
        }
        return Consistent(std::span(rows).first(active),std::span(phases).first(actors_.size()));
    }
    void Apply(std::span<const uint8_t> bytes)noexcept override{
        const auto active=Get32(bytes.subspan(12));
        size_t at=16;
        const auto restore_queue=[&](size_t offset,uint32_t count){
            uintptr_t head{},tail{};
            for(uint32_t n=0;n<count;++n,at+=8){
                const auto address=Node(Get32(bytes.subspan(at)));
                const auto owner=Get32(bytes.subspan(at+4));
                if(tail)Write(tail,8,address);
                else head=address;
                Write(address,0,tail);
                Write(address,8,uintptr_t{});
                Write(address,0x10,owner==Unowned?uintptr_t{}:actors_[owner]);
                tail=address;
            }
            Write(queue_,offset,head);
            Write(queue_,offset+8,tail);
            Write(queue_,offset+0x10,count);
        };
        restore_queue(Active,active);
        restore_queue(Free,capacity_-active);
        for(const auto actor:actors_){
            Write(actor,0x140,Get32(bytes.subspan(at)));
            Write(actor,0x1ac,Get32(bytes.subspan(at+4)));
            Write(actor,0x1c0,Get32(bytes.subspan(at+8)));
            Write(actor,0x1b8,Get32(bytes.subspan(at+12)));
            for(size_t n=0;n<PoseWords;++n)Write(actor,0x10+n*4,Get32(bytes.subspan(at+16+n*4)));
            at+=ActorBytes;
        }
    }
};
}
