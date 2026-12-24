// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "gameplay_route.hpp"
#include "rollback_input_channel.hpp"
#include "rollback_match_handshake.hpp"
#include "rollback_confirmed_checks.hpp"

namespace JStarsRollback {
// Owned by the simulation thread. The existing transport thread performs all
// socket reads, authentication and relay/direct failover. Each match gets its
// own negotiated identity and socket; closing it drops its queued datagrams.
class GameplayPeer {
    using Endpoint=JStarsGameplay::Endpoint;
    using Time=JStarsGameplay::Clock;
    using Error=Core::Net::Host::Error;
    static constexpr uint16_t FirstPort=0x4a70;
    std::shared_ptr<JStarsGameplay::Route> route_;
    std::shared_ptr<Core::Net::P2P::DatagramSocket> socket_;
    Config config_;
    Backend backend_;
    MatchHandshake handshake_;
    std::optional<InputChannel> input_;
    std::optional<ConfirmedChecks> checks_;
    Endpoint peer_;
    uint16_t remote_port_;
    Time::time_point last_send_{},last_hello_{},last_check_{};
    std::chrono::milliseconds batch_period_{};
    bool ack_due_{},hello_due_=true,failed_{};

    static MatchHandshake::Nonce RandomNonce(){
        MatchHandshake::Nonce nonce{};
        if(BCryptGenRandom(nullptr,nonce.data(),ULONG(nonce.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)
            throw std::runtime_error("could not create fresh rollback match identity");
        return nonce;
    }
    void SendHello(){
        const auto now=Time::now();
        if(!route_->SignalingReady() || now-last_hello_<std::chrono::milliseconds(8) ||
           (!hello_due_ && (input_ || now-last_hello_<std::chrono::milliseconds(40))))return;
        const auto data=handshake_.Packet();
        const auto result=socket_->SendTo(data,&peer_,remote_port_);
        last_hello_=now;
        if(result.error==Error::Ok && result.bytes==data.size())hello_due_=false;
        else if(result.error!=Error::WouldBlock && result.error!=Error::NoBufs)failed_=true;
    }

    void Flush(bool new_frame){
        if(!route_->SignalingReady())return;
        const auto now=Time::now();
        if(now-last_send_<batch_period_)return;
        const bool due=now-last_send_>=std::chrono::milliseconds(8);
        if(!new_frame && !(due && (input_->PendingInputs() || ack_due_)))return;
        const auto bytes=input_->Packet();
        if(bytes.empty()){failed_=true;return;}
        const auto sent=socket_->SendTo(bytes,&peer_,remote_port_);
        last_send_=now;
        if(sent.error==Error::Ok && sent.bytes==bytes.size())ack_due_=false;
        else if(sent.error!=Error::WouldBlock && sent.error!=Error::NoBufs)failed_=true;
    }
    void Verify(){
        if(!checks_->Update(input_->Simulation().Confirmed(),[&](Frame f){return input_->ChecksumAt(f);},
                            input_->Simulation().OldestSaved()) || !input_->Simulation().Error().empty()){
            failed_=true;
            return;
        }
        const auto now=Time::now();
        const auto interval=batch_period_.count() ? std::chrono::milliseconds(160) : std::chrono::milliseconds(32);
        if(!route_->SignalingReady() || now-last_check_<interval)return;
        const auto bytes=checks_->Packet();
        if(bytes.empty())return;
        last_check_=now;
        const auto sent=socket_->SendTo(bytes,&peer_,remote_port_);
        if(sent.error!=Error::Ok && sent.error!=Error::WouldBlock && sent.error!=Error::NoBufs)failed_=true;
    }
    bool Drain(){
        if(failed_ || JStarsGameplay::route.load()!=route_)return false;
        // RecvFrom truncates large datagrams. One extra byte distinguishes an
        // oversized message from a legal maximum-size batch.
        std::array<uint8_t,InputBatchMaxBytes+1> bytes;
        for(unsigned n=0;n<32;++n){
            Endpoint source;
            uint16_t port{};
            const auto packet=socket_->RecvFrom(bytes,false,&source,&port);
            if(packet.error==Error::WouldBlock)break;
            if(packet.error!=Error::Ok){failed_=true;return false;}
            if(!(source==peer_) || port!=remote_port_ || packet.bytes>InputBatchMaxBytes)continue;
            const auto message=std::span(bytes).first(packet.bytes);
            if(message.size()==MatchHandshake::Hello{}.size() && message[2]=='H'){
                const auto outcome=handshake_.Receive(message);
                if(outcome!=MatchHandshake::Result::Ignore)hello_due_=true;
                if(outcome==MatchHandshake::Result::Established){
                    config_.identity=*handshake_.Negotiated();
                    input_.emplace(config_,std::move(backend_));
                    checks_.emplace(config_.identity,config_.local_slot,batch_period_.count()!=0);
                }
                continue;
            }
            if(!input_)continue;
            if(message.size()==80 && message[2]=='C'){checks_->Receive(message);continue;}
            const auto receipt=input_->Receive(message);
            if(receipt==BatchReceipt::Failed){failed_=true;return false;}
            if(receipt==BatchReceipt::Accepted && packet.bytes>InputBatchHeaderBytes)ack_due_=true;
        }
        SendHello();
        return !failed_;
    }
public:
    GameplayPeer(const std::shared_ptr<Core::Net::P2P::Transport>& transport,
                 std::shared_ptr<JStarsGameplay::Route> route,Config config,Backend backend,
                 std::chrono::milliseconds batch_period={}):
        route_(std::move(route)),socket_(transport ? transport->CreateDatagram() : nullptr),
        config_(config),backend_(std::move(backend)),handshake_(config.identity.hz, config.local_slot,
            config.identity.content, RandomNonce()),peer_(route_ ? route_->Peer() : Endpoint{}),
        remote_port_(uint16_t(FirstPort+1-config.local_slot)),batch_period_(batch_period){
        if(!socket_ || !route_ || route_->LocalRole()!=config.local_slot || JStarsGameplay::route.load()!=route_ ||
           socket_->Bind(uint16_t(FirstPort+config.local_slot))!=Error::Ok ||
           socket_->SetPeer(peer_,remote_port_)!=Error::Ok)
            throw std::runtime_error("rollback virtual port or authenticated route unavailable");
    }
    GameplayPeer(const GameplayPeer&)=delete;
    GameplayPeer& operator=(const GameplayPeer&)=delete;
    Advance Tick(const Pad& local){
        if(!Drain())return Advance::Failed;
        if(!input_)return Advance::Waiting;
        const auto state=input_->Tick(local);
        if(state!=Advance::Failed){Flush(state==Advance::Advanced);Verify();}
        return failed_ ? Advance::Failed : state;
    }
    Reconciliation Poll(){
        if(!Drain())return Reconciliation::Failed;
        if(!input_)return Reconciliation::Waiting;
        const auto state=input_->TryReconcile();
        if(state!=Reconciliation::Failed){Flush(false);Verify();}
        return failed_ ? Reconciliation::Failed : state;
    }
    const Session* Simulation()const{return input_ ? &input_->Simulation() : nullptr;}
    size_t PendingInputs()const{return input_ ? input_->PendingInputs() : 0;}
    Frame VerifiedThrough()const{return checks_ ? checks_->Verified() : 0;}
    Frame Mismatch()const{return checks_ ? checks_->Mismatch() : 0;}
};
}
