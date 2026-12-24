// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_snapshot.hpp"
#include "replus_motion_probe.hpp"

namespace JStarsRollback {
// The title's AI context (native constructor 70c0, allocation 0x40 / 64 bytes)
// contains five owned subsystem pointers and a four-word xorshift128 stream.
// Capture only that stream, not the AI/event/relationship allocation graph.
// Other objects have separate streams; this is not a whole-game RNG domain.
class AiRandomDomain final:public StateDomain {
    uint32_t id_;
    void* context_;
    unsigned hz_;
    std::array<uintptr_t,5> anchors_{};
    std::function<bool()> lifetime_;
    template<class T>T Read(size_t at)const noexcept{
        T value;std::memcpy(&value,static_cast<const uint8_t*>(context_)+at,sizeof(value));return value;
    }
public:
    // live must cover context allocation generation and its binding to the
    // native global at 7e4cf8. Quiescence is required by the owning StateSchema.
    AiRandomDomain(uint32_t id,void* context,size_t extent,unsigned hz,std::function<bool()> live):
        id_(id),context_(context),hz_(hz),lifetime_(std::move(live)){
        if(!id_||!context_||extent<0x40||(hz!=30&&hz!=60)||!lifetime_||!lifetime_())
            throw std::invalid_argument("native AI random binding");
        for(size_t n=0;n<anchors_.size();++n)anchors_[n]=Read<uintptr_t>(n*8);
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 1;}
    size_t Size()const noexcept override{return 16;}
    bool Stable()const noexcept override{
        try{
            if(!lifetime_()||JStarsRate::mode!=int(hz_))return false;
            for(size_t n=0;n<anchors_.size();++n)
                if(Read<uintptr_t>(n*8)!=anchors_[n])return false;
            return true;
        }catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes out;for(size_t at=0x28;at<0x38;at+=4)Put32(out,Read<uint32_t>(at));return out;
    }
    // Even the all-zero fixed point is legal native input. Do not invent seed
    // restrictions that the native generator does not enforce.
    bool Validate(std::span<const uint8_t> bytes)const noexcept override{return bytes.size()==Size();}
    void Apply(std::span<const uint8_t> bytes)noexcept override{
        for(size_t n=0;n<4;++n){const auto word=Get32(bytes.subspan(n*4));
            std::memcpy(static_cast<uint8_t*>(context_)+0x28+n*4,&word,4);}
    }
};
}
