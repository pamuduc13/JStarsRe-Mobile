// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <span>
namespace JStarsDeathBeam {
template<class T> inline T Read(const void* p,size_t n){T v;std::memcpy(&v,static_cast<const unsigned char*>(p)+n,sizeof(v));return v;}
inline bool Eligible(int hz,int character,std::span<const unsigned char> record,int action=-1){
    if(hz!=60 || record.size()!=232 || Read<int16_t>(record.data(),0x94)!=0)return false;
    constexpr int final_flash_action=108;
    if(character!=8 && character!=1 && character!=5 && (character!=9 || action!=final_flash_action))return false;
    // Full authored-record fingerprints isolate Death Beam and the repeating
    // ultimate projectiles. Negative one-shot impact rows remain native.
    struct Record {int character;uint64_t hash;};
    constexpr std::array<Record,19> hashes{{
        {8,0x07903567251e3e3bull},{8,0x6434289fc2ac129full},{8,0x4e31440e2307af76ull},{8,0x7c71d0126192b8cdull},
        {8,0x2ff3c389bc9e496full},{8,0xbc751153f1823aa6ull},{8,0x713a1523e60c2940ull},{8,0xc89c399e4bd0916aull},
        {1,0x9eda1ef329da151full},{1,0xd585f6e271b149fdull},{1,0x3c3e07da85462c32ull},
        {1,0xc98019e3c79d8bbfull},{1,0x5e01fa57680b535eull},{1,0x726cb83b2fec4977ull},
        {5,0x7768b37e17406991ull},{5,0x9f2da3c863b1b775ull},{5,0xdeb71e8d2c68d7feull},{5,0xe61532e2107961b7ull},
        {9,0xc9e1b9e1392997eeull}}};
    uint64_t hash=14695981039346656037ull;for(auto b:record)hash=(hash^b)*1099511628211ull;
    for(auto expected:hashes)if(character==expected.character && hash==expected.hash)return true;return false;
}
inline bool TorikoFinisherRepeat(int hz,int action,std::span<const unsigned char> record){
    if(hz!=60 || action!=108 || record.size()!=156 || Read<int16_t>(record.data(),0x24)!=0)return false;
    // Action 108 graph's Twin Nail group 58: the seven overlapping repeat
    // rows (581-587). The two one-shot impacts and earlier rush stay native.
    constexpr std::array<uint64_t,7> hashes{
        0x5fa668f7a5837c51ull,0xdbe3b9d010c75a46ull,0x84d0ee26043ebd45ull,
        0x5b13babd42a19275ull,0x466e1994ad7e2935ull,0xf315482ba3447114ull,0x989988f8e89360a2ull};
    uint64_t hash=14695981039346656037ull;for(auto b:record)hash=(hash^b)*1099511628211ull;
    for(auto expected:hashes)if(hash==expected)return true;
    return false;
}
// The native list checks expiry BEFORE advancing its timer. A zero target
// expires on the next poll; one live step expires on the second poll (30 Hz
// contacts at 60 Hz). A full 1/30 target would incorrectly require THREE polls.
inline bool ArmRepeat(void* list,int target){
    auto* node=Read<unsigned char*>(list,0x10);
    for(unsigned count=0;node && count<256;++count,node=Read<unsigned char*>(node,8)){
        auto* payload=Read<unsigned char*>(node,0x10);
        if(!payload || Read<int>(payload,0)!=target)continue;
        const float step=Read<float>(payload,0x1c);
        if(Read<int>(payload,0x10)!=1 || Read<float>(payload,0x20)!=0.f || !std::isfinite(step) || step<=0.f)return false;
        std::memcpy(payload+0x20,&step,4);return true;
    }
    return false;
}
}
