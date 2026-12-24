// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_knockback_state.hpp"

namespace JStarsRollback {
// Audited action-runner motion subset, not a contact registry/collision world.
// The original component-4 factory selects the native action runners below.
// Each derived constructor calls the original 0x2a6d0 base constructor.
struct ActionMotionLayout {
    uintptr_t vtable;
    size_t extent, clocks;
};
inline constexpr auto ActionMotionLayouts=std::to_array<ActionMotionLayout>({
    {0x7b0870,0xd00,3},{0x7af3d0,0xd00,3},{0x7b0450,0xd00,3},{0x7aefb0,0xd00,3},
    {0x7b0240,0xd00,3},{0x7b0660,0xd00,3},{0x7af1c0,0xd00,3},{0x7b0030,0xd00,3},
    {0x7af5e0,0xd00,3},{0x7af7f0,0xd00,3},{0x7afa00,0xd00,3},{0x7afc10,0xd20,4},
    {0x7afe20,0xd00,3},
});
inline const ActionMotionLayout* FindActionMotionLayout(uintptr_t image,uintptr_t vtable) noexcept {
    const auto entry=std::ranges::find(ActionMotionLayouts,vtable-image,&ActionMotionLayout::vtable);
    return entry==ActionMotionLayouts.end()?nullptr:&*entry;
}

// The graph and authored-resource changes need separate checkpoint support.
class ActionMotionDomain final:public StateDomain {
    uint32_t id_,family_{};
    void* action_;
    uintptr_t base_,resource_{};
    std::function<bool()> lifetime_;
    std::unique_ptr<KnockbackDomain> motion_;
    static constexpr std::array<size_t,4> Clocks{0xaf0,0xb10,0xb60,0xcf8};
    const ActionMotionLayout* layout_{};
    bool proposal_{};
    static constexpr std::array<size_t,2> MotionVectors{0xa70,0xa90};
    template<class T>T Read(size_t at)const noexcept{return JStarsMotionProbe::Field<T>(action_,at);}
    void Write32(size_t at,uint32_t bits)noexcept{std::memcpy(static_cast<uint8_t*>(action_)+at,&bits,4);}
    bool Type()const noexcept{
        if(Read<uintptr_t>(0)!=base_+layout_->vtable||Read<uintptr_t>(0xa68)!=resource_)return false;
        for(auto at:std::span(Clocks).first(layout_->clocks))if(Read<uintptr_t>(at)!=base_+0x7d4740)return false;
        return true;
    }
public:
    // live covers this action allocation/resource and their local generations;
    // a native destructor can retain the base class vtable. No owner-node
    // relationship is asserted for action+0x10 (native initializes it to -1).
    ActionMotionDomain(uint32_t id,void* action,size_t extent,JStarsKnockback::Tail& tail,
                       unsigned hz,uintptr_t base,std::function<bool()> live,int slot=-1):
        id_(id),action_(action),base_(base),lifetime_(std::move(live)),proposal_(slot!=-1){
        if(!id_||!action_||extent<0xd00||(hz!=30&&hz!=60)||(reinterpret_cast<uintptr_t>(action_)&15)||
           !base_||!lifetime_||!lifetime_())throw std::invalid_argument("native action motion binding");
        layout_=FindActionMotionLayout(base_,Read<uintptr_t>(0));
        if(!layout_||extent<layout_->extent)throw std::invalid_argument("unsupported action runner layout");
        family_=uint32_t(layout_-ActionMotionLayouts.data());
        resource_=Read<uintptr_t>(0xa68);
        if(!Type())throw std::invalid_argument("native action motion timers");
        motion_=std::make_unique<KnockbackDomain>(id_,action_,extent,tail,hz,lifetime_,slot);
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 0x10000u|motion_->Version();}
    size_t Size()const noexcept override{return 4+motion_->Size()+20*layout_->clocks+(proposal_?32:0);}
    bool Stable()const noexcept override{
        try{return lifetime_()&&Type()&&motion_->Stable();}catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes b;b.reserve(Size());AppendCapture(b);return b;
    }
    void AppendCapture(Bytes& b)const override{
        Put32(b,family_);motion_->AppendCapture(b);
        for(auto clock:std::span(Clocks).first(layout_->clocks))for(size_t at=8;at<=0x18;at+=4)Put32(b,Read<uint32_t>(clock+at));
        if(proposal_)
            for(auto vector:MotionVectors)for(size_t at=0;at<16;at+=4)Put32(b,Read<uint32_t>(vector+at));
    }
    bool Validate(std::span<const uint8_t> b)const noexcept override{
        if(b.size()!=Size()||Get32(b)!=family_||!motion_->Validate(b.subspan(4,motion_->Size())))return false;
        const size_t timers=4+motion_->Size();
        const size_t after_timers=timers+20*layout_->clocks;
        for(size_t at=timers;at<after_timers;at+=20){
            // Native2f2df0 accepts any other mode as inactive, and finite
            // negative targets remain well-defined. Do not invent enum/range
            // restrictions from the usual start/reset API alone.
            for(size_t field=4;field<=16;field+=4){
                auto bits=Get32(b.subspan(at+field));float value;std::memcpy(&value,&bits,4);
                if(!std::isfinite(value))return false;
            }
        }
        for(size_t at=after_timers;at<b.size();at+=4)
            if(!std::isfinite(std::bit_cast<float>(Get32(b.subspan(at)))))return false;
        return true;
    }
    void Apply(std::span<const uint8_t> b)noexcept override{
        motion_->Apply(b.subspan(4,motion_->Size()));size_t input=4+motion_->Size();
        for(auto clock:std::span(Clocks).first(layout_->clocks))for(size_t at=8;at<=0x18;at+=4,input+=4)Write32(clock+at,Get32(b.subspan(input)));
        if(proposal_)
            for(auto vector:MotionVectors)for(size_t at=0;at<16;at+=4,input+=4)Write32(vector+at,Get32(b.subspan(input)));
    }
};
}
