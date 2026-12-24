// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>
#include "friendly_match_format.hpp"

namespace JStarsOnlineCompat {
// Metadata only: never inserted into guest gameplay packets or native attr 1.
inline constexpr unsigned Attribute = 0x58; // Room bin internal 2; JRE-owned.
using Digest = std::array<uint8_t,32>;
using Marker = std::array<uint8_t,44>;
enum class Rules : uint8_t { Original, Replus, Relite };
struct Profile {
    Rules rules{}; uint8_t hz=30; bool duel{}; Digest build{};uint32_t gameplay_features{};
    Marker Encode() const {
        Marker out{'J','R','P','2',2,static_cast<uint8_t>(rules),hz,static_cast<uint8_t>(duel)};
        std::copy(build.begin(),build.end(),out.begin()+8);
        for(unsigned i=0;i<4;++i)out[40+i]=uint8_t(gameplay_features>>(i*8));return out;
    }
    bool Legacy() const {return rules==Rules::Original && hz==30 && !duel;}
    bool Matches(std::span<const uint8_t> bytes) const {
        const auto expected=Encode();
        return bytes.size()==expected.size() && std::equal(bytes.begin(),bytes.end(),expected.begin());
    }
};
inline bool enabled=false;
inline Profile profile;
inline Marker marker{};
inline Profile SelectFormat(Profile value,JStarsOnline::FriendlyFormat format){
    value.duel=format==JStarsOnline::FriendlyFormat::Duel;
    constexpr uint32_t NativeLobby=16,Tag=1;
    value.gameplay_features&=~NativeLobby;
    if(format==JStarsOnline::FriendlyFormat::Default){
        value.gameplay_features=(value.gameplay_features&~Tag)|NativeLobby;
    }
    return value;
}
inline bool LocalSteering(bool replus,bool){return replus;}
inline bool Accept(unsigned count,std::span<const uint8_t> value,bool creating,bool duel=false,bool native=false) {
    if(!enabled)return true;
    auto selected=SelectFormat(profile,duel?JStarsOnline::FriendlyFormat::Duel:native?JStarsOnline::FriendlyFormat::Default:JStarsOnline::FriendlyFormat::Teams);
    // A missing marker cannot establish even a legacy room's frame rate.
    // Do not infer Original/30 from absence: old modded clients lacked one.
    if(count==0)return false;
    return count==1 && selected.Matches(value);
}
inline void Configure(std::string_view rules,unsigned hz,bool duel,const Digest& digest,uint32_t features=0){
    profile={rules=="replus"?Rules::Replus:rules=="relite"?Rules::Relite:Rules::Original,
             static_cast<uint8_t>(hz),duel,digest,features};
    marker=profile.Encode();enabled=true;
}
}
