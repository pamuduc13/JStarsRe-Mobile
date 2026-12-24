// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "render_image_lookup_stats.hpp"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace JStarsImageLookup {
// All page-table mutations are native Register/Unregister operations. The
// adapter invalidates before each one and at TextureCache lifetime boundaries.
inline std::atomic<uint64_t> region_epoch{1};
inline void InvalidateRegions(){region_epoch.fetch_add(1,std::memory_order_release);}
template<class Id> class RegionCandidates {
    static constexpr std::size_t Sets=64,Ways=4;
    struct Entry {
        const void* owner{};
        uint64_t address{},size{},epoch{};
        std::array<Id,16> ids{};
        std::size_t count{};
    };
    struct Bucket {std::array<Entry,Ways> entries{};std::size_t next{};};
    std::array<Bucket,Sets> buckets{};
    static std::size_t Hash(const void* owner,uint64_t address,uint64_t size){
        uint64_t value=(address>>8)^(size*0x9e3779b97f4a7c15ULL)^reinterpret_cast<uintptr_t>(owner);
        value=(value^(value>>30))*0xbf58476d1ce4e5b9ULL;
        return std::size_t(value^(value>>32))&(Sets-1);
    }
public:
    template<class Container> bool Load(const void* owner,uint64_t address,uint64_t size,
                                       uint64_t epoch,Container& out) const {
        for(const auto& entry:buckets[Hash(owner,address,size)].entries){
            if(entry.epoch!=epoch||entry.owner!=owner||entry.address!=address||entry.size!=size)continue;
            for(std::size_t i=0;i<entry.count;++i)out.push_back(entry.ids[i]);
            return true;
        }
        return false;
    }
    template<class Container> void Store(const void* owner,uint64_t address,uint64_t size,
                                        uint64_t epoch,const Container& ids){
        if(ids.size()>16){++totals.region_overflows;return;}
        auto& bucket=buckets[Hash(owner,address,size)];
        auto& entry=bucket.entries[bucket.next];bucket.next=(bucket.next+1)%Ways;
        entry.owner=owner;entry.address=address;entry.size=size;entry.epoch=epoch;entry.count=ids.size();
        for(std::size_t i=0;i<entry.count;++i)entry.ids[i]=ids[i];
    }
};
template<class Id> inline thread_local RegionCandidates<Id> region_candidates;
template<class Id,class Container,class Scan>
void CollectRegion(const void* owner,uint64_t address,uint64_t size,Container& out,Scan&& scan){
    // Unsupported ranges retain the complete native traversal and its behavior.
    if(!size||(address&0xff)||address>=0x10000000000ULL||size>=0x10000000000ULL-address){
        ++totals.region_bypasses;++totals.region_scans;scan();return;
    }
    const auto epoch=region_epoch.load(std::memory_order_acquire);
    auto& cache=region_candidates<Id>;
    if(cache.Load(owner,address,size,epoch,out)){++totals.region_hits;return;}
    ++totals.region_misses;++totals.region_scans;scan();
    // Never publish IDs obtained across a registration change. Exact-match
    // validation and all overlap-resolution side effects still run on a hit.
    if(epoch==region_epoch.load(std::memory_order_acquire))cache.Store(owner,address,size,epoch,out);
}
}
