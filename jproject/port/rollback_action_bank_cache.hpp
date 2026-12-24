// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_action_asset.hpp"
#include "rollback_session.hpp"
#include <mutex>
#include <unordered_map>

namespace JStarsRollback {
// The private native parser receives the returned address. Keep these banks
// resident for the runtime: a retired runner is not evidence that every
// native callback has stopped borrowing its authored records.
class ActionBankCache {
    static constexpr size_t ByteBudget=32*1024*1024, MaxBanks=8192;
    std::mutex mutex_;
    std::unordered_map<uint64_t,Bytes> banks_;
    std::unordered_map<const uint8_t*,size_t> spans_;
    size_t bytes_{};
public:
    static constexpr size_t MaxExtent=65536;

    const uint8_t* Pin(std::span<const uint8_t> available) {
        available=available.first(std::min(available.size(),MaxExtent));
        const auto bytes=available.first(ActionAsset(available).Extent());
        const auto identity=Checksum(bytes);
        std::lock_guard lock(mutex_);
        if(const auto old=banks_.find(identity);old!=banks_.end()){
            if(!std::ranges::equal(bytes,old->second))
                throw std::runtime_error("native action bank identity collision");
            return old->second.data();
        }
        if(banks_.size()>=MaxBanks||bytes.size()>ByteBudget-bytes_)
            throw std::runtime_error("native action bank residency exhausted");

        auto owned=Bytes(bytes.begin(),bytes.end());
        auto position=banks_.emplace(identity,std::move(owned)).first;
        const auto pointer=position->second.data();
        try{spans_.emplace(pointer,bytes.size());}
        catch(...){banks_.erase(position);throw;}
        bytes_+=bytes.size();
        return pointer;
    }

    std::span<const uint8_t> Find(const uint8_t* pointer) {
        std::lock_guard lock(mutex_);
        if(const auto span=spans_.find(pointer);span!=spans_.end())return {pointer,span->second};
        return {};
    }
};
}
