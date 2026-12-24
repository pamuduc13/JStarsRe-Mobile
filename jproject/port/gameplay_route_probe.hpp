// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "gameplay_route.hpp"
#include "core/net/p2p_codec.h"
#ifdef JSTARS_PRIVATE_ROLLBACK
#include "rollback_route_probe.hpp"
#endif

namespace JStarsGameplay {
inline int ProbeRoute() {
    using namespace Core::Net;
    using namespace Core::Net::P2P;
    if(!Host::Initialize()) return 1;
    try {
        JStarsMods::Json config;
        std::cin >> config;
        const auto role=config.at("role").get<unsigned>();
        const auto port=config.at("port").get<unsigned>();
        const auto host=config.at("host").get<std::string>();
        in_addr parsed{};
        if(role>1 || !port || port>65535 || inet_pton(AF_INET,host.c_str(),&parsed)!=1)
            throw std::runtime_error("invalid test endpoint");
        const auto identifier=JStarsMods::Hex(config.at("route").get<std::string>());
        auto installed=std::make_shared<Route>(identifier,static_cast<u8>(role),
            JStarsMods::Hex(config.at("peer_key").get<std::string>()),
            JStarsMods::Hex(config.at("server_key").get<std::string>()),
            Endpoint::IPv4(host.c_str(),static_cast<u16>(port)),
            config.at("remaining_ms").get<unsigned>(),config.value("force_relay",false),config.value("live",false));
        route.store(installed);
        Error error;
        auto transport=Transport::Create(AF_INET,Endpoint::IPv4("0.0.0.0",0),
            std::make_unique<FramingCodec>(std::make_shared<Keyring>()),TransportConfig{},&error);
        if(!transport) throw std::runtime_error("native UDP transport did not start");
#ifdef JSTARS_PRIVATE_ROLLBACK
        if(config.contains("private_rollback"))
            return JStarsRollback::CheckHostedPeer(transport,installed,config.at("private_rollback"),role);
#endif
        auto channel=transport->CreateDatagram();
        if(channel->Bind(static_cast<u16>(31000+role))!=Error::Ok)
            throw std::runtime_error("native virtual port bind failed");
        const auto peer=installed->Peer();
        const std::array<u8,8> sent{static_cast<u8>(role),0,255,4,8,12,16,20};
        std::array<u8,16> received{};
        const auto deadline=Clock::now()+9s;
        while(Clock::now()<deadline) {
            channel->SendTo(sent,&peer,static_cast<u16>(31001-role));
            Endpoint from;
            u16 vport=0;
            const auto result=channel->RecvFrom(received,false,&from,&vport);
            if(result.error==Error::Ok && result.bytes==sent.size() && from==peer &&
               vport==31001-role && received[0]==1-role &&
               std::equal(received.begin()+1,received.begin()+sent.size(),sent.begin()+1)) {
                // Keep receiving and responding briefly so the peer can finish its own check.
                for(int i=0;i<4;++i) {
                    channel->SendTo(sent,&peer,static_cast<u16>(31001-role));
                    std::this_thread::sleep_for(35ms);
                }
                std::puts("JRE_ROUTE verified native payload and virtual ports");
                return 0;
            }
            std::this_thread::sleep_for(35ms);
        }
        std::puts("JRE_ROUTE test timed out");
    } catch(...) {
        // Do not print errors from credential parsing or include any ticket in diagnostics.
        std::puts("JRE_ROUTE probe failed");
    }
    return 1;
}
}
