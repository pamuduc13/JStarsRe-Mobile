// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_hosted_room.hpp"
#include "rollback_hosted_commands_probe.hpp"

namespace JStarsRollback {
// Run two instances of the private runtime against the hosted route protocol.
// A local fixture drives and verifies inputs. No title window is created.
inline int CheckHostedPeer(std::shared_ptr<Core::Net::P2P::Transport> transport,
                           std::shared_ptr<JStarsGameplay::Route> route,
                           const JStarsMods::Json& settings,unsigned role){
    using Clock=JStarsGameplay::Clock;
    using namespace std::chrono_literals;
    const unsigned hz=settings.at("hz").get<unsigned>();
    if(hz!=30 && hz!=60)return 1;
    const auto content=JStarsMods::Hex(settings.at("content").get<std::string>());
    JStarsOnlineCompat::Digest build{};
    if(content.size()!=build.size())return 1;
    std::copy(content.begin(),content.end(),build.begin());
    Core::Net::SetP2PTransport(AF_INET,transport);
    JStarsGameplay::native_battle=true;
    JStarsOnlineCompat::Configure("replus",hz,true,build,1);
    constexpr uint64_t room_id=1;
    JStarsOnline::ConfirmLobbyIdentity(room_id);
    JStarsOnline::duel_room_confirmed.store(true);
    JStarsOnline::native_room_confirmed.store(false);
    constexpr Frame End=48;
    auto pad=[](Frame f,unsigned slot){
        Pad p;
        p.buttons=uint32_t(1u<<((f+slot)%16));
        p.lx=uint8_t(f*23+slot);
        return p;
    };
    auto apply=[](uint64_t s,const Inputs& inputs){
        for(const auto& p:inputs)s=(s^(uint64_t(p.buttons)*256+p.lx))*1099511628211ull;
        return s;
    };
    uint64_t state=17,expected=state;
    Frame committed=0;
    Backend backend{
        [&]{Bytes data;InputBatchWire::Append(data,state,8);return data;},
        [&](std::span<const uint8_t> data){
            if(data.size()!=8)return false;
            state=InputBatchWire::Read(data);return true;
        },
        [&](Frame,unsigned,const Inputs& inputs,bool){state=apply(state,inputs);return true;},
        [&](Frame f,const Inputs& inputs){
            if(f!=committed || inputs!=Inputs{pad(f,0),pad(f,1)})throw std::runtime_error("confirmed input mismatch");
            expected=apply(expected,inputs);++committed;
        }
    };
    const auto deadline=Clock::now()+18s;
    while(!route->SignalingReady() && Clock::now()<deadline)std::this_thread::sleep_for(1ms);
    const auto room=HostedBattleRoom::Current();
    if(!room || room->Rate()!=hz || room->LocalSlot()!=role)return 1;
    if(settings.contains("finalizer"))return CheckNativeCommandRoom(*room,settings);
    const auto connected=room->Connect(std::move(backend));
    if(!connected)return 1;
    auto& peer=*connected;
    auto next=Clock::now()+(role ? 100ms : 0ms);
    Clock::time_point completed{};
    while(Clock::now()<deadline){
        auto now=Clock::now();
        const auto* simulation=peer.Simulation();
        auto f=simulation ? simulation->Next() : 0;
        if(now>=next && f<End){
            const auto result=peer.Tick(pad(f,role));
            if(result==Advance::Failed)return 1;
            if(result==Advance::Advanced)next=now+std::chrono::microseconds(1'000'000/hz);
        }else if(peer.Poll()==Reconciliation::Failed)return 1;
        if(committed==End && peer.PendingInputs()==0 && peer.VerifiedThrough()==End){
            if(state!=expected)return 1;
            if(completed==Clock::time_point{})completed=now;
            if(now-completed>=400ms){
                JStarsOnline::ResetLobbyIdentity();
                JStarsOnline::ConfirmLobbyIdentity(room_id);
                if(room->Active())return 1;
                std::printf("JRE_ROLLBACK_PEER hz=%u role=%u committed=%llu replays=%llu checksum=%016llx verified=%llu\n",
                            hz,role,committed,peer.Simulation()->ReplayedFrames(),state,peer.VerifiedThrough());
                return 0;
            }
        }
        std::this_thread::sleep_for(1ms);
    }
    return 1;
}
}
