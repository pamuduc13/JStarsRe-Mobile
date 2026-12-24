// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "training_session.hpp"
#include <cstring>
#include <span>

namespace JStarsTraining {
using NativeClockInitialize=void(__attribute__((sysv_abi))*)(void*,void*,int);
// CUSA01593 01.02 component 15 (ctor b0ab0, size 0x68). The original
// b0ce0 initializer already implements an unlimited budget when seconds<=0.
// b0d70 checks that budget's flag before publishing a time-expired result.
// b1100/b0ff0 continue elapsed-time accounting; no global clock/actor freezing.
inline bool EnableUnlimitedClock(const Session& session,BattleToken token,
                                 std::span<std::byte> clock,uintptr_t expected_vtable,
                                 NativeClockInitialize initialize) {
    // The future lifecycle adapter must attach this actual clock as the
    // session's battle identity. Never accept an arbitrary actor or a global
    // guessed pointer. This adapter is not registered in the live build yet.
    if(!session.FreezeMatchClock(token) || !initialize || clock.size()!=0x68 ||
       token.owner!=reinterpret_cast<uintptr_t>(clock.data()) || !expected_vtable)return false;
    uintptr_t vtable=0;int component=-1;
    std::memcpy(&vtable,clock.data(),8);std::memcpy(&component,clock.data()+8,4);
    if(vtable!=expected_vtable || component!=15)return false;
    // Change only the native budget subobject, never the saved match config.
    // Native HUD b1190 already converts its flag to the unlimited display mode.
    initialize(clock.data(),clock.data()+0x18,0);
    return true;
}
}
