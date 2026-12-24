// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_input_state.hpp"

namespace JStarsRollback {
// Fixed-roster human command history at the phase-1 event-7 boundary. Native
// 6bcf0 also calls 85190 to send device/rumble output; that external side effect
// is deliberately outside this domain and must not be repeated during replay.
// This is not an entire actor, component graph, scheduler or battle snapshot.
class HumanControllerDomain final:public StateDomain {
    uint32_t id_;
    void* outer_;
    uintptr_t base_,owner_{};
    int component_{},player_{},mode_{},actor_{};
    std::function<bool()> lifetime_;
    std::unique_ptr<HumanInputDomain> inner_;
    template<class T>T Read(size_t at)const noexcept{return JStarsMotionProbe::Field<T>(outer_,at);}
    template<class T>void Write(size_t at,T value)noexcept{
        std::memcpy(static_cast<uint8_t*>(outer_)+at,&value,sizeof(value));
    }
    static constexpr size_t Begin=0x30,End=0x200;
    bool NativeClass()const noexcept{
        if(Read<uintptr_t>(0)!=base_+0x7b1e20||Read<uintptr_t>(0x200)!=base_+0x7b2fb0)return false;
        constexpr size_t slots[]{0x60,0x68,0x70,0x78};
        constexpr size_t getters[]{0x52acc0,0x52acd0,0x52ace0,0x52acf0};
        for(unsigned n=0;n<4;++n)
            if(JStarsMotionProbe::Field<uintptr_t>(reinterpret_cast<void*>(base_+0x7b1e20),slots[n])!=base_+getters[n])return false;
        return true;
    }
    bool NativeCode()const noexcept{
        // This implementation substitutes the four original getters with their
        // fixed-field equivalents. Reject a different native class/override.
        constexpr uint8_t a[]{0x48,0x63,0xc6,0x8b,0x44,0x87,0x30,0xc3};
        constexpr uint8_t b[]{0x48,0x63,0xc6,0x8b,0x84,0x87,0xa4,0,0,0,0xc3};
        constexpr uint8_t c[]{0x48,0x63,0xc6,0x8b,0x84,0x87,0x18,1,0,0,0xc3};
        constexpr uint8_t d[]{0x48,0x63,0xc6,0x8b,0x84,0x87,0x8c,1,0,0,0xc3};
        return std::memcmp(reinterpret_cast<void*>(base_+0x52acc0),a,sizeof(a))==0&&
            std::memcmp(reinterpret_cast<void*>(base_+0x52acd0),b,sizeof(b))==0&&
            std::memcmp(reinterpret_cast<void*>(base_+0x52ace0),c,sizeof(c))==0&&
            std::memcmp(reinterpret_cast<void*>(base_+0x52acf0),d,sizeof(d))==0;
    }
    void Finish()noexcept{
        const uint32_t pressed=Read<uint32_t>(0x224),current=Read<uint32_t>(0x21c);
        for(unsigned button=0;button<29;++button){
            const size_t at=button*4;const uint32_t bit=uint32_t{1}<<button;
            if(pressed&bit){
                Write(0x30+at,Read<uint32_t>(0x30+at)+uint32_t{1});
                Write(0x118+at,Read<uint32_t>(0x118+at)+uint32_t{1});
                // Native 6c25d calls vtable+0x70 again, after updating +0x118.
                // The fourth array therefore becomes the third array PLUS ONE,
                // rather than incrementing its own old value. Preserve it.
                Write(0x18c+at,Read<uint32_t>(0x118+at)+uint32_t{1});
            }
            if(current&bit)Write(0xa4+at,Read<uint32_t>(0xa4+at)+uint32_t{1});
        }
    }
public:
    // live must cover both the component allocation and its owner (+0x10),
    // including their local allocation generations; pointer reuse is not an
    // identity. base is the already validated, mapped native image.
    HumanControllerDomain(uint32_t id,void* outer,size_t extent,unsigned hz,uintptr_t base,std::function<bool()> live,
                          int network_slot=-1):
        id_(id),outer_(outer),base_(base),lifetime_(std::move(live)){
        if(!id_||!outer_||extent<0x598||!base_||!lifetime_||!lifetime_())
            throw std::invalid_argument("native human controller binding");
        if(!NativeClass()||!NativeCode()||Read<uintptr_t>(0x20)!=reinterpret_cast<uintptr_t>(outer_))
            throw std::invalid_argument("native human controller class");
        owner_=Read<uintptr_t>(0x10);component_=Read<int>(8);
        player_=Read<int>(0x28);mode_=Read<int>(0x2c);
        if(!owner_)throw std::invalid_argument("native human controller owner");
        actor_=JStarsMotionProbe::Field<int>(reinterpret_cast<void*>(owner_),8);
        if(actor_!=Read<int>(0x20c)||player_!=Read<int>(0x208)||mode_!=(network_slot<0?1:2))
            throw std::invalid_argument("native human controller identity");
        inner_=std::make_unique<HumanInputDomain>(id_,static_cast<uint8_t*>(outer_)+0x200,extent-0x200,hz,lifetime_,network_slot);
    }
    uint32_t Id()const noexcept override{return id_;}
    // Include the inner format revision in the composite domain revision.
    uint32_t Version()const noexcept override{return 0x10000u|inner_->Version();}
    size_t Size()const noexcept override{return inner_->Size()+End-Begin;}
    bool Stable()const noexcept override{
        try{return lifetime_()&&NativeClass()&&NativeCode()&&Read<int>(8)==component_&&Read<uintptr_t>(0x10)==owner_&&
            Read<uintptr_t>(0x20)==reinterpret_cast<uintptr_t>(outer_)&&Read<int>(0x28)==player_&&Read<int>(0x2c)==mode_&&
            JStarsMotionProbe::Field<int>(reinterpret_cast<void*>(owner_),8)==actor_&&inner_->Stable();
        }catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes b;b.reserve(Size());AppendCapture(b);return b;
    }
    void AppendCapture(Bytes& b)const override{
        inner_->AppendCapture(b);
        for(size_t at=Begin;at<End;at+=4)Put32(b,Read<uint32_t>(at));
    }
    bool Validate(std::span<const uint8_t> b)const noexcept override{
        return b.size()==Size()&&inner_->Validate(b.first(inner_->Size()));
    }
    void Apply(std::span<const uint8_t> b)noexcept override{
        inner_->Apply(b.first(inner_->Size()));size_t offset=inner_->Size();
        for(size_t at=Begin;at<End;at+=4,offset+=4)Write(at,Get32(b.subspan(offset)));
    }
    bool Advance(const CommandPacket& packet){
        if(!Stable()||!inner_->Advance(base_,packet))return false;
        Finish();return true;
    }
    bool AdvanceMapped(const CommandPacket& packet,bool suppressed){
        if(!Stable()||!inner_->AdvanceMapped(base_,packet,suppressed))return false;
        Finish();return true;
    }
    bool AdvanceSkipped(){
        if(!Stable()||!inner_->AdvanceSkipped(base_))return false;
        Finish();return true;
    }
};
}
