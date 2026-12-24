// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_session.hpp"
#include <utility>

namespace JStarsRollback {

// Separate host payload. A caller must supply an authenticated transport,
// bind a fresh match identity to the full negotiated compatibility profile,
// and deliver packets on the Session's simulation thread.
struct InputBatch {
    static constexpr size_t MaxInputs=16;
    Identity identity;
    unsigned sender{};
    Frame acknowledged{},first{};
    size_t count{};
    std::array<Pad,MaxInputs> inputs{};
};
inline constexpr size_t InputBatchHeaderBytes=72;
inline constexpr size_t InputBatchMaxBytes=InputBatchHeaderBytes+InputBatch::MaxInputs*PadWire::Size;

namespace InputBatchWire {
inline void Append(Bytes& bytes,uint64_t value,unsigned length){
    for(unsigned i=length;i>0;--i)bytes.push_back(uint8_t(value>>((i-1)*8)));
}
inline uint64_t Read(std::span<const uint8_t> bytes){
    uint64_t value{};
    for(auto byte:bytes)value=(value<<8)|byte;
    return value;
}
inline bool ValidRange(Frame first,size_t count){
    return count==0 ? first==0 : first<=std::numeric_limits<Frame>::max()-count;
}
}

inline Bytes EncodeInputBatch(const InputBatch& batch){
    if(!batch.identity.Valid()||batch.sender>1||batch.count>InputBatch::MaxInputs||
       !InputBatchWire::ValidRange(batch.first,batch.count))
        throw std::invalid_argument("rollback input batch profile or range");
    Bytes bytes{'J','R','I','2',2,uint8_t(batch.identity.hz),uint8_t(batch.sender),uint8_t(batch.count)};
    bytes.reserve(InputBatchHeaderBytes+batch.count*PadWire::Size);
    bytes.insert(bytes.end(),batch.identity.session.begin(),batch.identity.session.end());
    bytes.insert(bytes.end(),batch.identity.content.begin(),batch.identity.content.end());
    InputBatchWire::Append(bytes,batch.acknowledged,8);
    InputBatchWire::Append(bytes,batch.first,8);
    for(size_t i=0;i<batch.count;++i)PadWire::Append(bytes,batch.inputs[i]);
    return bytes;
}

inline bool DecodeInputBatch(std::span<const uint8_t> bytes,InputBatch& out){
    if(bytes.size()<InputBatchHeaderBytes||bytes.size()>InputBatchMaxBytes||
       bytes[0]!='J'||bytes[1]!='R'||bytes[2]!='I'||bytes[3]!='2'||bytes[4]!=2||
       (bytes[5]!=30&&bytes[5]!=60)||bytes[6]>1||bytes[7]>InputBatch::MaxInputs||
       bytes.size()!=InputBatchHeaderBytes+bytes[7]*PadWire::Size)return false;
    InputBatch batch;
    batch.identity.hz=bytes[5];batch.sender=bytes[6];batch.count=bytes[7];
    std::copy_n(bytes.begin()+8,16,batch.identity.session.begin());
    std::copy_n(bytes.begin()+24,32,batch.identity.content.begin());
    batch.acknowledged=InputBatchWire::Read(bytes.subspan(56,8));
    batch.first=InputBatchWire::Read(bytes.subspan(64,8));
    if(!batch.identity.Valid()||!InputBatchWire::ValidRange(batch.first,batch.count))return false;
    for(size_t i=0;i<batch.count;++i){
        const auto pad=bytes.subspan(InputBatchHeaderBytes+i*PadWire::Size).first<PadWire::Size>();
        batch.inputs[i]=PadWire::Read(pad);
    }
    out=batch;
    return true;
}

enum class BatchReceipt {Accepted,Invalid,WrongPeer,FutureAcknowledgement,OutsideWindow,Failed};

// ACKs cover contiguous received inputs up to the sender's simulation position.
// Tick and Receive belong to one owner. The network schedules Packet() calls
// and may send the result again after loss, even while Tick reports Waiting.
class InputChannel {
    Config config_;
    Session session_;
    std::array<Pad,600> pending_{}; // Session caps history_frames at 600.
    Frame peer_acknowledged_{},offered_until_{};

public:
    InputChannel(Config config,Backend backend):config_(config),session_(config,std::move(backend)){}
    const Session& Simulation()const{return session_;}
    bool Reconcile(){return session_.Reconcile();}
    Reconciliation TryReconcile(){return session_.TryReconcile();}
    std::optional<uint64_t> ChecksumAt(Frame frame){return session_.ChecksumAt(frame);}
    size_t PendingInputs()const{return size_t(session_.Next()-peer_acknowledged_);}

    Advance Tick(const Pad& local){
        if(PendingInputs()>=config_.history_frames)
            return TryReconcile()==Reconciliation::Failed?Advance::Failed:Advance::Waiting;
        const Frame frame=session_.Next();
        const auto result=session_.Tick(local);
        if(result==Advance::Advanced)pending_[frame%config_.history_frames]=local;
        return result;
    }

    Bytes Packet(){
        if(!session_.Error().empty())return {};
        InputBatch batch;
        batch.identity=config_.identity;
        batch.sender=config_.local_slot;
        batch.acknowledged=session_.Confirmed();
        batch.count=std::min(PendingInputs(),InputBatch::MaxInputs);
        if(batch.count){
            batch.first=peer_acknowledged_;
            for(size_t i=0;i<batch.count;++i)batch.inputs[i]=pending_[(batch.first+i)%config_.history_frames];
        }
        auto bytes=EncodeInputBatch(batch);
        if(batch.count)offered_until_=std::max(offered_until_,batch.first+batch.count);
        return bytes;
    }

    BatchReceipt Receive(std::span<const uint8_t> bytes){
        if(!session_.Error().empty())return BatchReceipt::Failed;
        InputBatch batch;
        if(!DecodeInputBatch(bytes,batch))return BatchReceipt::Invalid;
        if(batch.identity!=config_.identity||batch.sender!=1-config_.local_slot)return BatchReceipt::WrongPeer;
        if(batch.acknowledged>offered_until_)return BatchReceipt::FutureAcknowledgement;
        if(batch.count){
            const Frame last=batch.first+batch.count-1;
            if(last>session_.Next()&&last-session_.Next()>config_.history_frames)return BatchReceipt::OutsideWindow;
        }
        for(size_t i=0;i<batch.count;++i){
            const auto received=session_.Receive({batch.identity,batch.sender,batch.first+i,batch.inputs[i]});
            if(received==Receipt::Conflict||received==Receipt::Failed)return BatchReceipt::Failed;
        }
        peer_acknowledged_=std::max(peer_acknowledged_,batch.acknowledged);
        return BatchReceipt::Accepted;
    }
};
}
