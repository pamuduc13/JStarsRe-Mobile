// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <array>
#include <optional>

namespace JStarsTraining {
enum class ResourceOption : unsigned { Stamina, Voltage1, Voltage2, Burst, SupportCooldown, TagCooldown, Count };
enum class StaminaMode : unsigned { Normal, Infinite, Regenerate, Quarter, Half, ThreeQuarter };
inline constexpr std::array StaminaNames{u"Normal",u"Infinite",u"Regenerate",u"25%",u"50%",u"75%"};
struct ResourceSettings {
    unsigned mask=0;
    StaminaMode stamina=StaminaMode::Normal;
    bool Shows(ResourceOption option)const {
        if(option==ResourceOption::Stamina && stamina==StaminaMode::Infinite)return true;
        return unsigned(option)<unsigned(ResourceOption::Count) && (mask & (1u<<unsigned(option)));
    }
    void Toggle(ResourceOption option) {
        if(unsigned(option)<unsigned(ResourceOption::Count))mask^=1u<<unsigned(option);
    }
    void NextStamina(){mask&=~1u;stamina=StaminaMode((unsigned(stamina)+1)%StaminaNames.size());}
    void NextVoltage(){
        const unsigned bits=(1u<<unsigned(ResourceOption::Voltage1))|(1u<<unsigned(ResourceOption::Voltage2));
        const unsigned next=Shows(ResourceOption::Voltage1)?1u<<unsigned(ResourceOption::Voltage2):
            Shows(ResourceOption::Voltage2)?0:1u<<unsigned(ResourceOption::Voltage1);
        mask=(mask&~bits)|next;
    }
};

// Simulation updates, never wall time. Normal attacks and specials reset this
// delay throughout their animation, including recovery. Full refill takes 1 s.
struct StaminaRecovery {
    unsigned quiet_ticks=0,remainder=0;
    int Apply(StaminaMode mode,int current,int maximum,bool attacking,unsigned hz){
        hz=hz==30?30:60;
        if(attacking){quiet_ticks=0;remainder=0;return current;}
        if(quiet_ticks<3*hz){++quiet_ticks;return current;}
        if(mode==StaminaMode::Normal || mode==StaminaMode::Infinite || current<0 || maximum<=0)return current;
        const unsigned percent=mode==StaminaMode::Quarter?25:mode==StaminaMode::Half?50:
            mode==StaminaMode::ThreeQuarter?75:100;
        const int cap=int(int64_t(maximum)*percent/100);
        if(current>=cap)return current;
        remainder+=maximum;
        const int gain=remainder/hz;remainder%=hz;
        return std::min(cap,current+gain);
    }
};

// 5dea0 drains both current and usable capacity. The upper (blue) portion
// uses the same pool, above the base limit. 5e1b0 returns the native ceiling.
inline constexpr int StaminaMaximum=200000;
struct StaminaValues { int current,capacity,base_limit; };
constexpr bool CanRefillStamina(StaminaValues value) {
    return value.base_limit>0 && value.base_limit<=StaminaMaximum &&
        value.current>=0 && value.current<=value.capacity &&
        value.capacity<=StaminaMaximum && value.current<StaminaMaximum;
}
constexpr int VoltageMaximum=7500;
constexpr int VoltageRefill(ResourceSettings settings,unsigned team,int current) {
    if(team>=2 || current<0 || current>=VoltageMaximum)return 0;
    return settings.Shows(team==0?ResourceOption::Voltage1:ResourceOption::Voltage2)
        ? VoltageMaximum-current : 0;
}
enum class MeterPreset : unsigned { Normal, Empty, Quarter, Half, ThreeQuarter, Full };
inline constexpr std::array MeterPresetNames{u"Normal",u"Empty",u"25%",u"50%",u"75%",u"Full"};
struct MeterSelection {
    MeterPreset preset=MeterPreset::Normal;
    bool pending=false;
    void Next(bool voltage){
        if(voltage) {
            switch(preset){
            case MeterPreset::Normal:preset=MeterPreset::Empty;break;
            case MeterPreset::Empty:preset=MeterPreset::Full;break;
            default:preset=MeterPreset::Normal;break;
            }
        }else{
            preset=static_cast<MeterPreset>((static_cast<unsigned>(preset)+1)%MeterPresetNames.size());
        }
        pending=preset!=MeterPreset::Normal;
    }
    std::optional<int> Target(int maximum)const{
        if(!pending || maximum<=0 || preset==MeterPreset::Normal)return {};
        return static_cast<int>(static_cast<int64_t>(maximum)*(static_cast<unsigned>(preset)-1)/4);
    }
};
inline bool CanHoldBurstTimer(int state,int team,int timer_state,float elapsed,float step,float duration) {
    return state==3 && unsigned(team)<2 && timer_state==1 &&
        std::isfinite(elapsed) && std::isfinite(step) && std::isfinite(duration) &&
        elapsed>=0 && step>0 && duration-elapsed>=0.001f;
}
}
