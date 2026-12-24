// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_health_hooks.hpp"
#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace JStarsRollback::LiveBattleTrace {
namespace Health = JStarsRollbackHealthHooks::Detail;

struct Fighter {
    uint32_t slot{}, character{};
    std::array<uint32_t,8> input{};
    std::array<uint32_t,3> position{};
    uint32_t action{}, hp{}, stamina{};
    std::array<uint32_t,4> rng{};
    std::array<uint32_t,3> wire{};
    uint32_t steering_basis{};
    bool has_basis{};
    bool has_wire{};
};
struct Sample {
    uint64_t match{};
    uint32_t tick{}, clock{}, count{};
    std::array<Fighter,4> fighters{};
};

// Match sampling reads native components and writes one line per fighter
// per frame. Only enable it for an explicit diagnostic capture.
inline const bool enabled=[] {
    const auto* value=std::getenv("JSTARS_BATTLE_SAMPLE");
    return value && value[0]=='1' && value[1]=='\0';
}();

inline uintptr_t image{};
inline bool (*read_steering_basis)(uint32_t seat,uint32_t& value) noexcept{};
inline std::array<Sample,256> pending{};
inline std::atomic<unsigned> written{}, read{}, missed{};
inline std::atomic_flag collecting = ATOMIC_FLAG_INIT;

// These are read-only observations of guest allocations. A disappearing
// component skips a row. Never retain a native pointer between battle ticks.
template<class T>
inline bool Copy(uintptr_t object,size_t offset,T& out) noexcept {
    if (!object || offset>UINTPTR_MAX-object || sizeof(out)>UINTPTR_MAX-(object+offset)) return false;
    SIZE_T size{};
    return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(object+offset),
                             &out,sizeof(out),&size) && size==sizeof(out);
}
template<class T=uint32_t,size_t N>
inline T Field(const std::array<uint8_t,N>& bytes,size_t offset) noexcept {
    T value;
    std::memcpy(&value,bytes.data()+offset,sizeof(value));
    return value;
}
inline bool ReadFighter(uintptr_t base, uintptr_t record,unsigned slot,Fighter& result,
                        uintptr_t battle, uintptr_t config) noexcept {
    uintptr_t owner{}, table{};
    uint32_t capacity{},actor{};
    std::array<uintptr_t,7> components{};
    if (!Copy(record,8,owner) || !Copy(owner,8,actor) || actor>=24 ||
        !Copy(owner,0x20,capacity) || (capacity>>1)<components.size() ||
        !Copy(owner,0x18,table) || !Copy(table,0,components)) return false;
    std::array<uint8_t,0x2b8> fighter{};
    std::array<uint8_t,0x4f8> controller{};
    std::array<uint8_t,0xa0> transform{};
    std::array<uint8_t,0x598> model{};
    if (!Copy(components[6],0,fighter) || !Copy(components[1],0,controller) ||
        !Copy(components[0],0,transform) || !Copy(components[3],0,model)) return false;
    if (Field<uintptr_t>(fighter,0)!=base+Health::FighterVtableRva ||
        Field<uintptr_t>(fighter,0x20)!=components[6] || Field<uintptr_t>(fighter,0x10)!=owner ||
        Field(fighter,0x30)!=0 || Field(fighter,0x28)>1 || !Field(fighter,0xb4) ||
        Field<uintptr_t>(transform,0)!=base+0x7b1840 || Field<uintptr_t>(model,0)!=base+0x7b1340 ||
        Field<uintptr_t>(model,0x10)!=owner || Field<uintptr_t>(controller,0)!=base+0x7b1e20 ||
        Field<uintptr_t>(controller,0x200)!=base+0x7b2fb0 || Field<uintptr_t>(controller,0x10)!=owner ||
        Field(controller,0x20c)!=actor) return false;
    result.slot=slot;
    result.character=Field(fighter,0x3c);
    std::memcpy(result.input.data(),controller.data()+0x21c,16);
    std::memcpy(result.input.data()+4,controller.data()+0x4e8,16);
    std::memcpy(result.position.data(),transform.data()+0x90,12);
    result.action=Field(model,0x594);
    result.hp=Field(fighter,0xac);
    result.stamina=Field(fighter,0xb8);
    std::memcpy(result.rng.data(),fighter.data()+0x2a8,16);
    const uint32_t source=Field(controller,0x210);
    uint32_t seat{};
    if (Field(controller,0x214)==2 && source<4 && Copy(config,0xd0+source*0x94,seat) && seat<4) {
        result.has_wire=Copy(battle,0x168+seat*20,result.wire);
        if (result.has_wire && read_steering_basis)
            result.has_basis=read_steering_basis(seat,result.steering_basis);
    }
    uintptr_t final_owner{},final_table{};
    return Copy(record,8,final_owner) && final_owner==owner &&
           Copy(owner,0x18,final_table) && final_table==table;
}
inline void Collect(uint64_t match,uint32_t tick,const void* battle) noexcept {
    if (!enabled || !match || !battle) return;
    if (collecting.test_and_set(std::memory_order_acquire)) { ++missed; return; }
    struct Release { ~Release(){ collecting.clear(std::memory_order_release); } } release;
    const auto w=written.load(std::memory_order_relaxed);
    if (w-read.load(std::memory_order_acquire)>=pending.size()) { ++missed; return; }
    Health::Binding scene{};
    if (!Health::ResolveScene(image,scene)) return;
    auto& sample=pending[w%pending.size()];
    sample={};
    sample.match=match;
    sample.tick=tick;
    uintptr_t config{};
    std::array<uintptr_t,4> records{};
    if (!Copy(scene.clock,0x34,sample.clock) || !Copy(scene.teams,0x20,records)) return;
    Copy(image,0x7e4fe8,config);
    for (unsigned slot=0;slot<records.size();++slot) {
        Fighter f{};
        if (ReadFighter(image,records[slot],slot,f,uintptr_t(battle),config))
            sample.fighters[sample.count++]=f;
    }
    if (sample.count) written.store(w+1,std::memory_order_release);
}
template<size_t N>
inline auto Hex(const std::array<uint32_t,N>& words) noexcept {
    constexpr char alphabet[]="0123456789abcdef";
    std::array<char,8*N+1> buffer{};
    size_t offset{};
    for (auto word:words) for (int shift=28;shift>=0;shift-=4) buffer[offset++]=alphabet[(word>>shift)&15];
    return buffer;
}
inline void Drain(FILE* log=stderr) noexcept {
    if (!enabled) return;
    unsigned r=read.load(std::memory_order_relaxed);
    const unsigned limit=written.load(std::memory_order_acquire);
    for (;r!=limit;++r) {
        const auto& sample=pending[r%pending.size()];
        for (unsigned i=0;i<sample.count;++i) {
            const auto& f=sample.fighters[i];
            std::fprintf(log,"JRE_BATTLE_SAMPLE match=%llu tick=%u slot=%u character=%u input=%s position=%s action=%08x hp=%08x stamina=%08x rng=%s clock=%u wire=%s basis=%s\n",
                static_cast<unsigned long long>(sample.match),sample.tick,f.slot,f.character,Hex(f.input).data(),
                Hex(f.position).data(),f.action,f.hp,f.stamina,Hex(f.rng).data(),sample.clock,
                f.has_wire?Hex(f.wire).data():"-", f.has_basis?Hex(std::array{f.steering_basis}).data():"-");
        }
        read.store(r+1,std::memory_order_release);
    }
    if (auto lost=missed.exchange(0)) std::fprintf(log,"JRE_BATTLE_SAMPLE_GAP count=%u\n",lost);
}
}
