// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "gameplay_route.hpp"
#include "mods.hpp"
#include "shadnet/client.h"
#include "core/libraries/net/net_p2p.h"

namespace JStarsGameplay {
inline LobbyPeer ReadTicket(const JStarsMods::Json& ticket,unsigned slot,
                            const LobbyPeers* previous=nullptr) {
        const auto peer=ticket.at("peer").get<std::string>();
        const auto host=ticket.at("host").get<std::string>();
        const auto port=ticket.at("port").get<unsigned>();
        const auto role=ticket.at("role").get<unsigned>();
        in_addr ipv4{};
        if(!ticket.at("live").get<bool>() || peer.empty() ||
           peer.size()>16 || role>1 || !port || port>65535 || inet_pton(AF_INET,host.c_str(),&ipv4)!=1)
            throw std::runtime_error("invalid route");
        const auto id=JStarsMods::Hex(ticket.at("route").get<std::string>());
        if(previous && (*previous)[slot].name==peer){
            const auto& prior=(*previous)[slot].connection;
            if(prior && prior->HasId(id))return (*previous)[slot];
        }
        auto next=std::make_shared<Route>(id,static_cast<u8>(role),
            JStarsMods::Hex(ticket.at("peer_key").get<std::string>()),
            JStarsMods::Hex(ticket.at("server_key").get<std::string>()),
            Endpoint::IPv4(host.c_str(),static_cast<u16>(port)),
            ticket.at("remaining_ms").get<unsigned>(),force_relay,true,slot);
        return {peer,std::move(next)};
}

inline void SessionTicket(const ShadNet::ShadNetClient* client, const std::vector<u8>& payload) {
    try {
        if(payload.size()>4096)throw std::runtime_error("invalid route");
        const auto ticket=JStarsMods::Json::parse(payload.begin(),payload.end());
        if(ticket.is_null()){
            BindRoute(client,{},nullptr);
            return;
        }
        if(!client->IsAuthenticated())throw std::runtime_error("invalid route");
        if(ticket.contains("routes")){
            const auto& routes=ticket.at("routes");
            if(!routes.is_array() || routes.size()>3)throw std::runtime_error("invalid lobby routes");
            auto next=std::make_shared<LobbyPeers>();
            const auto previous=lobby_peers.load();
            for(const auto& entry:routes){
                const auto slot=entry.at("peer_slot").get<unsigned>();
                if(slot>=next->size() || (*next)[slot].connection)
                    throw std::runtime_error("invalid lobby peer slot");
                (*next)[slot]=ReadTicket(entry,slot,previous.get());
            }
            BindLobbyPeers(client,std::move(next));
        }else{
            auto peer=ReadTicket(ticket,4);
            BindRoute(client,std::move(peer.name),std::move(peer.connection));
        }
        Libraries::Net::EnsureP2PTransport();
    } catch(...) {
        BindRoute(client,{},nullptr);
        std::puts("JRE_ROUTE rejected session ticket");
    }
}

inline bool ResolvePeer(const ShadNet::ShadNetClient& client,std::string_view name,u32* addr,u16* port) {
    const auto deadline=Clock::now()+7s;
    while(client.IsAuthenticated() && Clock::now()<deadline) {
        const auto current=PeerRoute(name);
        if(current && current->SignalingReady()) {
            const auto peer=current->Peer();
            const auto* endpoint=reinterpret_cast<const sockaddr_in*>(peer.Sockaddr());
            *addr=endpoint->sin_addr.s_addr;
            *port=endpoint->sin_port;
            return true;
        }
        std::this_thread::sleep_for(35ms);
    }
    return false;
}
}
