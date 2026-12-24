// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_hosted_room.hpp"
#include "rollback_command_hooks.hpp"
#include "rollback_native_input_forecast.hpp"
#include "rollback_native_battle_input.hpp"
#include "rollback_live_battle_trace.hpp"
#include "rollback_live_frame_capture.hpp"
#include "rollback_live_hosted.hpp"
#include "rollback_tag_steering.hpp"
#include "network_gameplay_input.hpp"
#include "online_tag_commands.hpp"
#include <cstdio>
#include <semaphore>
#include <thread>

namespace JStarsRollback::HostedCommands {
namespace Forecast=NativeInputForecast;
// The observer owns this state. No predicted command reaches a live actor.
struct CommandWorld {
    struct Player { NativeCommands::Word word{}; uint32_t native_flags{}; Forecast::Result history{}; };
    static_assert(sizeof(Player)==12+8+sizeof(Forecast::Counters));
    std::array<Player,2> players{};
    Forecast::Finish finish;
    explicit CommandWorld(Forecast::Finish fn):finish(fn){}
    void Step(const Inputs& input) {
        for(unsigned slot=0;slot<2;++slot) {
            auto& p=players[slot];
            const auto current=NativeCommands::Word::From(input[slot]);
            p.history=Forecast::History::Step(finish,p.history.counters,p.word.buttons,current.buttons);
            p.word=current;
            p.native_flags=input[slot].native_flags;
        }
    }
    // Both clients run the same little-endian executable. Only fixed-width
    // fields are serialized, in host/guest order, without guest pointers.
    Bytes Save() const {
        const auto* data=reinterpret_cast<const uint8_t*>(players.data());
        return Bytes(data,data+sizeof(players));
    }
    bool Load(std::span<const uint8_t> data) {
        if(data.size()!=sizeof(players))return false;
        std::memcpy(players.data(),data.data(),data.size());
        return true;
    }
    Backend Bind(std::function<void(Frame,const Inputs&)> confirm) {
        return {[this]{return Save();},[this](auto data){return Load(data);},
                [this](Frame,unsigned,const Inputs& input,bool){Step(input);return true;},std::move(confirm)};
    }
};

class Match {
    HostedBattleRoom room_;
    CommandWorld world_;
    std::unique_ptr<GameplayPeer> peer_;
    NativeCommands::LocalInputQueue queue_;
    uint64_t ticket_;
    std::atomic<uint64_t>& remote_;
    Frame commits_{};
public:
    Match(HostedBattleRoom room, std::atomic<uint64_t>& remote,
          Forecast::Finish finalize=Forecast::FinalizeCopy):
        room_(std::move(room)), world_(finalize), ticket_(queue_.Begin()), remote_(remote) {
        peer_=room_.Connect(world_.Bind([this](Frame f,const Inputs& input){
            if(f!=commits_)throw std::runtime_error("private command commit sequence");
            ++commits_;
            remote_.store((uint64_t{1}<<32)|input[1-room_.LocalSlot()].buttons);
        }),std::chrono::milliseconds(42));
        if(!peer_)throw std::runtime_error("private command route retired");
    }
    bool Active()const{return room_.Active();}
    const GameplayPeer& Peer()const{return *peer_;}
    const CommandWorld& World()const{return world_;}
    Frame Committed()const{return commits_;}
    bool Submit(uint32_t generation, NativeCommands::Packet local) {
        queue_.Publish(ticket_,generation,local);
        return Poll();
    }
    bool Poll() {
        if(queue_.Failed(ticket_))return false;
        if(auto next=queue_.Peek(ticket_)) {
            auto status=peer_->Tick(*next);
            if(status==Advance::Failed)return false;
            if(status==Advance::Advanced && !queue_.Consume(ticket_))return false;
        } else if(peer_->Poll()==Reconciliation::Failed)return false;
        return true;
    }
};

inline std::atomic<uint64_t> battle_epoch{};
inline void Reset() {
    NativeBattleInput::Reset();
    LiveFrameCapture::Reset(++battle_epoch);
}

struct Scope {
    uint64_t room{},battle{};
    bool operator==(const Scope&) const = default;
    static Scope Current() {
        return {JStarsOnline::lobby_room_epoch.load(),battle_epoch.load()};
    }
};
struct AcceptedInput {
    Scope scope;
    uint32_t frame;
    NativeCommands::Packet command;
};

class Observer {
    static constexpr unsigned Capacity=128;
    std::counting_semaphore<Capacity> ready_{0};
    std::array<AcceptedInput,Capacity> queue_{};
    std::atomic<unsigned> written_{},consumed_{};
    std::atomic_flag publisher_{};
    std::atomic<uint64_t> missed_battle_{};
    std::jthread worker_;

    void Run(std::stop_token stop) {
        using namespace std::chrono_literals;
        std::atomic<uint64_t> remote{};
        std::unique_ptr<Match> match;
        Scope scope;
        bool failed=false;
        unsigned rate{};
        Frame next_report=1;
        std::optional<uint32_t> first,last;
        while(!stop.stop_requested()) {
            LiveBattleTrace::Drain();
            std::array<AcceptedInput,Capacity> incoming;
            unsigned count{};
            if(ready_.try_acquire_for(match ? 4ms : 20ms)) {
                auto read=consumed_.load(std::memory_order_relaxed);
                do {
                    incoming[count++]=queue_[read++%Capacity];
                } while(count<Capacity && ready_.try_acquire());
                consumed_.store(read,std::memory_order_release);
            }
            if(stop.stop_requested())return;
            const auto active=Scope::Current();
            if(scope!=active || !JStarsOnline::lobby_room_id.load()) {
                scope=active;
                match.reset();
                failed=false;
                first.reset();
                last.reset();
                next_report=1;
            }
            if(failed || !JStarsNetworkInput::enabled || !JStarsOnline::lobby_room_id.load() || !scope.battle)
                continue;
            const auto fail=[&](const char* reason) {
                std::fprintf(stderr,"JRE_ROLLBACK_COMMAND_OBSERVER stopped reason=%s mismatch=%llu\n",
                    reason,match ? match->Peer().Mismatch() : 0ull);
                match.reset();
                failed=true;
            };
            if(missed_battle_.load()==scope.battle){fail("publication-overflow");continue;}
            if(match && !match->Active()){fail("route-retired");continue;}
            try {
                for(size_t n=0;n<count && Scope::Current()==scope;++n) {
                    const auto& packet=incoming[n];
                    if(packet.scope!=scope)continue;
                    if(!match) {
                        auto room=HostedBattleRoom::Current();
                        if(!room)break;
                        rate=room->Rate();
                        match=std::make_unique<Match>(std::move(*room),remote);
                        first=packet.frame;
                    }
                    if(last && packet.frame!=*last+uint32_t{1}) {
                        fail("native-frame-gap");
                        break;
                    }
                    last=packet.frame;
                    if(!match->Submit(packet.frame,packet.command)){fail("command-history");break;}
                }
                if(!match || Scope::Current()!=scope)continue;
                if(!match->Poll()){fail("command-history");continue;}
                if(match->Committed()>=next_report) {
                    std::fprintf(stderr,
                        "JRE_ROLLBACK_COMMAND_OBSERVER hz=%u match=%llu native_first=%u native_last=%u confirmed=%llu verified=%llu replayed=%llu\n",
                        rate,scope.battle,*first,*last,match->Committed(),match->Peer().VerifiedThrough(),
                        match->Peer().Simulation()->ReplayedFrames());
                    next_report+=rate*30;
                }
            } catch(...) {
                fail("observer-unavailable");
            }
        }
    }

public:
    void Start() { worker_=std::jthread([this](std::stop_token stop){Run(stop);}); }
    void Stop() {
        if(!worker_.joinable())return;
        worker_.request_stop();
        worker_.join();
        LiveBattleTrace::Drain();
    }
    void Publish(uint32_t frame,NativeCommands::Packet command) noexcept {
        if(!JStarsNetworkInput::enabled || !JStarsOnline::lobby_room_id.load())return;
        const auto scope=Scope::Current();
        if(!scope.battle || missed_battle_.load()==scope.battle)return;
        // The title's single network publisher never waits on the observer,
        // even if it enters from a second thread or outruns the reader.
        if(publisher_.test_and_set(std::memory_order_acquire)) {
            missed_battle_=scope.battle;
            return;
        }
        const auto write=written_.load(std::memory_order_relaxed);
        if(write-consumed_.load(std::memory_order_acquire)==Capacity)missed_battle_=scope.battle;
        else {
            queue_[write%Capacity]={scope,frame,command};
            written_.store(write+1,std::memory_order_relaxed);
            ready_.release();
        }
        publisher_.clear(std::memory_order_release);
    }
};
inline Observer observer;
inline void Observe(uint32_t frame,NativeCommands::Packet command) noexcept { observer.Publish(frame,command); }
inline void PublishTagCommands(uintptr_t image,uint32_t tick,const void* battle) noexcept {
    if(!TagBasisWire::Active())return;
    namespace Health=JStarsRollbackHealthHooks::Detail;
    uintptr_t config{};
    if(!Health::Fetch(image,0x7e4fe8,config) || !config)return;
    // The native team descriptors point to the starting roster rows. The
    // rows keep their participant seat when control moves to a reserve.
    std::array<unsigned,2> seats{};
    for(unsigned team=0;team<2;++team){
        unsigned lead{},route{};
        if(!Health::Fetch(config,0x34+team*0x18,lead) || lead>=4 ||
           !Health::Fetch(config,0x80+lead*0x94,route) || route!=2 ||
           !Health::Fetch(config,0xd0+lead*0x94,seats[team]))return;
    }
    JStarsOnlineTagCommands::Publish(tick,static_cast<const uint8_t*>(battle)+0x168,seats);
}
inline void Prepare(uintptr_t base,size_t size,void* steering_storage) {
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&Reset),"private command battle lifecycle");
    TagBasisWire::in_scope=[]() noexcept {
        return JStarsNetworkInput::enabled.load() && JStarsNetworkInput::tag_enabled.load() &&
            !JStarsOnline::duel_room_confirmed.load() && !JStarsOnline::native_room_confirmed.load();
    };
    TagSteering::Prepare(base,size,steering_storage);
    if(LiveFrameCapture::image)NativeCommands::Prepare(base,size);
    else NativeCommands::PreparePublication(base,size,true);
    NativeBattleInput::Prepare(base,size);
    LiveBattleTrace::image=base;
    LiveBattleTrace::read_steering_basis=[](uint32_t seat,uint32_t& value) noexcept {
        if (!TagBasisWire::Active()) return false;
        value=TagBasisWire::ForSeat(seat);
        return true;
    };
    NativeBattleInput::on_applied=[](uint32_t tick,const void* battle) noexcept {
        PublishTagCommands(LiveBattleTrace::image,tick,battle);
        LiveBattleTrace::Collect(battle_epoch.load(),tick,battle);
        LiveFrameCapture::Accept(tick,battle);
        if(LiveFrameCapture::live_requested&&LiveFrameCapture::image&&JStarsOnline::duel_room_confirmed.load())
            LiveHosted::battle.Observe(tick,battle);
    };
    if(!LiveFrameCapture::live_requested||!LiveFrameCapture::image){
        observer.Start();
        NativeCommands::on_submitted=&Observe;
    }
}
}
