// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>

namespace JStarsOnline {
enum class FriendlyFormat { Teams, Duel, Default };
constexpr FriendlyFormat CycleFormat(FriendlyFormat value,int direction){
    return FriendlyFormat((int(value)+(direction<0?2:1))%3);
}
constexpr bool UseTagPartners(bool available,bool duel,bool native){return available && !duel && !native;}

constexpr int ChannelNativeRows(int variant) {
    return variant==0 ? 4 : variant==1 ? 2 : 0;
}

// The added row follows every native setting. The renderer must admit it
// before input can enter it.
struct ChannelFormatInput {
    int row;
    FriendlyFormat format;
};

constexpr std::optional<ChannelFormatInput> HandleChannelFormatInput(
    int variant,int row,FriendlyFormat format,int vertical,int horizontal,bool row_visible) {
    const int native_rows=ChannelNativeRows(variant);
    if(!row_visible || native_rows==0 || row<0 || row>native_rows)return {};
    if(horizontal!=0 && vertical==0 && row==native_rows)
        return ChannelFormatInput{row,CycleFormat(format,horizontal)};
    if(horizontal!=0 || (vertical!=1 && vertical!=-1))return {};
    if((row==native_rows-1 && vertical==1) || (row==0 && vertical==-1))
        return ChannelFormatInput{native_rows,format};
    if(row==native_rows)
        return ChannelFormatInput{vertical==1?0:native_rows-1,format};
    return {}; // Let the existing widget handle movement between native rows.
}

// A room-internal marker can be read from both the Create and Join replies.
// Keep the wire layout independent of native integer size and byte order.
// Attribute ID selection and shadNet round-trip verification are separate
// from decoding this value.
inline constexpr std::array<uint8_t,5> FriendlyDuelMarker{'J','R','E',1,1};

constexpr bool FriendlyRoomMatches(FriendlyFormat selection,
                                   std::optional<std::span<const uint8_t>> marker) {
    if(!marker)return selection!=FriendlyFormat::Duel;
    if(marker->size()!=FriendlyDuelMarker.size())return false;
    for(size_t i=0;i<FriendlyDuelMarker.size();++i)
        if((*marker)[i]!=FriendlyDuelMarker[i])return false;
    return selection==FriendlyFormat::Duel;
}
struct FriendlyFighter {int kind=0,controller=0,source=-1;};
using FriendlyTeams=std::array<std::array<int,4>,2>;
using FriendlyFighters=std::array<FriendlyFighter,6>;
struct FriendlyConfiguration {
    FriendlyTeams teams{};
    FriendlyFighters fighters{};
};
inline std::optional<FriendlyConfiguration> ReadFriendlyConfiguration(std::span<const std::byte> bytes) {
    if(bytes.size()<0x3c0)return {};
    auto read=[&](size_t offset){
        int value;
        std::memcpy(&value,bytes.data()+offset,sizeof(value));
        return value;
    };
    if(read(4)!=2)return {};
    FriendlyConfiguration result;
    for(size_t team=0;team<2;++team)
        for(size_t seat=0;seat<4;++seat)
            result.teams[team][seat]=read(0x34+team*0x18+seat*4);
    for(size_t index=0;index<result.fighters.size();++index){
        const auto record=index*0x94;
        result.fighters[index]={read(record+0x68),read(record+0x80),read(record+0xd0)};
    }
    return result;
}

// Input is the complete native configuration after both team descriptors
// have been copied. Human controller identities must be distinct.
constexpr std::optional<FriendlyTeams> PlanFriendlyTeams(
    FriendlyFormat format,const FriendlyTeams& teams,const FriendlyFighters& fighters,bool play_alone=false) {
    if(format!=FriendlyFormat::Duel)return teams;
    FriendlyTeams result{{{-1,-1,-1,-1},{-1,-1,-1,-1}}};
    std::array<bool,6> used{};
    std::array<int,2> sources{-1,-1};
    for(unsigned side=0;side<2;++side){
        unsigned size=0;
        bool lead=false;
        bool ended=false;
        for(const int index:teams[side]){
            if(index==-1){ended=true;continue;}
            if(ended || index<0 || index>=6 || used[index])return {};
            used[index]=true;
            const auto fighter=fighters[index];
            if(fighter.kind==1 && fighter.controller==2 && fighter.source>=0){
                if(lead || (play_alone && side==1))return {};
                lead=true;
                sources[side]=fighter.source;
                result[side][size++]=index;
            }else if(fighter.kind==1 && fighter.controller==3 && fighter.source==-1 &&
                     play_alone && side==1 && !lead){
                lead=true;
                result[side][size++]=index;
            }else if(fighter.kind==2 && fighter.controller==3 && fighter.source==-1 && lead){
                continue;
            }else if(fighter.kind==3 && size==1){
                result[side][size++]=index;
            }else return {};
        }
        if(!lead)return {};
    }
    if(sources[0]==sources[1])return {};
    return result;
}
}
