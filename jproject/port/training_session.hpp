// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <limits>

namespace JStarsTraining {
// Host-owned, session-scoped state. Never placed in the game's save/progression
// structure. Native callbacks own all changes to game objects.
enum class Phase { Inactive, Selecting, Loading, Battle, Paused };
enum class FreeBattleChoice { TwoPlayers=0, OnePlayer=1, Training=2 };
struct Rules { bool infinite_match_time=true; bool suppress_match_completion=true; };
struct BattleToken {
    uint64_t session=0, generation=0;
    uintptr_t owner=0;
    friend bool operator==(const BattleToken&,const BattleToken&)=default;
};

// Mutations belong on the original game's menu/battle execution thread. No
// polling thread or rendering-thread writes are used. Owner is an identity,
// never a pointer that this controller dereferences.
class Session {
    Phase phase_=Phase::Inactive;
    Rules rules_{};
    uint64_t session_=0, generation_=0;
    uintptr_t owner_=0;
    bool Advance(uint64_t& n) {
        if(n==std::numeric_limits<uint64_t>::max()){Leave();return false;}
        ++n;return true;
    }
public:
    Phase phase()const {return phase_;}
    Rules settings()const {return rules_;}
    void RestoreRules(Rules rules){if(phase_==Phase::Selecting || phase_==Phase::Loading)rules_=rules;}
    bool SelectFreeBattle(int choice) {
        // Only a confirmed native Free Battle action may call this boundary.
        // Ordinary choices, malformed choices and a new visit clear old rules.
        Leave();
        if(choice!=static_cast<int>(FreeBattleChoice::Training))return false;
        if(!Advance(session_))return false;
        phase_=Phase::Selecting;return true;
    }
    bool BeginLoad() {
        if(phase_!=Phase::Selecting)return false;
        phase_=Phase::Loading;return true;
    }
    BattleToken AttachBattle(uintptr_t owner) {
        if(phase_!=Phase::Loading || owner==0 || !Advance(generation_))return {};
        owner_=owner;phase_=Phase::Battle;return {session_,generation_,owner_};
    }
    bool Owns(BattleToken token)const {
        return (phase_==Phase::Battle || phase_==Phase::Paused) && owner_ &&
            token==BattleToken{session_,generation_,owner_};
    }
    bool Pause(BattleToken token) {
        if(!Owns(token) || phase_!=Phase::Battle)return false;
        phase_=Phase::Paused;return true;
    }
    bool Resume(BattleToken token) {
        if(!Owns(token) || phase_!=Phase::Paused)return false;
        phase_=Phase::Battle;return true;
    }
    bool SetRules(BattleToken token,Rules rules) {
        if(!Owns(token) || phase_!=Phase::Paused)return false;
        rules_=rules;return true;
    }
    bool Restart(BattleToken token) {
        if(!Owns(token))return false;
        owner_=0;phase_=Phase::Loading;return true;
    }
    bool Reselect(BattleToken token) {
        if(!Owns(token))return false;
        owner_=0;phase_=Phase::Selecting;return true;
    }
    // Failure/teardown is deliberately not a restart: adapters must identify
    // the real transition instead of retaining overrides after unknown exits.
    void Leave() {owner_=0;phase_=Phase::Inactive;rules_={};}
    bool FreezeMatchClock(BattleToken token)const {
        return Owns(token) && rules_.infinite_match_time;
    }
    bool SuppressMatchCompletion(BattleToken token)const {
        return Owns(token) && rules_.suppress_match_completion;
    }
};
}
