// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_runtime.hpp"
#include "local_dual_hud.hpp"
#include "replus_frieza_charge.hpp"
#include "replus_effort_input.hpp"
#include "replus_limit_burst.hpp"

namespace TrainingPolishFixture {
struct Actor {std::array<unsigned char,0x180> fighter{};std::array<unsigned char,0x140> voice{};std::array<unsigned char,0x30> owner{},bank{};std::array<unsigned char,0x80> stream{};std::array<unsigned char,0x740> sound{};bool audible=false;};
inline std::array<Actor,16> actors;
inline std::array<unsigned char,0xa0> entities;
inline int cue=-1,priority=-1,outgoing=-1;
inline int stopped=0,released=0;
inline int sample_grunts=0;
// Authored Goku action-voice row 16 (sample IDs 30..31, not stream cues).
inline std::array<int16_t,2> action_voice{30,31};
inline uintptr_t __attribute__((sysv_abi)) VoiceBySeat(int seat){return unsigned(seat)<actors.size()?uintptr_t(actors[seat].voice.data()):0;}
inline int __attribute__((sysv_abi)) EntityId(const void* p){
    const auto owner=JStarsTraining::Live::TagNativeField<uintptr_t>(uintptr_t(p)+0x10);
    return JStarsTraining::Live::TagNativeField<int>(owner+8);
}
inline int __attribute__((sysv_abi)) Zero(const void*,int=0){return 0;}
inline const void* __attribute__((sysv_abi)) ActionVoiceRow(int,int){return action_voice.data();}
inline int __attribute__((sysv_abi)) SampleVoice(void*,int,int,int){++sample_grunts;return -1;}
inline void __attribute__((sysv_abi)) TrackVoice(void*,int,int,int,float){}
inline uint8_t voice_flags=2;
inline const void* voice_flags_pointer=&voice_flags;
inline std::array<uintptr_t,20> stream_vtable{};
inline std::array<uintptr_t,3> audio_manager{};
inline uintptr_t __attribute__((sysv_abi)) Context(){return 1;}
inline uintptr_t __attribute__((sysv_abi)) Pool(uintptr_t){return 1;}
inline uintptr_t __attribute__((sysv_abi)) AudioManager(){return uintptr_t(audio_manager.data());}
inline void __attribute__((sysv_abi)) UpdateEffects(void*){}
inline void __attribute__((sysv_abi)) Stop(void* stream){
    for(auto& actor:actors)if(stream==actor.stream.data()){actor.audible=false;++stopped;return;}
    std::terminate();
}
inline void __attribute__((sysv_abi)) Release(uintptr_t,void* stream){
    for(auto& actor:actors)if(stream==actor.stream.data()){actor.audible=false;++released;return;}
    std::terminate();
}
inline uintptr_t __attribute__((sysv_abi)) Component(uintptr_t,int id,int type){return unsigned(id)<actors.size() && type==6?uintptr_t(actors[id].fighter.data()):0;}
inline int __attribute__((sysv_abi)) Character(int id){return id;}
inline void __attribute__((sysv_abi)) Play(uintptr_t object,const void* row,int part,int selected,int,int level){
    outgoing=-1;for(unsigned i=0;i<actors.size();++i)if(object==uintptr_t(actors[i].voice.data()))outgoing=int(i);
    if(outgoing<0 || part || JStarsTraining::Live::TagNativeField<int16_t>(uintptr_t(row)+30)!=selected)std::terminate();
    cue=selected;priority=level;
    auto& actor=actors[outgoing];actor.audible=true;
    const uintptr_t voice=object,stream=uintptr_t(actor.stream.data());
    std::memcpy(actor.stream.data()+0x48,&voice,8);std::memcpy(actor.voice.data()+0x120,&stream,8);
}
}
template<class Check,class Boundary> void TestTrainingPolish(unsigned char* memory,size_t size,Boundary boundary,Check check,std::span<const unsigned char> ko_code){
    using namespace JStarsTraining;
    namespace live=JStarsTraining::Live;
    const bool diagnostics=std::exchange(live::diagnostic_output,false);
    for(unsigned hz:{30u,60u}){
        StaminaRecovery regen;
        for(unsigned i=0;i<3*hz;++i)check(regen.Apply(StaminaMode::Regenerate,0,200000,false,hz)==0,"regen waits more than 3 simulation seconds");
        int current=0;
        for(unsigned i=0;i<hz;++i)current=regen.Apply(StaminaMode::Regenerate,current,200000,false,hz);
        check(current==200000,"regen reaches full over 1 simulation second at either rate");
        regen.Apply(StaminaMode::Regenerate,current,200000,true,hz);
        check(regen.Apply(StaminaMode::Regenerate,0,200000,false,hz)==0,"another attack restarts recovery delay");
        for(auto mode:{StaminaMode::Quarter,StaminaMode::Half,StaminaMode::ThreeQuarter}){
            regen={};current=0;
            for(unsigned i=0;i<5*hz;++i)current=regen.Apply(mode,current,200000,false,hz);
            check(current==(mode==StaminaMode::Quarter?50000:mode==StaminaMode::Half?100000:150000),"percentage recovery stops at its cap at 30 and 60 Hz");
        }
        DummyDrill drill;
        check(drill.Advance(true,hz),"drill sends one initial input");
        for(unsigned i=0;i<4*hz;++i)check(!drill.Advance(false,hz),"long move emits no second input while animating");
        check(!drill.Advance(true,hz),"recovery end starts the buffer");
        for(unsigned i=1;i<2*hz;++i)check(!drill.Advance(true,hz),"2 second buffer emits no held attack or extra press");
        check(drill.Advance(true,hz),"next single input occurs exactly 2 seconds after neutral");
        DummyDrill burst;
        check(!burst.Advance(true,hz,false)&&burst.Advance(false,hz,true),"stamina burst can wait for eligible hitstun");
    }
    ResourceSettings resources;
    JStarsEffortCounter::CounterInput chord;
    for(unsigned phase=4;phase;--phase){
        const auto input=EffortDrillCommand(phase);
        check(chord.Sample(4-phase,input.axes[1]>.45f,(input.buttons&0x10)!=0,60)==(phase==1),"CPU drill primes input and arms only the complete Up, Up + Square chord");
    }
    check(chord.Ready(3,60),"first Effort drill is armed without requiring a second repetition");
    for(unsigned i=1;i<=StaminaNames.size();++i){resources.NextStamina();check(unsigned(resources.stamina)==i%StaminaNames.size(),"Stamina cycle preserves requested order");}
    for(auto [behavior,mask]:std::array{std::pair{DummyBehavior::Weak,0x2010u},std::pair{DummyBehavior::Strong,0x8020u},std::pair{DummyBehavior::Area,0x6110u},std::pair{DummyBehavior::StaminaBurst,0x180u}}){
        check(DummyCommand(behavior,false,true).buttons==mask && DummyCommand(behavior,false,false).buttons==0,"drill uses one correct command pulse");
    }
    DummyTape tape;tape.Record(60);tape.TakePlayerInput({0x10});tape.TakeTag(2);tape.BeginTick();
    check(tape.Play(),"tag recording is playable");tape.BeginTick();
    check(tape.ForDummy()->tag==2 && tape.ForDummy()->buttons==0x10,"recording carries attack and tag on the same tick");
    TrainingPreferences original;
    original.rules={false,false};original.resources.stamina=StaminaMode::Half;
    original.resources.Toggle(ResourceOption::TagCooldown);original.hud.Toggle(2);
    original.tools={TrainingSpeed::Half,true,true};original.behavior=DummyBehavior::EffortCounter;
    original.controlled=5;original.health[0].mode=HealthMode::Infinite;original.health[1].mode=HealthMode::Quarter;
    original.secondary_behaviors={DummyBehavior::Guard,DummyBehavior::Jump};original.record_target=2;
    original.tape=tape;original.tape.ToggleLoop();
    auto loaded=TrainingPreferences::Decode(original.Encode());
    check(loaded.Encode()==original.Encode() && loaded.tape.Mode()==TapeMode::Idle,"all durable training settings and input tape survive a fresh decode without resuming playback");
    constexpr std::array saved_cpu_ids{DummyBehavior::Stand,DummyBehavior::Cpu,DummyBehavior::Guard,
        DummyBehavior::GuardAfterHit,DummyBehavior::Jump,DummyBehavior::Weak,DummyBehavior::Strong,
        DummyBehavior::Area,DummyBehavior::EffortCounter,DummyBehavior::StaminaBurst};
    for(unsigned id=0;id<saved_cpu_ids.size();++id){
        auto data=original.Encode();data["cpu"]=id;data["cpu_activities"]={id,id,id};
        const auto restored=TrainingPreferences::Decode(data);
        check(restored.behavior==saved_cpu_ids[id] && restored.secondary_behaviors==std::array{saved_cpu_ids[id],saved_cpu_ids[id]} &&
              restored.Encode()==data,"existing numeric CPU IDs retain their intended behavior in every saved CPU slot");
    }
    auto recovery=original;
    recovery.behavior=DummyBehavior::Recovery;
    recovery.secondary_behaviors={DummyBehavior::GuardAfterHitRecover,DummyBehavior::Recovery};
    const auto recovery_data=recovery.Encode();
    const auto restored_recovery=TrainingPreferences::Decode(recovery_data);
    check(recovery_data["cpu"]==10 && recovery_data["cpu_activities"]==JStarsMods::Json::array({10,11,10}) &&
          restored_recovery.behavior==recovery.behavior && restored_recovery.secondary_behaviors==recovery.secondary_behaviors &&
          restored_recovery.Encode()==recovery_data,"both new recovery modes persist without renumbering older saves");
    check(DummyCommand(DummyBehavior::Recovery,true,false).buttons==0 &&
          DummyCommand(DummyBehavior::GuardAfterHitRecover,false,false).buttons==0 &&
          DummyCommand(DummyBehavior::GuardAfterHitRecover,true,false).buttons==0x100,
          "combined recovery mode uses first-hit guard while Recovery alone does not guard");
    auto old_health=original.Encode();old_health["health"]={2,3};
    const auto recovered_health=TrainingPreferences::Decode(old_health);
    check(recovered_health.health[0].mode==HealthMode::Regenerate &&
          recovered_health.health[1].mode==HealthMode::Half && recovered_health.Encode()==old_health,
          "existing saved Full and percentage indices retain their intended recovery settings");
    for(unsigned mask=0;mask<4;++mask){
        auto roles=original;roles.tag_partners={bool(mask&1),bool(mask&2)};
        check(TrainingPreferences::Decode(roles.Encode()).tag_partners==roles.tag_partners,"all independent team Tag choices survive a save roundtrip");
    }
    auto legacy=original.Encode();legacy.erase("tag_partners");
    check(TrainingPreferences::Decode(legacy).tag_partners==std::array<bool,2>{true,true},"legacy training saves retain the original two Tag teams by default");
    for(const auto invalid:{JStarsMods::Json::array({true}),JStarsMods::Json::array({true,false,true}),JStarsMods::Json::array({1,0})}){
        auto data=original.Encode();data["tag_partners"]=invalid;bool rejected_roles=false;
        try{TrainingPreferences::Decode(data);}catch(...){rejected_roles=true;}
        check(rejected_roles,"invalid class-save layouts cannot partially apply team choices");
    }
    bool rejected=false;auto corrupt=original.Encode();corrupt["resources"][1]=999;
    try{TrainingPreferences::Decode(corrupt);}catch(...){rejected=true;}
    check(rejected,"malformed settings cannot install an invalid stamina mode");
    const auto folder=std::filesystem::temp_directory_path()/
        (L"jstars-training-save-fixture-"+std::to_wstring(GetCurrentProcessId()));
    TrainingSave save{folder/L"training-settings.json"};
    check(save.Store(original),"settings commit atomically to a companion save");
    TrainingSave new_process{save.path};auto reloaded=new_process.Load();
    check(reloaded && reloaded->Encode()==original.Encode(),"settings reopen from disk in a separate save instance");
    check(reloaded && reloaded->secondary_behaviors==original.secondary_behaviors && reloaded->record_target==2,"each CPU behavior and selected recording target survives reopening");
    auto legacy_activities=original.Encode();legacy_activities.erase("cpu_activities");legacy_activities.erase("cpu_record_target");legacy_activities["controlled"]=2;
    const auto migrated=TrainingPreferences::Decode(legacy_activities);
    check(migrated.controlled==4 && migrated.behavior==original.behavior && migrated.secondary_behaviors==std::array<DummyBehavior,2>{} && migrated.record_target==0,"legacy ally controller bit migrates while extra CPU behavior defaults to No Activity");
    for(const auto& invalid:JStarsMods::Json::array({JStarsMods::Json::array({0}),JStarsMods::Json::array({0,0,0,0}),JStarsMods::Json::array({0,12,0}),JStarsMods::Json::array({0,-1,0}),JStarsMods::Json::array({0,"guard",0})})){
        auto data=original.Encode();data["cpu_activities"]=invalid;bool rejected=false;
        try{TrainingPreferences::Decode(data);}catch(...){rejected=true;}
        check(rejected,"malformed independent CPU activities are rejected");
    }
    for(const auto& invalid:JStarsMods::Json::array({-1,3,0.5,"Ally"})){
        auto data=original.Encode();data["cpu_record_target"]=invalid;bool rejected=false;
        try{TrainingPreferences::Decode(data);}catch(...){rejected=true;}
        check(rejected,"malformed CPU recording target is rejected");
    }
    live::ConfigureTrainingSave(folder);
    const bool role_save_enabled=std::exchange(live::enabled,true);
    live::training_tag_partners={false,true};
    live::SaveTrainingRoleChoices();
    live::training_save.Close();
    auto expected=original;expected.tag_partners={false,true};
    const auto role_saved=new_process.Load();
    check(role_saved && role_saved->Encode()==expected.Encode(),"selection-only role save preserves resources, HUD and recorded commands");
    live::training_tag_partners={true,true};live::ConfigureTrainingSave(folder);
    check(live::training_tag_partners==std::array<bool,2>{false,true},"a new runtime loads the persisted independent team classes");
    live::training_save.Close();

    std::vector<DummyInput> full_tape(1200);
    for(size_t frame=0;frame<full_tape.size();++frame){
        full_tape[frame]={uint32_t(frame),{float(frame%8)/8.f,0.f,0.f,0.f},-1};
    }
    check(expected.tape.Restore(full_tape,60,true),"fixture stores a maximum-length recorded input tape");
    check(save.Store(expected),"fixture writes the full recorded input tape before opening HUD Settings");
    live::ConfigureTrainingSave(folder);

    auto hud=expected.hud;
    hud.Apply(HudPreset::Hidden);
    live::SaveReplayHudSettings(hud);
    live::training_save.Close();
    expected.hud=hud;
    const auto hidden=new_process.Load();
    check(hidden && hidden->Encode()==expected.Encode(),"Hidden HUD persists without changing the 1,200-frame recording or any other preference");

    live::ConfigureTrainingSave(folder);
    for(const auto preset:{HudPreset::Visible,HudPreset::Essentials,HudPreset::Hidden,HudPreset::Visible}){
        hud.Apply(preset);
        live::SaveReplayHudSettings(hud);
        check(live::ReplayHudSettings().preset==preset,"a queued write immediately updates the HUD used in gameplay");
    }
    live::training_save.Close();
    expected.hud=hud;
    const auto visible=new_process.Load();
    check(visible && visible->Encode()==expected.Encode(),"the final All Visible preset survives rapid changes and shutdown with the full recording intact");

    HANDLE reader=CreateFileW(save.path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    check(reader!=INVALID_HANDLE_VALUE,"fixture can hold the old save open without delete sharing");
    auto rejected_write=expected;
    rejected_write.hud.Apply(HudPreset::Hidden);
    const bool replaced_while_open=new_process.Store(rejected_write);
    CloseHandle(reader);
    const auto after_failure=new_process.Load();
    check(!replaced_while_open && after_failure && after_failure->Encode()==expected.Encode(),
        "atomic replacement failure preserves the complete previously committed save");

    live::saved_training.reset();live::training_tag_partners={true,true};live::enabled=role_save_enabled;
    std::filesystem::remove(save.path);std::filesystem::remove(folder);
    check(live::NativeUiName("fl_stop")==0x69a3c9c8 && live::NativeUiName("fl_in_1")==0x96bab4a1,"native UI hash matches two original title constants");
    check(live::CooldownPortraitBrightness(0.f)==.5f && live::CooldownPortraitBrightness(.49f)==.5f &&
        live::CooldownPortraitBrightness(.5f)==.9f && live::CooldownPortraitBrightness(.99f)==.9f &&
        live::CooldownPortraitBrightness(1.f)==1.f,"cooldown portrait has three exact brightness tiers");
    alignas(16) std::array<unsigned char,0x100> ko{};
    using Submit=void(__attribute__((sysv_abi))*)(void*,const void*);
    const auto submit=JStarsGuest::Cast<Submit>(memory+0xba900);
    for(int repetition=0;repetition<2;++repetition){
        std::array<int,4> data{1,0,0,0};submit(ko.data(),data.data());
        check(JStarsDualHud::KoAnnouncementActive(live::TagNativeField<int>(uintptr_t(ko.data())+0xe4)),"native first and second KO show the banner");
        data[0]=2;submit(ko.data(),data.data());
        check(!JStarsDualHud::KoAnnouncementActive(live::TagNativeField<int>(uintptr_t(ko.data())+0xe4)),"native first revival ends DOWN without waiting for a second KO");
        for(int variant:{0,1,2}){
            std::memcpy(ko.data()+0xe0,&variant,4);
            // No renderer callback is installed here. A stale submission by
            // any native variant, including P1's type 2, would fault.
            JStarsDualHud::DrawKoAnnouncement(ko.data());
            check(true,"all native KO widget variants stop submitting after revival");
        }
    }
    EntryHook down;
    // HUD iterator fixtures replace callbacks in the shared image. Use the
    // saved original bytes in a separate executable fixture for this entry.
    auto* ko_image=static_cast<unsigned char*>(VirtualAlloc(nullptr,0x100000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));
    check(ko_image!=nullptr,"separate native KO fixture allocation");
    std::memcpy(ko_image+0xba880,ko_code.data(),ko_code.size());
    down.Prepare(uintptr_t(ko_image),0x100000,0xba880,JStarsMods::Hex("554889e553504889fb837b28027307"),uintptr_t(&JStarsDualHud::DrawKoAnnouncement));
    reinterpret_cast<live::Unary>(down.Original())(ko.data());
    check(down.Size()>0,"KO draw trampoline safely relocates the native short branch");
    VirtualFree(ko_image,0,MEM_RELEASE);
    DWORD protection{};VirtualProtect(memory,size,PAGE_EXECUTE_READWRITE,&protection);
    boundary(0x8b0e0,uintptr_t(&TrainingPolishFixture::Component));boundary(0x3cd40,uintptr_t(&TrainingPolishFixture::Character));
    boundary(0x94260,uintptr_t(&TrainingPolishFixture::Play));
    boundary(0xd3790,uintptr_t(&TrainingPolishFixture::Context));boundary(0xd3ad0,uintptr_t(&TrainingPolishFixture::Pool));
    boundary(0xafef0,uintptr_t(&TrainingPolishFixture::Release));boundary(0x2ebbb0,uintptr_t(&TrainingPolishFixture::AudioManager));
    boundary(0x9af70,uintptr_t(&TrainingPolishFixture::UpdateEffects));
    boundary(0x3cde0,uintptr_t(&TrainingPolishFixture::VoiceBySeat));boundary(0x8a3a0,uintptr_t(&TrainingPolishFixture::EntityId));
    boundary(0x34730,uintptr_t(&TrainingPolishFixture::Zero));boundary(0x35140,uintptr_t(&TrainingPolishFixture::Zero));
    boundary(0x3f7e0,uintptr_t(&TrainingPolishFixture::ActionVoiceRow));boundary(0x75a70,uintptr_t(&TrainingPolishFixture::SampleVoice));
    boundary(0x75330,uintptr_t(&TrainingPolishFixture::TrackVoice));
    auto action_voice_patch=live::tag_action_voice_hook.Prepare(uintptr_t(memory),size,0x75880,
        JStarsMods::Hex("554889e541574156415541545350"),uintptr_t(&live::TagActionVoice));
    auto stop_voice_patch=live::tag_voice_stop_hook.Prepare(uintptr_t(memory),size,0x94160,
        JStarsMods::Hex("554889e54156534889fb488b8320010000"),uintptr_t(&live::TagStopVoice));
    std::memcpy(memory+action_voice_patch.rva,action_voice_patch.after.data(),action_voice_patch.after.size());
    std::memcpy(memory+stop_voice_patch.rva,stop_voice_patch.after.data(),stop_voice_patch.after.size());
    const auto entities=uintptr_t(TrainingPolishFixture::entities.data());
    std::memcpy(memory+0x7e5bb8,&entities,8);
    DWORD ignored{};VirtualProtect(memory,size,protection,&ignored);FlushInstructionCache(GetCurrentProcess(),memory,size);
    live::base=uintptr_t(memory);
    const unsigned capacity=33;std::memcpy(TrainingPolishFixture::entities.data()+0x98,&capacity,4);
    for(int id:{0,1,3,5}){
        auto& a=TrainingPolishFixture::actors[id];
        const uintptr_t table=uintptr_t(memory)+0x7b1620,owner=uintptr_t(a.owner.data()),bank=uintptr_t(a.bank.data()),voice=uintptr_t(a.voice.data()),loaded_voice=1;
        std::memcpy(a.fighter.data(),&table,8);std::memcpy(a.fighter.data()+0x10,&owner,8);std::memcpy(a.owner.data()+8,&id,4);
        std::memcpy(a.fighter.data()+0x50,&bank,8);std::memcpy(a.bank.data()+0x10,&voice,8);std::memcpy(a.voice.data()+0xf8,&loaded_voice,8);
        const uintptr_t flags=uintptr_t(&TrainingPolishFixture::voice_flags_pointer),stream_table=uintptr_t(TrainingPolishFixture::stream_vtable.data());
        std::memcpy(a.voice.data()+0x50,&flags,8);std::memcpy(a.stream.data(),&stream_table,8);
        std::memcpy(a.sound.data()+0x10,&owner,8);std::memcpy(a.sound.data()+0x2c,&id,4);
        std::memcpy(a.sound.data()+0x50,&bank,8);
    }
    TrainingPolishFixture::stream_vtable[0x68/8]=uintptr_t(&TrainingPolishFixture::Stop);
    for(auto pair:std::array{std::pair{0,1},std::pair{1,0},std::pair{3,5},std::pair{5,3}}){
        live::TagOutgoingNameCall(pair.first,pair.second);
        check(TrainingPolishFixture::outgoing==pair.first && TrainingPolishFixture::cue==238+pair.second && TrainingPolishFixture::priority==0,
            "starting and reserve actors on either team speak from their own bank even when actor IDs differ from roster seats");
    }
    using UpdateVoice=void(__attribute__((sysv_abi))*)(void*);
    const auto update_voice=JStarsGuest::Cast<UpdateVoice>(memory+0x93a30);
    std::array<int16_t,25> previous_action;previous_action.fill(-1);previous_action[0]=0;
    std::array<int16_t,25> name_row{};name_row[15]=239;
    auto& primary=TrainingPolishFixture::actors[0];const auto pending=uintptr_t(previous_action.data());
    std::memcpy(primary.voice.data()+0x108,&pending,8);
    TrainingPolishFixture::Play(uintptr_t(primary.voice.data()),name_row.data(),0,239,0,0);
    update_voice(primary.voice.data());
    check(!primary.audible,"reproduces native previous-action playlist recycling a newly played starting-character name");
    for(auto pair:std::array{std::pair{0,1},std::pair{1,0},std::pair{3,5},std::pair{5,3}}){
        auto& actor=TrainingPolishFixture::actors[pair.first];
        TrainingPolishFixture::Play(uintptr_t(actor.voice.data()),name_row.data(),0,239,0,0);
        std::memcpy(actor.voice.data()+0x108,&pending,8);
        const int before_stop=TrainingPolishFixture::stopped;
        live::TagOutgoingNameCall(pair.first,pair.second,true);
        check(TrainingPolishFixture::stopped==before_stop+1 && actor.audible &&
              TrainingPolishFixture::outgoing==pair.first && TrainingPolishFixture::cue==238+pair.second,
              "normal tag replaces only its outgoing actor's native action stream on both teams and in both directions");
        update_voice(actor.voice.data());update_voice(actor.voice.data());
        check(actor.audible && live::TagNativeField<uintptr_t>(uintptr_t(actor.voice.data())+0x108)==0,
              "native voice updates keep the tag name alive after retiring the old action playlist");
        const int after_stop=TrainingPolishFixture::stopped;
        live::TagOutgoingNameCall(pair.first,pair.second);
        check(TrainingPolishFixture::stopped==after_stop,"attack tag keeps its working voice dispatch without a new stop operation");
    }
    live::tag_ready=true;live::tag_step_pairs[1]=uint32_t(4)|(uint32_t(6)<<16);
    check(live::TagBackstepVoice(TrainingPolishFixture::actors[3].voice.data(),64) &&
          live::TagBackstepVoice(TrainingPolishFixture::actors[5].voice.data(),65),"tag movement voices are suppressed before either actor's first sidestep frame");
    check(!live::TagBackstepVoice(TrainingPolishFixture::actors[0].voice.data(),64),"other team's ordinary movement voice remains native");
    check(!live::TagBackstepVoice(TrainingPolishFixture::actors[3].voice.data(),243),"teammate name call bypasses the tag movement voice filter");
    for(auto& pair:live::tag_step_pairs)pair.store(0);live::tag_ready=false;
    using ActionVoice=void(__attribute__((sysv_abi))*)(void*,const void*);
    const auto native_event=JStarsGuest::Cast<ActionVoice>(memory+0x742d0);
    std::array<unsigned char,0xa0> step_descriptor{},step_event{};
    auto put=[]<class T>(auto& bytes,size_t offset,T value){std::memcpy(bytes.data()+offset,&value,sizeof(value));};
    put(step_descriptor,4,JStarsTag::SidestepAction);put(step_descriptor,0x10,1);
    // The requested action (17) produces its sound-entry event (18) later.
    // It was the later event that canceled names submitted at tag start.
    put(step_event,0x10,0x18);put(step_event,0x20,uintptr_t(step_descriptor.data()));
    put(step_event,0x14,0);
    const int before_grunt=TrainingPolishFixture::sample_grunts;
    native_event(TrainingPolishFixture::actors[0].sound.data(),step_event.data());
    check(TrainingPolishFixture::sample_grunts==before_grunt+1,
          "original action-entry event plays a sampled sidestep grunt through 75A70 without entering stream hook 94100");
    for(bool normal_tag:{true,false})for(unsigned hz:{30u,60u})for(auto pair:std::array{std::pair{0,1},std::pair{1,0},std::pair{3,5},std::pair{5,3}}){
        live::tag_ready=true;
        const unsigned team=pair.first>=3?1:0;
        const auto pair_bits=uint32_t(pair.first+1)|(uint32_t(pair.second+1)<<16);
        if(normal_tag)live::tag_step_pairs[team]=pair_bits;
        live::TagOutgoingNameCall(pair.first,pair.second,normal_tag);
        live::tag_step_pairs[team]=pair_bits;
        const int grunts=TrainingPolishFixture::sample_grunts,stops=TrainingPolishFixture::stopped;
        put(step_event,0x14,pair.first);
        for(unsigned i=0;i<hz/30;++i){
            native_event(TrainingPolishFixture::actors[pair.first].sound.data(),step_event.data());
            update_voice(TrainingPolishFixture::actors[pair.first].voice.data());
        }
        check(TrainingPolishFixture::sample_grunts==grunts && TrainingPolishFixture::stopped==stops &&
              TrainingPolishFixture::actors[pair.first].audible,
              "later normal/attack tag-entry cleanup cannot cut the name or add a sampled grunt on either team at 30/60 Hz");
        put(step_descriptor,4,47);
        native_event(TrainingPolishFixture::actors[pair.first].sound.data(),step_event.data());
        check(!TrainingPolishFixture::actors[pair.first].audible && TrainingPolishFixture::sample_grunts==grunts+1,
              "an actual hit reaction releases tag-name protection and retains its own native voice");
        put(step_descriptor,4,JStarsTag::SidestepAction);
        const int other=team?0:3;
        live::TagOutgoingNameCall(other,other==0?1:5);
        JStarsGuest::Cast<UpdateVoice>(memory+0x94160)(TrainingPolishFixture::actors[other].voice.data());
        check(!TrainingPolishFixture::actors[other].audible,"unrelated team's ordinary voice stop remains native");
        for(auto& actors:live::tag_step_pairs)actors.store(0);live::tag_ready=false;
        native_event(TrainingPolishFixture::actors[pair.first].sound.data(),step_event.data());
        check(TrainingPolishFixture::sample_grunts==grunts+2,
              "the same actor's ordinary sidestep still has its native grunt outside a tag");
    }
    live::tag_name_playback={};
    for(unsigned hz:{30u,60u}){
        JStarsTag::Stamina s{0,100000,false};
        for(unsigned i=0;i<hz;++i)s=JStarsTag::RecoverReserveStamina(s,1000,1000,1000,200000,hz);
        check(s.current==30000,"reserve recovery follows native authored rate at both FPS values");
        for(unsigned i=0;i<hz*10;++i)s=JStarsTag::RecoverReserveStamina(s,1000,1000,1000,200000,hz);
        check(s.current==100000,"reserve never passively regenerates Level 2 charge");
        s={150000,150000,false};for(unsigned i=0;i<hz*10;++i)s=JStarsTag::RecoverReserveStamina(s,1000,1000,1000,200000,hz);
        check(s==JStarsTag::Stamina{150000,150000,false},"stored partial Level 2 charge neither drains nor grows on the bench");
    }
    check(JStarsLimitBurst::FirstTrainingHitFrame(0,47,false) && JStarsLimitBurst::FirstTrainingHitFrame(0,57,false),"automatic Stamina Burst recognizes the first hitstun or knockback frame");
    check(!JStarsLimitBurst::FirstTrainingHitFrame(47,47,false) && !JStarsLimitBurst::FirstTrainingHitFrame(55,58,false) && !JStarsLimitBurst::FirstTrainingHitFrame(0,60,true),"Stamina Burst cannot activate late during the same reaction or from Down");
    check(JStarsLimitBurst::FirstTrainingHitFrame(47,47,true),"a new hit restarting the same hitstun creates a new first-frame opportunity");
    check(JStarsFriezaCharge::LuckyStarPlaybackScale(JStarsFriezaCharge::lucky_star_fingerprint,60,1.f)==.5f &&
        JStarsFriezaCharge::LuckyStarPlaybackScale(JStarsFriezaCharge::lucky_star_fingerprint,30,1.f)==1.f &&
        JStarsFriezaCharge::LuckyStarPlaybackScale(0,60,1.f)==1.f,"star/UFO clock correction is restricted to its asset at 60 Hz");
    live::diagnostic_output=diagnostics;
}
