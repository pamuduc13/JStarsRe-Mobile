// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_clock.hpp"
#include <array>
#include <vector>

namespace TrainingClockFixture {
inline int rate=30;
inline std::array<uint32_t,4> result{};
inline std::vector<int> end_events;
inline std::vector<std::pair<int,std::array<int,5>>> hud;
inline int __attribute__((sysv_abi)) Rate(){return rate;}
inline void* __attribute__((sysv_abi)) Result(){return result.data();}
inline void* __attribute__((sysv_abi)) NoHud(void*){return nullptr;}
inline void __attribute__((sysv_abi)) End(int id){end_events.push_back(id);}
inline void __attribute__((sysv_abi)) Hud(void*,int id,const int* values){
    std::array<int,5> copy;std::copy_n(values,5,copy.begin());hud.emplace_back(id,copy);
}
}
template<class Check> void TestNativeClock(unsigned char* memory,Check check) {
    using namespace JStarsTraining;
    using namespace TrainingClockFixture;
    auto initialize=JStarsGuest::Cast<NativeClockInitialize>(memory+0xb0ce0);
    using Advance=void(__attribute__((sysv_abi))*)(void*,void*);
    auto advance=JStarsGuest::Cast<Advance>(memory+0xb0ff0);
    using Display=void(__attribute__((sysv_abi))*)(void*);
    auto display=JStarsGuest::Cast<Display>(memory+0xb1190);
    constexpr size_t vtable_rva=0x7b99f0;
    auto vtable=reinterpret_cast<uintptr_t>(memory)+vtable_rva;
    alignas(32) std::array<std::byte,0x68> clock{};
    auto put=[&](size_t o,const auto& n){std::memcpy(clock.data()+o,&n,sizeof(n));};
    auto read=[&]<class T>(size_t o){T n;std::memcpy(&n,clock.data()+o,sizeof(n));return n;};
    for(int hz:{30,60}) {
        rate=hz;clock.fill(std::byte{});put(0,vtable);put(8,int{15});
        result.fill(0);end_events.clear();hud.clear();
        initialize(clock.data(),clock.data()+0x18,120);
        check(read.template operator()<uint32_t>(0x18)==120u*hz &&
              read.template operator()<uint32_t>(0x20)==120 &&
              read.template operator()<uint32_t>(0x2c)==0,"native limited match budget initialized at live rate");
        for(int i=0;i<hz*2;++i)advance(clock.data(),clock.data()+0x30);
        check(read.template operator()<uint32_t>(0x50)==118 &&
              read.template operator()<uint32_t>(0x38)==2 && end_events.empty(),
              "original match timer advances in real seconds at 30 and 60 Hz");
        Session session;auto unchanged=clock;
        check(!EnableUnlimitedClock(session,{},clock,vtable,initialize) && clock==unchanged,
              "normal battle clock cannot be changed by Training adapter");
        session.SelectFreeBattle(2);session.BeginLoad();
        auto token=session.AttachBattle(reinterpret_cast<uintptr_t>(clock.data()));
        auto wrong=token;wrong.owner++;
        check(!EnableUnlimitedClock(session,wrong,clock,vtable,initialize) && clock==unchanged,
              "foreign clock token rejected");
        check(!EnableUnlimitedClock(session,token,std::span(clock).first(0x64),vtable,initialize),
              "short clock object rejected");
        check(!EnableUnlimitedClock(session,token,clock,vtable+8,initialize),"wrong clock vtable rejected");
        put(8,int{14});check(!EnableUnlimitedClock(session,token,clock,vtable,initialize),"wrong component rejected");put(8,int{15});
        check(EnableUnlimitedClock(session,token,clock,vtable,initialize),"Training invokes native unlimited budget path");
        check(read.template operator()<uint32_t>(0x2c)==1 &&
              std::memcmp(unchanged.data(),clock.data(),0x18)==0 &&
              std::memcmp(unchanged.data()+0x30,clock.data()+0x30,0x38)==0,
              "only original budget subobject changes");
        display(clock.data());
        check(!hud.empty() && hud[0].first==0x17 && hud[0].second[2]==1,
              "original HUD receives unlimited display flag");
        for(int i=0;i<hz*180;++i)advance(clock.data(),clock.data()+0x30);
        check(result[0]==0 && result[1]==0 && end_events.empty(),
              "native unlimited budget does not publish timeout past original limit");
        check(read.template operator()<uint32_t>(0x38)==182 &&
              read.template operator()<uint32_t>(0x34)==182u*hz,
              "unlimited budget preserves actual elapsed-time updates");
        session.Leave();unchanged=clock;
        check(!EnableUnlimitedClock(session,token,clock,vtable,initialize) && clock==unchanged,
              "stale session cannot mutate clock");
        // An independent normal match must still expire through original code.
        clock.fill(std::byte{});put(0,vtable);put(8,int{15});result.fill(0);end_events.clear();
        initialize(clock.data(),clock.data()+0x18,1);
        for(int i=0;i<hz;++i)advance(clock.data(),clock.data()+0x30);
        check(result[0]==4 && result[1]==2 && end_events==std::vector<int>{1,2},
              "ordinary native timeout and both end notifications preserved");
        check(read.template operator()<uint32_t>(0x50)==0,"native remaining time clamps to zero");
    }
}
