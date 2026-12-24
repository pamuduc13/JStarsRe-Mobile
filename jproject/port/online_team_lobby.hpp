// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "online_team_select.hpp"
#include "online_lobby_text.hpp"

namespace JStarsOnlineTeamLobby {
inline std::optional<int> LocalReserve(){
    const int selected=JStarsOnlineLobby::LocalReserve();
    return JStarsOnlineLobby::Playable(selected)?std::optional(selected):std::nullopt;
}
inline void Prepare(uintptr_t base,size_t size){
    if(!JStarsOnline::friendly_formats)return;
    // Set Channel uses mode zero for Create and mode one for Search.
    // Initialize J-Customize to Off (1) when opening either form.
    const auto before=JStarsMods::Hex("89774cc36666662e0f1f840000000000");
    JStarsMods::Require(size>=0x1c69d0+before.size(),"online card-effects default span");
    JStarsMods::plan.patches.push_back({"online:lobby-card-effects-default",0x1c69d0,
        before,JStarsMods::Hex("89774c83fe017704c6475601c30f1f00")});
    JStarsOnlineLobbyText::scope=&JStarsOnlineLobby::TeamsOnly;
    JStarsOnlineLobbyText::reserve=&LocalReserve;
    JStarsOnlineLobby::Prepare(base,size);
    JStarsOnlineTeamSelect::Prepare(base,size);
    JStarsOnlineLobbyText::tag_shortcut=&JStarsOnlineTeamSelect::ShortcutAvailable;
    JStarsOnlineLobbyText::Prepare(base,size);
}
}
