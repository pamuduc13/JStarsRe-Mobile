// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_input_channel.hpp"

namespace JStarsRollback {
// Confirmed simulation boundaries, in order. Keep compact hashes even after
// the much larger rewind snapshots have been evicted. Stop-and-wait for
// proofs is independent of input delivery and never holds a simulation tick.
class ConfirmedChecks {
    struct Proof { Frame frame; uint64_t hash; };
    Identity id_;
    unsigned role_;
    unsigned interval_;
    std::map<Frame, uint64_t> local_;
    std::optional<Proof> remote_, last_;
    Frame recorded_{}, offered_{}, acknowledged_{}, verified_{}, mismatch_{};
    bool failed_{};
    static constexpr size_t Limit = 120;
public:
    ConfirmedChecks(Identity id, unsigned role, bool per_second=false)
        : id_(id), role_(role), interval_(per_second ? id.hz : (id.hz == 30 ? 4 : 8)) {
        if (!id.Valid() || role > 1) throw std::invalid_argument("confirmed check profile");
    }
    template<class Lookup>
    bool Update(Frame confirmed, Lookup&& lookup, Frame oldest=0) {
        while (confirmed >= recorded_ && confirmed - recorded_ >= interval_) {
            const auto frame = recorded_ + interval_;
            if (frame < oldest) { failed_ = true; return false; }
            const auto local = lookup(frame);
            if (!local) break; // A busy boundary can be sampled on the next poll.
            if (local_.size() == Limit) { failed_ = true; return false; }
            local_.emplace(frame, *local);
            recorded_ = frame;
        }
        if (remote_) {
            const auto it = local_.find(remote_->frame);
            if (it != local_.end()) {
                if (it->second != remote_->hash) { mismatch_ = it->first; failed_ = true; }
                else verified_ = it->first;
                remote_.reset();
            }
        }
        while (!local_.empty() && local_.begin()->first <= std::min(verified_, acknowledged_))
            local_.erase(local_.begin());
        return !failed_;
    }
    void Receive(std::span<const uint8_t> bytes) {
        if (bytes.size() != 80 || bytes[0]!='J' || bytes[1]!='R' || bytes[2]!='C' || bytes[3]!='1' ||
            bytes[4]!=1 || bytes[5]!=id_.hz || bytes[6]!=1-role_ || bytes[7]!=0 ||
            !std::equal(id_.session.begin(), id_.session.end(), bytes.begin()+8) ||
            !std::equal(id_.content.begin(), id_.content.end(), bytes.begin()+24)) return;
        const auto frame = InputBatchWire::Read(bytes.subspan(56,8));
        const auto hash = InputBatchWire::Read(bytes.subspan(64,8));
        const auto ack = InputBatchWire::Read(bytes.subspan(72,8));
        if (!frame || frame%interval_ || ack%interval_ || ack>offered_) return;
        acknowledged_ = std::max(acknowledged_, ack);
        if (frame <= verified_ || frame-verified_ != interval_) return;
        if (remote_ && remote_->hash != hash) { mismatch_ = frame; failed_ = true; return; }
        remote_ = Proof{frame,hash};
    }
    Bytes Packet() {
        if (auto it=local_.upper_bound(acknowledged_); it!=local_.end()) {
            last_=Proof{it->first,it->second};
            offered_=it->first;
        }
        if (!last_) return {};
        Bytes bytes{'J','R','C','1',1,uint8_t(id_.hz),uint8_t(role_),0};
        bytes.reserve(80);
        bytes.insert(bytes.end(),id_.session.begin(),id_.session.end());
        bytes.insert(bytes.end(),id_.content.begin(),id_.content.end());
        InputBatchWire::Append(bytes,last_->frame,8);
        InputBatchWire::Append(bytes,last_->hash,8);
        InputBatchWire::Append(bytes,verified_,8);
        return bytes;
    }
    Frame Verified() const { return verified_; }
    Frame Mismatch() const { return mismatch_; }
};
}
