// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_runtime.hpp"

namespace TrainingHudFixture {
inline std::vector<int> callbacks,submissions;
inline size_t guarded_callbacks=0;
inline int disable_on_draw=-1;
inline uintptr_t disable_widget=0;
inline void __attribute__((sysv_abi)) Draw(void* p){
    namespace live=JStarsTraining::Live;
    auto widget=reinterpret_cast<uintptr_t>(p);int id=live::Read<int>(widget+0x10);
    callbacks.push_back(id);
    if(live::hud_owns_gate)++guarded_callbacks;
    if(id==disable_on_draw && disable_widget){int off=0;std::memcpy(reinterpret_cast<void*>(disable_widget+0x2c),&off,4);}
    if(!live::HideHudDraw(widget+0x100))submissions.push_back(id);
}
template<class Boundary> void Bind(unsigned char* memory,Boundary boundary){
    for(const auto& spec:JStarsTraining::HudWidgets){
        auto ptr=reinterpret_cast<uintptr_t>(memory)+spec.draw;
        std::memcpy(memory+spec.vtable+0x28,&ptr,8);
        boundary(spec.draw,JStarsGuest::Address(&Draw));
    }
}
}
template<class Check> void TestTrainingHud(unsigned char* memory,size_t size,Check check){
    using namespace JStarsTraining;
    namespace live=JStarsTraining::Live;
    namespace f=TrainingHudFixture;
    const auto base=reinterpret_cast<uintptr_t>(memory);
    live::base=base;live::enabled=true;live::diagnostic_output=false;live::hud_reports=3;
    alignas(32) std::array<std::byte,0x1d8> manager{};
    alignas(32) std::array<std::byte,0x30> component{};
    alignas(32) std::array<std::byte,0x68> clock{};
    std::array<std::array<uintptr_t,2>,48> nodes{};
    std::array<std::array<std::byte,0x48>,48> widgets{};
    auto put=[](auto& a,size_t offset,const auto& v){std::memcpy(reinterpret_cast<std::byte*>(a.data())+offset,&v,sizeof(v));};
    auto ptr=[](auto& a){return reinterpret_cast<uintptr_t>(a.data());};
    put(manager,0,base+0x7b9d70);put(manager,0x2c,1);put(manager,0x48,48);put(manager,0x50,48);
    put(manager,0x38,ptr(nodes[0]));put(manager,0x40,ptr(nodes[47]));
    put(component,0,base+0x7b9eb0);put(component,8,12);put(component,0x20,ptr(manager));
    put(clock,0,base+0x7b99f0);put(clock,8,15);
    for(size_t i=0;i<48;++i){
        nodes[i]={i==47?0:ptr(nodes[i+1]),ptr(widgets[i])};
        put(widgets[i],0,base+HudWidgets[i].vtable);put(widgets[i],0x10,int(i));put(widgets[i],0x2c,1);
        put(widgets[i],0x30,ptr(widgets[i])+0x100);
        put(manager,0x58+i*8,ptr(widgets[i]));
    }
    TrainingPauseFixture::scene={};TrainingPauseFixture::manager={};
    TrainingPauseFixture::scene[0x68/8]=ptr(component);TrainingPauseFixture::scene[0x80/8]=ptr(clock);
    TrainingPauseFixture::manager[1]=ptr(TrainingPauseFixture::scene);
    auto attach=[&](){live::session.SelectFreeBattle(2);live::session.BeginLoad();live::token=live::session.AttachBattle(ptr(clock));};
    attach();
    auto config=live::Read<uintptr_t>(base+0x7e4fe8);
    auto mode=reinterpret_cast<int*>(config+4),split=reinterpret_cast<int*>(config+0x18);
    *mode=1;*split=0;
    for(unsigned mask=0;mask<=HudAllVisibleMask;++mask){
        for(const int native_mode:{3,6}){
            uint64_t expected=0;
            for(size_t i=0;i<HudWidgets.size();++i){
                if(native_mode==6 && !(uint64_t{0x2082fc000000}&(uint64_t{1}<<i)))continue;
                const auto& widget=HudWidgets[i];
                const bool visible=widget.part==HudPart::Count ||
                    (mask&(1u<<static_cast<size_t>(widget.part)));
                const bool mixed_panel=i==18 && (mask&(1u<<static_cast<size_t>(HudPart::TeamAlerts)));
                if(visible || mixed_panel || !HudSubmissionOnly(widget.draw))expected|=uint64_t{1}<<i;
            }
            check(HudDispatchSlots(static_cast<uint16_t>(mask),native_mode)==expected,
                  "all HUD visibility combinations preserve native callback admission");
        }
    }
    auto draw=reinterpret_cast<live::NativeHudDraw>(memory+0xb3760);
    auto run=[&](){
        f::callbacks.clear();f::submissions.clear();f::guarded_callbacks=0;
        const auto result=draw(manager.data());
        check(!live::hud_owns_gate,"HUD render releases the current thread's ownership on return");
        return result;
    };
    live::hud_settings.Apply(HudPreset::Visible);
    check(run()==config && f::callbacks.size()==48 && f::submissions==f::callbacks,"original b3760 executes all factory draw callbacks in order");
    check(!f::guarded_callbacks,"bare native HUD calls have no hook ownership");
    const auto reference=f::callbacks;
    std::vector<JStarsMods::Patch> patches;
    auto add=[&](EntryHook& h,size_t rva,const char* bytes,uintptr_t callback){patches.push_back(h.Prepare(base,size,rva,JStarsMods::Hex(bytes),callback));};
    live::PrepareHudHooks(add);JStarsMods::Transaction tx;tx.Apply(base,size,{{base,size}},patches);
    check(run()==config && f::callbacks==reference && f::submissions==reference,"hooked All Visible matches original callback order and return");
    check(f::guarded_callbacks==reference.size(),"all stock HUD callbacks share the enclosing gate");
    const auto before_widgets=widgets;const auto before_manager=manager;
    {
        // Keep activity reads at the native dispatch point, not in the initial
        // manager/widget snapshot: an earlier callback can disable a later one.
        f::disable_on_draw=0;f::disable_widget=ptr(widgets[9]);
        live::hud_settings.Apply(HudPreset::Visible);run();const auto native=f::callbacks;
        put(widgets[9],0x2c,1);
        live::hud_settings.Apply(HudPreset::Visible);live::hud_settings.Toggle(size_t(HudPart::Subtitles));run();
        auto expected=native;std::erase(expected,39);
        check(f::callbacks==expected && std::find(f::callbacks.begin(),f::callbacks.end(),9)==f::callbacks.end(),
              "filtered HUD observes callback changes to later widget activity");
        f::disable_on_draw=-1;f::disable_widget=0;put(widgets[9],0x2c,1);
    }
    {
        auto allocation=static_cast<unsigned char*>(VirtualAlloc(nullptr,8192,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        check(allocation!=nullptr,"HUD region fixture allocation");
        JStarsHudMemory::Snapshot<64> snapshot;
        check(snapshot.Load(reinterpret_cast<uintptr_t>(allocation+128)),"HUD cache records actual used span");
        DWORD old=0;
        check(VirtualProtect(allocation+4096,4096,PAGE_READONLY,&old)!=0 && snapshot.Load(reinterpret_cast<uintptr_t>(allocation+128)),
              "unrelated page split does not invalidate readable HUD objects");
        check(VirtualProtect(allocation,4096,PAGE_READONLY,&old)!=0 && snapshot.Load(reinterpret_cast<uintptr_t>(allocation+128)),
              "HUD cache accepts readable RO/RW tracking changes");
        check(VirtualProtect(allocation,4096,PAGE_NOACCESS,&old)!=0 && !snapshot.Load(reinterpret_cast<uintptr_t>(allocation+128)),
              "HUD cache still rejects inaccessible used spans");
        check(VirtualProtect(allocation,4096,PAGE_READWRITE,&old)!=0 && snapshot.Load(reinterpret_cast<uintptr_t>(allocation+128)),
              "HUD cache rechecks current committed memory after protection restoration");
        VirtualFree(allocation,0,MEM_RELEASE);
        check(!snapshot.Load(reinterpret_cast<uintptr_t>(allocation+128)),"HUD cache rejects freed used spans");
    }
    for(int rate:{30,60}){
        live::hud_settings.Apply(HudPreset::Hidden);
        for(int frame=0;frame<rate*2;++frame)run();
        check(f::callbacks==std::vector<int>({0,1,2,3,4,5,6,7,19,32,33,34,35,36,37,38}) &&
              f::submissions==std::vector<int>({0,33}),
              "All Hidden skips verified submissions and keeps projection and character callbacks at both rates");
        check(f::guarded_callbacks==f::callbacks.size(),"filtered HUD callbacks share the enclosing gate");
        check(widgets==before_widgets && manager==before_manager,"HUD suppression never writes engine visibility, phase, list or widget state");
        check(live::hud_widget_cache.valid && live::hud_widget_cache.manager==ptr(manager) &&
              live::hud_widget_cache.token==live::token,"steady-state HUD ownership cache stays admitted");
        live::hud_settings.Toggle(size_t(HudPart::Stocks));run();
        check(f::submissions==std::vector<int>({0,9,10,33}),"stock visibility changes only stock and fire submissions");
        live::hud_settings.Toggle(size_t(HudPart::Clock));run();
        check(f::submissions==std::vector<int>({0,9,10,23,33}),"timer HUD independent of stocks and underlying unlimited clock");
    }
    {
        // Compare the former independent reads to the combined owner/roster
        // pass in an otherwise identical steady-state native HUD call.
        live::hud_settings.Apply(HudPreset::Hidden);run();
        live::ResetHudProbe();
        JStarsHudMemory::Snapshot<0x1c> configuration;
        std::array<uintptr_t,48> captured{};
        check(configuration.Load(config) && live::OwnsHud(ptr(manager),JStarsHudMemory::BeginPass()) &&
              JStarsHudMemory::Read<int>(ptr(manager)+0x2c) &&
              live::CaptureHudWidgetsCached(ptr(manager),captured),"independent reference snapshots admit the same HUD");
        const auto separate=JStarsHudMemory::counters;
        live::ResetHudProbe();run();
        const auto combined=JStarsHudMemory::counters;
        check(combined.reads<separate.reads+f::callbacks.size() &&
              combined.bytes<separate.bytes+f::callbacks.size()*sizeof(int),
              "shared owner and roster pages reduce checked process-memory reads and bytes");
        std::fprintf(stderr,"HUD_SNAPSHOT_FIXTURE old_reads=%llu new_reads=%llu old_bytes=%llu new_bytes=%llu\n",
            static_cast<unsigned long long>(separate.reads+f::callbacks.size()),
            static_cast<unsigned long long>(combined.reads),
            static_cast<unsigned long long>(separate.bytes+f::callbacks.size()*sizeof(int)),
            static_cast<unsigned long long>(combined.bytes));
        check(f::submissions==std::vector<int>({0,33}) && f::callbacks.size()==16,
              "shared snapshots preserve all hidden HUD draws and state updates");
        live::ResetHudProbe();
        check(!JStarsHudMemory::counters.reads && !JStarsHudMemory::counters.bytes && !live::hud_probe_metrics.hud_calls,
              "HUD diagnostics clear page counters and CPU time together between battles");
    }
    // The cache must reject changed native list topology and widget classes,
    // then re-admit only after the original exhaustive factory checks pass.
    live::hud_settings.Apply(HudPreset::Hidden);run();
    {
        std::array<uintptr_t,48> captured{};
        auto next=nodes[20][0];nodes[20][0]=0;
        check(!live::CaptureHudWidgetsCached(ptr(manager),captured) &&
              !live::hud_widget_cache.valid,"cached HUD rejects changed linked-list topology");
        nodes[20][0]=next;run();
        check(live::hud_widget_cache.valid && f::submissions==std::vector<int>({0,33}),
              "native HUD is re-admitted after list restoration");
        auto vtable=base+HudWidgets[9].vtable;
        put(widgets[9],0,base+HudWidgets[11].vtable);
        check(!live::CaptureHudWidgetsCached(ptr(manager),captured) &&
              !live::hud_widget_cache.valid,"cached HUD rejects changed widget class");
        put(widgets[9],0,vtable);run();
        check(live::hud_widget_cache.valid && f::submissions==std::vector<int>({0,33}),
              "native HUD is re-admitted after widget restoration");
    }
    live::hud_settings.Apply(HudPreset::Visible);run();
    check(f::submissions==reference,"All Visible bypasses Training HUD filtering");
    live::hud_settings.Toggle(size_t(HudPart::Stocks));
    live::hud_settings.Toggle(size_t(HudPart::Stocks));
    live::hud_widget_cache={};run();
    check(f::submissions==reference && !live::hud_widget_cache.valid,
          "a fully visible Custom mask also bypasses filtering");
    for(size_t p=0;p<HudPartCount;++p){
        live::hud_settings.Apply(HudPreset::Hidden);live::hud_settings.Toggle(p);run();
        std::vector<int> expected;
        for(size_t i=0;i<48;++i)if(HudWidgets[i].part==HudPart::Count || size_t(HudWidgets[i].part)==p)expected.push_back(int(i));
        check(f::submissions==expected,"each HUD render group independently selects only its native owners");
    }
    live::hud_settings.Apply(HudPreset::Essentials);
    check(!live::hud_settings.Shows(HudPart::Stocks) && !live::hud_settings.Shows(HudPart::PlayerKO) && live::hud_settings.Shows(HudPart::PlayerPanel),"Essentials preserves combat information but hides stock and KO groups");
    {auto old=live::hud_draw;live::hud_draw={&live::hud_settings,ptr(widgets[18]),18};
        put(widgets[18],0x38,uintptr_t{0x123450});put(widgets[18],0x40,uintptr_t{0x123460});
        check(!live::HideHudDraw(ptr(widgets[18])+0x100) && live::HideHudDraw(0x123450) && live::HideHudDraw(0x123460),"player panel and both team-down contexts have independent visibility");
        check(!live::HideHudDraw(0x987654),"unrecognized player panel context remains visible");
        live::hud_draw=old;check(!live::HideHudDraw(0x123450),"HUD context is released after its native draw");
    }
    widgets=before_widgets;
    live::hud_settings.Apply(HudPreset::Visible);*mode=6;run();
    std::vector<int> masked;for(size_t i=0;i<48;++i)if(NativeHudSlotEnabled(i,6))masked.push_back(int(i));
    check(f::callbacks==masked,"original special-mode draw mask and ordering preserved");*mode=1;
    std::array<uintptr_t,48> captured{};
    check(live::CaptureHudWidgets(ptr(manager),captured),"complete single-player factory list admitted");
    put(manager,0x48,47);check(!live::CaptureHudWidgets(ptr(manager),captured),"incomplete native list rejected");put(manager,0x48,48);
    nodes[47][0]=ptr(nodes[0]);check(!live::CaptureHudWidgets(ptr(manager),captured),"cyclic list rejected without traversal overrun");nodes[47][0]=0;
    put(widgets[9],0,base+0x7ba620);check(!live::CaptureHudWidgets(ptr(manager),captured),"wrong widget class rejected");widgets=before_widgets;
    auto n=nodes[0][1];nodes[0][1]=nodes[1][1];check(!live::CaptureHudWidgets(ptr(manager),captured),"list/table disagreement rejected");nodes[0][1]=n;
    check(!live::CaptureHudWidgets(0,captured) && !live::CaptureHudWidgets(UINTPTR_MAX-4,captured),"unmapped and overflowing manager spans rejected");
    live::hud_settings.Apply(HudPreset::Hidden);TrainingPauseFixture::scene[0x80/8]=0;
    run();check(f::callbacks==reference && f::submissions==reference,"foreign scene runs original HUD unchanged");TrainingPauseFixture::scene[0x80/8]=ptr(clock);
    *split=1;live::hud_widget_cache={};
    const auto previous_captures=live::hud_probe_metrics.hud_cache_rebuilds;
    run();check(f::submissions==reference,"split-screen configuration is not filtered");
    check(!live::hud_widget_cache.valid && live::hud_probe_metrics.hud_cache_rebuilds==previous_captures,
          "unsupported split HUD bypasses all custom widget capture work");*split=0;
    live::session.Leave();run();check(f::submissions==reference,"normal battle retains original native HUD");
    {
        auto saved=std::move(live::saved_training);live::saved_training.reset();
        *mode=3;live::enabled=false;live::gallery_camera_scene=true;live::gallery_camera_clock=ptr(clock);
        run();check(f::submissions==reference,"Replay with no saved HUD preferences shows the entire stock HUD");
        live::saved_training.emplace().hud.Apply(HudPreset::Hidden);
        run();check(f::submissions==std::vector<int>({0,33}),"Replay uses shared settings even with Training disabled");
        live::saved_training->hud.Toggle(size_t(HudPart::Subtitles));
        run();check(f::submissions==std::vector<int>({0,33,39}),"Replay independently enables spoken subtitles in the native renderer");
        live::gallery_camera_clock=0;
        run();check(f::submissions==reference,"Unowned Replay HUD falls through to the native renderer");
        live::gallery_camera_scene=false;live::enabled=true;*mode=1;live::saved_training=std::move(saved);
    }
    attach();live::enabled=false;run();check(f::submissions==reference,"disabled Training cannot filter rendering");live::enabled=true;
    // Preservation regressions for the user-verified external stock fix.
    std::array<int,0xf0/4> teams{};teams[0xac/4]=teams[0xec/4]=3;
    TrainingPauseFixture::scene[0x30/8]=ptr(teams);live::admitted_rule=ptr(component);live::stock_rearm_reports=32;
    for(int ko=0;ko<6;++ko){++teams[0xa8/4];live::RearmStockBeforeVerdict();check(teams[0xa8/4]==1,"six synthetic KO increments keep the verified preterminal stock rearm active with HUD hidden");}
    live::session.Pause(live::token);live::session.SetRules(live::token,{true,false});live::session.Resume(live::token);
    teams[0xa8/4]=2;live::RearmStockBeforeVerdict();check(teams[0xa8/4]==2,"Original victory policy bypasses stock rearm");
    live::session.Pause(live::token);live::session.SetRules(live::token,{true,true});live::session.Resume(live::token);
    live::RearmStockBeforeVerdict();check(teams[0xa8/4]==1,"returning to Prevent retains tested two-to-one normalization");
    for(int total:{0,1,2,4,99})for(int lost:{-1,0,1,2,3,4})check(!RearmStock(lost,total),"stock helper refuses unverified stock limits");
    for(int lost:{-1,0,1,3,4})check(!RearmStock(lost,3),"stock helper preserves every other loss count");
    live::session.Leave();teams[0xa8/4]=2;live::RearmStockBeforeVerdict();check(teams[0xa8/4]==2,"normal battle stock counters remain untouched");
    tx.Rollback();run();check(f::callbacks==reference && f::submissions==reference,"HUD transaction rollback restores exact original code");
    live::base=0;live::enabled=false;live::token={};live::admitted_rule=0;live::hud_settings={};live::diagnostic_output=true;
}
