// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace JStarsNarutoCloneCombat {
// Native bindings classify the current action; this policy never starts or
// cancels an animation, changes health, or interprets native action numbers.
enum class NativeState {Neutral,Attack,Recovery,Retreat,Hitstun};
enum class Phase {Ready,Combo,Cooldown};
struct Input {
    NativeState native{NativeState::Neutral};
    bool can_start_combo{};
    bool combo_finished{}; // Full third-hit animation finished, not merely hit.
    bool simulation_advanced{true};
    double authored_units{}; // 30 authored units per in-game second.
};
struct Decision {
    bool request_combo{},request_backstep{};
    bool allow_attacks{},allow_auto_approach{},mirror_owner_movement{};
    bool vulnerable{true}; // Cooldown is offensive downtime, never immunity.
};
class Controller {
    uint64_t generation_{};
    Phase phase_{Phase::Ready};
    double remaining_{};
    bool retreat_pending_{},hitstun_latched_{},combo_interrupted_{};
    Decision Permissions(NativeState native)const noexcept{
        Decision result;
        if(!generation_)return result;
        const bool stunned=hitstun_latched_||native==NativeState::Hitstun;
        result.allow_attacks=!stunned&&phase_!=Phase::Cooldown;
        result.allow_auto_approach=result.allow_attacks&&native==NativeState::Neutral;
        result.mirror_owner_movement=!stunned&&native==NativeState::Neutral&&phase_!=Phase::Combo;
        return result;
    }
public:
    static constexpr double CooldownUnits=150.;
    // A late callback must not consume a whole cooldown after a clock jump.
    // The binding supplies actual simulation advancement, never wall time.
    static constexpr double MaximumTickUnits=3.;
    bool Bind(uint64_t generation)noexcept{
        if(!generation)return false;
        if(generation_==generation)return true;
        generation_=generation;phase_=Phase::Ready;remaining_=0;
        retreat_pending_=hitstun_latched_=combo_interrupted_=false;return true;
    }
    void Unbind()noexcept{
        generation_=0;phase_=Phase::Ready;remaining_=0;
        retreat_pending_=hitstun_latched_=combo_interrupted_=false;
    }
    uint64_t Generation()const noexcept{return generation_;}
    Phase CurrentPhase()const noexcept{return phase_;}
    double RemainingUnits()const noexcept{return remaining_;}
    bool RetreatPending()const noexcept{return retreat_pending_;}
    bool ObserveNativeComboStarted(uint64_t generation)noexcept{
        if(!generation||generation!=generation_||hitstun_latched_||phase_==Phase::Cooldown)return false;
        if(phase_==Phase::Ready){phase_=Phase::Combo;combo_interrupted_=false;}
        return true;
    }
    // An unsuccessful native entry can be acknowledged without pretending the
    // clone executed a combo. Stale lifetime callbacks cannot change this one.
    bool ComboStartRejected(uint64_t generation)noexcept{
        if(!generation||generation!=generation_||phase_!=Phase::Combo)return false;
        phase_=Phase::Ready;combo_interrupted_=false;return true;
    }
    Decision Tick(uint64_t generation,const Input& input)noexcept{
        if(!generation||generation!=generation_)return {};
        if(!input.simulation_advanced)return Permissions(input.native);
        if(input.native==NativeState::Hitstun){
            hitstun_latched_=true;
            if(phase_==Phase::Combo)combo_interrupted_=true;
        }else if(input.native==NativeState::Neutral){
            hitstun_latched_=false;
            if(phase_==Phase::Combo&&combo_interrupted_&&!input.combo_finished){
                phase_=Phase::Ready;combo_interrupted_=false;
            }
        }
        if(phase_==Phase::Cooldown){
            const auto elapsed=std::isfinite(input.authored_units)?
                std::clamp(input.authored_units,0.,MaximumTickUnits):0.;
            remaining_=std::max(0.,remaining_-elapsed);
        }
        // The event is accepted once per started combo. Holding the event high
        // throughout recovery cannot restart the timer on every callback.
        if(phase_==Phase::Combo&&input.combo_finished){
            phase_=Phase::Cooldown;remaining_=CooldownUnits;
            retreat_pending_=true;combo_interrupted_=false;
        }
        bool backstep=false;
        if(phase_==Phase::Cooldown){
            if(retreat_pending_&&!hitstun_latched_&&input.native==NativeState::Neutral){
                retreat_pending_=false;backstep=true;
            }
            // Do not replace an active retreat or hit reaction when time ends.
            if(!backstep&&!retreat_pending_&&remaining_<=1e-9&&
               !hitstun_latched_&&input.native==NativeState::Neutral)phase_=Phase::Ready;
        }
        auto result=Permissions(input.native);
        result.request_backstep=backstep;
        if(backstep)result.mirror_owner_movement=false;
        if(!backstep&&phase_==Phase::Ready&&!hitstun_latched_&&
           input.native==NativeState::Neutral&&input.can_start_combo){
            phase_=Phase::Combo;result=Permissions(input.native);result.request_combo=true;
        }
        return result;
    }
};
}
