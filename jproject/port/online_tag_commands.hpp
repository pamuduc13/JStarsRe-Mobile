// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "network_gameplay_input.hpp"
#include <array>
#include <cstring>
#include <optional>

namespace JStarsOnlineTagCommands {
using Codes=std::array<unsigned,2>;
inline std::atomic<uint64_t> accepted{};

inline void Publish(uint32_t tick,const void* cache,std::array<unsigned,2> seats) noexcept {
    if(seats[0]>=4 || seats[1]>=4 || seats[0]==seats[1])return;
    const auto* data=static_cast<const uint8_t*>(cache);
    uint64_t frame=(uint64_t(tick)+1)<<8;
    for(unsigned team=0;team<2;++team){
        uint32_t word;
        std::memcpy(&word,data+seats[team]*20,sizeof(word));
        frame|=uint64_t(JStarsNetworkInput::Code(word))<<(team*4);
    }
    accepted.store(frame,std::memory_order_release);
}

struct Consumer {
    uint64_t consumed{};
    Codes held{};

    std::optional<Codes> Advance(uint64_t frame) noexcept {
        const auto tick=frame>>8;
        if(!tick || tick<=consumed)return {};
        consumed=tick;
        Codes edges{};
        for(unsigned team=0;team<2;++team){
            const unsigned code=(frame>>(team*4))&7;
            if(code && code<=4 && code!=held[team])edges[team]=code;
            held[team]=code;
        }
        return edges;
    }
};
}
