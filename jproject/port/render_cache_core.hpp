// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace JStarsRenderCache {
using Key=std::array<uint64_t,5>;
// Bounded, thread-local, four-way cache. Hash collisions always compare full keys.
// Values must be plain metadata, never resources or objects with GPU lifetimes.
template<class Value,size_t Sets=128,size_t Ways=4> class MetadataCache {
    static_assert(std::is_trivially_copyable_v<Value>);
    static_assert((Sets&(Sets-1))==0 && Sets>0 && Ways>0);
    struct Entry { Key key{};std::array<unsigned char,sizeof(Value)> bytes;bool valid{}; };
    struct Bucket { std::array<Entry,Ways> entries;size_t next{}; };
    std::array<Bucket,Sets> buckets{};
    static size_t Hash(const Key& key) {
        uint64_t hash=0x9e3779b97f4a7c15ULL;
        for(auto word:key)hash=(hash^word)*0xbf58476d1ce4e5b9ULL;
        return size_t(hash^(hash>>32))&(Sets-1);
    }
public:
    bool Load(const Key& key,Value* out) const {
        for(const auto& entry:buckets[Hash(key)].entries)if(entry.valid&&entry.key==key){
            std::memcpy(out,entry.bytes.data(),sizeof(Value));return true;
        }
        return false;
    }
    void Store(const Key& key,const Value& value) {
        auto& bucket=buckets[Hash(key)];
        auto& entry=bucket.entries[bucket.next];bucket.next=(bucket.next+1)%Ways;
        entry.key=key;std::memcpy(entry.bytes.data(),&value,sizeof(Value));entry.valid=true;
    }
    void Clear(){for(auto& bucket:buckets){for(auto& entry:bucket.entries)entry.valid=false;bucket.next=0;}}
};
struct Counters{uint64_t hits{},misses{},vertex_requests{},index_requests{},geometry_bytes{};};
inline thread_local Counters counters;
}
