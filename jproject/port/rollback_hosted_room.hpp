// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_gameplay_peer.hpp"
#include "online_compatibility.hpp"
#include "online_trace.hpp"
#include "core/net/guest_net.h"

namespace Core::Net {
std::shared_ptr<P2P::Transport> RollbackRoomTransport();
}
namespace JStarsRollback {
// The same socket registry the guest uses for this room, including host and
// guest on a shared public IP. No second physical bind or peer IP lookup.
class HostedBattleRoom {
    std::shared_ptr<Core::Net::P2P::Transport> transport_;
    std::shared_ptr<JStarsGameplay::Route> route_;
    uint64_t room_,epoch_;
    Config config_;
    HostedBattleRoom(std::shared_ptr<Core::Net::P2P::Transport> transport,
                     std::shared_ptr<JStarsGameplay::Route> route,uint64_t room,uint64_t epoch,Config config):
        transport_(std::move(transport)),route_(std::move(route)),room_(room),epoch_(epoch),config_(config){}
public:
    static std::optional<HostedBattleRoom> Current(bool live=false){
        if(!JStarsOnlineCompat::enabled || !JStarsGameplay::native_battle)return {};
        const auto epoch=JStarsOnline::lobby_room_epoch.load();
        const auto id=JStarsOnline::lobby_room_id.load();
        auto route=JStarsGameplay::route.load();
        if(!id || !route || !route->SignalingReady())return {};
        auto transport=Core::Net::RollbackRoomTransport();
        if(!transport)return {};
        const auto format=JStarsOnline::duel_room_confirmed.load() ? JStarsOnline::FriendlyFormat::Duel :
            JStarsOnline::native_room_confirmed.load() ? JStarsOnline::FriendlyFormat::Default : JStarsOnline::FriendlyFormat::Teams;
        const auto profile=JStarsOnlineCompat::SelectFormat(JStarsOnlineCompat::profile,format);
        if((profile.hz!=30 && profile.hz!=60) ||
           std::none_of(profile.build.begin(),profile.build.end(),[](auto b){return b!=0;}))return {};
        const auto marker=profile.Encode();
        auto config=Config::ForRate(profile.hz,route->LocalRole());
        std::array<uint8_t,marker.size()+9> data;
        std::copy(marker.begin(),marker.end(),data.begin());
        for(unsigned n=0;n<8;++n)data[marker.size()+n]=uint8_t(id>>(56-8*n));
        // A command observer and a live driver must never share a handshake.
        data.back()=1;
        if(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,data.data(),ULONG(data.size()-!live),
                      config.identity.content.data(),ULONG(config.identity.content.size()))<0)return {};
        HostedBattleRoom room(std::move(transport),std::move(route),id,epoch,config);
        if(!room.Active())return {};
        return room;
    }
    bool Active() const{
        return JStarsOnline::lobby_room_epoch.load()==epoch_ && JStarsOnline::lobby_room_id.load()==room_ &&
               JStarsGameplay::route.load()==route_ && Core::Net::RollbackRoomTransport()==transport_;
    }
    std::unique_ptr<GameplayPeer> Connect(Backend backend,std::chrono::milliseconds batch_period={}) const{
        if(!Active())return {};
        return std::make_unique<GameplayPeer>(transport_,route_,config_,std::move(backend),batch_period);
    }
    unsigned Rate()const{return config_.identity.hz;}
    unsigned LocalSlot()const{return config_.local_slot;}
    const Identity& ProfileIdentity()const{return config_.identity;}
};
}
