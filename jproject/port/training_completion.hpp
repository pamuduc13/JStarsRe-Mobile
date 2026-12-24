// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "training_session.hpp"

namespace JStarsTraining {
using NativeVerdict=int(__attribute__((sysv_abi))*)(void*,int,void*);
// Original a0830 performs explicit exit/restart branches BEFORE the virtual
// +150 verdict call. a0a40 handles reasons 1..4 (timeout / team thresholds)
// and schedules state 8 only when it returns a nonzero verdict. Suppress this
// particular decision, not KO processing, actors, or the entire battle update.
// The native lifecycle adapter must admit the exact rule object for this battle;
// merely having a Training token is insufficient. No live hook is installed yet.
inline int EvaluateTrainingVerdict(const Session& session,BattleToken token,
                                   uintptr_t admitted_rule,void* rule,int reason,
                                   void* winner_bits,NativeVerdict original) {
    if(session.SuppressMatchCompletion(token) && admitted_rule &&
       admitted_rule==reinterpret_cast<uintptr_t>(rule) && winner_bits &&
       reason>=1 && reason<=4)return 0;
    // Unknown reasons, a foreign rule object, and ordinary modes retain their
    // original behavior. A zero result above means "no verdict", not success.
    return original(rule,reason,winner_bits);
}
}
