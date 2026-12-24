// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>

namespace JStarsOnlineTeamSelect {
struct Origin {
    uint64_t room{},epoch{};
    uintptr_t scene{},controller{},members{};
    uint16_t local{},host{};
    bool operator==(const Origin&)const=default;
    bool Valid()const{return room && scene && controller && members && local && host;}
    int Team()const{return Valid()?(local==host?0:1):-1;}
};
// A ticket is issued by the Friendly settings confirmation, never by Arcade.
// Matching a character-select scene ID alone is deliberately insufficient.
struct Ticket {
    Origin origin{};
    uintptr_t child{};
    bool Owns(const Origin& current,uintptr_t object)const{
        return child && object==child && origin.Valid() && current==origin;
    }
};
inline constexpr std::array<int,3> EditableSeats{0,1,4};
inline constexpr bool Editable(int seat){return seat==0 || seat==1 || seat==4;}
}
