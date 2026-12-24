// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_snapshot.hpp"
#include <cstring>
#include <mutex>

namespace JStarsRollback {

class EffectPoolLifetime {
public:
    struct Episode {
        uintptr_t pool{};
        uint64_t generation{};
        bool operator==(const Episode&)const=default;
    };
private:
    std::mutex mutex_;
    uint64_t generation_{};
    std::array<Episode,8> pools_{};
    bool exhausted_{};
public:
    void Publish(uintptr_t pool) {
        std::lock_guard lock(mutex_);
        if(exhausted_||!pool)return;
        auto slot=pools_.end();
        for(auto item=pools_.begin();item!=pools_.end();++item)
            if(item->pool==pool){exhausted_=true;return;}
            else if(!item->pool&&slot==pools_.end())slot=item;
        if(slot==pools_.end()||generation_==UINT64_MAX){exhausted_=true;return;}
        *slot={pool,++generation_};
    }
    bool Retire(uintptr_t pool) {
        std::lock_guard lock(mutex_);
        if(!pool)return false;
        for(auto& item:pools_)
            if(item.pool==pool){item={};return true;}
        return false;
    }
    std::optional<Episode> Find(uintptr_t pool) {
        std::lock_guard lock(mutex_);
        if(exhausted_||!pool)return {};
        for(const auto& item:pools_)if(item.pool==pool)return item;
        return {};
    }
};

// The native effect factory uses linked free and active queues plus a sorted
// eviction cache. Restoring these indices requires separate ownership of
// renderer payloads and all lifecycle writers.
class EffectPoolPartition final : public StateDomain {
public:
    static constexpr size_t MaxRows=128, RowBytes=0x390, OwnerBytes=0x1cd50;
private:
    static constexpr size_t Free=0x1c800, Active=0x1c818, Cache=0x1c830, Link=0xc0;
    static constexpr uint8_t Missing=0xff;
    uint32_t id_, count_;
    uintptr_t image_;
    std::span<uint8_t> owner_;
    std::function<bool()> live_;
    using Rows=std::array<uint8_t,MaxRows>;
    struct Order {Rows partition{},cache{};uint32_t active{};};

    template<class T> T Read(size_t offset)const noexcept{
        T result;
        std::memcpy(&result,owner_.data()+offset,sizeof(result));
        return result;
    }
    template<class T> void Write(size_t offset,T value)noexcept{
        std::memcpy(owner_.data()+offset,&value,sizeof(value));
    }
    uintptr_t Address(unsigned slot,size_t offset=0)const noexcept{
        return uintptr_t(owner_.data())+slot*RowBytes+offset;
    }
    std::optional<uint8_t> Index(uintptr_t address,size_t offset)const noexcept{
        const auto delta=address-Address(0,offset);
        if(delta%RowBytes||delta/RowBytes>=count_)return {};
        return static_cast<uint8_t>(delta/RowBytes);
    }
    bool InspectQueue(size_t list,std::span<uint8_t> items,std::array<bool,MaxRows>& seen)const noexcept{
        uintptr_t previous{};
        auto node=Read<uintptr_t>(list);
        for(auto& item:items){
            const auto slot=Index(node,Link);
            if(!slot||seen[*slot])return false;
            const auto row=*slot*RowBytes;
            if(Read<uintptr_t>(row)!=image_+0x7cfb40||Read<uint32_t>(row+0xd8)!=*slot||
               Read<uint32_t>(row+0x388)!=uint32_t(list==Active)||Read<uintptr_t>(row+Link)!=previous)return false;
            seen[*slot]=true;
            item=*slot;
            previous=node;
            node=Read<uintptr_t>(row+Link+8);
        }
        return !node&&Read<uintptr_t>(list+8)==previous;
    }
    bool Inspect(Order& order)const noexcept{
        order.active=Read<uint32_t>(Active+0x10);
        if(order.active>count_||Read<uint32_t>(Free+0x10)!=count_-order.active)return false;
        std::array<bool,MaxRows> seen{};
        auto partition=std::span(order.partition).first(count_);
        if(!InspectQueue(Active,partition.first(order.active),seen)||
           !InspectQueue(Free,partition.subspan(order.active),seen))return false;
        seen.fill(false);
        bool ended=false;
        for(size_t n=0;n<MaxRows;++n){
            const auto address=Read<uintptr_t>(Cache+n*8);
            if(!address){ended=true;order.cache[n]=Missing;continue;}
            const auto slot=Index(address,0);
            if(ended||!slot||seen[*slot])return false;
            seen[*slot]=true;
            order.cache[n]=*slot;
        }
        return true;
    }
    void RestoreQueue(size_t list,std::span<const uint8_t> items)noexcept{
        Write(list,items.empty()?uintptr_t{}:Address(items.front(),Link));
        Write(list+8,items.empty()?uintptr_t{}:Address(items.back(),Link));
        Write(list+0x10,static_cast<uint32_t>(items.size()));
        for(size_t n=0;n<items.size();++n){
            const size_t row=items[n]*RowBytes;
            Write(row+Link,n?Address(items[n-1],Link):uintptr_t{});
            Write(row+Link+8,n+1<items.size()?Address(items[n+1],Link):uintptr_t{});
            Write(row+0x388,uint32_t(list==Active));
        }
    }
public:
    EffectPoolPartition(uint32_t id,uintptr_t image,std::span<uint8_t> owner,uint32_t count,
                        std::function<bool()> live)
        :id_(id),count_(count),image_(image),owner_(owner),live_(std::move(live)){
        const auto address=uintptr_t(owner_.data());
        if(!id_||!image_||image_>UINTPTR_MAX-0x7cfb40||!count_||count_>MaxRows||
           !address||(address&15)||OwnerBytes>UINTPTR_MAX-address||owner_.size()!=OwnerBytes||
           !live_||!Stable())throw std::invalid_argument("native effect pool partition");
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 1;}
    size_t Size()const noexcept override{return 8+count_+MaxRows+count_*4;}
    bool Stable()const noexcept override{
        try{Order order;return live_()&&Inspect(order);}catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes result;
        result.reserve(Size());
        AppendCapture(result);
        return result;
    }
    void AppendCapture(Bytes& result)const override{
        Order order;
        if(!live_()||!Inspect(order))throw std::runtime_error("native effect pool changed");
        Put32(result,count_);
        Put32(result,order.active);
        result.insert(result.end(),order.partition.begin(),order.partition.begin()+count_);
        result.insert(result.end(),order.cache.begin(),order.cache.end());
        for(size_t n=0;n<count_;++n)Put32(result,Read<uint32_t>(n*RowBytes+0x124));
    }
    bool Validate(std::span<const uint8_t> bytes)const noexcept override{
        if(bytes.size()!=Size()||Get32(bytes)!=count_||Get32(bytes.subspan(4))>count_)return false;
        std::array<bool,MaxRows> seen{};
        for(const auto slot:bytes.subspan(8,count_)){
            if(slot>=count_||seen[slot])return false;
            seen[slot]=true;
        }
        seen.fill(false);
        bool ended=false;
        for(const auto slot:bytes.subspan(8+count_,MaxRows)){
            if(slot==Missing){ended=true;continue;}
            if(ended||slot>=count_||seen[slot])return false;
            seen[slot]=true;
        }
        return true;
    }
    void Apply(std::span<const uint8_t> bytes)noexcept override{
        const auto active=Get32(bytes.subspan(4));
        const auto partition=bytes.subspan(8,count_);
        RestoreQueue(Active,partition.first(active));
        RestoreQueue(Free,partition.subspan(active));
        for(size_t n=0;n<MaxRows;++n){
            const auto slot=bytes[8+count_+n];
            Write(Cache+n*8,slot==Missing?uintptr_t{}:Address(slot));
        }
        for(size_t n=0;n<count_;++n)
            Write(n*RowBytes+0x124,Get32(bytes.subspan(8+count_+MaxRows+n*4)));
    }
};
}
