// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "training_session.hpp"
#include "tag_battle.hpp"
#include <cstddef>
#include <cstring>
#include <span>

namespace JStarsTraining {
// CUSA01593 01.02 only. Proven by 137f00 initialization, 136ca0 input and
// 136560 confirm dispatch. Native index 1 sets config+18=0 (one local player);
// index 0 sets config+18=1 (split-screen). Visual row order is not this enum.
struct NativeSelector {int32_t count,index,visible,first,last;};
static_assert(sizeof(NativeSelector)==20);
inline constexpr size_t FreeBattleSelectorOffset=0xb0;
inline constexpr int FreeBattleMainIndex=3;
using MenuDispatch=void(__attribute__((sysv_abi))*)(void*,int,int);
using SelectorInitialize=void(__attribute__((sysv_abi))*)(void*,int,int,int,int);

inline bool ExpandFreeBattleSelector(std::span<std::byte> scene,bool native_labels_ready,
                                    SelectorInitialize initialize,int tag_rows=0,bool training=true) {
    // Invoke only after the original 137f00 setup AND verified resource loading.
    // A false readiness value prevents an invisible third selectable action.
    if(!native_labels_ready || !initialize || scene.size()<FreeBattleSelectorOffset+sizeof(NativeSelector))return false;
    auto location=scene.data()+FreeBattleSelectorOffset;
    NativeSelector before;
    std::memcpy(&before,location,sizeof(before));
    if(before.count!=2 || before.visible!=2 || before.first!=0 || before.last!=1 ||
       before.index<0 || before.index>2)return false;
    const int rows=JStarsTag::FirstMenuRow(training)+tag_rows;
    if(rows<=2 || tag_rows<0 || tag_rows>2)return false;
    initialize(location,0,before.index,rows,rows);return true;
}

inline bool DispatchMenu(Session& session,std::span<std::byte> scene,
                         int main_index,int argument,MenuDispatch original,bool restarting=false,
                         int tag_rows=0,bool training_enabled=true) {
    auto reject=[&](){session.Leave();return false;};
    if(!original || scene.empty() || main_index<0 || main_index>8)return reject();
    if(main_index!=FreeBattleMainIndex) {
        session.Leave();original(scene.data(),main_index,argument);return true;
    }
    if(scene.size()<FreeBattleSelectorOffset+sizeof(NativeSelector))return reject();
    NativeSelector selector;
    std::memcpy(&selector,scene.data()+FreeBattleSelectorOffset,sizeof(selector));
    if(tag_rows<0 || tag_rows>2 ||
       (selector.count!=2 && selector.count!=JStarsTag::FirstMenuRow(training_enabled)+tag_rows) ||
       selector.visible!=selector.count ||
       selector.first!=0 || selector.last!=selector.count-1 || selector.index<0 ||
       selector.index>=selector.count)return reject();
    if(restarting && session.phase()==Phase::Loading &&
       selector.index==static_cast<int>(FreeBattleChoice::OnePlayer)){
        original(scene.data(),main_index,argument);
        return true;
    }
    const bool training=training_enabled && selector.index==static_cast<int>(FreeBattleChoice::Training);
    const int tag_players=JStarsTag::MenuPlayers(selector.index,training_enabled,tag_rows);
    if(!training && !tag_players) {
        session.SelectFreeBattle(selector.index);
        original(scene.data(),main_index,argument);return true;
    }
    if(training && !session.SelectFreeBattle(selector.index))return false;
    if(tag_players)session.Leave();
    // Reuse the native local-player setup and the original 10/15/14 scene
    // queue. Do not invent a new roster, match-config enum, or progression bit.
    // The original function exits this menu after scheduling its transitions.
    auto replacement=selector;
    replacement.index=tag_players==2?static_cast<int>(FreeBattleChoice::TwoPlayers)
                                     :static_cast<int>(FreeBattleChoice::OnePlayer);
    auto location=scene.data()+FreeBattleSelectorOffset;
    std::memcpy(location,&replacement,sizeof(replacement));
    struct Restore {
        std::byte* location;NativeSelector selector;
        ~Restore(){std::memcpy(location,&selector,sizeof(selector));}
    } restore{location,tag_players?replacement:selector};
    original(scene.data(),main_index,argument);
    return true;
}
}
