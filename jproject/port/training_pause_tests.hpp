// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_runtime.hpp"

namespace TrainingPauseFixture {
inline std::array<uintptr_t,20> scene{};
inline std::array<uintptr_t,2> manager{};
inline int input=0; // 1 up, 2 down, 3 confirm, 4 cancel, 5 Options, 6 left, 7 right
inline std::array<int,18> pad{};
inline std::array<JStarsTraining::Live::NativeSelectSeat,6> quick_seats{};
inline std::array<int,8> quick_stage{};
inline int sounds=0;
inline JStarsTraining::PauseDescriptor root_descriptor{},confirmation{};
inline int root_id=3;
inline std::array<int,16> sprite{};
inline int __attribute__((sysv_abi)) Ready(void*){return 1;}
inline void* __attribute__((sysv_abi)) Device(void*,int){
    pad[0x44/4]=input==6?0x4004:input==7?0x8008:0;
    return pad.data();
}
inline void* __attribute__((sysv_abi)) QuickRoster(){return quick_seats.data();}
inline void* __attribute__((sysv_abi)) QuickStage(){return quick_stage.data();}
inline void* __attribute__((sysv_abi)) QuickSeat(void*,int slot){return quick_seats.at(slot).data();}
inline void* __attribute__((sysv_abi)) GetQuickStage(void*){return quick_stage.data();}
inline void __attribute__((sysv_abi)) SetQuickStage(void*,const int* fields){
    std::copy_n(fields,quick_stage.size(),quick_stage.begin());
}
inline void* __attribute__((sysv_abi)) Manager(){return manager.data();}
inline int __attribute__((sysv_abi)) Connected(void*,int){return 1;}
inline int __attribute__((sysv_abi)) Start(void*,int){return input==5;}
inline int __attribute__((sysv_abi)) Direction(void*,int mask){
    return (input==1 && mask==0x1001)||(input==2 && mask==0x2002)||(pad[0x44/4]&mask);
}
inline int __attribute__((sysv_abi)) Confirm(void*){return input==3;}
inline int __attribute__((sysv_abi)) Cancel(void*){return input==4;}
inline float __attribute__((sysv_abi)) Width(void*,const char16_t* text,int){return float(std::char_traits<char16_t>::length(text)*12);}
inline float __attribute__((sysv_abi)) Height(void*,const char16_t*,int){return 20.f;}
inline void __attribute__((sysv_abi)) Sound(void*,int,int,int){++sounds;}
inline void __attribute__((sysv_abi)) SelectOrdinaryMode(void*,int,int){}
inline void* __attribute__((sysv_abi)) Sprite(void*,int,int){sprite[0x38/4]=80;sprite[0x3c/4]=32;return sprite.data();}
inline const void* __attribute__((sysv_abi)) Descriptor(void*,int,int id){return id==root_id?&root_descriptor:&confirmation;}
template<class Boundary> void Bind(unsigned char* memory,Boundary boundary){
    boundary(0x2f4f80,JStarsGuest::Address(&Width));boundary(0x2f4f90,JStarsGuest::Address(&Height));
    boundary(0x2725f0,JStarsGuest::Address(&Manager));boundary(0x2ebbd0,JStarsGuest::Address(&Manager));
    boundary(0x273d20,JStarsGuest::Address(&Connected));boundary(0x273c50,JStarsGuest::Address(&Device));
    boundary(0x34fc90,JStarsGuest::Address(&Start));boundary(0x34fcf0,JStarsGuest::Address(&Direction));
    boundary(0x34fe40,JStarsGuest::Address(&Confirm));boundary(0x34fe50,JStarsGuest::Address(&Cancel));
    boundary(0x2ec9e0,JStarsGuest::Address(&Sound));
    boundary(0x2f69d0,JStarsGuest::Address(&Sprite));boundary(0x2f6a20,JStarsGuest::Address(&Descriptor));
    boundary(0x108610,JStarsGuest::Address(&QuickRoster));
    boundary(0x108460,JStarsGuest::Address(&QuickSeat));
    boundary(0x192900,JStarsGuest::Address(&QuickStage));
    boundary(0x1927c0,JStarsGuest::Address(&GetQuickStage));
    boundary(0x192770,JStarsGuest::Address(&SetQuickStage));
    uintptr_t value=reinterpret_cast<uintptr_t>(manager.data());std::memcpy(memory+0x7e6f40,&value,8);
    auto base=reinterpret_cast<uintptr_t>(memory);
    value=JStarsGuest::Address(&Ready);std::memcpy(memory+0x7b3860+0x10,&value,8);
    value=base+0x2f7f70;std::memcpy(memory+0x7b3860+0x58,&value,8);
    value=base+0x2f8090;std::memcpy(memory+0x7b3860+0x60,&value,8);
}
}
template<class Check> void TestNativePause(unsigned char* memory,size_t size,const JStarsMods::Json& source,
                                          std::vector<std::pair<int,int>>& queued_scenes,Check check){
    using namespace JStarsTraining;
    namespace live=JStarsTraining::Live;
    namespace fixture=TrainingPauseFixture;
    live::base=reinterpret_cast<uintptr_t>(memory);live::diagnostic_output=false;
    std::vector<JStarsMods::Patch> patches;
    auto add=[&](EntryHook& h,size_t rva,const char* bytes,uintptr_t callback){
        patches.push_back(h.Prepare(live::base,size,rva,JStarsMods::Hex(bytes),callback));
    };
    live::PreparePauseHooks(add);
    std::sort(patches.begin(),patches.end(),[](const auto& a,const auto& b){return a.rva<b.rva;});
    JStarsMods::Transaction transaction;transaction.Apply(live::base,size,{{live::base,size}},patches);
    auto layout=JStarsGuest::Cast<NativePauseLayout>(memory+0x2f6b60);
    auto input=JStarsGuest::Cast<NativePauseAction>(memory+0x2f7d80);
    auto index=JStarsGuest::Cast<NativePauseAction>(memory+0x2f8120);
    auto confirm=JStarsGuest::Cast<NativePauseAction>(memory+0x2f7f70);
    auto text=JStarsGuest::Cast<NativePauseText>(memory+0x3436d0);
    PauseDescriptor original{};original.count=6;
    const int ids[]={0,0,3,8,9,10},actions[]={-1,0x5e,0x5d,23,22,17};
    for(int i=0;i<6;++i){original.rows[i].text=ids[i];original.rows[i].action=actions[i];}
    original.rows[0].kind=0;original.rows[0].flags=0;original.rows[1].flags=5;
    if(source.contains("pause_descriptors")){
        auto raw=JStarsMods::Hex(source["pause_descriptors"][3]["bytes"]);
        JStarsMods::Require(raw.size()==16+6*sizeof(PauseRow),"verified pause asset size");
        std::memcpy(&original,raw.data(),raw.size());
    }
    fixture::root_descriptor=original;fixture::confirmation={};fixture::confirmation.count=3;
    fixture::confirmation.rows[0].kind=1;fixture::confirmation.rows[0].text=0;fixture::confirmation.rows[0].flags=0;
    fixture::confirmation.rows[1].text=1;fixture::confirmation.rows[1].action=98;
    fixture::confirmation.rows[2].text=2;fixture::confirmation.rows[2].action=0x5e;fixture::confirmation.rows[2].flags=5;
    const auto unchanged=original;
    alignas(32) std::array<std::byte,0x3e0> child{},foreign{};
    alignas(32) std::array<std::byte,0x68> clock{};
    alignas(32) std::array<std::byte,0x1000> text_table{};
    auto put=[](auto& array,size_t offset,const auto& value){std::memcpy(array.data()+offset,&value,sizeof(value));};
    for(int id=0;id<15;++id){int offset=0x300+id*32;put(text_table,id*48+16,offset);std::memcpy(text_table.data()+offset,u"Fixture",16);}
    auto setup=[&](){
        child.fill(std::byte{});clock.fill(std::byte{});fixture::scene={};fixture::manager={};
        put(child,0,live::base+0x7b3860);put(child,0x10,int{3});put(child,0x48,reinterpret_cast<uintptr_t>(text_table.data()));
        put(child,0x50,int{3});
        put(clock,0,live::base+0x7b99f0);put(clock,8,int{15});
        put(clock,0x30,int{60});put(clock,0x34,int{60}); // elapsed ticks must survive setting changes
        fixture::scene[0x80/8]=reinterpret_cast<uintptr_t>(clock.data());
        fixture::manager[1]=reinterpret_cast<uintptr_t>(fixture::scene.data());
        live::session.SelectFreeBattle(2);live::session.BeginLoad();live::token=live::session.AttachBattle(reinterpret_cast<uintptr_t>(clock.data()));
        live::original_clock_seconds=180;
    };
    setup();layout(child.data(),&original,1,-1);
    auto child_address=reinterpret_cast<uintptr_t>(child.data());
    auto row=[&](){return live::Read<int>(child_address+0x54);};
    auto press=[&](int button){fixture::input=button;int result=input(child.data());fixture::input=0;return result;};
    check(live::AtTrainingRoot(child_address) && live::pause_menus.root.count==7 && live::pause_menus.inserted==1,"Training Options is the first selectable pause row");
    check(std::memcmp(&original,&unchanged,sizeof(original))==0,"original pause descriptor never modified");
    check(row()==2 && live::Read<float>(child_address+0x3d8)>0,"original pause layout measures augmented menu and retains native default selection");
    check(live::session.phase()==Phase::Paused,"native pause installation admits paused Training token");
    check(std::u16string(text(text_table.data(),TrainingText))==u"Training Options","native text lookup returns stable UTF-16 label");
    check(std::u16string(text(text_table.data(),3))==u"Fixture","ordinary native string lookup remains original");
    check(press(2)==-1 && row()==3 && press(3)==0x5d && index(child.data())==2,"Skill Table action and native index unchanged");
    press(1);
    check(press(1)==-1 && row()==1 && press(3)==-1 && live::AtTrainingOptions(child_address),"actual native input and confirm open Training submenu");
    check(row()==0 && press(3)==-1 && live::AtTrainingTools(child_address),"Training Tools is the first Training Options row");
    auto elapsed=std::span(clock).subspan(0x30,0x18);std::array<std::byte,0x18> elapsed_copy{};std::copy(elapsed.begin(),elapsed.end(),elapsed_copy.begin());
    check(press(3)==-1 && !live::session.settings().infinite_match_time && live::Read<int>(live::token.owner+0x20)==180 && live::Read<int>(live::token.owner+0x2c)==0,"timer option restores captured budget through original initializer");
    check(std::equal(elapsed.begin(),elapsed.end(),elapsed_copy.begin()),"restoring original timer preserves elapsed time");
    check(press(3)==-1 && live::session.settings().infinite_match_time && live::Read<int>(live::token.owner+0x2c)==1,"timer option returns to native unlimited flag");
    press(2);check(row()==1 && press(3)==-1 && !live::session.settings().suppress_match_completion,"victory option changes real verdict policy");
    check(std::u16string(text(text_table.data(),VictoryText))==u"Automatic victory: Allow","option label reflects applied policy");
    check(press(4)==-1 && live::AtTrainingOptions(child_address) && row()==0,"Training Tools returns to its parent row");
    press(2);check(row()==1 && press(3)==-1 && live::AtHudSettings(child_address),"native confirm opens HUD Settings");
    check(std::u16string(text(text_table.data(),HudPresetText))==u"Preset: Training Essentials" &&
          live::hud_settings.Shows(HudPart::Subtitles),"new Training HUD defaults to Essentials with subtitles");
    const auto snapshot_folder=std::filesystem::temp_directory_path()/
        (L"jstars-native-pause-save-"+std::to_wstring(GetCurrentProcessId()));
    const bool training_was_enabled=std::exchange(live::enabled,true);
    live::ConfigureTrainingSave(snapshot_folder);
    check(live::training_save.Configured(),"native Training persistence worker is available");
    std::vector<DummyInput> recorded(1200);
    recorded.back()={0x10,{0.5f,0.f,0.f,0.f},2};
    check(live::dummy_tape.Restore(recorded,60,true),"native pause fixture starts with a full recorded tape");
    check(press(3)==-1 && live::hud_settings.preset==HudPreset::Hidden &&
          press(3)==-1 && live::hud_settings.preset==HudPreset::Visible,"HUD preset uses original native confirm path");
    live::training_save.Close();
    live::enabled=training_was_enabled;
    TrainingSave test_file{snapshot_folder/L"training-settings.json"};
    const auto reloaded=test_file.Load();
    check(reloaded && reloaded->hud.preset==HudPreset::Visible && reloaded->tape.Size()==recorded.size() &&
          reloaded->tape.Frames().back().buttons==recorded.back().buttons &&
          reloaded->tape.Frames().back().tag==recorded.back().tag &&
          reloaded->tape.Loop() && !reloaded->rules.suppress_match_completion,
          "Hidden to All Visible persists through native Training confirm with the full tape and rules intact");
    std::filesystem::remove(test_file.path);
    std::filesystem::remove(snapshot_folder);
    live::saved_training.reset();
    live::dummy_tape.Reset();
    press(2);check(press(3)==-1 && !live::hud_settings.Shows(HudPart::Stocks) && live::hud_settings.preset==HudPreset::Custom,"stock toggle independently changes HUD policy");
    check(!live::session.settings().suppress_match_completion,"HUD toggle leaves Automatic Victory unchanged");
    for(int i=0;i<6;++i)press(2);
    check(row()==7 && press(3)==-1 && live::pause_menus.hud_page==1 && row()==0,"native HUD next page stays within bounded descriptor");
    check(press(5)==-1 && live::AtTrainingOptions(child_address) && row()==1,"Options returns from HUD to Training Options");
    press(2);
    check(row()==2 && press(3)==-1 && live::AtTrainingResources(child_address),"native menu opens Resource Settings");
    check(press(3)==-1 && live::training_health[0].mode==HealthMode::Infinite &&
          std::u16string_view(text(text_table.data(),PlayerHealth))==u"Player Health: Infinite",
          "player health changes independently");
    check(press(3)==-1 && live::training_health[0].mode==HealthMode::Regenerate &&
          std::u16string_view(text(text_table.data(),PlayerHealth))==u"Player Health: Regenerate",
          "Regenerate replaces the old Full selection in the native resource menu");
    press(2);
    check(press(3)==-1 && live::training_health[1].pending,"enemy health selection queues a native update");
    press(2);
    check(press(3)==-1 && live::resource_settings.stamina==StaminaMode::Infinite &&
          std::u16string_view(text(text_table.data(),StaminaSelect))==u"Stamina: Infinite",
          "one consolidated Stamina setting uses the native menu text route");
    press(2);
    check(press(3)==-1 && live::resource_settings.Shows(ResourceOption::TagCooldown),"Tag cooldown override follows Stamina");
    press(2);check(press(3)==-1 && live::resource_settings.Shows(ResourceOption::SupportCooldown),"Support cooldown override follows Tag");
    press(2);check(press(3)==-1 && live::resource_settings.Shows(ResourceOption::Burst),"Infinite Victory Burst follows cooldowns");
    press(2);check(press(3)==-1 && live::resource_settings.Shows(ResourceOption::Voltage1),"single voltage selector enables Team 1");
    check(press(3)==-1 && live::resource_settings.Shows(ResourceOption::Voltage2) && !live::resource_settings.Shows(ResourceOption::Voltage1),"voltage selector changes Team 1 to Team 2");
    check(press(3)==-1 && !live::resource_settings.Shows(ResourceOption::Voltage2),"voltage selector returns to Off");
    press(2);
    check(press(3)==-1 && live::AtTrainingOptions(child_address) && row()==2,"native resource Back selects its parent entry");
    live::cpu_roster_token=live::token;live::controllable_cpu_ids={2,3,1};
    live::cpu_behaviors={};live::cpu_activity={};live::controlled_cpus=0;live::dummy_tape_slot=0;
    press(2);
    check(row()==3 && press(3)==-1 && live::AtTrainingCpu(child_address),
          "native menu opens CPU Settings");
    check(std::u16string_view(text(text_table.data(),ControlCpu2))==u"CPU 1: No Activity",
          "CPU Settings defaults to No Activity");
    check(press(3)==-1 && live::dummy_behavior==DummyBehavior::Cpu &&
          std::u16string_view(text(text_table.data(),ControlCpu2))==u"CPU 1: Active",
          "native confirm enables CPU activity and updates its label");
    live::controlled_cpus=1;
    check(press(3)==-1 && live::dummy_behavior==DummyBehavior::Stand && !live::controlled_cpus.load(),"cycling past Player Controlled returns that CPU to No Activity");
    press(3);press(3);
    check(live::dummy_behavior==DummyBehavior::Guard && live::cpu_behaviors[1]==DummyBehavior::Stand && live::cpu_behaviors[2]==DummyBehavior::Stand,"CPU activity is independent of opponent two and Ally");
    press(2);press(2);press(2);
    check(press(3)==-1 && live::AtTrainingTape(child_address) && !live::pause_menus.tape.rows[2].flags,
          "native recording menu disables playback while slot is empty");
    check(press(3)==-1 && live::dummy_tape.Mode()==TapeMode::Recording && row()==1,
          "record arms for the next battle update");
    check(press(3)==-1 && live::dummy_tape.Mode()==TapeMode::Idle && row()==0,
          "stop disarms recording and restores menu selection");
    check(press(4)==-1 && live::AtTrainingCpu(child_address) && row()==3,
          "recording menu Back returns to CPU Settings");
    live::cpu_behaviors={};live::BuildTrainingCpuMenu();press(1);press(1);press(1);
    for(unsigned slot=0;slot<3;++slot){
        check(press(6)==-1 && live::controlled_cpus.load()==(1u<<slot) &&
              std::u16string_view(text(text_table.data(),ControlCpu2+slot)).ends_with(u"Player Controlled"),
              "each CPU row can independently select controller two while releasing the previous owner");
        if(slot<2)press(2);
    }
    for(int slot=0;slot<3;++slot){
        while(row()>slot)press(1);while(row()<slot)press(2);
        if(live::controlled_cpus.load()&(1u<<slot))press(3);
        for(unsigned behavior=1;behavior<=DummyMenuOrder.size();++behavior){
            check(press(3)==-1,"native confirm cycles the selected CPU activity");
            check(behavior==DummyMenuOrder.size()?(live::controlled_cpus.load()&(1u<<slot))!=0:
                  live::cpu_behaviors[slot]==DummyMenuOrder[behavior],"all CPU rows expose every behavior and Player Controlled");
            const auto label=std::u16string_view(text(text_table.data(),ControlCpu2+slot));
            if(behavior==3)check(label.ends_with(u"Guard After First Hit"),"first-hit guard precedes Recovery");
            if(behavior==4)check(label.ends_with(u"Recovery") && live::cpu_behaviors[slot]==DummyBehavior::Recovery,
                                "Recovery follows Guard After First Hit for each CPU row");
            if(behavior==5)check(label.ends_with(u"Guard After Hit & Recover") && live::cpu_behaviors[slot]==DummyBehavior::GuardAfterHitRecover,
                                "combined guard and recovery follows Recovery for each CPU row");
            if(behavior==6)check(label.ends_with(u"Jump"),"Jump follows both recovery modes");
        }
        press(3);
    }
    press(2);press(3);press(2);press(2);
    check(live::AtTrainingTape(child_address) && row()==6 &&
          std::u16string_view(text(text_table.data(),TapeTarget))==u"Target: CPU 1","recording menu exposes a live CPU target selector");
    live::controlled_cpus=4;
    check(press(3)==-1 && live::dummy_tape_slot==1 &&
          std::u16string_view(text(text_table.data(),TapeTarget))==u"Target: CPU 2","recording target advances to the second opponent");
    check(press(3)==-1 && live::dummy_tape_slot==2 &&
          std::u16string_view(text(text_table.data(),TapeTarget))==u"Target: Ally" &&
          std::u16string_view(text(text_table.data(),TapeRecord))==u"Start Recording: Player 2","Ally can record from its assigned controller two route");
    press(1);press(1);press(3);
    check(live::dummy_tape.Mode()==TapeMode::Recording && !live::pause_menus.tape.rows[6].flags,"target cannot change while recording is running");
    press(3);press(4);live::controlled_cpus=0;live::dummy_tape_slot=0;
    check(press(4)==-1 && live::AtTrainingOptions(child_address) && row()==3,
          "CPU Settings cancel selects its parent entry");
    press(1);press(1);press(1);
    check(row()==0 && press(3)==-1 && live::AtTrainingTools(child_address),
          "native confirm opens Training Tools");
    press(2);press(2);
    for(size_t i=0;i<SpeedLabels.size();++i){
        check(std::u16string_view(text(text_table.data(),NextSpeed))==SpeedLabels[i],
              "speed menu shows current native tick policy");
        check(press(3)==-1,"speed selection stays inside Training Tools");
    }
    press(2);press(3);press(2);press(3);
    check(live::tool_settings.action_states && live::tool_settings.hitboxes,
          "the two visual tools toggle independently");
    check(press(5)==-1 && live::AtTrainingOptions(child_address) && row()==0,
          "Options returns from Training Tools to its parent");
    for(int i=0;i<4;++i)press(2);
    check(row()==4 && live::pause_menus.options.rows[4].action==OpenQuickSelect,
          "Quick Select follows CPU Settings");
    press(2);
    check(press(3)==-1 && live::AtTrainingRoot(child_address) && live::menu_reset_requested,
          "Reset Positions schedules a position reset after native resume");
    press(3);
    for(int i=0;i<6;++i)press(2);
    check(row()==6 && press(3)==-1,"Restore Training Defaults directly follows Reset Positions");
    check(live::resource_settings.mask==0 && live::session.settings().suppress_match_completion &&
          live::hud_settings.preset==HudPreset::Essentials && live::dummy_behavior==DummyBehavior::Stand &&
          !live::tool_settings.action_states && !live::tool_settings.hitboxes &&
          live::tool_settings.speed==TrainingSpeed::Normal,
          "restore defaults resets resource, Training, HUD, CPU and tool policies");
    check(press(4)==-1 && live::AtTrainingRoot(child_address) && row()==1,"Circle returns to native pause without closing game menu");
    press(2);press(2);press(2);check(row()==4 && index(child.data())==3 && press(3)==-1 && live::Read<int>(child_address+0x3c0)==1,"Restart opens original nested confirmation instead of leaking custom action");
    put(child,0x10,int{3});check(press(4)==-1 && live::AtTrainingRoot(child_address) && row()==4,"native confirmation cancellation restores augmented root selection");
    put(child,0x10,int{3});layout(child.data(),&original,1,3);check(row()==4,"native parent reopen maps original selected index back to augmented root");
    press(1);press(1);press(1);press(3);check(press(5)==-1 && live::AtTrainingRoot(child_address),"Options button in Training submenu returns to parent");
    check(press(5)==0x5e && live::session.phase()==Phase::Battle,"Options button at pause root retains native resume action");
    layout(child.data(),&original,1,-1);press(1);press(3);
    live::session.Leave();auto clock_before=clock;
    check(confirm(child.data())==-1 && clock==clock_before,"stale token never dispatches private action or changes a clock");
    setup();live::original_clock_seconds=0;layout(child.data(),&original,1,2);press(1);press(1);press(3);press(3);
    check(row()==1 && !(live::pause_menus.tools.rows[0].flags&1),"unproven original timer is disabled rather than invented");
    press(1);check(row()==5,"native navigation skips disabled timer row and wraps");
    press(3);check(live::AtTrainingOptions(child_address),"Training Tools Back restores its parent");
    foreign=child;put(foreign,0,live::base+0x7b3868);layout(foreign.data(),&original,1,0);
    check(live::Read<uintptr_t>(reinterpret_cast<uintptr_t>(foreign.data())+0x38)==JStarsGuest::Address(&original),"foreign menu vtable is never augmented");
    live::session.Leave();layout(child.data(),&original,1,0);
    check(live::Read<uintptr_t>(child_address+0x38)==JStarsGuest::Address(&original),"normal battle retains original pause descriptor");
    setup();layout(child.data(),&original,1,3);
    live::resource_settings.Toggle(ResourceOption::Burst);
    const auto prior=live::token;
    check(press(3)==-1 && live::Read<int>(child_address+0x3c0)==1,"Restart enters native confirmation");
    put(child,0x10,int{3}); // Native submenu opening animation has settled.
    put(child,0xac,int{1}); // selected row at native nesting level one
    check(press(3)==98 && live::session.phase()==Phase::Loading &&
          !live::session.Owns(prior) && live::resource_settings.Shows(ResourceOption::Burst),
          "confirmed Restart invalidates the old token and retains resource preferences");
    check(live::pause_token==BattleToken{} && live::original_clock_seconds==0,
          "Restart clears pause and clock state before the new match");
    check(!live::AttachRestartClock(prior.owner+8),"in-place Restart rejects a different clock");
    check(live::AttachRestartClock(prior.owner) && !live::restart_pending,
          "in-place Restart reacquires the still-owned native clock without a constructor");
    check(live::session.FreezeMatchClock(live::token) && !live::session.Owns(prior),
          "restarted Training owns a fresh generation even when the clock address is reused");
    put(child,0x3c0,int{0}); // The new battle creates a root pause menu.
    layout(child.data(),&original,1,0);
    check(live::AtTrainingRoot(child_address) && live::pause_token==live::token,
          "restarted Training admits the new pause menu");
    if(source.contains("pause_descriptors")){
        const auto raw=JStarsMods::Hex(source["pause_descriptors"][22]["bytes"]);
        JStarsMods::Require(raw.size()==16+3*sizeof(PauseRow),"verified reselection descriptor size");
        std::memcpy(&fixture::confirmation,raw.data(),raw.size());
    }else fixture::confirmation.rows[1].action=91;
    auto open_reselect=[&](){
        layout(child.data(),&original,1,4);
        check(press(3)==-1 && live::Read<int>(child_address+0x3c0)==1 &&
              live::Read<int>(child_address+0xa8)==22,"native Reselect opens descriptor 22");
        put(child,0x10,int{3});
        put(child,0xac,int{1});
    };
    setup();open_reselect();
    const auto before_reselect=live::token;
    check(live::session.SetRules(before_reselect,{false,true}),"reselection fixture sets custom rules");
    live::hud_settings.NextPreset();
    const auto hud_preset=live::hud_settings.preset;
    check(press(3)==91 && live::session.phase()==Phase::Selecting && live::token==BattleToken{} &&
          !live::session.Owns(before_reselect) && live::resource_settings.Shows(ResourceOption::Burst) &&
          live::hud_settings.preset==hud_preset,"native Reselect retains Training settings and releases old ownership");
    check(live::session.BeginLoad(),"reselected Training can start loading");
    live::token=live::session.AttachBattle(before_reselect.owner);
    check(live::session.Owns(live::token) && !live::session.Owns(before_reselect) &&
          !live::session.FreezeMatchClock(live::token) && live::session.SuppressMatchCompletion(live::token),
          "reselected match attaches a new generation and retains its rules");
    for(const int mode:{FreeBattleMainIndex,1}){
        setup();
        std::array<std::byte,0x190> selection{};
        put(selection,FreeBattleSelectorOffset,NativeSelector{3,1,3,0,2});
        check(DispatchMenu(live::session,selection,mode,0,&fixture::SelectOrdinaryMode),
              "ordinary Free Battle or Victory Road dispatch clears the Training session");
        live::token={};
        open_reselect();
        check(press(3)==91 && live::session.phase()==Phase::Inactive &&
              !live::session.BeginLoad(),"ordinary character reselection cannot activate Training");
    }
    live::resource_settings={};
    PauseMenus model;auto bytes=std::span(reinterpret_cast<const std::byte*>(&original),16+original.count*sizeof(PauseRow));
    check(!model.Build(bytes.first(8),true) && !model.Build(bytes.first(bytes.size()-1),true),"short descriptors rejected");
    auto bad=original;bad.rows[2].text=4;
    check(!model.Build(std::span(reinterpret_cast<const std::byte*>(&bad),bytes.size()),true),"unrecognized Skill Table descriptor rejected");
    check(model.Build(bytes,true) && model.ToNative(1)==-1 && model.ToNative(5)==4,"private row has no fabricated native index");
    setup();
    const auto progress=live::Function<live::QuickNativeGet>(0xde310)();
    const auto config=live::Function<live::QuickNativeGet>(0x17220)();
    std::memset(reinterpret_cast<void*>(progress),0,0x1c);
    auto write=[&](uintptr_t address,const auto& value){
        std::memcpy(reinterpret_cast<void*>(address),&value,sizeof(value));
    };
    write(config+0xc,int{1});
    write(config+0x34,std::array{0,2,4,-1});
    write(config+0x4c,std::array{1,3,5,-1});
    fixture::quick_stage[3]=1;
    const std::array<int,6> fighters{7,9,4,17,200,202};
    for(size_t slot=0;slot<fighters.size();++slot){
        write(config+0x60+slot*0x94,int16_t(fighters[slot]));
        fixture::quick_seats[slot]={0,1,0,int(slot==2 || slot==3 || slot==5),2,2,0,12,1,1,2};
    }
    layout(child.data(),&original,1,0);
    put(child,0x54,live::pause_menus.inserted);press(3);
    for(int i=0;i<4;++i)press(2);
    check(press(3)==-1 && live::AtTrainingQuickSelect(child_address) &&
          std::u16string_view(text(text_table.data(),QuickSelectFirst))==u"Red Team Slot 1: Goku" &&
          std::u16string_view(text(text_table.data(),QuickSelectFirst+2))==u"Red Team Slot 3: Neuro",
          "Quick Select displays the resolved fighters and assists from the native match");
    check(press(6)==-1 && live::quick_select_draft.selection.selected[0]==6 &&
          press(7)==-1 && live::quick_select_draft.selection.selected[0]==7,
          "left and right cycle the highlighted choice through native pause input");
    press(7);
    for(int i=0;i<6;++i)press(2);
    check(press(7)==-1 && std::u16string_view(text(text_table.data(),QuickSelectFirst+6))==u"Stage: Alabasta",
          "stage entry cycles between native map IDs");
    press(2);
    const auto before_quick_select=live::token;
    check(press(3)==91 && live::quick_select_pending && !live::session.Owns(before_quick_select) &&
          live::session.phase()==Phase::Selecting && fixture::quick_stage[3]==1,
          "Confirm requests a native teardown without mutating the live arena");
    std::array<std::byte,0x2e8> selection_scene{};
    std::array<std::byte,0x168> route_queue{};
    put(selection_scene,0,live::base+0x7be340);
    put(selection_scene,0x20,reinterpret_cast<uintptr_t>(route_queue.data()));
    put(selection_scene,0x70,1);
    put(route_queue,0x140,30);
    const auto selection_address=reinterpret_cast<uintptr_t>(selection_scene.data());
    check(!live::ApplyQuickSelection(selection_address) && fixture::quick_stage[3]==1 &&
          fixture::quick_seats[0][1]==1,"a full native queue cannot commit part of a Quick Select");
    put(route_queue,0x140,0);
    queued_scenes.clear();
    check(live::ApplyQuickSelection(selection_address) && !live::quick_select_pending &&
          live::Read<int>(selection_address+0x70)==0 && live::Read<unsigned char>(selection_address+0x37)==0x40 &&
          fixture::quick_stage[3]==2 && fixture::quick_seats[0][2]==8 && fixture::quick_seats[0][7]==-1 &&
          fixture::quick_seats[4][2]==200,"handoff commits the stage and roster before closing character selection");
    check(queued_scenes==std::vector<std::pair<int,int>>{{14,2},{18,1},{19,1}},
          "Quick Select schedules the native battle loader without the stage selection screen");
    auto cycle=QuickSelection{};
    for(const auto slot:{0,1,3,4}){
        cycle.selected[slot]=41;
        cycle.Cycle(slot,1);
        check(cycle.selected[slot]<200,"fighter slots skip assist-only characters");
    }
    cycle.selected[5]=41;
    cycle.Cycle(5,1);
    check(cycle.selected[5]==200,"assist slots accept assist-only characters");
    if(source.contains("pause_descriptors")){
        auto saved=std::move(live::saved_training);
        const auto old_training_enabled=live::enabled;
        live::enabled=false;
        for(const auto id:{BattleReplayPause,GalleryReplayPause}){
            PauseDescriptor replay{};
            const auto asset=JStarsMods::Hex(source["pause_descriptors"][id]["bytes"]);
            JStarsMods::Require(asset.size()==16+ReplayHudRow*sizeof(PauseRow),"verified stock replay pause descriptor size");
            std::memcpy(&replay,asset.data(),asset.size());
            fixture::root_id=id;fixture::root_descriptor=replay;
            setup();live::session.Leave();live::token={};live::pause_child=live::pause_text_table=0;
            live::gallery_camera_scene=true;
            live::gallery_camera_clock=reinterpret_cast<uintptr_t>(clock.data());
            put(child,0x50,id);
            TrainingPreferences preference;
            preference.rules.infinite_match_time=false;
            preference.resources.Toggle(ResourceOption::Burst);
            preference.hud.Apply(HudPreset::Visible);
            live::saved_training=preference;
            layout(child.data(),&replay,1,-1);
            check(live::AtReplayPauseRoot(child_address) && row()==1 && index(child.data())==1,
                  "stock Replay opens with HUD Settings appended and the native default selection retained");
            check(std::memcmp(asset.data(),&replay,asset.size())==0 &&
                  std::memcmp(replay.rows.data(),live::replay_pause_root.rows.data(),ReplayHudRow*sizeof(PauseRow))==0,
                  "stock Replay descriptor and action rows remain intact");
            press(1);
            check(row()==ReplayHudRow && index(child.data())==-1 && press(3)==-1 && live::AtHudSettings(child_address),
                  "native Replay navigation opens the shared HUD submenu without a private action escaping");
            check(std::u16string_view(text(text_table.data(),HudPresetText))==u"Preset: All Visible",
                  "Replay starts with the saved Training HUD preset");
            check(press(3)==-1 && live::ReplayHudSettings().preset==HudPreset::Essentials,
                  "Replay selects presets through the native confirm route");
            const auto native_clock=clock;
            size_t parts=0;
            for(size_t page=0;page<PauseMenus::HudPages;++page){
                for(const auto part:live::pause_menus.hud.rows){
                    if(part.action<HudToggleText || part.action>HudTextEnd)continue;
                    const auto which=part.action-HudToggleText;
                    const bool before=live::ReplayHudSettings().visible[which];
                    press(2);
                    check(press(3)==-1 && live::ReplayHudSettings().visible[which]!=before,
                          "Replay changes each shared Training HUD part independently");
                    ++parts;
                }
                press(2);
                check(live::pause_menus.hud.rows[row()].action==HudNextText && press(3)==-1 && row()==0,
                      "Replay pages through the whole shared HUD submenu");
            }
            check(parts==HudPartCount,"Replay exposes every Training HUD toggle including subtitles");
            preference.hud=live::ReplayHudSettings();
            check(live::saved_training->Encode()==preference.Encode() && clock==native_clock && live::session.phase()==Phase::Inactive,
                  "Replay edits preserve saved Training gameplay preferences, native clock, and inactive Training state");
            check(press(4)==-1 && live::AtReplayPauseRoot(child_address) && row()==ReplayHudRow,
                  "Replay HUD Circle returns to HUD Settings row");
            check(press(3)==-1 && press(5)==-1 && live::AtReplayPauseRoot(child_address) && row()==ReplayHudRow,
                  "Replay HUD Options returns to HUD Settings row");
            check(press(5)==0x5e,"Replay root keeps native Options resume action");
            layout(child.data(),&replay,1,2);
            check(press(3)==-1 && live::Read<int>(child_address+0x3c0)==1 &&
                  live::Read<int>(child_address+0xa8)==25,"Replay keeps the native replay confirmation descriptor");
            put(child,0x10,int{3}); // Native menu transition has settled.
            check(press(4)==-1 && live::AtReplayPauseRoot(child_address) && row()==2,
                  "Native confirmation cancellation restores the augmented Replay root and original row index");
            put(child,0x10,int{3});
            put(child,0x54,ReplayHudRow);press(3);
            live::gallery_camera_clock=0;
            check(press(3)==-1 && live::ReplayHudSettings().preset==HudPreset::Custom,
                  "Expired Replay clock rejects HUD actions without forwarding them to native dispatch");
            layout(child.data(),&replay,1,-1);
            check(!live::AtReplayPauseRoot(child_address),"Unowned Replay clock leaves the stock pause descriptor untouched");
        }
        live::gallery_camera_scene=false;live::gallery_camera_clock=0;
        live::replay_pause_child=live::replay_pause_clock=live::replay_pause_text_table=0;
        live::enabled=old_training_enabled;
        live::saved_training=std::move(saved);
        fixture::root_id=3;
    }
    transaction.Rollback();live::session.Leave();live::token={};live::pause_child=live::pause_text_table=0;live::base=0;live::diagnostic_output=true;
}
