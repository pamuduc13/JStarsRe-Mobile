// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_match_ownership.hpp"
#include "training_runtime.hpp"

namespace JStarsRollback {

// The action sound component owns its last cue per action and the selector's
// RNG. Mixer voices and banks are ownership witnesses, never snapshot data.
class LiveVoiceSelectionFrame {
    static constexpr size_t LastCue=0x5f4, Suppressed=0x720, End=0x734;
    static constexpr size_t CueBytes=0x71c-LastCue, SelectorBytes=End-Suppressed;
    using Fighter=FighterLifetimeWitnesses::Fighter;

    struct Binding {
        Fighter fighter;
        uintptr_t owner{},components{},sound{},bank{},voice{};
        bool operator==(const Binding&)const=default;
    };
    struct Voice {
        Binding binding;
        std::array<uint8_t,CueBytes> cue{};
        std::array<uint32_t,SelectorBytes/sizeof(uint32_t)> selector{};
    };

    uintptr_t image_{};
    std::array<Voice,2> voices_{};

    static bool Leased() noexcept {
        return world_access.HeldExclusivelyByCaller()&&MatchOwnership::registry.gate.HeldExclusivelyByCaller();
    }

    static std::optional<Binding> Bind(uintptr_t image,Fighter fighter,uintptr_t owner,uintptr_t components) noexcept {
        using JStarsRollbackClockHooks::Detail::Fetch;
        Binding result{fighter,owner,components};
        uintptr_t vtable{},sound_owner{};
        if(!MatchOwnership::Life::Detail::witnesses.Live(fighter)||
           !Fetch(components,10*sizeof(uintptr_t),result.sound)||
           !Fetch(result.sound,0,vtable)||vtable!=image+0x7b2120||
           !Fetch(result.sound,0x10,sound_owner)||sound_owner!=owner||
           !Fetch(result.sound,0x50,result.bank)||!Fetch(result.bank,0x10,result.voice)||!result.voice)
            return {};
        return result;
    }

public:
    static std::optional<LiveVoiceSelectionFrame> Capture(uintptr_t image,const MatchOwnership::RegistryView& lease) noexcept {
        using JStarsRollbackClockHooks::Detail::Fetch;
        if(!image||!Leased())return {};
        LiveVoiceSelectionFrame result;
        result.image_=image;
        for(size_t role=0;role<result.voices_.size();++role){
            const auto& player=lease.Get().players[role];
            const auto binding=Bind(image,player.lifetime,player.binding.owner,player.binding.components);
            auto& out=result.voices_[role];
            if(!binding||!Fetch(binding->sound,LastCue,out.cue)||!Fetch(binding->sound,Suppressed,out.selector)||
               out.selector[0]>1)return {};
            out.binding=*binding;
        }
        if(result.voices_[0].binding.sound==result.voices_[1].binding.sound)return {};
        return result;
    }

    size_t StorageBytes()const noexcept{return sizeof(*this);}

    template<class Apply>
    bool RestoreTogether(Apply&& apply)const {
        if(!Leased())return false;
        for(const auto& voice:voices_){
            const auto& b=voice.binding;
            if(Bind(image_,b.fighter,b.owner,b.components)!=b||
               !JStarsTraining::Live::Writable(b.sound+LastCue,End-LastCue))return false;
        }
        if(!std::forward<Apply>(apply)())return false;
        for(const auto& voice:voices_){
            const auto sound=voice.binding.sound;
            std::memcpy(reinterpret_cast<void*>(sound+LastCue),voice.cue.data(),voice.cue.size());
            std::memcpy(reinterpret_cast<void*>(sound+Suppressed),voice.selector.data(),SelectorBytes);
        }
        return true;
    }
};

}
