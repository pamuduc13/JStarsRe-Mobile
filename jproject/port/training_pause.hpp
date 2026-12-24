// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "training_session.hpp"
#include "training_hud.hpp"
#include "training_resources.hpp"
#include "training_tools.hpp"
#include "training_dummy.hpp"
#include "training_quick_select.hpp"
#include <array>
#include <cstddef>
#include <cstring>
#include <span>

namespace JStarsTraining {
// CUSA01593 01.02: 2f6b60 lays out this descriptor; 2f7d80 navigates enabled
// rows, 2f7f70 dispatches action, 2f7400 renders with the native UTF-16 font.
struct PauseRow {
    int32_t kind=2,text=0,action=-1;
    std::array<int32_t,15> choices{};
    uint32_t flags=1;
};
static_assert(sizeof(PauseRow)==0x4c && offsetof(PauseRow,flags)==0x48);
struct PauseDescriptor {
    int32_t count=0;
    std::array<int32_t,3> header{};
    std::array<PauseRow,16> rows{};
};
static_assert(offsetof(PauseDescriptor,rows)==0x10);
inline int PauseRowFor(const PauseDescriptor& descriptor,int action){
    for(int i=0;i<descriptor.count;++i)if(descriptor.rows[i].action==action)return i;
    return -1;
}
inline constexpr int TrainingText=0x7000,ClockText=0x7001,VictoryText=0x7002,
    DefaultsText=0x7003,BackText=0x7004;
inline constexpr int OpenTraining=0x7000,ToggleClock=0x7001,ToggleVictory=0x7002,
    ResetRules=0x7003,BackToPause=0x7004;
inline constexpr int HudText=0x7005,OpenHud=0x7005,HudPresetText=0x7010,
    HudNextText=0x7011,HudBackText=0x7012,HudToggleText=0x7020,HudTextEnd=0x7020+int(HudPartCount)-1;
inline constexpr int OpenResources=0x7030,ResourceToggle=0x7031,
    ResourceBack=ResourceToggle+int(ResourceOption::Count);
inline constexpr int OpenCpu=0x7040,ToggleCpu=0x7041,CpuBack=0x7042;
inline constexpr int OpenTools=0x7050,NextSpeed=0x7051,ToggleStates=0x7052,
    ToggleHitboxes=0x7053,ToolsBack=0x7054;
inline constexpr int OpenTape=0x7060,TapeRecord=0x7061,TapeStop=0x7062,TapePlay=0x7063,
    TapeLoop=0x7064,TapeClear=0x7065,TapeDuration=0x7066,TapeBack=0x7067;
inline constexpr int PlayerHealth=0x7070,EnemyHealth=0x7071,ResetPositions=0x7072;
inline constexpr int OpenMeters=0x7080,MeterSelect=0x7081,MeterBack=0x7085;
inline constexpr int ControlCpu2=0x7090,ControlCpu4=0x7092;
inline constexpr int OpenQuickSelect=0x70a0,QuickSelectFirst=0x70a1,
    QuickSelectConfirm=QuickSelectFirst+int(QuickSelection::ConfirmRow);
inline constexpr int StaminaSelect=0x70b0,VoltageSelect=0x70b1;
inline constexpr int TapeTarget=0x70b2;
inline constexpr int BattleReplayPause=11,GalleryReplayPause=13,ReplayHudRow=4;
inline bool BuildReplayPauseRoot(PauseDescriptor& root,const PauseDescriptor& stock,int id){
    if((id!=BattleReplayPause && id!=GalleryReplayPause) || stock.count!=ReplayHudRow)return false;
    constexpr int kinds[]{0,2,2,2},flags[]{0,5,1,1};
    const int titles[]{0,0,12,id==GalleryReplayPause?14:13};
    const int actions[]{-1,0x5e,25,id==GalleryReplayPause?19:26};
    for(int i=0;i<ReplayHudRow;++i){
        const auto& row=stock.rows[i];
        if(row.kind!=kinds[i] || row.text!=titles[i] || row.action!=actions[i] || row.flags!=unsigned(flags[i]))
            return false;
    }
    root=stock;
    root.rows[ReplayHudRow]=PauseRow{};
    root.rows[ReplayHudRow].text=HudText;
    root.rows[ReplayHudRow].action=OpenHud;
    ++root.count;
    return true;
}
using NativePauseLayout=void(__attribute__((sysv_abi))*)(void*,const void*,int,int);
using NativePauseAction=int(__attribute__((sysv_abi))*)(void*);
using NativePauseText=const char16_t*(__attribute__((sysv_abi))*)(void*,int);

// Stable host storage: game descriptors are copied, never patched or freed.
// No fabricated actions escape to the original pause container.
struct PauseMenus {
    PauseDescriptor root{},options{},hud{},resources{},cpu{},tools{},tape{},meters{},quick_select{};
    std::array<std::u16string,2> health_labels;
    std::u16string tape_duration;
    std::array<std::u16string,3> cpu_labels,cpu_names;
    std::u16string tape_target_label;
    mutable std::u16string stamina_label;
    std::array<std::u16string,4> meter_labels;
    std::array<std::u16string,QuickSelection::ConfirmRow> quick_labels;
    size_t hud_page=0;
    static constexpr size_t HudPageSize=6,HudPages=(HudPartCount+HudPageSize-1)/HudPageSize;
    std::array<std::u16string,HudPartCount> hud_labels;
    std::u16string preset_label;
    int inserted=-1;
    bool Build(std::span<const std::byte> original,bool finite_clock) {
        if(original.size()<16)return false;
        int count;std::memcpy(&count,original.data(),4);
        if(count<1 || count>=16 || original.size()!=16+size_t(count)*sizeof(PauseRow))return false;
        PauseDescriptor candidate{};std::memcpy(&candidate,original.data(),original.size());
        int skill=-1;
        for(int i=0;i<count;++i) {
            const auto& row=candidate.rows[i];
            if(row.kind<0 || row.kind>3 || row.action>=OpenTraining)return false;
            // 003_free_battle_pause_PS4.dat: type 2 is a selectable framed
            // text row. PAU_003_US is Skill table, native action 5d.
            if(row.kind==2 && row.text==3 && row.action==0x5d && (row.flags&1)) {
                if(skill!=-1)return false;skill=i;
            }
        }
        if(skill<0)return false;
        int at=0;
        while(at<skill && !(candidate.rows[at].flags&1))++at;
        for(int i=count;i>at;--i)candidate.rows[i]=candidate.rows[i-1];
        candidate.rows[at]=PauseRow{};
        candidate.rows[at].text=TrainingText;candidate.rows[at].action=OpenTraining;
        candidate.count=count+1;root=candidate;inserted=at;
        options={};options.count=8;
        const int texts[]={OpenTools,HudText,OpenResources,OpenCpu,OpenQuickSelect,ResetPositions,DefaultsText,BackText};
        const int actions[]={OpenTools,OpenHud,OpenResources,OpenCpu,OpenQuickSelect,ResetPositions,ResetRules,BackToPause};
        for(int i=0;i<options.count;++i){options.rows[i].text=texts[i];options.rows[i].action=actions[i];}
        BuildCpu();
        tools={};tools.count=6;
        const int tool_texts[]={ClockText,VictoryText,NextSpeed,ToggleStates,ToggleHitboxes,ToolsBack};
        const int tool_actions[]={ToggleClock,ToggleVictory,NextSpeed,ToggleStates,ToggleHitboxes,ToolsBack};
        for(int i=0;i<tools.count;++i){tools.rows[i].text=tool_texts[i];tools.rows[i].action=tool_actions[i];}
        tools.rows[0].flags=finite_clock?1:0;
        resources={};resources.count=8;
        const std::array resource_actions{PlayerHealth,EnemyHealth,StaminaSelect,
            ResourceToggle+int(ResourceOption::TagCooldown),ResourceToggle+int(ResourceOption::SupportCooldown),
            ResourceToggle+int(ResourceOption::Burst),VoltageSelect,ResourceBack};
        for(int i=0;i<resources.count;++i){
            const int action=resource_actions[i];
            auto& row=resources.rows[i];
            row.text=row.action=action;
        }
        return true;
    }
    void BuildCpu(std::array<int,3> actors={0,1,2},std::array<DummyBehavior,3> behaviors={},unsigned controlled=0){
        cpu={};unsigned opponent=0;
        for(size_t slot=0;slot<3;++slot){
            cpu_names[slot]=slot==2?u"Ally":slot==0?u"CPU 1":u"CPU 2";
            if(actors[slot]<0)continue;
            if(slot<2)cpu_names[slot]=++opponent==1?u"CPU 1":u"CPU 2";
            cpu_labels[slot]=cpu_names[slot]+u": ";
            cpu_labels[slot]+=(controlled&(1u<<slot))?u"Player Controlled":DummyNames[size_t(behaviors[slot])];
            auto& row=cpu.rows[cpu.count++];row.text=row.action=ControlCpu2+int(slot);
        }
        for(int id:{OpenTape,CpuBack}){auto& row=cpu.rows[cpu.count++];row.text=row.action=id;}
    }
    void BuildQuickSelect(const QuickSelection& selection){
        quick_select={};quick_select.count=int(QuickSelection::ConfirmRow)+1;
        for(int i=0;i<quick_select.count;++i)
            quick_select.rows[i].text=quick_select.rows[i].action=QuickSelectFirst+i;
        for(size_t i=0;i<quick_labels.size();++i){
            quick_labels[i]=QuickSelection::RowNames[i];
            quick_labels[i]+=QuickSelection::Name(i,selection.selected[i]);
        }
    }
    void BuildHealth(const std::array<HealthSetting,2>& settings){
        health_labels[0]=u"Player Health: ";health_labels[1]=u"Enemy Health: ";
        for(size_t i=0;i<settings.size();++i)
            health_labels[i]+=HealthValues[static_cast<size_t>(settings[i].mode)];
    }
    void BuildTape(const DummyTape& recording,unsigned target=0,int available=1){
        tape={};tape.count=8;
        for(int i=0;i<7;++i)tape.rows[i].text=tape.rows[i].action=TapeRecord+i;
        tape.rows[6].text=tape.rows[6].action=TapeTarget;
        tape.rows[7].text=tape.rows[7].action=TapeBack;
        tape.rows[6].flags=available>1 && recording.Mode()==TapeMode::Idle;
        tape_target_label=u"Target: "+(target<3 && !cpu_names[target].empty()?cpu_names[target]:std::u16string(u"CPU 1"));
        tape.rows[0].flags=available>0 && recording.Mode()!=TapeMode::Recording;
        tape.rows[1].flags=recording.Mode()!=TapeMode::Idle;
        tape.rows[2].flags=available>0 && recording.Size()>0 && recording.Mode()!=TapeMode::Recording;
        tape.rows[4].flags=recording.Size()>0 && recording.Mode()!=TapeMode::Recording;
        tape.rows[5].flags=0;
        const auto ms=recording.Milliseconds();
        const auto seconds=std::to_string(ms/1000)+"."+std::to_string(ms/100%10)+" s";
        tape_duration=u"Slot 1: ";tape_duration.append(seconds.begin(),seconds.end());
    }
    void BuildMeters(const std::array<MeterSelection,4>& settings,ResourceSettings resources){
        meters={};meters.count=5;
        constexpr std::array names{u"Player Stamina: ",u"Enemy Stamina: ",u"Team 1 Voltage: ",u"Team 2 Voltage: "};
        for(size_t i=0;i<settings.size();++i){
            auto& row=meters.rows[i];
            row.text=row.action=MeterSelect+static_cast<int>(i);
            const auto option=i<2?ResourceOption::Stamina:i==2?ResourceOption::Voltage1:ResourceOption::Voltage2;
            const bool infinite=resources.Shows(option);
            row.flags=!infinite;
            meter_labels[i]=names[i];
            meter_labels[i]+=infinite?u"Infinite":MeterPresetNames[static_cast<size_t>(settings[i].preset)];
        }
        meters.rows[4].text=meters.rows[4].action=MeterBack;
    }
    int ToNative(int row)const {return row==inserted?-1:row-(row>inserted?1:0);}
    int ToAugmented(int row)const {return row<0?row:row+(row>=inserted?1:0);}
    void BuildHud(const HudSettings& settings,size_t page) {
        hud_page=page%HudPages;hud={};
        const char16_t* presets[]={u"All Hidden",u"All Visible",u"Training Essentials",u"Custom"};
        preset_label=std::u16string(u"Preset: ")+presets[static_cast<size_t>(settings.preset)];
        for(size_t i=0;i<HudPartCount;++i)
            hud_labels[i]=std::u16string(HudNames[i])+(settings.visible[i]?u": On":u": Off");
        auto add=[&](int id){auto& row=hud.rows[hud.count++];row.text=id;row.action=id;};
        add(HudPresetText);
        for(size_t i=hud_page*HudPageSize;i<std::min(HudPartCount,(hud_page+1)*HudPageSize);++i)add(HudToggleText+int(i));
        add(HudNextText);add(HudBackText);
    }
    const char16_t* HudTextFor(int id)const {
        switch(id){
        case HudText:return u"HUD Settings";
        case HudPresetText:return preset_label.c_str();
        case HudNextText:return hud_page==0?u"Next: Combat HUD":hud_page==1?u"Next: Other HUD":u"Next: Stocks and KO";
        case HudBackText:return u"Back";
        default:return id>=HudToggleText && id<=HudTextEnd?hud_labels[id-HudToggleText].c_str():nullptr;
        }
    }
    const char16_t* Text(int id,Rules rules,ResourceSettings settings={},DummyBehavior dummy=DummyBehavior::Stand,
                        TrainingTools tool_settings={},bool loop=false,unsigned controlled=0)const {
        if(id==StaminaSelect){
            stamina_label=u"Stamina: ";stamina_label+=StaminaNames[unsigned(settings.stamina)];
            return stamina_label.c_str();
        }
        if(id==VoltageSelect)return settings.Shows(ResourceOption::Voltage1)?u"Instant Voltage: Team 1":
            settings.Shows(ResourceOption::Voltage2)?u"Instant Voltage: Team 2":u"Instant Voltage: Off";
        if(id>=ControlCpu2 && id<=ControlCpu4)return cpu_labels[id-ControlCpu2].c_str();
        if(id==TapeTarget)return tape_target_label.c_str();
        if(id>=MeterSelect && id<MeterBack)return meter_labels[id-MeterSelect].c_str();
        if(id>=QuickSelectFirst && id<QuickSelectConfirm)return quick_labels[id-QuickSelectFirst].c_str();
        if(id>=ResourceToggle && id<ResourceBack){
            static constexpr const char16_t* labels[int(ResourceOption::Count)][2]={
                {u"Infinite Stamina: Off",u"Infinite Stamina: On"},
                {u"Instant Voltage - Team 1: Off",u"Instant Voltage - Team 1: On"},
                {u"Instant Voltage - Team 2: Off",u"Instant Voltage - Team 2: On"},
                {u"Infinite Victory Burst: Off",u"Infinite Victory Burst: On"},
                {u"Disable Support Cooldown: Off",u"Disable Support Cooldown: On"},
                {u"Disable Tag-Assist CD: Off",u"Disable Tag-Assist CD: On"},
            };
            const auto option=static_cast<ResourceOption>(id-ResourceToggle);
            return labels[id-ResourceToggle][settings.Shows(option)];
        }
        switch(id){
        case TrainingText:return u"Training Options";
        case ClockText:return rules.infinite_match_time?u"Match timer: Unlimited":u"Match timer: Original";
        case VictoryText:return rules.suppress_match_completion?u"Automatic victory: Prevent":u"Automatic victory: Allow";
        case DefaultsText:return u"Restore Training defaults";
        case BackText:return u"Back";
        case OpenResources:return u"Resource Settings";
        case ResourceBack:return u"Back";
        case OpenCpu:return u"CPU Settings";
        case OpenQuickSelect:return u"Quick Select";
        case QuickSelectConfirm:return u"Confirm";
        case ToggleCpu:return DummyLabels[static_cast<size_t>(dummy)];
        case CpuBack:return u"Back";
        case OpenTools:return u"Training Tools";
        case NextSpeed:return SpeedLabels[static_cast<size_t>(tool_settings.speed)];
        case ToggleStates:return tool_settings.action_states?u"Action State Display: On":u"Action State Display: Off";
        case ToggleHitboxes:return tool_settings.hitboxes?u"Hitbox Display: On":u"Hitbox Display: Off";
        case ToolsBack:return u"Back";
        case OpenTape:return u"Record / Playback";
        case TapeRecord:return (controlled&1)?u"Start Recording: Player 2":u"Start Recording: Player 1";
        case TapeStop:return u"Stop Recording / Playback";
        case TapePlay:return u"Play Recording";
        case TapeLoop:return loop?u"Playback Loop: On":u"Playback Loop: Off";
        case TapeClear:return u"Clear Recording";
        case TapeDuration:return tape_duration.c_str();
        case TapeBack:return u"Back";
        case PlayerHealth:return health_labels[0].c_str();
        case EnemyHealth:return health_labels[1].c_str();
        case ResetPositions:return u"Reset Positions";
        case OpenMeters:return u"Meter Presets";
        case MeterBack:return u"Back";
        default:return HudTextFor(id);
        }
    }
};
}
