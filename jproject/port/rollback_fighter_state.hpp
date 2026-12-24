// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_snapshot.hpp"
#include "replus_motion_probe.hpp"

namespace JStarsRollback {
// Audited scalar resource subset of native Fighter component 6. This is not
// the action/model runner, embedded timers, collision state or whole fighter.
class FighterResourceDomain final:public StateDomain {
    uint32_t id_;
    void* fighter_;
    uintptr_t base_,owner_{};
    unsigned hz_;
    int component_{},actor_{},team_{},roster_{},ordinal_{},character_{},network_slot_;
    std::array<unsigned char,0x58> descriptor_{};
    std::function<bool()> lifetime_;
    template<class T>T Read(size_t at)const noexcept{return JStarsMotionProbe::Field<T>(fighter_,at);}
    void Write(size_t at,uint32_t n)noexcept{std::memcpy(static_cast<uint8_t*>(fighter_)+at,&n,4);}
    static constexpr size_t Resources[]{0xac,0xb0,0xb4,0xb8,0xbc,0xc0};
    bool Class()const noexcept{return Read<uintptr_t>(0)==base_+0x7b1620;}
    std::array<uint32_t,5> IdentityWords()const noexcept{
        if(network_slot_>=0)return {0x80000000u|uint32_t(network_slot_),0,0,uint32_t(ordinal_),uint32_t(character_)};
        return {uint32_t(actor_),uint32_t(team_),uint32_t(roster_),uint32_t(ordinal_),uint32_t(character_)};
    }
public:
    // live must cover BOTH component and owner allocation generations. Native
    // destructor 5abf0 retains the class vtable; a type check is insufficient.
    // base must be the independently validated original native image.
    FighterResourceDomain(uint32_t id,void* fighter,size_t extent,unsigned hz,uintptr_t base,
                          std::function<bool()> live,int network_slot=-1):
        id_(id),fighter_(fighter),base_(base),hz_(hz),network_slot_(network_slot),lifetime_(std::move(live)){
        if(!id||!fighter||extent<0x2c0||!base||(hz!=30&&hz!=60)||
           network_slot_ < -1||network_slot_ > 1||!lifetime_||!lifetime_())
            throw std::invalid_argument("fighter resource binding");
        if(!Class()||Read<uintptr_t>(0x20)!=reinterpret_cast<uintptr_t>(fighter_))
            throw std::invalid_argument("fighter resource class");
        owner_=Read<uintptr_t>(0x10);component_=Read<int>(8);
        if(!owner_)throw std::invalid_argument("fighter resource owner");
        actor_=JStarsMotionProbe::Field<int>(reinterpret_cast<void*>(owner_),8);
        team_=Read<int>(0x28);roster_=Read<int>(0x2c);ordinal_=Read<int>(0x30);character_=Read<int>(0x3c);
        if(actor_<0||actor_>=24||team_<0||team_>1||roster_<0||roster_>3||ordinal_!=0||character_<0)
            throw std::invalid_argument("fixed-roster fighter identity");
        std::memcpy(descriptor_.data(),static_cast<uint8_t*>(fighter_)+0x28,descriptor_.size());
    }
    uint32_t Id()const noexcept override{return id_;}
    // Local-only composition handle; never part of the canonical payload.
    void* LocalObject()const noexcept{return fighter_;}
    uint32_t Version()const noexcept override{return network_slot_<0?1u:2u;}
    size_t Size()const noexcept override{return 48;}
    bool Stable()const noexcept override{
        try{return lifetime_()&&JStarsRate::mode==int(hz_)&&Class()&&Read<int>(8)==component_&&
            Read<uintptr_t>(0x10)==owner_&&Read<uintptr_t>(0x20)==reinterpret_cast<uintptr_t>(fighter_)&&
            JStarsMotionProbe::Field<int>(reinterpret_cast<void*>(owner_),8)==actor_&&
            std::memcmp(descriptor_.data(),static_cast<uint8_t*>(fighter_)+0x28,descriptor_.size())==0;
        }catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes b;b.reserve(Size());AppendCapture(b);return b;
    }
    void AppendCapture(Bytes& b)const override{
        for(auto word:IdentityWords())Put32(b,word);
        Put32(b,Read<uint32_t>(0x80));
        for(auto at:Resources)Put32(b,Read<uint32_t>(at));
    }
    bool Validate(std::span<const uint8_t> b)const noexcept override{
        if(b.size()!=Size())return false;
        const auto identity=IdentityWords();
        for(size_t n=0;n<identity.size();++n)if(Get32(b.subspan(n*4))!=identity[n])return false;
        // Native resource writers clamp negatives. Do not impose guessed gauge
        // ordering or a character-independent maximum on mutable stamina caps.
        for(size_t at=24;at<48;at+=4)if(Get32(b.subspan(at))>uint32_t(INT32_MAX))return false;
        return Get32(b.subspan(32))!=0&&Get32(b.subspan(44))!=0;
    }
    void Apply(std::span<const uint8_t> b)noexcept override{
        Write(0x80,Get32(b.subspan(20)));size_t index=24;
        for(auto at:Resources){Write(at,Get32(b.subspan(index)));index+=4;}
    }
};
// Fighter-local xorshift128 state used by 5cfc0's property/reaction branch.
// This is distinct from the global AI RNG. Binding must outlive this domain.
class FighterRandomDomain final:public StateDomain {
    uint32_t id_;
    FighterResourceDomain& binding_;
public:
    FighterRandomDomain(uint32_t id,FighterResourceDomain& binding):id_(id),binding_(binding){
        if(!id_||!binding_.Stable())throw std::invalid_argument("fighter random binding");
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 1;}
    size_t Size()const noexcept override{return 16;}
    bool Stable()const noexcept override{return binding_.Stable();}
    Bytes Capture()const override{
        Bytes b;b.reserve(Size());AppendCapture(b);return b;
    }
    void AppendCapture(Bytes& b)const override{
        for(size_t at=0x2a8;at<0x2b8;at+=4)
            Put32(b,JStarsMotionProbe::Field<uint32_t>(binding_.LocalObject(),at));
    }
    bool Validate(std::span<const uint8_t> b)const noexcept override{return b.size()==Size();}
    void Apply(std::span<const uint8_t> b)noexcept override{
        for(size_t n=0;n<4;++n){const auto word=Get32(b.subspan(n*4));
            std::memcpy(static_cast<uint8_t*>(binding_.LocalObject())+0x2a8+n*4,&word,4);}
    }
};
}
