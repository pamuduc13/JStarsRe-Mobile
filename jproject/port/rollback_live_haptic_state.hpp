// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_match_ownership.hpp"
#include "training_runtime.hpp"

namespace JStarsRollback {

// The gameplay controller checkpoint owns bit 0 of 0x56c. The native
// haptic dispatcher consumes bit 1 and reads its three request values.
// Capture only these local fields and merge the bits after combat restore.
class LiveHapticRequestFrame {
    static constexpr size_t Flags=0x56c, Motors=0x570, End=0x57c;
    using Player=MatchOwnership::Participant;
    struct Request {
        Player owner;
        uint8_t pending{};
        std::array<float,3> motors{};
    };
    uintptr_t image_{};
    std::array<Request,2> requests_{};

    static bool Leased() noexcept {
        return world_access.HeldExclusivelyByCaller()&&MatchOwnership::registry.gate.HeldExclusivelyByCaller();
    }

    static bool Current(uintptr_t image,const Player& p) noexcept {
        using JStarsRollbackClockHooks::Detail::Fetch;
        uintptr_t controller{},outer{},inner{},owner{};
        return MatchOwnership::Life::Detail::witnesses.Live(p.lifetime)&&
            Fetch(p.binding.components,sizeof(uintptr_t),controller)&&controller==p.controller&&
            Fetch(controller,0,outer)&&outer==image+0x7b1e20&&
            Fetch(controller,0x200,inner)&&inner==image+0x7b2fb0&&
            Fetch(controller,0x10,owner)&&owner==p.binding.owner;
    }

public:
    static std::optional<LiveHapticRequestFrame> Capture(uintptr_t image,const MatchOwnership::RegistryView& lease) noexcept {
        using JStarsRollbackClockHooks::Detail::Fetch;
        if(!image||!Leased())return {};
        LiveHapticRequestFrame result;
        result.image_=image;
        for(size_t role=0;role<result.requests_.size();++role){
            const auto& player=lease.Get().players[role];
            auto& request=result.requests_[role];
            uint8_t flags{};
            if(!Current(image,player)||!Fetch(player.controller,Flags,flags)||
               !Fetch(player.controller,Motors,request.motors))return {};
            request.owner=player;
            request.pending=flags&2;
        }
        return result;
    }

    size_t StorageBytes()const noexcept{return sizeof(*this);}

    template<class Apply>
    bool RestoreTogether(Apply&& apply)const {
        if(!Leased())return false;
        for(const auto& request:requests_)
            if(!Current(image_,request.owner)||
               !JStarsTraining::Live::Writable(request.owner.controller+Flags,End-Flags))return false;
        if(!std::forward<Apply>(apply)())return false;
        for(const auto& request:requests_){
            auto* state=reinterpret_cast<uint8_t*>(request.owner.controller);
            state[Flags]=uint8_t((state[Flags]&~2u)|request.pending);
            std::memcpy(state+Motors,request.motors.data(),3*sizeof(float));
        }
        return true;
    }
};

}
