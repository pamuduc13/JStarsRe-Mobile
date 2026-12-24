// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_runtime.hpp"
#include "training_hooks.hpp"
#include "training_clock_tests.hpp"

namespace TrainingCompletionFixture {
inline JStarsTraining::Session session;
inline JStarsTraining::BattleToken token;
inline uintptr_t admitted_rule=0;
inline JStarsTraining::NativeVerdict original=nullptr;
inline std::array<unsigned char,0x100> team_manager{};
inline std::array<std::array<int,16>,2> teams{};
inline std::vector<int> transitions,active_changes;
inline int verdict_calls=0;
inline void __attribute__((sysv_abi)) Fighters(int* first,int* second){*first=0;*second=1;}
inline void* __attribute__((sysv_abi)) Team(int i){return teams.at(i).data();}
inline int __attribute__((sysv_abi)) PlayerTeam(void*,int i){return i;}
inline int __attribute__((sysv_abi)) Online(int){return 0;}
inline void __attribute__((sysv_abi)) Transition(void*,int to){transitions.push_back(to);}
inline void __attribute__((sysv_abi)) Active(void*,int value){active_changes.push_back(value);}
inline int __attribute__((sysv_abi)) Verdict(void* rule,int reason,void* out) {
    ++verdict_calls;
    return JStarsTraining::EvaluateTrainingVerdict(session,token,admitted_rule,rule,reason,out,original);
}
}
template<class Check> void TestNativeCompletion(unsigned char* memory,size_t image_size,
        std::array<uintptr_t,2>& manager,std::array<uintptr_t,20>& scene,Check check) {
    using namespace JStarsTraining;
    using namespace TrainingCompletionFixture;
    namespace live=JStarsTraining::Live;
    auto base=reinterpret_cast<uintptr_t>(memory);
    const auto pointer=[](const auto& array){return reinterpret_cast<uintptr_t>(array.data());};
    const auto old_manager=manager;
    const auto old_scene=scene;
    manager[1]=pointer(scene);
    scene[0x30/8]=pointer(team_manager);
    EntryHook hook;
    auto patch=hook.Prepare(base,image_size,0xa0a40,
        JStarsMods::Hex("554889e54157415641554154534883ec48"),JStarsGuest::Address(&Verdict));
    original=JStarsGuest::Cast<NativeVerdict>(hook.Original());
    JStarsMods::Transaction transaction;transaction.Apply(base,image_size,{{base,image_size}},{patch});
    std::array<uintptr_t,0x160/8> table{};table[0x150/8]=base+0xa0a40;
    alignas(32) std::array<uintptr_t,16> rule{},owner{};
    rule[0]=reinterpret_cast<uintptr_t>(table.data());rule[0x20/8]=reinterpret_cast<uintptr_t>(owner.data());
    owner[0x20/8]=reinterpret_cast<uintptr_t>(owner.data());
    admitted_rule=reinterpret_cast<uintptr_t>(rule.data());
    using Decide=int(__attribute__((sysv_abi))*)(void*);
    auto decide=JStarsGuest::Cast<Decide>(base+0xa0830);
    auto setup=[&](int a,int b) {
        team_manager.fill(0);teams={};teams[0][0x28/4]=3;teams[1][0x28/4]=1;
        auto field=[&](size_t o,int x){std::memcpy(team_manager.data()+o,&x,4);};
        field(0xa8,a);field(0xac,3);field(0xe8,b);field(0xec,3);
        TrainingClockFixture::result.fill(0);TrainingClockFixture::end_events.clear();
        transitions.clear();active_changes.clear();verdict_calls=0;
    };
    auto training=[&](){session.SelectFreeBattle(2);session.BeginLoad();token=session.AttachBattle(0x12345000);};
    for(auto threshold:std::array<std::pair<int,int>,3>{{{3,0},{0,3},{3,3}}}) {
        session.Leave();setup(threshold.first,threshold.second);
        check(decide(rule.data())==1 && verdict_calls==1 && transitions==std::vector<int>{8} &&
              active_changes==std::vector<int>{0},"original team threshold schedules completion");
        auto expected=threshold.first>=3?1u:2u;
        check((TrainingClockFixture::result[0]&3)==expected && TrainingClockFixture::result[1]==1,
              "original verdict publishes winner and completion cause");
        setup(threshold.first,threshold.second);training();
        auto unchanged=team_manager;
        check(decide(rule.data())==0 && verdict_calls==1 && transitions.empty() && active_changes.empty(),
              "Training declines verdict before native result transition");
        check(TrainingClockFixture::result==std::array<uint32_t,4>{} && team_manager==unchanged,
              "Training verdict leaves team gauge and result storage untouched");
    }
    setup(0,0);training();
    check(decide(rule.data())==0 && verdict_calls==0,"no threshold retains native no-verdict path");
    setup(0,0);TrainingClockFixture::result[1]=2;
    check(decide(rule.data())==0 && transitions.empty(),"Training protects native timeout verdict as second boundary");
    setup(3,0);admitted_rule++;
    check(decide(rule.data())==1 && transitions==std::vector<int>{8},"foreign rule object retains native behavior");
    admitted_rule--;
    setup(3,0);session.Leave();
    check(decide(rule.data())==1 && transitions==std::vector<int>{8},"stale Training token does not affect normal match");
    for(uint32_t exit_flag:{8u,16u}) {
        setup(3,0);training();TrainingClockFixture::result[0]=exit_flag;
        check(decide(rule.data())==1 && verdict_calls==0 &&
              transitions==std::vector<int>{exit_flag==8?11:10},
              "native explicit menu exit/restart branches bypass Training verdict gate");
    }
    setup(0,0);training();
    int bits=0;
    check(JStarsGuest::Cast<NativeVerdict>(base+0xa0a40)(rule.data(),5,&bits)==0 &&
          transitions.empty() && bits==0,"unknown reason reaches original rejection");
    session.Leave();transaction.Rollback();original=nullptr;admitted_rule=0;
    setup(3,0);
    check(decide(rule.data())==1 && verdict_calls==0,"verdict rollback restores native completion code");

    auto dispatch=live::rule_hook.Prepare(base,image_size,0xa0830,
        JStarsMods::Hex("554889e54157415641554154534883ec18"),uintptr_t(&live::RuleDispatch));
    auto verdict=live::verdict_hook.Prepare(base,image_size,0xa0a40,
        JStarsMods::Hex("554889e54157415641554154534883ec48"),uintptr_t(&live::Verdict));
    JStarsMods::Transaction live_hooks;
    live_hooks.Apply(base,image_size,{{base,image_size}},{dispatch,verdict});
    const auto old_base=live::base;
    auto& active=live::session;
    live::base=base;
    live::stock_rearm_reports=32;
    alignas(16) std::array<uintptr_t,14> clock{},foreign_clock{};
    clock[0]=foreign_clock[0]=base+0x7b99f0;
    clock[1]=foreign_clock[1]=15;
    const auto attach=[&](uintptr_t owner){
        active.SelectFreeBattle(2);
        active.BeginLoad();
        live::token=active.AttachBattle(owner);
        live::placed_pair=live::token; // The fixture has no actors to place.
    };
    attach(pointer(clock));
    live::consumed_reset_press=live::reset_chord_presses.load();
    live::menu_reset_requested=false;
    const auto loss=[&](unsigned side){
        int value{};
        std::memcpy(&value,team_manager.data()+0xa8+side*0x40,sizeof(value));
        return value;
    };
    scene[0x80/8]=pointer(clock);
    setup(2,2);
    check(decide(rule.data())==0 && loss(0)==1 && loss(1)==1 && !live::admitted_rule,
          "rule dispatch rearms both stocks before the original verdict and clears its admission");
    scene[0x78/8]=pointer(clock);
    setup(2,0);
    check(decide(rule.data())==0 && loss(0)==2,"duplicate clock entries do not admit Training stock editing");
    scene[0x78/8]=0;
    scene[0x80/8]=pointer(foreign_clock);
    setup(3,0);
    check(decide(rule.data())==1 && loss(0)==3,"a foreign live clock leaves the native match verdict intact");
    scene[0x80/8]=pointer(clock);
    clock[1]=13;
    setup(2,0);
    check(decide(rule.data())==0 && loss(0)==2,"a wrong clock component ID does not admit Training");
    clock[1]=15;
    check(!live::BattleContainsClock(UINTPTR_MAX),"inaccessible clock identity is rejected");

    std::array<uintptr_t,18> primary{};
    std::array<uintptr_t,20> fallback{};
    primary[0x88/8]=pointer(fallback);
    fallback[0x30/8]=pointer(team_manager);
    fallback[0x80/8]=pointer(clock);
    manager[0]=pointer(primary);
    manager[1]=0;
    setup(2,0);
    check(decide(rule.data())==0 && loss(0)==1,"primary-scene fallback rearms the native stock");
    manager[1]=pointer(scene);
    scene[0x80/8]=pointer(foreign_clock);
    setup(2,0);
    check(decide(rule.data())==0 && loss(0)==2,"the native override takes precedence over the primary scene");
    scene[0x80/8]=pointer(clock);
    active.Pause(live::token);
    setup(2,0);
    check(decide(rule.data())==0 && loss(0)==2,"paused Training does not edit stocks");
    active.Resume(live::token);
    active.Restart(live::token);
    setup(2,0);
    check(decide(rule.data())==0 && loss(0)==2,"restart rejects the old Training token");
    live::token=active.AttachBattle(pointer(clock));
    live::placed_pair=live::token;
    setup(2,0);
    check(decide(rule.data())==0 && loss(0)==1,"reattaching the clock restores immediate stock rearm");
    active.Leave();
    live::token={};
    live::placed_pair={};
    live::base=old_base;
    live::stock_rearm_reports=0;
    live_hooks.Rollback();
    manager=old_manager;
    scene=old_scene;
}
