// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace JStarsYusukeRecovery {
template<class T> inline T Read(const void* bytes,size_t offset) {
    T value{};
    if(bytes)std::memcpy(&value,static_cast<const unsigned char*>(bytes)+offset,sizeof(value));
    return value;
}
// Only authored animation playback rates change. Branches, command conditions,
// movement, landing and Spirit Gun recovery-attack records stay native.
inline std::vector<unsigned char> Correct(int character,int action,std::span<const unsigned char> source) {
    if(character!=10 || (action!=64 && action!=65) || source.size()<4 ||
       Read<uint32_t>(source.data(),0)!=0x4f41464c)return {};
    constexpr std::array<size_t,11> widths{8,8,8,4,8,60,12,4,32,12,16};
    size_t cursor=4,poses=0,pose_count=0;
    for(size_t i=0;i<widths.size();++i){
        if(cursor>source.size() || source.size()-cursor<4)return {};
        const auto count=Read<uint32_t>(source.data(),cursor);cursor+=4;
        if(count>4096 || count>(source.size()-cursor)/widths[i])return {};
        if(i==5){poses=cursor;pose_count=count;}
        cursor+=count*widths[i];
    }
    // Refuse another title/version or graph rather than guessing its layout.
    uint64_t hash=14695981039346656037ull;
    for(auto byte:source.first(cursor))hash=(hash^byte)*1099511628211ull;
    if((action==64 && (cursor!=764 || pose_count!=4 || hash!=0x8fcf7266ce07ed69ull)) ||
       (action==65 && (cursor!=1820 || pose_count!=9 || hash!=0x36608cd811b5a828ull)))return {};
    std::vector<unsigned char> result(source.begin(),source.begin()+cursor);
    auto speed=[&](size_t pose,float value){std::memcpy(result.data()+poses+pose*60+20,&value,4);};
    if(action==64)speed(0,1.7f); // Match Oga/native get-up; undo the v0.7.1 slowdown.
    else {
        speed(0,1.7f); // Cross tech, grounded clip 200: previously 1.0.
        speed(4,1.7f); // Cross tech, air clip 48 with movement.
        speed(8,1.7f); // Cross tech, air clip 48 without movement.
    }
    return result;
}

inline std::vector<unsigned char> AllowAwakenedUltimate(int action,std::span<const unsigned char> source) {
    constexpr size_t StandSize=2056, RunSize=936;
    const size_t size=action==0?StandSize:action==10?RunSize:0;
    if(!size || source.size()<size)return {};
    uint64_t hash=14695981039346656037ull;
    for(auto byte:source.first(size))hash=(hash^byte)*1099511628211ull;
    if(hash!=(action==0?0x85fd814b23c53ddeull:0xebb629339f9fb743ull))return {};
    const size_t edge_start=12+Read<uint32_t>(source.data(),4)*8;
    const auto edges=action==0?std::array<size_t,2>{13,22}:std::array<size_t,2>{4,16};
    std::vector<unsigned char> result(source.begin(),source.begin()+size);
    // The pinned R3 edges test input, Ultimate readiness, then form. Only
    // the last condition is excluded, leaving the original input and VB gates.
    constexpr uint16_t Conditions=2;
    for(const size_t edge:edges)
        std::memcpy(result.data()+edge_start+edge*8+6,&Conditions,sizeof(Conditions));
    return result;
}
}
