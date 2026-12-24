// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_snapshot.hpp"
#include <bit>
#include <cmath>
#include <cstring>

namespace JStarsRollback {
// Registered Transform component at native slot zero. The surrounding
// component, its owner and other scene volumes have separate lifetimes.
class FighterTransformDomain final : public StateDomain {
    static constexpr uintptr_t NativeType=0x7b1840;
    static constexpr size_t Vectors=0x90,VectorBytes=0x40;
    uint32_t id_,slot_,route_{};
    uintptr_t owner_,vtable_;
    std::span<uint8_t> transform_;
    std::function<bool()> bound_;

    template<class T> T Read(size_t offset)const noexcept{
        T value;
        std::memcpy(&value,transform_.data()+offset,sizeof(value));
        return value;
    }
    void Write(size_t offset,uint32_t value)noexcept{
        std::memcpy(transform_.data()+offset,&value,sizeof(value));
    }
public:
    static constexpr size_t Extent=0xd4;
    FighterTransformDomain(uint32_t id,uint32_t slot,uintptr_t base,uintptr_t owner,
                          std::span<uint8_t> transform,std::function<bool()> bound)
        :id_(id),slot_(slot),owner_(owner),vtable_(base+NativeType),transform_(transform),bound_(std::move(bound)){
        const auto address=uintptr_t(transform_.data());
        if(!id_||slot_>1||!base||base>UINTPTR_MAX-NativeType||!owner_||!address||(address&15)||
           transform_.size()<Extent||address>UINTPTR_MAX-Extent||!bound_||!bound_())
            throw std::invalid_argument("registered fighter transform");
        route_=Read<uint32_t>(0xd0);
        if(!Stable())throw std::invalid_argument("registered fighter transform class");
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 1;}
    size_t Size()const noexcept override{return 16+VectorBytes;}
    bool Stable()const noexcept override{
        try{
            return bound_()&&Read<uintptr_t>(0)==vtable_&&Read<uintptr_t>(0x10)==owner_&&
                Read<uintptr_t>(0x20)==uintptr_t(transform_.data())&&Read<uint32_t>(0xd0)==route_;
        }catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes payload;payload.reserve(Size());AppendCapture(payload);return payload;
    }
    void AppendCapture(Bytes& payload)const override{
        Put32(payload,slot_);Put32(payload,route_);
        Put32(payload,Read<uint32_t>(0x80));Put32(payload,Read<uint32_t>(0x84));
        for(size_t offset=0;offset<VectorBytes;offset+=4)Put32(payload,Read<uint32_t>(Vectors+offset));
    }
    bool Validate(std::span<const uint8_t> payload)const noexcept override{
        if(payload.size()!=Size()||Get32(payload)!=slot_||Get32(payload.subspan(4))!=route_)return false;
        for(size_t offset=16;offset<Size();offset+=4)
            if(!std::isfinite(std::bit_cast<float>(Get32(payload.subspan(offset)))))return false;
        return true;
    }
    void Apply(std::span<const uint8_t> payload)noexcept override{
        Write(0x80,Get32(payload.subspan(8)));Write(0x84,Get32(payload.subspan(12)));
        for(size_t offset=0;offset<VectorBytes;offset+=4)
            Write(Vectors+offset,Get32(payload.subspan(16+offset)));
    }
};

// Position-related fields read and written by the native action commit paths.
// The caller owns and verifies the action, owner and transform lifetimes.
class ActionPositionDomain final : public StateDomain {
    static constexpr size_t Proposal = 0xa90;
    static constexpr size_t Position = 0x90;
    static constexpr size_t VectorBytes = 16;
    uint32_t id_, actor_{};
    uint8_t* action_;
    uint8_t* transform_;
    uintptr_t action_class_{}, transform_class_;
    std::function<bool()> bound_;

    template<class T> static T Read(const uint8_t* data,size_t at) noexcept {
        T value;
        std::memcpy(&value,data+at,sizeof(value));
        return value;
    }

public:
    ActionPositionDomain(uint32_t id,std::span<uint8_t> action,std::span<uint8_t> transform,
                         uintptr_t base,std::function<bool()> bound)
        : id_(id), action_(action.data()), transform_(transform.data()), transform_class_(base+0x7b1840),
          bound_(std::move(bound)) {
        const auto a=reinterpret_cast<uintptr_t>(action_);
        const auto t=reinterpret_cast<uintptr_t>(transform_);
        if(!id_||!base||base>UINTPTR_MAX-0x7b1840||!a||!t||(a&15)||(t&15)||
           action.size()<Proposal+VectorBytes||transform.size()<Position+VectorBytes||
           action.size()>UINTPTR_MAX-a||transform.size()>UINTPTR_MAX-t||
           (a<t+transform.size()&&t<a+action.size())||!bound_||!bound_())
            throw std::invalid_argument("action position binding");
        action_class_=Read<uintptr_t>(action_,0);
        actor_=Read<uint32_t>(action_,8);
        if((action_class_!=base+0x7af3d0&&action_class_!=base+0x7b0870)||actor_>=24||!Stable())
            throw std::invalid_argument("action position identity");
    }

    uint32_t Id() const noexcept override { return id_; }
    uint32_t Version() const noexcept override { return 1; }
    size_t Size() const noexcept override { return 4+2*VectorBytes; }

    bool Stable() const noexcept override {
        try {
            return bound_()&&Read<uintptr_t>(action_,0)==action_class_&&Read<uint32_t>(action_,8)==actor_&&
                   Read<uintptr_t>(transform_,0)==transform_class_;
        } catch(...) { return false; }
    }

    Bytes Capture() const override {
        Bytes encoded;
        encoded.reserve(Size());
        AppendCapture(encoded);
        return encoded;
    }

    void AppendCapture(Bytes& encoded) const override {
        Put32(encoded,actor_);
        for(size_t at=0;at<VectorBytes;at+=4)Put32(encoded,Read<uint32_t>(action_,Proposal+at));
        for(size_t at=0;at<VectorBytes;at+=4)Put32(encoded,Read<uint32_t>(transform_,Position+at));
    }

    bool Validate(std::span<const uint8_t> encoded) const noexcept override {
        if(encoded.size()!=Size()||Get32(encoded)!=actor_)return false;
        for(size_t at=4;at<encoded.size();at+=4)
            if(!std::isfinite(std::bit_cast<float>(Get32(encoded.subspan(at)))))return false;
        return true;
    }

    void Apply(std::span<const uint8_t> encoded) noexcept override {
        for(size_t at=0;at<VectorBytes;at+=4){
            const auto delta=Get32(encoded.subspan(4+at));
            const auto position=Get32(encoded.subspan(4+VectorBytes+at));
            std::memcpy(action_+Proposal+at,&delta,4);
            std::memcpy(transform_+Position+at,&position,4);
        }
    }
};
}
