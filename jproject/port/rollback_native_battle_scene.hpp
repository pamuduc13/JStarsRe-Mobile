// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_clock_hooks.hpp"
#include "rollback_snapshot.hpp"

namespace JStarsRollback {

struct NativeBattleScenes {
    static constexpr size_t FrameCounter=0x54, SceneSlots=18, TextEnd=0x7300e4, ImageEnd=0x82f780;
    struct Dispatch {
        uintptr_t address{}, type{};
        uint32_t suspended{};
        std::array<uintptr_t,4> phases{};
        bool operator==(const Dispatch&) const=default;
    };
    uintptr_t driver{}, commands{}, combat{}, table{};
    std::array<Dispatch,SceneSlots> dispatch{};
    size_t commands_slot{},combat_slot{};
    bool operator==(const NativeBattleScenes&)const=default;

    static std::optional<NativeBattleScenes> Bind(uintptr_t image,uintptr_t driver,
                                                  uintptr_t commands,uintptr_t combat) noexcept {
        using JStarsRollbackClockHooks::Detail::Fetch;
        if(!image||image>UINTPTR_MAX-ImageEnd||!commands||!combat||commands==combat)return {};
        NativeBattleScenes scenes{driver,commands,combat};
        std::array<uintptr_t,SceneSlots> slots{};
        if(!Fetch(driver,0x88,scenes.table)||!Fetch(scenes.table,8,slots))return {};
        // 912e0 skips slot zero. Only the published scene table can admit
        // an object to its four native update wrappers.

        for(size_t slot=1;slot<slots.size();++slot){
            const auto address=slots[slot];
            if(!address)continue;
            if(std::find(slots.begin()+1,slots.begin()+slot,address)!=slots.begin()+slot)return {};
            auto& record=scenes.dispatch[slot];
            record.address=address;
            if(!Fetch(address,0,record.type)||record.type<image||record.type-image>=ImageEnd||
               !Fetch(address,0x14,record.suspended))return {};
            if(!record.suspended){
                if(!Fetch(record.type,0x20,record.phases)||
                   !std::ranges::all_of(record.phases,[image](uintptr_t callback){
                       return callback>=image&&callback-image<TextEnd;
                   }))return {};
            }
            if(address==commands)scenes.commands_slot=slot;
            if(address==combat)scenes.combat_slot=slot;
        }
        if(!scenes.commands_slot||!scenes.combat_slot)return {};
        const auto& input=scenes.dispatch[scenes.commands_slot];
        const auto& action=scenes.dispatch[scenes.combat_slot];
        uint32_t counter{};
        if(input.type!=image+0x7b8070||input.suspended||input.phases[0]!=image+0xab780||
           action.type!=image+0x7b0d10||action.suspended||
           !Fetch(combat,FrameCounter,counter)||
           action.phases!=std::array{image+0x37250,image+0x375d0,image+0x376e0,image+0x377c0})return {};
        return scenes;
    }

    uint64_t Signature(uintptr_t image) const {
        Bytes wire;
        wire.reserve(SceneSlots*24);
        for(const auto& scene:dispatch){
            Put32(wire,scene.address?static_cast<uint32_t>(scene.type-image):UINT32_MAX);
            Put32(wire,scene.suspended);
            for(const auto callback:scene.phases)
                Put32(wire,callback?static_cast<uint32_t>(callback-image):UINT32_MAX);
        }
        return Checksum(wire);
    }
};

// The native combat scene's phase-one counter has its own owner. It is
// independent of both the match clock and the confirmed network tick.
class NativeCombatFrame final : public StateDomain {
    uint32_t id_;
    uintptr_t image_;
    NativeBattleScenes scenes_;
    uint64_t signature_;
    std::function<bool()> lease_;
public:
    NativeCombatFrame(uint32_t id,uintptr_t image,NativeBattleScenes scenes,std::function<bool()> lease):
        id_(id),image_(image),scenes_(scenes),signature_(scenes.Signature(image)),lease_(std::move(lease)){
        if(!id_||!Stable())throw std::invalid_argument("native combat frame binding");
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 2;}
    size_t Size()const noexcept override{return sizeof(uint32_t)+sizeof(uint64_t);}
    bool Stable()const noexcept override{
        try{return lease_&&lease_()&&NativeBattleScenes::Bind(image_,scenes_.driver,scenes_.commands,scenes_.combat)==scenes_;}
        catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes result;
        result.reserve(Size());
        AppendCapture(result);
        return result;
    }
    void AppendCapture(Bytes& result)const override{
        uint32_t counter{};
        if(!JStarsRollbackClockHooks::Detail::Fetch(scenes_.combat,NativeBattleScenes::FrameCounter,counter))
            throw std::runtime_error("native combat counter disappeared");
        Put32(result,counter);
        Put64(result,signature_);
    }
    bool Validate(std::span<const uint8_t> payload)const noexcept override{return payload.size()==Size()&&Get64(payload.subspan(4))==signature_;}
    void Apply(std::span<const uint8_t> payload)noexcept override{
        const auto counter=Get32(payload);
        std::memcpy(reinterpret_cast<void*>(scenes_.combat+NativeBattleScenes::FrameCounter),&counter,sizeof(counter));
    }
};
}
