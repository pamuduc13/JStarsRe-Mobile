// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_snapshot.hpp"
#include "replus_motion_probe.hpp"

namespace JStarsRollback {
// Normalized native COMMANDS, after local bindings; not raw SDL/PS4 buttons.
// Analog triggers/inversion are resolved by the native packet producer.
// AdvanceMapped applies simulation-owned allow/suppression gates afterward.
struct CommandPacket {
    uint32_t commands{};
    uint8_t lx=127,ly=127,rx=127,ry=127;
};
static_assert(sizeof(CommandPacket)==8);

// Human sampling history used by 84d90 -> 84e20 -> 850b0. Local binding and
// inversion settings are guarded, never copied from another peer. Device output,
// input-tape writes and kind-2/3/4 providers are outside this gameplay domain.
// Nothing here installs a guest hook or reads physical controllers on replay.
class HumanInputDomain final:public StateDomain {
    uint32_t id_;
    void* state_;
    int player_{},actor_{},network_slot_=-1;
    int assignment_{},tape_slot_{};
    uintptr_t type_{};
    std::array<uint32_t,29> bindings_{};
    uint32_t inversion_{};
    unsigned hz_;
    std::function<bool()> lifetime_;
    template<class T>T Read(size_t at)const noexcept{return JStarsMotionProbe::Field<T>(state_,at);}
    template<class T>void Write(size_t at,T value)noexcept{std::memcpy(static_cast<uint8_t*>(state_)+at,&value,sizeof(value));}
    static constexpr size_t CounterBegin=0x30,CounterEnd=0x2e8;
    uint32_t PlayerKey() const noexcept { return network_slot_<0 ? uint32_t(player_) : 0x80000000u|uint32_t(network_slot_); }
    uint32_t ActorKey() const noexcept { return network_slot_<0 ? uint32_t(actor_) : 0u; }
    void FinalizePacket(uintptr_t base,const CommandPacket& packet){
        // Caller has validated the complete binding before its first write.
        // Do not run a second fallible lifetime callback after changing state.
        Write(0x20,Read<uint32_t>(0x1c));Write(0x1c,packet.commands);
        Write(0x24,uint32_t{});Write(0x28,uint32_t{});
        using Axis=float(__attribute__((sysv_abi)) *)(int);
        auto convert=JStarsGuest::Cast<Axis>(base+0x343a0);
        const uint8_t axes[]{packet.lx,packet.ly,packet.rx,packet.ry};
        for(size_t n=0;n<4;++n)Write(0x2e8+n*4,convert(axes[n]));
        using Finalize=void(__attribute__((sysv_abi)) *)(void*);
        JStarsGuest::Cast<Finalize>(base+0x850b0)(state_);
    }
public:
    HumanInputDomain(uint32_t id,void* state,size_t extent,unsigned hz,std::function<bool()> live,int network_slot=-1):
        id_(id),state_(state),network_slot_(network_slot),hz_(hz),lifetime_(std::move(live)){
        if(!id||!state||extent<0x398||(hz!=30&&hz!=60)||!lifetime_||!lifetime_())
            throw std::invalid_argument("native input binding");
        player_=Read<int>(8);actor_=Read<int>(0xc);
        if(network_slot_<-1||network_slot_>1||actor_<0||actor_>=24||
           (network_slot_<0 ? (player_<0||player_>1||Read<int>(0x14)!=1)
                            : (Read<int>(0x14)!=2||unsigned(Read<int>(0x10))>=4)))
            throw std::invalid_argument("native human input identity");
        assignment_=Read<int>(0x10);tape_slot_=Read<int>(0x18);type_=Read<uintptr_t>(0);
        for(size_t n=0;n<bindings_.size();++n)bindings_[n]=Read<uint32_t>(0x2f8+n*4);
        inversion_=Read<uint32_t>(0x37c);
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return network_slot_<0 ? 2 : 3;}
    size_t Size()const noexcept override{return 744;}
    bool Stable()const noexcept override{
        try{
            if(!lifetime_()||JStarsRate::mode!=int(hz_)||Read<int>(8)!=player_||
               Read<int>(0xc)!=actor_||Read<int>(0x14)!=(network_slot_<0?1:2)||Read<int>(0x10)!=assignment_||
               Read<int>(0x18)!=tape_slot_||Read<uintptr_t>(0)!=type_||
               Read<uint32_t>(0x37c)!=inversion_)return false;
            for(size_t n=0;n<bindings_.size();++n)
                if(Read<uint32_t>(0x2f8+n*4)!=bindings_[n])return false;
            return true;
        }catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes b;b.reserve(Size());AppendCapture(b);return b;
    }
    void AppendCapture(Bytes& b)const override{
        Put32(b,PlayerKey());Put32(b,ActorKey());
        for(size_t at=0x1c;at<0x2c;at+=4)Put32(b,Read<uint32_t>(at));
        for(size_t at=CounterBegin;at<CounterEnd;at+=4)Put32(b,Read<uint32_t>(at));
        for(size_t at=0x2e8;at<0x2f8;at+=4)Put32(b,Read<uint32_t>(at));
        Put32(b,Read<uint32_t>(0x2c));Put32(b,Read<uint8_t>(0x36c)&1u);
    }
    bool Validate(std::span<const uint8_t> b)const noexcept override{
        if(b.size()!=Size()||Get32(b)!=PlayerKey()||Get32(b.subspan(4))!=ActorKey()||
           Get32(b.subspan(740))>1)return false;
        for(size_t at=720;at<736;at+=4){auto bits=Get32(b.subspan(at));float f;std::memcpy(&f,&bits,4);
            if(!std::isfinite(f)||std::abs(f)>1.0000001f)return false;}
        return true;
    }
    void Apply(std::span<const uint8_t> b)noexcept override{
        size_t input=8;
        for(size_t at=0x1c;at<0x2c;at+=4){Write(at,Get32(b.subspan(input)));input+=4;}
        for(size_t at=CounterBegin;at<CounterEnd;at+=4){Write(at,Get32(b.subspan(input)));input+=4;}
        for(size_t at=0x2e8;at<0x2f8;at+=4){Write(at,Get32(b.subspan(input)));input+=4;}
        Write(0x2c,Get32(b.subspan(736)));
        Write(0x36c,uint8_t((Read<uint8_t>(0x36c)&~1u)|Get32(b.subspan(740))));
    }
    bool Advance(uintptr_t base,const CommandPacket& packet){
        if(!base||!Stable())return false;
        // Post-gate boundary, retained for the phase-3 history fixture. For
        // rollback input production use AdvanceMapped with pre-gate commands.
        // Exact fixed-field prefix from native 84d90, with the hardware sampler
        // replaced by the recorded command packet. Original 850b0 still derives
        // edges and all six 29-button history arrays.
        FinalizePacket(base,packet);return true;
    }
    bool AdvanceMapped(uintptr_t base,const CommandPacket& packet,bool suppressed){
        if(!base||!Stable())return false;
        // Caller derives suppression from the restored simulation, not physical
        // focus/device state and not a packet produced by a predicted world.
        // 84e20 zeroes commands/left stick when suppressed, applies +2c, then
        // gates left-stick axes on command bit 20. Right-stick axes survive.
        Write(0x36c,uint8_t((Read<uint8_t>(0x36c)&~1u)|uint8_t(suppressed)));
        auto filtered=packet;
        filtered.commands=suppressed?0u:packet.commands&Read<uint32_t>(0x2c);
        if(!(filtered.commands&0x100000u)){
            using Neutral=uint8_t(__attribute__((sysv_abi)) *)(float);
            filtered.lx=filtered.ly=JStarsGuest::Cast<Neutral>(base+0x34350)(0.f);
        }
        FinalizePacket(base,filtered);return true;
    }
    bool AdvanceSkipped(uintptr_t base){
        // The early-return branches of 84e20 still follow 84d90's zeroed
        // prefix and 850b0 release-edge derivation. They leave bit 0 unchanged.
        // 127 normalizes to exact zero through the native center deadzone.
        return Advance(base,CommandPacket{});
    }
};
}
