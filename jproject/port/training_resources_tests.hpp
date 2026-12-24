// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_pause_tests.hpp"

namespace TrainingResourceFixture {
inline std::array<std::byte,0x154> voltage{};
inline std::array<std::byte,0x9c> entity_manager{};
inline std::array<std::byte,0x60> battle_state{};
inline int cleanup_count=0;
inline int __attribute__((sysv_abi)) Zero(){return 0;}
inline int __attribute__((sysv_abi)) One(){return 1;}
inline float __attribute__((sysv_abi)) OneFloat(){return 1.f;}
inline float __attribute__((sysv_abi)) Rate(){return 60.f;}
inline int __attribute__((sysv_abi)) UltimateTeam(int actor){return actor==2?0:1;}
inline float __attribute__((sysv_abi)) UltimateCost(int){return 0.5f;}
inline void* __attribute__((sysv_abi)) BattleState(){return battle_state.data();}
inline void __attribute__((sysv_abi)) Debit(void* p,int cost){
    auto* stamina=static_cast<std::byte*>(p)+0xb8;
    int current{};
    std::memcpy(&current,stamina,sizeof(current));
    constexpr int capacity=90000;
    const std::array values{std::clamp(current-cost,0,capacity),capacity};
    std::memcpy(stamina,values.data(),sizeof(values));
}
inline void __attribute__((sysv_abi)) Cleanup(void* p){
    const int idle=0;
    std::memcpy(static_cast<std::byte*>(p)+8,&idle,4);
    ++cleanup_count;
}
template<class Boundary> void Bind(unsigned char* memory,Boundary boundary){
    auto put=[&](size_t rva,uintptr_t value){std::memcpy(memory+rva,&value,8);};
    const auto base=reinterpret_cast<uintptr_t>(memory);
    put(0x7e5c18,reinterpret_cast<uintptr_t>(voltage.data()));
    put(0x7e5bb8,reinterpret_cast<uintptr_t>(entity_manager.data()));
    put(0x7d4740+0x20,base+0x2f2df0);
    put(0x7d4740+0x40,base+0x2f2d60);
    put(0x7b1520+0x48,JStarsGuest::Address(&Zero));
    put(0x7b1620+0x30,JStarsGuest::Address(&Zero));
    put(0x7b1620+0x98,base+0x5e090);
    put(0x7b1620+0xb8,base+0x5e070);
    put(0x7b1620+0x138,JStarsGuest::Address(&BattleState));
    put(0x7b1620+0xf8,JStarsGuest::Address(&One));
    put(0x7b1620+0xc8,base+0x5e140);
    put(0x7b1620+0xd8,base+0x5e180);
    boundary(0x3c5a0,JStarsGuest::Address(&Zero));
    boundary(0x3c320,JStarsGuest::Address(&OneFloat));
    boundary(0x404350,JStarsGuest::Address(&Rate));
    boundary(0x3c300,JStarsGuest::Address(&BattleState));
    boundary(0x427f0,JStarsGuest::Address(&Zero));
    boundary(0x42810,JStarsGuest::Address(&Zero));
    boundary(0x8feb0,JStarsGuest::Address(&Cleanup));
    boundary(0x3ff80,JStarsGuest::Address(&UltimateTeam));
    boundary(0x42850,JStarsGuest::Address(&UltimateCost));
    boundary(0x5dea0,JStarsGuest::Address(&Debit));
}
}
template<class Check> void TestTrainingResources(unsigned char* memory,size_t size,Check check){
    using namespace JStarsTraining;
    namespace live=JStarsTraining::Live;
    namespace f=TrainingResourceFixture;
    const auto base=reinterpret_cast<uintptr_t>(memory);
    auto ptr=[](auto& a){return reinterpret_cast<uintptr_t>(a.data());};
    auto put=[](auto& a,size_t offset,const auto& v){
        std::memcpy(reinterpret_cast<std::byte*>(a.data())+offset,&v,sizeof(v));
    };
    std::array<std::byte,0x68> clock{};
    std::array<std::byte,0xf0> teams{};
    std::array<uintptr_t,2> roster{};
    std::array<int,4> actor{};
    std::array<uintptr_t,5> entity{};
    std::array<uintptr_t,15> components{};
    std::array<std::byte,0x30> health_controller{};
    std::array<std::byte,0x15c> health_actor{};
    std::array<std::byte,0x14c> fighter{};
    std::array<std::byte,0x88> support{};
    std::array<uintptr_t,3> entities{0,0,ptr(entity)};
    put(clock,0,base+0x7b99f0);put(clock,8,15);
    TrainingPauseFixture::scene={};
    TrainingPauseFixture::scene[0x80/8]=ptr(clock);
    TrainingPauseFixture::scene[0x30/8]=ptr(teams);
    TrainingPauseFixture::manager[1]=ptr(TrainingPauseFixture::scene);
    put(teams,0x20,ptr(roster));roster[1]=ptr(actor);actor[2]=2;
    put(f::entity_manager,0x90,ptr(entities));put(f::entity_manager,0x98,6u);
    put(entity,8,2);put(entity,0xc,1);put(entity,0x18,ptr(components));put(entity,0x20,30u);
    components[4]=ptr(health_controller);
    put(health_controller,0,base+0x7b13c0);put(health_controller,0x28,ptr(health_actor));
    put(health_actor,8,2);
    components[6]=ptr(fighter);
    components[14]=ptr(support);
    put(support,0,base+0x7b1520);put(support,0x10,ptr(entity));
    put(support,0x30,base+0x7d4740);put(support,0x38,1);
    put(support,0x48,10.f);put(support,0x58,1);put(support,0x5c,2.f);
    put(teams,0x9c,0);put(teams,0xdc,-1);
    put(fighter,0,base+0x7b1620);put(fighter,0x10,ptr(entity));put(fighter,0xac,100);
    put(fighter,0xb8,1000);put(fighter,0xbc,90000);put(fighter,0xc0,100000);
    put(fighter,0x148,200);put(fighter,0x80,uint8_t{0x40});
    put(f::voltage,0,base+0x7b3570);put(f::voltage,0x150,1);
    live::base=base;live::enabled=true;live::diagnostic_output=false;
    live::session.SelectFreeBattle(2);live::session.BeginLoad();
    live::token=live::session.AttachBattle(ptr(clock));live::resource_settings={};
    std::vector<JStarsMods::Patch> patches;
    auto add=[&](EntryHook& hook,size_t rva,const char* bytes,uintptr_t callback){
        patches.push_back(hook.Prepare(base,size,rva,JStarsMods::Hex(bytes),callback));
    };
    live::PrepareResourceHooks(add);
    live::PrepareHealthHook(add);
    std::ranges::sort(patches,{},&JStarsMods::Patch::rva);
    JStarsMods::Transaction tx;tx.Apply(base,size,{{base,size}},patches);
    const auto damage=reinterpret_cast<live::NativeDamage>(memory+0x5dfa0);
    live::cpu_roster_token=live::token;live::cpu_fighters={2,-1,-1,-1};live::player_fighter=-1;
    live::controllable_cpu_ids={2,-1,-1};live::cpu_behaviors={};live::cpu_activity={};
    live::training_health={};live::dummy_behavior=DummyBehavior::GuardAfterHit;live::dummy_recovery_guard={};
    put(fighter,0xac,1000);put(fighter,0xb0,1000);put(fighter,0xb4,1000);
    check(damage(fighter.data(),200,200)==0 && live::Read<int>(ptr(fighter)+0xac)==800 &&
          live::dummy_recovery_guard.phase==RecoveryGuard::Phase::Waiting,"original damage reduces HP and arms first-hit guard");
    live::controllable_cpu_ids={-1,-1,2};live::cpu_fighters[0]=1;
    live::cpu_behaviors={DummyBehavior::Stand,DummyBehavior::Stand,DummyBehavior::GuardAfterHit};live::cpu_activity={};
    check(damage(fighter.data(),100,100)==0 && live::Read<int>(ptr(fighter)+0xac)==700 &&
          live::cpu_activity[2].recovery.phase==RecoveryGuard::Phase::Waiting &&
          live::cpu_activity[0].recovery.phase==RecoveryGuard::Phase::Idle,"ally damage arms only the ally's first-hit guard state");
    live::cpu_behaviors[2]=DummyBehavior::GuardAfterHitRecover;live::cpu_activity={};
    check(damage(fighter.data(),0,0)==0 && live::Read<int>(ptr(fighter)+0xac)==700 &&
          live::cpu_activity[2].recovery.phase==RecoveryGuard::Phase::Idle,
          "combined recovery does not arm guard without actual damage");
    check(damage(fighter.data(),100,100)==0 && live::Read<int>(ptr(fighter)+0xac)==600 &&
          live::cpu_activity[2].recovery.phase==RecoveryGuard::Phase::Waiting &&
          live::cpu_activity[0].recovery.phase==RecoveryGuard::Phase::Idle,
          "combined recovery arms first-hit guard for the damaged ally only");
    live::cpu_activity={};live::cpu_behaviors[2]=DummyBehavior::Recovery;
    check(damage(fighter.data(),100,100)==0 && live::Read<int>(ptr(fighter)+0xac)==500 &&
          live::cpu_activity[2].recovery.phase==RecoveryGuard::Phase::Idle,
          "recovery-only behavior takes damage without arming guard");
    live::cpu_behaviors[2]=DummyBehavior::GuardAfterHitRecover;live::controlled_cpus=1u<<2;
    check(damage(fighter.data(),100,100)==0 && live::Read<int>(ptr(fighter)+0xac)==400 &&
          live::cpu_activity[2].recovery.phase==RecoveryGuard::Phase::Idle,
          "manual CPU control suppresses combined recovery guard on damage");
    live::controlled_cpus=0;live::dummy_tape_slot=2;live::dummy_tape.Record(60);
    check(damage(fighter.data(),100,100)==0 && live::Read<int>(ptr(fighter)+0xac)==300 &&
          live::cpu_activity[2].recovery.phase==RecoveryGuard::Phase::Idle,
          "recording suppresses combined recovery guard on damage");
    live::dummy_tape.Clear();live::dummy_tape_slot=0;
    live::controllable_cpu_ids={2,-1,-1};live::cpu_fighters[0]=2;live::cpu_behaviors={};live::cpu_activity={};
    live::training_health[1]={HealthMode::Quarter,true};
    live::ApplyTrainingHealthPreset(ptr(fighter));
    check(live::Read<int>(ptr(fighter)+0xac)==250 && live::Read<int>(ptr(fighter)+0xb0)==250 &&
          !live::training_health[1].pending,
          "percentage health immediately caps current and recoverable bars");
    live::training_health[0]={HealthMode::Infinite,false};
    check(damage(fighter.data(),50,50)==0 && live::Read<int>(ptr(fighter)+0xac)==200,
          "other team's infinite health leaves this fighter's native damage unchanged");
    const auto health_tick=reinterpret_cast<live::Unary>(memory+0x5c4f0);
    // Keep the fixture's unrelated native stamina break-recovery path active;
    // the full charge pipeline is outside this health resource fixture.
    put(fighter,0x148,0);
    for(unsigned hz:{30u,60u}){
        live::dummy_hz=hz;live::health_recovery={};live::training_health={};
        live::training_health[1]={HealthMode::Regenerate,true};
        put(fighter,0xac,400);put(fighter,0xb0,600);put(health_actor,0xb4,0);
        for(unsigned frame=0;frame<3*hz;++frame)health_tick(fighter.data());
        check(live::Read<int>(ptr(fighter)+0xac)==400 && live::Read<int>(ptr(fighter)+0xb0)==600,
              "Regenerate waits three simulation seconds before healing");
        health_tick(fighter.data());
        check(live::Read<int>(ptr(fighter)+0xac)>400 && live::Read<int>(ptr(fighter)+0xac)<1000,
              "Regenerate begins gradual healing on the next native update");
        for(unsigned frame=1;frame<hz;++frame)health_tick(fighter.data());
        check(live::Read<int>(ptr(fighter)+0xac)==1000 && live::Read<int>(ptr(fighter)+0xb0)==1000,
              "Regenerate fills full HP and recoverable HP at the stamina recovery rate");
        check(damage(fighter.data(),300,300)==0 && live::Read<int>(ptr(fighter)+0xac)==700,
              "Regenerate allows original damage instead of Infinite HP");
        health_tick(fighter.data());
        for(unsigned frame=0;frame<3*hz;++frame)health_tick(fighter.data());
        check(live::Read<int>(ptr(fighter)+0xac)==700,"new damage resets the regeneration delay");
        put(health_actor,0xb4,88);
        for(unsigned frame=0;frame<4*hz;++frame)health_tick(fighter.data());
        check(live::Read<int>(ptr(fighter)+0xac)==700,"health does not regenerate during attack animation");
        put(health_actor,0xb4,47);
        for(unsigned frame=0;frame<4*hz;++frame)health_tick(fighter.data());
        check(live::Read<int>(ptr(fighter)+0xac)==700,"health does not regenerate during native hit reaction");
        put(health_actor,0xb4,0);
        for(unsigned frame=0;frame<3*hz;++frame)health_tick(fighter.data());
        check(live::Read<int>(ptr(fighter)+0xac)==700,"recovery ends before the three-second quiet interval starts");
        for(unsigned frame=0;frame<hz;++frame)health_tick(fighter.data());
        check(live::Read<int>(ptr(fighter)+0xac)==1000,"subsequent damage regenerates without changing menu selection");
        for(auto [mode,cap]:std::array{std::pair{HealthMode::Half,500},std::pair{HealthMode::Quarter,250}}){
            live::training_health[1]={mode,true};put(fighter,0xac,1000);put(fighter,0xb0,1000);
            health_tick(fighter.data());
            check(live::Read<int>(ptr(fighter)+0xac)==cap && live::Read<int>(ptr(fighter)+0xb0)==cap,
                  "percentage selection uses its maximum-health cap");
            check(damage(fighter.data(),100,100)==0,"percentage health permits native damage");
            health_tick(fighter.data());
            for(unsigned frame=0;frame<3*hz;++frame)health_tick(fighter.data());
            check(live::Read<int>(ptr(fighter)+0xac)==cap-100,"percentage health uses the same recovery delay");
            for(unsigned frame=0;frame<2*hz;++frame)health_tick(fighter.data());
            check(live::Read<int>(ptr(fighter)+0xac)==cap && live::Read<int>(ptr(fighter)+0xb0)==cap,
                  "persistent percentage health recovery never exceeds the selected cap");
        }
        live::training_health[1]={HealthMode::Normal,false};put(fighter,0xac,200);put(fighter,0xb0,200);
        for(unsigned frame=0;frame<5*hz;++frame)health_tick(fighter.data());
        check(live::Read<int>(ptr(fighter)+0xac)==200,"Normal health disables persistent healing");
        live::training_health[0]={HealthMode::Regenerate,true};
        for(unsigned frame=0;frame<5*hz;++frame)health_tick(fighter.data());
        check(live::Read<int>(ptr(fighter)+0xac)==200,"other team's regeneration does not heal the enemy");
        live::training_health[0]={};live::training_health[1]={HealthMode::Regenerate,true};
        live::cpu_roster_token={};
        for(unsigned frame=0;frame<5*hz;++frame)health_tick(fighter.data());
        check(live::Read<int>(ptr(fighter)+0xac)==200,"stale Training generation never regenerates health");
        live::cpu_roster_token=live::token;
        put(fighter,0xac,0);put(fighter,0xb0,0);
        for(unsigned frame=0;frame<5*hz;++frame)health_tick(fighter.data());
        check(live::Read<int>(ptr(fighter)+0xac)==0,"Regenerate leaves native KO cleanup intact");
    }
    live::dummy_hz=60;live::health_recovery={};
    put(fighter,0x148,200);
    put(fighter,0xac,200);put(fighter,0xb0,200);
    live::training_health[0]={};
    live::training_health[1]={HealthMode::Infinite,false};
    check(damage(fighter.data(),5000,5000)==0 && live::Read<int>(ptr(fighter)+0xac)==1000,
          "infinite HP runs original nonlethal damage before restoring full health");
    live::cpu_roster_token={};
    check(damage(fighter.data(),5000,5000)==1 && live::Read<int>(ptr(fighter)+0xac)==0,
          "stale Training generation still runs original lethal damage");
    put(fighter,0xac,100);
    live::training_health={};live::dummy_behavior=DummyBehavior::Stand;
    live::cpu_roster_token=live::token;live::meter_settings={};
    live::meter_settings[1]={MeterPreset::Half,true};
    live::ApplyTrainingStaminaPreset(ptr(fighter));
    check(live::Read<int>(ptr(fighter)+0xb8)==45000 && live::Read<int>(ptr(fighter)+0xbc)==90000 &&
          !live::meter_settings[1].pending,"stamina preset uses the live usable cap and applies once");
    put(fighter,0xb8,1000);put(fighter,0x80,uint8_t{0x40});
    auto stamina=reinterpret_cast<live::Unary>(memory+0x5c4f0);
    stamina(fighter.data());
    check(live::Read<int>(ptr(fighter)+0xb8)==1200,"Off runs original stamina recovery");
    live::resource_settings.Toggle(ResourceOption::Stamina);
    stamina(fighter.data());
    check(live::Read<int>(ptr(fighter)+0xb8)==StaminaMaximum &&
          live::Read<int>(ptr(fighter)+0xbc)==StaminaMaximum &&
          live::Read<int>(ptr(fighter)+0xc0)==100000 &&
          live::Read<uint8_t>(ptr(fighter)+0x80)==0,
          "stamina refills both layers and original recovery clears exhaustion");
    const auto before_auxiliary=live::hud_probe_metrics.stamina_checks;
    for(int ordinal=1;ordinal<=7;++ordinal){
        auto auxiliary=fighter;
        put(auxiliary,0x30,ordinal);
        put(auxiliary,0xb8,1000);put(auxiliary,0xbc,90000);put(auxiliary,0x80,uint8_t{0x40});
        for(unsigned frame=0;frame<100;++frame)stamina(auxiliary.data());
        check(live::Read<int>(ptr(auxiliary)+0xb8)==21000 && live::Read<int>(ptr(auxiliary)+0xbc)==90000 &&
              live::Read<uint8_t>(ptr(auxiliary)+0x80)==0x40,
              "auxiliary fighter retains original recovery and exhaustion");
    }
    check(live::hud_probe_metrics.stamina_checks==before_auxiliary,
          "700 auxiliary updates need no Training refill ownership probes");
    for(unsigned slot=0;slot<6;++slot){
        put(teams,0x20,uintptr_t{});
        put(teams,0x20+slot*sizeof(uintptr_t),ptr(roster));
        put(fighter,0x2c,static_cast<int>(slot));
        put(fighter,0xb8,110000);put(fighter,0xbc,125000);
        // Leave the native charge timer inactive with a positive duration.
        put(fighter,0x138,1.f);put(fighter,0x11c,150);
        for(unsigned frame=0;frame<4;++frame){
            stamina(fighter.data());
            check(live::Read<int>(ptr(fighter)+0xb8)==StaminaMaximum &&
                  live::Read<int>(ptr(fighter)+0xbc)==StaminaMaximum,
                  "each primary seat refills repeated native stamina spending");
        }
        put(teams,0x20+slot*sizeof(uintptr_t),uintptr_t{});
    }
    put(teams,0x20,ptr(roster));put(fighter,0x2c,0);
    put(fighter,0xb8,1000);put(fighter,0xbc,90000);put(fighter,0x80,uint8_t{0x40});
    live::tag_ready=true;live::tag_teams[0].suspended_actor=2;
    const auto before_reserve=live::hud_probe_metrics.stamina_checks;
    stamina(fighter.data());
    check(live::Read<int>(ptr(fighter)+0xb8)==1000 && live::hud_probe_metrics.stamina_checks==before_reserve,
          "suspended tag reserve still skips native and Training stamina");
    live::tag_teams[0].suspended_actor=-1;
    stamina(fighter.data());
    check(live::Read<int>(ptr(fighter)+0xb8)==StaminaMaximum,
          "newly activated tag fighter refills on the same update");
    live::tag_ready=false;
    put(fighter,0xb8,1000);put(fighter,0xbc,90000);put(fighter,0x80,uint8_t{0x40});
    TrainingPauseFixture::scene[0x80/8]=0;
    stamina(fighter.data());
    check(live::Read<int>(ptr(fighter)+0xb8)==1200 && live::Read<int>(ptr(fighter)+0xbc)==90000,
          "a stale battle scene cannot refill a live fighter");
    TrainingPauseFixture::scene[0x80/8]=ptr(clock);
    put(fighter,0x80,uint8_t{});
    for(auto preset:{HudPreset::Hidden,HudPreset::Essentials,HudPreset::Visible}){
        live::hud_settings.Apply(preset);
        put(fighter,0xb8,110000);put(fighter,0xbc,125000);
        check(!live::NativeStaminaNeedsRefill(fighter.data(),true) &&
              live::NativeStaminaNeedsRefill(fighter.data(),false),
              "native preflight skips healthy recovery but sees a spent blue bar");
        live::RefillFighterStamina(ptr(fighter),true);
        check(live::Read<int>(ptr(fighter)+0xbc)==125000,
              "nonexhausted stamina skips pre-tick ownership and refill");
        live::RefillFighterStamina(ptr(fighter));
        check(live::Read<int>(ptr(fighter)+0xb8)==StaminaMaximum &&
              live::Read<int>(ptr(fighter)+0xbc)==StaminaMaximum,
              "spent blue stamina refills independently of the HUD preset");
        check(!live::NativeStaminaNeedsRefill(fighter.data(),false),
              "native full bar needs no ownership validation or write");
    }
    live::resource_settings.Toggle(ResourceOption::Stamina);
    put(fighter,0xb8,110000);put(fighter,0xbc,125000);
    live::RefillFighterStamina(ptr(fighter));
    check(live::Read<int>(ptr(fighter)+0xb8)==110000 && live::Read<int>(ptr(fighter)+0xbc)==125000,
          "stamina Off leaves current and blue capacity to native consumption");
    live::resource_settings.Toggle(ResourceOption::Stamina);
    auto foreign=fighter;
    put(foreign,0xb8,123);
    live::RefillFighterStamina(ptr(foreign));
    check(live::Read<int>(ptr(foreign)+0xb8)==123,"foreign fighter with a copied entity identity is rejected");
    put(fighter,0xac,0);put(fighter,0xb8,123);
    live::RefillFighterStamina(ptr(fighter));
    check(live::Read<int>(ptr(fighter)+0xb8)==123,"KO fighter is left to native cleanup");
    const auto before_ko=live::hud_probe_metrics.stamina_checks;
    put(fighter,0x80,uint8_t{0x40});
    stamina(fighter.data());
    check(live::Read<int>(ptr(fighter)+0xb8)==323 && live::hud_probe_metrics.stamina_checks==before_ko,
          "the KO callback keeps the native path without probing a Training refill");
    for(unsigned mask=0;mask<4;++mask){
        live::resource_settings.mask=mask<<1;
        put(f::voltage,0x140,100);put(f::voltage,0x144,200);
        live::RefillVoltage();
        check(live::Read<int>(ptr(f::voltage)+0x140)==((mask&1)?7500:100) &&
              live::Read<int>(ptr(f::voltage)+0x144)==((mask&2)?7500:200),
              "all team combinations use the original voltage gain writer independently");
        check(live::Read<int>(ptr(f::voltage)+8)==0,"voltage refill does not call activation");
    }
    live::resource_settings.mask=1u<<unsigned(ResourceOption::Voltage1);
    const auto capped=live::hud_probe_metrics;
    for(unsigned frame=0;frame<600;++frame)live::RefillVoltage();
    check(live::hud_probe_metrics.voltage_checks==capped.voltage_checks+600 &&
          live::hud_probe_metrics.voltage_owner_checks==capped.voltage_owner_checks &&
          live::hud_probe_metrics.voltage_writes==capped.voltage_writes,
          "capped voltage frames use no battle-owner checks or native writes");
    put(f::voltage,0x140,7000);
    const auto valid_clock=TrainingPauseFixture::scene[0x80/8];
    TrainingPauseFixture::scene[0x80/8]=0;
    live::RefillVoltage();
    check(live::Read<int>(ptr(f::voltage)+0x140)==7000,"a stale battle cannot refill spent voltage");
    TrainingPauseFixture::scene[0x80/8]=valid_clock;
    put(f::voltage,8,3);
    live::RefillVoltage();
    check(live::Read<int>(ptr(f::voltage)+0x140)==7000,"active Burst preserves the native gauge");
    put(f::voltage,8,0);
    live::RefillVoltage();
    check(live::Read<int>(ptr(f::voltage)+0x140)==VoltageMaximum &&
          live::hud_probe_metrics.voltage_writes==capped.voltage_writes+1,
          "spent voltage in the current idle battle refills once");
    live::resource_settings={};live::RefillVoltage();
    check(live::Read<int>(ptr(f::voltage)+0x140)==7500,"disabling leaves current voltage intact");
    put(f::voltage,0x144,200);
    live::meter_settings[2]={MeterPreset::Empty,true};
    live::meter_settings[3]={MeterPreset::Full,true};
    live::RefillVoltage();
    check(live::Read<int>(ptr(f::voltage)+0x140)==0 &&
          live::Read<int>(ptr(f::voltage)+0x144)==VoltageMaximum &&
          !live::meter_settings[2].pending && !live::meter_settings[3].pending,
          "team voltage presets apply signed native gain once without entering Burst");
    auto burst=reinterpret_cast<live::Unary>(memory+0x8ed70);
    put(f::voltage,8,3);put(f::voltage,0x10,0);put(f::voltage,0x20,base+0x7d4740);
    put(f::voltage,0x28,1);put(f::voltage,0x2c,0.f);put(f::voltage,0x34,1.f);put(f::voltage,0x38,3.f);
    put(f::battle_state,0x5c,-1);
    f::cleanup_count=0;
    burst(f::voltage.data());
    check(live::Read<float>(ptr(f::voltage)+0x2c)==1.f,"Burst Off advances the actual native timer");
    live::resource_settings.Toggle(ResourceOption::Burst);
    TrainingPauseFixture::scene[0x80/8]=0;
    burst(f::voltage.data());
    check(live::Read<float>(ptr(f::voltage)+0x2c)==2.f &&
          live::Read<float>(ptr(f::voltage)+0x34)==1.f,
          "Burst On cannot hold a timer from a stale battle scene");
    TrainingPauseFixture::scene[0x80/8]=valid_clock;
    put(f::voltage,0x2c,1.f);
    for(int i=0;i<8;++i)burst(f::voltage.data());
    check(live::Read<float>(ptr(f::voltage)+0x2c)==1.f &&
          live::Read<float>(ptr(f::voltage)+0x34)==1.f &&
          f::cleanup_count==0,"Burst On holds elapsed time and restores the native step");
    live::resource_settings.Toggle(ResourceOption::Burst);
    burst(f::voltage.data());burst(f::voltage.data());
    check(f::cleanup_count==1 && live::Read<int>(ptr(f::voltage)+8)==0,
          "Burst Off resumes expiry and reaches the cleanup boundary exactly once");
    using Spend=void(__attribute__((sysv_abi))*)(void*,int);
    auto spend=JStarsGuest::Cast<Spend>(memory+0x8f310);
    for(unsigned hz:{30u,60u}){
        put(f::voltage,8,3);put(f::voltage,0x10,0);
        put(f::voltage,0x28,1);put(f::voltage,0x2c,1.f);put(f::voltage,0x30,1.f);
        put(f::voltage,0x34,1.f/hz);put(f::voltage,0x38,40.f);
        spend(f::voltage.data(),3);
        check(live::Read<float>(ptr(f::voltage)+0x2c)==1.f,
              "ultimate charge is owned by the active native Burst team");
        spend(f::voltage.data(),2);
        check(live::Read<float>(ptr(f::voltage)+0x2c)==16.f &&
              live::Read<float>(ptr(f::voltage)+0x30)==16.f,
              "Infinite Burst Off consumes native ultimate charge at either frame rate");
        put(f::voltage,0x2c,1.f);put(f::voltage,0x30,1.f);
        live::resource_settings.Toggle(ResourceOption::Burst);
        for(int use=0;use<4;++use){spend(f::voltage.data(),2);burst(f::voltage.data());}
        check(live::Read<float>(ptr(f::voltage)+0x2c)==1.f &&
              live::Read<float>(ptr(f::voltage)+0x30)==1.f &&
              live::Read<float>(ptr(f::voltage)+0x34)==1.f/hz,
              "Infinite Burst preserves ultimate charge and timer through repeated uses");
        auto foreign_voltage=f::voltage;
        spend(foreign_voltage.data(),2);
        check(live::Read<float>(ptr(foreign_voltage)+0x2c)==16.f &&
              live::Read<float>(ptr(foreign_voltage)+0x30)==16.f,
              "Infinite Burst does not protect a foreign voltage owner");
        TrainingPauseFixture::scene[0x80/8]=0;
        spend(f::voltage.data(),2);
        check(live::Read<float>(ptr(f::voltage)+0x2c)==16.f &&
              live::Read<float>(ptr(f::voltage)+0x30)==16.f,
              "Infinite Burst does not protect an expired Training scene");
        TrainingPauseFixture::scene[0x80/8]=valid_clock;
        live::resource_settings.Toggle(ResourceOption::Burst);
        spend(f::voltage.data(),2);
        check(live::Read<float>(ptr(f::voltage)+0x2c)==31.f &&
              live::Read<float>(ptr(f::voltage)+0x30)==31.f,
              "turning Infinite Burst Off resumes native ultimate charge consumption");
    }
    put(f::voltage,8,0);put(f::voltage,0x28,0);
    auto support_tick=reinterpret_cast<live::Unary>(memory+0x55770);
    auto ready=JStarsGuest::Cast<int(__attribute__((sysv_abi))*)(void*)>(memory+0x55d00);
    auto remaining=JStarsGuest::Cast<float(__attribute__((sysv_abi))*)(void*)>(memory+0x55d50);
    support_tick(support.data());
    check(!ready(support.data()) && remaining(support.data())>9.f,
          "support cooldown Off advances the original timer and blocks a new call");
    live::resource_settings.Toggle(ResourceOption::SupportCooldown);
    auto foreign_support=support;
    support_tick(foreign_support.data());
    check(!ready(foreign_support.data()) && remaining(foreign_support.data())>9.f,
          "support component with a copied owner is rejected by the registry check");
    put(teams,0x9c,-1);
    support_tick(support.data());
    check(!ready(support.data()) && remaining(support.data())>9.f,
          "a registered component outside both support slots keeps its cooldown");
    put(teams,0xdc,0);
    support_tick(support.data());
    check(ready(support.data()) && remaining(support.data())==0.f &&
          live::Read<int>(ptr(support)+0x38)==0 && live::Read<float>(ptr(support)+0x5c)==2.f,
          "owned support expires via native reset, enables the next call and preserves secondary timer");
    put(support,0x38,1);put(support,0x48,10.f);
    live::resource_settings.Toggle(ResourceOption::SupportCooldown);
    support_tick(support.data());
    check(!ready(support.data()) && remaining(support.data())>9.f,
          "disabling the option restores a full cooldown for subsequent uses");
    live::session.Leave();live::resource_settings.mask=15;
    put(f::voltage,0x140,100);live::RefillVoltage();
    check(live::Read<int>(ptr(f::voltage)+0x140)==100,"normal battle rejects enabled Training resource settings");
    put(f::voltage,8,3);put(f::voltage,0x10,0);put(f::voltage,0x28,1);
    put(f::voltage,0x2c,1.f);put(f::voltage,0x30,1.f);put(f::voltage,0x38,40.f);
    spend(f::voltage.data(),2);
    check(live::Read<float>(ptr(f::voltage)+0x2c)==16.f &&
          live::Read<float>(ptr(f::voltage)+0x30)==16.f,
          "normal battle consumes ultimate charge even with saved Training settings");
    live::resource_settings.Toggle(ResourceOption::SupportCooldown);
    support_tick(support.data());
    check(!ready(support.data()) && remaining(support.data())>9.f,
          "normal battle retains the original support cooldown");
    tx.Rollback();
    live::token={};live::enabled=false;live::base=0;live::resource_settings={};live::diagnostic_output=true;
}
