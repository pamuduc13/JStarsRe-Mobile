// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_snapshot.hpp"
#include "replus_motion_probe.hpp"

namespace JStarsRollback {
// Native AI event manager: 64 embedded nodes, not the separate scene-event
// allocator. Payloads are four 32-bit scalar values, never native pointers.
// The AI relationship graph and full event producers/consumers remain separate.
class AiEventPoolDomain final:public StateDomain {
    uint32_t id_;
    void* pool_;
    void* owner_;
    unsigned hz_;
    std::function<bool()> lifetime_;
    static constexpr uint32_t Count=64;
    static constexpr size_t Stride=0x30;
    struct Topology {uint32_t free{};std::array<uint32_t,Count> order{};};
    template<class T>T Read(size_t at)const noexcept{return JStarsMotionProbe::Field<T>(pool_,at);}
    template<class T>void Write(size_t at,T value)noexcept{std::memcpy(static_cast<uint8_t*>(pool_)+at,&value,sizeof(value));}
    void* Node(uint32_t index)const noexcept{return static_cast<uint8_t*>(pool_)+index*Stride;}
    bool Index(uintptr_t address,uint32_t& index)const noexcept{
        const auto begin=reinterpret_cast<uintptr_t>(pool_);
        if(address<begin||address-begin>=Count*Stride||(address-begin)%Stride)return false;
        index=uint32_t((address-begin)/Stride);return true;
    }
    bool Inspect(Topology& out)const noexcept{
        const uint32_t counts[]{Read<uint32_t>(0xc10),Read<uint32_t>(0xc28)};
        if(counts[0]>Count||counts[1]>Count||counts[0]+counts[1]!=Count)return false;
        std::array<bool,Count> seen{};size_t write{};out.free=counts[0];
        for(unsigned list=0;list<2;++list){
            const size_t head_at=list?0xc18:0xc00,tail_at=list?0xc20:0xc08;
            auto current=Read<uintptr_t>(head_at);uintptr_t previous{};
            for(uint32_t n=0;n<counts[list];++n){
                uint32_t index{};
                // Validate that each link names an embedded node BEFORE any
                // read through it; reject cycles, cross-list aliases and reuse.
                if(!Index(current,index)||seen[index])return false;
                const auto at=size_t(index)*Stride;
                if(Read<uintptr_t>(at)!=previous)return false;
                seen[index]=true;out.order[write++]=index;
                previous=current;current=Read<uintptr_t>(at+8);
            }
            if(current||Read<uintptr_t>(tail_at)!=previous)return false;
        }
        return write==Count;
    }
public:
    // live covers BOTH pool and owning AI-context allocation generations and
    // their global binding. No inspection can prove reuse from addresses alone.
    AiEventPoolDomain(uint32_t id,void* pool,size_t extent,void* owner,size_t owner_extent,
                      unsigned hz,std::function<bool()> live):
        id_(id),pool_(pool),owner_(owner),hz_(hz),lifetime_(std::move(live)){
        if(!id||!pool||extent<0xc30||!owner||owner_extent<0x40||(hz!=30&&hz!=60)||!lifetime_||!lifetime_())
            throw std::invalid_argument("AI event pool binding");
        if(JStarsMotionProbe::Field<void*>(owner_,0x20)!=pool_)throw std::invalid_argument("AI event owner binding");
        Topology topology;if(!Inspect(topology))throw std::invalid_argument("AI event pool topology");
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 1;}
    size_t Size()const noexcept override{return 1288;}
    bool Stable()const noexcept override{
        try{
            if(!lifetime_()||JStarsRate::mode!=int(hz_)||JStarsMotionProbe::Field<void*>(owner_,0x20)!=pool_)return false;
            Topology topology;return Inspect(topology);
        }catch(...){return false;}
    }
    Bytes Capture()const override{
        Topology topology;if(!Inspect(topology))throw std::runtime_error("invalid AI event topology");
        Bytes b;Put32(b,topology.free);Put32(b,Count-topology.free);
        for(auto index:topology.order)Put32(b,index);
        std::array<bool,Count> active{};
        for(size_t n=topology.free;n<Count;++n)active[topology.order[n]]=true;
        // Native 9750 overwrites all 16 bytes before activation. Free-node
        // payloads are unobservable stale storage and cannot enter peer hashes.
        for(size_t node=0;node<Count;++node)for(size_t at=0x18;at<0x28;at+=4)
            Put32(b,active[node]?Read<uint32_t>(node*Stride+at):0u);
        return b;
    }
    bool Validate(std::span<const uint8_t> b)const noexcept override{
        if(b.size()!=Size())return false;
        const auto free=Get32(b),active=Get32(b.subspan(4));
        if(free>Count||active>Count||free+active!=Count)return false;
        std::array<bool,Count> seen{};
        for(size_t n=0;n<Count;++n){auto index=Get32(b.subspan(8+n*4));
            if(index>=Count||seen[index])return false;seen[index]=true;}
        for(size_t n=0;n<free;++n){auto index=Get32(b.subspan(8+n*4));
            for(size_t at=0;at<16;at+=4)
                if(Get32(b.subspan(8+Count*4+index*16+at)))return false;}
        return true;
    }
    void Apply(std::span<const uint8_t> b)noexcept override{
        const auto free=Get32(b);const uint32_t lengths[]{free,Count-free};size_t cursor{};
        for(unsigned list=0;list<2;++list){
            const auto length=lengths[list];void* head{};void* previous{};
            for(uint32_t n=0;n<length;++n){const auto index=Get32(b.subspan(8+cursor++*4));
                auto* node=Node(index);if(!head)head=node;
                Write(index*Stride,previous);Write(index*Stride+8,static_cast<void*>(nullptr));
                if(previous)std::memcpy(static_cast<uint8_t*>(previous)+8,&node,sizeof(node));
                previous=node;
            }
            Write(list?0xc18:0xc00,head);Write(list?0xc20:0xc08,previous);Write(list?0xc28:0xc10,length);
        }
        size_t offset=8+Count*4;
        for(size_t node=0;node<Count;++node)for(size_t at=0x18;at<0x28;at+=4,offset+=4)
            Write(node*Stride+at,Get32(b.subspan(offset)));
    }
};
}
