// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// Experimental, transport-independent coordinator. No guest hooks are installed.
// All calls belong to one simulation thread, between complete simulation ticks.
namespace JStarsRollback {
using Frame=uint64_t;
using Bytes=std::vector<uint8_t>;
struct Pad {
    uint32_t buttons{};
    uint8_t lx=128,ly=128,rx=128,ry=128,l2{},r2{};
    uint32_t native_flags{};
    bool operator==(const Pad&)const=default;
};
using Inputs=std::array<Pad,2>;
namespace PadWire {
inline constexpr size_t Size=14;
inline void Append(Bytes& bytes,const Pad& pad){
    for(int shift=24;shift>=0;shift-=8)bytes.push_back(uint8_t(pad.buttons>>shift));
    bytes.insert(bytes.end(),{pad.lx,pad.ly,pad.rx,pad.ry,pad.l2,pad.r2});
    for(int shift=24;shift>=0;shift-=8)bytes.push_back(uint8_t(pad.native_flags>>shift));
}
inline Pad Read(std::span<const uint8_t,Size> bytes)noexcept{
    Pad pad{0,bytes[4],bytes[5],bytes[6],bytes[7],bytes[8],bytes[9]};
    for(size_t n=0;n<4;++n){
        pad.buttons=(pad.buttons<<8)|bytes[n];
        pad.native_flags=(pad.native_flags<<8)|bytes[10+n];
    }
    return pad;
}
}
// Diagnostic checksum only, never authentication. The backend must serialize
// canonical gameplay fields, excluding padding, pointers and presentation data.
inline uint64_t Checksum(std::span<const uint8_t> state){
    uint64_t hash=14695981039346656037ull;
    for(auto byte:state){hash^=byte;hash*=1099511628211ull;}return hash;
}
struct Identity {
    unsigned hz=60;
    std::array<uint8_t,32> content{};
    std::array<uint8_t,16> session{};
    bool operator==(const Identity&)const=default;
    bool Valid()const{return (hz==30||hz==60)&&
        std::any_of(content.begin(),content.end(),[](auto n){return n!=0;})&&
        std::any_of(session.begin(),session.end(),[](auto n){return n!=0;});}
};
// Fixed byte layout, independent of C++ padding/endian/host pointer size.
// Identity checking is not authentication; a future transport must authenticate.
struct Message {Identity identity;unsigned sender{};Frame frame{};Pad pad;};
inline Bytes Encode(const Message& m){
    if(!m.identity.Valid()||m.sender>1)throw std::invalid_argument("rollback message profile");
    Bytes b{'J','R','B','2',2,uint8_t(m.identity.hz),uint8_t(m.sender),0};
    b.insert(b.end(),m.identity.session.begin(),m.identity.session.end());
    b.insert(b.end(),m.identity.content.begin(),m.identity.content.end());
    for(int n=7;n>=0;--n)b.push_back(uint8_t(m.frame>>(n*8)));
    PadWire::Append(b,m.pad);
    return b;
}
inline bool Decode(std::span<const uint8_t> b,Message& out){
    if(b.size()!=64+PadWire::Size||b[0]!='J'||b[1]!='R'||b[2]!='B'||b[3]!='2'||b[4]!=2||
       (b[5]!=30&&b[5]!=60)||b[6]>1||b[7])return false;
    Message m;m.identity.hz=b[5];m.sender=b[6];
    std::copy_n(b.begin()+8,16,m.identity.session.begin());
    std::copy_n(b.begin()+24,32,m.identity.content.begin());
    for(size_t n=56;n<64;++n)m.frame=(m.frame<<8)|b[n];
    m.pad=PadWire::Read(b.last<PadWire::Size>());
    if(!m.identity.Valid())return false;
    out=m;return true;
}
enum class RestoreResult {Restored,Waiting,Failed};
enum class StepResult {Advanced,Waiting,Recovering,Failed};

// Native allocation data travels with its combat checkpoint inside the
// history. Only canonical bytes enter checksums or the input protocol.
struct LocalSnapshot {
    virtual ~LocalSnapshot()=default;
    virtual size_t StorageBytes()const noexcept=0;
};
struct Checkpoint {
    Bytes canonical;
    std::shared_ptr<const LocalSnapshot> local;
    size_t StorageBytes()const noexcept{
        const auto extra=local?local->StorageBytes():0;
        return extra>SIZE_MAX-canonical.size()?SIZE_MAX:canonical.size()+extra;
    }
};
struct Backend {
    std::function<Bytes()> save;
    std::function<bool(std::span<const uint8_t>)> load;
    // Must advance exactly one fixed tick, without rendering, network sends,
    // disk writes or irreversible effects. replay=true identifies resimulation.
    std::function<bool(Frame,unsigned,const Inputs&,bool)> step;
    // Exactly once, in frame order, only after both inputs are confirmed.
    std::function<void(Frame,const Inputs&)> commit;
    // Optional cooperative snapshot operations. The backend holds its own
    // exclusion through each operation. A busy boundary returns nullopt or
    // Waiting and leaves the backend untouched.
    std::function<std::optional<Bytes>()> try_save{};
    std::function<RestoreResult(std::span<const uint8_t>)> try_load{};
    std::function<std::optional<Checkpoint>()> capture_checkpoint{};
    std::function<RestoreResult(const Checkpoint&)> restore_checkpoint{};
    // Waiting leaves simulation untouched. Recovering holds a failed native
    // tick until settle_step restores its pre-tick state or reports failure.
    // The native executor can retain this same capture if the tick needs recovery.
    std::function<StepResult(Frame,unsigned,const Inputs&,bool,const std::shared_ptr<const Checkpoint>&)> try_step{};
    std::function<RestoreResult()> settle_step{};
};
struct Config {
    Identity identity;
    unsigned local_slot{};
    unsigned prediction_frames=8;
    unsigned history_frames=120;
    size_t max_state_bytes=8*1024*1024;
    size_t max_snapshot_bytes=128*1024*1024;
    static Config ForRate(unsigned hz,unsigned slot=0){
        Config c;c.identity.hz=hz;c.local_slot=slot;
        c.prediction_frames=hz==30?4:8;c.history_frames=hz*2;return c;
    }
};
enum class Receipt {Accepted,Duplicate,Stale,OutsideWindow,WrongPeer,Conflict,Failed};
enum class Advance {Advanced,Waiting,Failed};
enum class Reconciliation {Ready,Waiting,Failed};
class Session {
    struct Record {Pad local,remote_before,remote_used;std::shared_ptr<const Checkpoint> state;};
    struct Replay {Frame cursor;Pad predicted;};
    Config config_;Backend backend_;
    std::map<Frame,Pad> remote_;
    std::map<Frame,Record> frames_;
    Frame next_{},remote_prefix_{},committed_{},retained_{};
    Frame dirty_=std::numeric_limits<Frame>::max();
    std::optional<Replay> replay_;
    bool settling_{};
    Pad last_remote_;
    size_t snapshot_bytes_{};
    uint64_t replays_{},rollbacks_{};
    std::string error_;
    bool Fail(const char* message){if(error_.empty())error_=message;return false;}
    Reconciliation ReconcileError(const char* message){
        Fail(message);
        return Reconciliation::Failed;
    }
    std::shared_ptr<const Checkpoint> Save(){
        std::optional<Checkpoint> checkpoint;
        if(backend_.capture_checkpoint)checkpoint=backend_.capture_checkpoint();
        else{
            auto canonical=backend_.try_save?backend_.try_save():std::optional<Bytes>(backend_.save());
            if(canonical)checkpoint=Checkpoint{std::move(*canonical),{}};
        }
        if(checkpoint&&(checkpoint->canonical.empty()||checkpoint->StorageBytes()>config_.max_state_bytes))
            throw std::runtime_error("snapshot size");
        return checkpoint?std::make_shared<const Checkpoint>(std::move(*checkpoint)):nullptr;
    }
    RestoreResult Load(const Checkpoint& state){
        if(backend_.restore_checkpoint)return backend_.restore_checkpoint(state);
        if(backend_.try_load)return backend_.try_load(state.canonical);
        return backend_.load(state.canonical)?RestoreResult::Restored:RestoreResult::Failed;
    }
    StepResult Step(Frame frame,const Inputs& input,bool replay,const std::shared_ptr<const Checkpoint>& state){
        if(!backend_.try_step)
            return backend_.step(frame,config_.identity.hz,input,replay)?StepResult::Advanced:StepResult::Failed;
        const auto result=backend_.try_step(frame,config_.identity.hz,input,replay,state);
        if(result==StepResult::Recovering){
            if(!backend_.settle_step)return StepResult::Failed;
            settling_=true;
        }
        return result;
    }
    Inputs Input(const Pad& local,const Pad& remote)const{
        Inputs in;in[config_.local_slot]=local;in[1-config_.local_slot]=remote;return in;
    }
    void RefreshRetained(){
        retained_=frames_.empty()?next_:frames_.begin()->first;
        while(!remote_.empty()&&remote_.begin()->first<retained_)remote_.erase(remote_.begin());
    }
    bool MakeSnapshotRoom(size_t incoming,size_t replacing=0){
        // Confirmed diagnostic history may be shorter than history_frames when
        // native states are large. Never discard speculative/dirty snapshots:
        // their replay and confirmed-commit callbacks still need those records.
        if(incoming>config_.max_snapshot_bytes||replacing>snapshot_bytes_)return false;
        const Frame safe_end=std::min({committed_,Confirmed(),dirty_});
        while(incoming>config_.max_snapshot_bytes-(snapshot_bytes_-replacing)){
            if(frames_.empty()||frames_.begin()->first>=safe_end){RefreshRetained();return false;}
            snapshot_bytes_-=frames_.begin()->second.state->StorageBytes();frames_.erase(frames_.begin());
        }
        RefreshRetained();return true;
    }
    void Prune(){
        const Frame keep=next_>config_.history_frames?next_-config_.history_frames:0;
        while(!frames_.empty()&&frames_.begin()->first<keep&&frames_.begin()->first<committed_){
            snapshot_bytes_-=frames_.begin()->second.state->StorageBytes();frames_.erase(frames_.begin());
        }
        RefreshRetained();
    }
public:
    Session(Config config,Backend backend):config_(config),backend_(std::move(backend)){
        if(!config.identity.Valid()||config.local_slot>1||!config.prediction_frames||
           config.history_frames<config.prediction_frames||config.history_frames>600||
           !config.max_state_bytes||config.max_snapshot_bytes<config.max_state_bytes||
           bool(backend_.capture_checkpoint)!=bool(backend_.restore_checkpoint)||
           (!backend_.capture_checkpoint&&((!backend_.save&&!backend_.try_save)||(!backend_.load&&!backend_.try_load)))||
           (!backend_.step&&!backend_.try_step)||(!backend_.try_step&&backend_.settle_step))
            throw std::invalid_argument("rollback session configuration");
    }
    Session(const Session&)=delete;
    Session& operator=(const Session&)=delete;
    Frame Next()const{return next_;}
    Frame OldestSaved()const{return retained_;}
    Frame Confirmed()const{return std::min(next_,remote_prefix_);}
    size_t SnapshotBytes()const{return snapshot_bytes_;}
    size_t BufferedInputs()const{return remote_.size();}
    uint64_t ReplayedFrames()const{return replays_;}
    uint64_t Rollbacks()const{return rollbacks_;}
    const std::string& Error()const{return error_;}
    // Boundary N is the state after ticks [0,N). Speculative states are never
    // advertised as confirmed. Call Reconcile before requesting a checksum.
    std::optional<uint64_t> ChecksumAt(Frame boundary){
        if(!error_.empty()||settling_||replay_||dirty_!=std::numeric_limits<Frame>::max()||boundary>Confirmed()||boundary<retained_)
            return std::nullopt;
        try{
            if(boundary==next_){
                if(auto state=Save())return Checksum(state->canonical);
                return std::nullopt;
            }
            if(auto it=frames_.find(boundary);it!=frames_.end())return Checksum(it->second.state->canonical);
        }catch(...){Fail("checksum snapshot exception");}
        return std::nullopt;
    }
    Message LocalMessage(const Pad& local)const{return {config_.identity,config_.local_slot,next_,local};}
    Receipt Receive(const Message& m){
        if(!error_.empty())return Receipt::Failed;
        if(m.identity!=config_.identity||m.sender!=1-config_.local_slot)return Receipt::WrongPeer;
        if(m.frame<retained_)return Receipt::Stale;
        if(m.frame>next_&&m.frame-next_>config_.history_frames)return Receipt::OutsideWindow;
        auto [it,inserted]=remote_.emplace(m.frame,m.pad);
        if(!inserted){
            if(it->second==m.pad)return Receipt::Duplicate;
            Fail("conflicting confirmed input");return Receipt::Conflict;
        }
        while(remote_.contains(remote_prefix_)){
            if(remote_prefix_==std::numeric_limits<Frame>::max()){Fail("frame overflow");return Receipt::Failed;}
            ++remote_prefix_;
        }
        // Input at or after the replay cursor has not been replayed yet.
        if(auto frame=frames_.find(m.frame);frame!=frames_.end()&&
           (!replay_||m.frame<replay_->cursor)&&frame->second.remote_used!=m.pad)
            dirty_=std::min(dirty_,m.frame);
        return Receipt::Accepted;
    }
    Reconciliation TryReconcile(){
        if(!error_.empty())return Reconciliation::Failed;
        try{
            if(settling_){
                const auto settled=backend_.settle_step();
                if(settled==RestoreResult::Waiting)return Reconciliation::Waiting;
                settling_=false;
                return ReconcileError(settled==RestoreResult::Restored?
                    "native tick rejected and restored":"native tick recovery failed");
            }
            if(dirty_!=std::numeric_limits<Frame>::max()){
                auto first=frames_.find(dirty_);
                if(first==frames_.end()||dirty_<committed_)return ReconcileError("rollback state unavailable");
                const auto restored=Load(*first->second.state);
                if(restored==RestoreResult::Waiting)return Reconciliation::Waiting;
                if(restored!=RestoreResult::Restored)return ReconcileError("snapshot restore failed");
                replay_=Replay{dirty_,first->second.remote_before};
                dirty_=std::numeric_limits<Frame>::max();
                ++rollbacks_;
            }
            if(replay_){
                auto& replay=*replay_;
                for(auto it=frames_.find(replay.cursor);replay.cursor<next_;++it){
                    if(it==frames_.end()||it->first!=replay.cursor)
                        return ReconcileError("rollback replay frame unavailable");
                    auto state=Save();
                    if(!state)return Reconciliation::Waiting;
                    if(!MakeSnapshotRoom(state->StorageBytes(),it->second.state->StorageBytes()))
                        return ReconcileError("snapshot budget exceeded");
                    Pad remote=replay.predicted;
                    if(auto actual=remote_.find(replay.cursor);actual!=remote_.end())remote=actual->second;
                    const auto result=Step(replay.cursor,Input(it->second.local,remote),true,state);
                    if(result==StepResult::Failed)return ReconcileError("resimulation failed");
                    if(result!=StepResult::Advanced)return Reconciliation::Waiting;
                    const size_t remaining=snapshot_bytes_-it->second.state->StorageBytes();
                    snapshot_bytes_=remaining+state->StorageBytes();it->second.state=std::move(state);
                    it->second.remote_before=replay.predicted;
                    it->second.remote_used=remote;
                    replay.predicted=remote;
                    ++replay.cursor;
                    ++replays_;
                }
                last_remote_=replay.predicted;
                replay_.reset();
            }
            while(committed_<Confirmed()){
                auto frame=frames_.find(committed_);
                if(frame==frames_.end())return ReconcileError("commit state unavailable");
                if(backend_.commit)backend_.commit(committed_,Input(frame->second.local,frame->second.remote_used));
                ++committed_;
            }
            Prune();return Reconciliation::Ready;
        }catch(...){return ReconcileError("backend exception");}
    }
    bool Reconcile(){return TryReconcile()==Reconciliation::Ready;}
    Advance Tick(const Pad& local){
        const auto ready=TryReconcile();
        if(ready!=Reconciliation::Ready)
            return ready==Reconciliation::Waiting?Advance::Waiting:Advance::Failed;
        if(next_==std::numeric_limits<Frame>::max()){Fail("frame overflow");return Advance::Failed;}
        if(next_>=remote_prefix_&&next_-remote_prefix_>=config_.prediction_frames)return Advance::Waiting;
        try{
            auto state=Save();
            if(!state)return Advance::Waiting;
            if(!MakeSnapshotRoom(state->StorageBytes())){Fail("snapshot budget exceeded");return Advance::Failed;}
            Pad remote=last_remote_;
            if(auto actual=remote_.find(next_);actual!=remote_.end())remote=actual->second;
            const auto bytes=state->StorageBytes();
            auto entry=frames_.emplace(next_,Record{local,last_remote_,remote,std::move(state)}).first;
            const auto result=Step(next_,Input(local,remote),false,entry->second.state);
            if(result!=StepResult::Advanced){
                frames_.erase(entry);
                if(result!=StepResult::Failed)return Advance::Waiting;
                Fail("simulation failed");return Advance::Failed;
            }
            snapshot_bytes_+=bytes;
            last_remote_=remote;++next_;
            return TryReconcile()==Reconciliation::Failed?Advance::Failed:Advance::Advanced;
        }catch(...){Fail("backend exception");return Advance::Failed;}
    }
};
}
