// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace JStarsGpuTiming {
inline constexpr std::size_t PairCount=64;
enum class Phase : uint8_t { Free, Recording, Ended, Submitted };
enum class QueryStatus { Ready, NotReady, Error };
struct Pair {
    Phase phase=Phase::Free;
    uint64_t tick{};
    int map_id=-1;
};
struct QueryValues {
    uint64_t begin{},end{};
};
// Only the scheduler's command-recording thread accesses this state. A pair is
// never reset while its old commands are unsubmitted or awaiting completion.
struct Ring {
    std::array<Pair,PairCount> pairs{};
    int recording=-1;
    uint64_t skipped{};
    int Begin(int map_id) {
        if(recording>=0){++skipped;return -1;}
        for(std::size_t i=0;i<PairCount;++i){
            if(pairs[i].phase!=Phase::Free)continue;
            pairs[i]={Phase::Recording,0,map_id};
            return recording=static_cast<int>(i);
        }
        ++skipped;
        return -1;
    }
    int End() {
        const int index=recording;
        if(index>=0)pairs[index].phase=Phase::Ended;
        recording=-1;
        return index;
    }
    void Submitted(uint64_t tick) {
        for(auto& pair:pairs)if(pair.phase==Phase::Ended){
            pair.phase=Phase::Submitted;
            pair.tick=tick;
        }
    }
    template<class Read,class Sample> bool Poll(uint64_t completed,Read&& read,Sample&& sample) {
        for(std::size_t i=0;i<PairCount;++i){
            auto& pair=pairs[i];
            if(pair.phase!=Phase::Submitted||pair.tick>completed)continue;
            QueryValues values{};
            const auto status=read(static_cast<uint32_t>(i),values);
            if(status==QueryStatus::Error)return false;
            if(status!=QueryStatus::Ready)continue;
            sample(values,pair.map_id);
            pair={};
        }
        return true;
    }
    bool AllSubmittedComplete(uint64_t completed) const {
        for(const auto& pair:pairs)
            if(pair.phase==Phase::Submitted&&pair.tick>completed)return false;
        return true;
    }
    std::size_t Pending() const {
        std::size_t count{};
        for(const auto& pair:pairs)count+=pair.phase==Phase::Submitted;
        return count;
    }
};
inline double Milliseconds(QueryValues values,uint32_t valid_bits,double period_ns) {
    const uint64_t mask=valid_bits==64?UINT64_MAX:((uint64_t{1}<<valid_bits)-1);
    return static_cast<double>((values.end-values.begin)&mask)*period_ns/1'000'000.;
}
}
