// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_snapshot.hpp"
#include "knockback_timing.hpp"

namespace JStarsRollback {
// First audited native routine-state domain, not a complete battle snapshot.
// Verified reads: actor+8,+b4,+a80..8f,+ad0,+ad4,+be4 and host Tail.
// Native 2e5c0 writes only +a80..8f / +ad4. This bare adapter does not certify
// the receiver class: ActionMotionDomain binds the audited native runner family.
// Never bind small Fighter component6. The local +10 guard word is scalar/config
// storage in that family, not an owner-node pointer.
class KnockbackDomain final:public StateDomain {
    uint32_t id_;
    void* actor_;
    int actor_id_;
    int slot_;
    uintptr_t anchor_{};
    unsigned hz_;
    JStarsKnockback::Tail& tail_;
    std::function<bool()> lifetime_;
    template<class T>T Read(size_t at)const noexcept{return JStarsMotionProbe::Field<T>(actor_,at);}
    void Write32(size_t at,uint32_t bits)noexcept{std::memcpy(static_cast<uint8_t*>(actor_)+at,&bits,4);}
public:
    KnockbackDomain(uint32_t id,void* actor,size_t extent,JStarsKnockback::Tail& tail,unsigned hz,
                    std::function<bool()> lifetime,int slot=-1):
        id_(id),actor_(actor),actor_id_(-1),slot_(slot),hz_(hz),tail_(tail),lifetime_(std::move(lifetime)){
        if(!id||!actor||extent<0xbe8||(reinterpret_cast<uintptr_t>(actor)&15)||
           (hz!=30&&hz!=60)||!lifetime_)throw std::invalid_argument("knockback binding");
        // Validate caller-owned lifetime BEFORE the first read from actor.
        if(!lifetime_())throw std::invalid_argument("expired knockback binding");
        actor_id_=Read<int>(8);anchor_=Read<uintptr_t>(0x10);
        if(actor_id_<0||actor_id_>=24||slot_<-1||slot_>=24)throw std::invalid_argument("knockback actor identity");
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return slot_==-1?3:4;}
    size_t Size()const noexcept override{return 72;}
    bool Stable()const noexcept override{
        try{return lifetime_()&&JStarsRate::mode==int(hz_)&&Read<int>(8)==actor_id_&&Read<uintptr_t>(0x10)==anchor_&&
            (!tail_.actor||tail_.actor==actor_);}catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes b;b.reserve(Size());AppendCapture(b);return b;
    }
    void AppendCapture(Bytes& b)const override{
        Put32(b,uint32_t(slot_==-1?actor_id_:slot_));Put32(b,Read<uint32_t>(0xb4));
        for(size_t off:{size_t{0xa80},size_t{0xa84},size_t{0xa88},size_t{0xa8c},size_t{0xad0},size_t{0xad4},size_t{0xbe4}})Put32(b,Read<uint32_t>(off));
        for(size_t off=0;off<16;off+=4){uint32_t bits;std::memcpy(&bits,tail_.velocity.data()+off,4);Put32(b,bits);}
        uint32_t damping;std::memcpy(&damping,&tail_.damping,4);Put32(b,damping);
        Put32(b,tail_.actor?1u:0u);Put32(b,tail_.repeat?1u:0u);
        Put32(b,std::bit_cast<uint32_t>(tail_.hold));Put32(b,tail_.authored_pair?1u:0u);
    }
    bool Validate(std::span<const uint8_t> b)const noexcept override{
        if(b.size()!=Size()||Get32(b)!=uint32_t(slot_==-1?actor_id_:slot_)||Get32(b.subspan(56))>1||Get32(b.subspan(60))>1||Get32(b.subspan(68))>1||
           !std::isfinite(std::bit_cast<float>(Get32(b.subspan(64)))))return false;
        for(size_t offset=8;offset<=52;offset+=4){
            auto bits=Get32(b.subspan(offset));float f;std::memcpy(&f,&bits,4);
            if(!std::isfinite(f))return false;
            if(offset==28&&f<0)return false;
            if(offset==32&&f!=0.f&&std::abs(f-1.f/hz_)>.0000001f)return false;
        }
        return true;
    }
    void Apply(std::span<const uint8_t> b)noexcept override{
        Write32(0xb4,Get32(b.subspan(4)));size_t index=8;
        for(size_t off:{size_t{0xa80},size_t{0xa84},size_t{0xa88},size_t{0xa8c},size_t{0xad0},size_t{0xad4},size_t{0xbe4}}){Write32(off,Get32(b.subspan(index)));index+=4;}
        for(size_t off=0;off<16;off+=4){auto bits=Get32(b.subspan(36+off));std::memcpy(tail_.velocity.data()+off,&bits,4);}
        auto damping=Get32(b.subspan(52));std::memcpy(&tail_.damping,&damping,4);
        tail_.actor=Get32(b.subspan(56))?actor_:nullptr;tail_.repeat=Get32(b.subspan(60))!=0;
        tail_.hold=std::bit_cast<float>(Get32(b.subspan(64)));tail_.authored_pair=Get32(b.subspan(68))!=0;
    }
};
}
