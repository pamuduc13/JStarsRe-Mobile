// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_hooks.hpp"
#include "latency_trace.hpp"
#include <cstring>

namespace JStarsNativeInputLatency {
inline uintptr_t base{};
inline JStarsTraining::EntryHook publisher_hook;
struct PublisherContext {uintptr_t object{};int counter=-1;};
inline thread_local PublisherContext publisher;
template<class T>inline T Field(uintptr_t address,size_t offset){
    T value{};std::memcpy(&value,reinterpret_cast<const void*>(address+offset),sizeof(value));return value;
}
inline bool Readable(uintptr_t address,size_t bytes){
    MEMORY_BASIC_INFORMATION region{};
    return address && VirtualQuery(reinterpret_cast<const void*>(address),&region,sizeof(region)) &&
        region.State==MEM_COMMIT && !(region.Protect&(PAGE_GUARD|PAGE_NOACCESS)) &&
        address>=reinterpret_cast<uintptr_t>(region.BaseAddress) &&
        bytes<=region.RegionSize-(address-reinterpret_cast<uintptr_t>(region.BaseAddress));
}
// The publisher counter is a native local accepted-publication ordinal. It is
// not proven to be a simulation frame or a cross-peer packet identifier.
inline void __attribute__((sysv_abi)) Publish(void* object){
    using Fn=void(__attribute__((sysv_abi))*)(void*);
    const auto original=JStarsGuest::Cast<Fn>(publisher_hook.Original());
    if(!JStarsLatency::enabled.load(std::memory_order_relaxed)){original(object);return;}
    const auto address=reinterpret_cast<uintptr_t>(object);
    if(!Readable(address,0x808)){original(object);return;}
    struct Restore {PublisherContext before=publisher;~Restore(){publisher=before;}} restore;
    publisher={address,Field<int>(address,0x7d8)};
    JStarsLatency::Record("native_publish_begin",address,publisher.counter,Field<int>(address,0x7f0));
    original(object);
    JStarsLatency::Record("native_publish_end",address,Field<int>(address,0x7d8),Field<int>(address,0x7e8));
}
inline void Packet(const char* kind,const void* packet,int64_t id){
    if(!JStarsLatency::enabled.load(std::memory_order_relaxed) || !packet)return;
    const auto address=reinterpret_cast<uintptr_t>(packet);
    const auto stamp=JStarsLatency::Stamp();
    JStarsLatency::Record(kind,id,Field<uint32_t>(address,0),Field<uint32_t>(address,4),stamp);
}
inline void NetworkPacket(const void* packet,uintptr_t caller){
    if(!JStarsLatency::enabled.load(std::memory_order_relaxed) || !packet)return;
    const auto stamp=JStarsLatency::Stamp();const auto address=reinterpret_cast<uintptr_t>(packet);
    JStarsLatency::Record("native_packet_network",publisher.counter,Field<uint32_t>(address,0),Field<uint32_t>(address,4),stamp);
    JStarsLatency::Record("native_packet_context",publisher.object,caller,publisher.counter,stamp);
}
// Observe the existing input callback's return boundary before Re:+ extension
// bits are consumed. A paused/blocked early return may retain older commands;
// this deliberately does not claim that an action or simulation frame ran.
inline void InputReturn(const void* state){
    if(!JStarsLatency::enabled.load(std::memory_order_relaxed) || !state)return;
    const auto address=reinterpret_cast<uintptr_t>(state);
    const auto stamp=JStarsLatency::Stamp();
    const auto actor=Field<int>(address,0xc),source=Field<int>(address,0x10),route=Field<int>(address,0x14);
    JStarsLatency::Record("native_input_return",actor,Field<uint32_t>(address,0x1c),Field<uint8_t>(address,0x36c),stamp);
    JStarsLatency::Record("native_input_route",actor,route,source,stamp);
    if(route==2 && source>=0 && source<4 && base){
        const auto config=Field<uintptr_t>(base,0x7e4fe8);
        const size_t offset=0xd0+size_t(source)*0x94;
        if(Readable(config+offset,sizeof(int)))
            JStarsLatency::Record("native_cache_index",actor,Field<int>(config,offset),source,stamp);
    }
}
inline void Prepare(uintptr_t address,size_t size,bool online){
    if(!JStarsLatency::enabled.load(std::memory_order_relaxed))return;
    base=address;
    if(!online)return;
    auto patch=publisher_hook.Prepare(address,size,0x2e9200,
        JStarsMods::Hex("554889e541574156534883ec184889fb"),JStarsGuest::Address(&Publish));
    patch.owner="diagnostic:native-input-publication";JStarsMods::plan.patches.push_back(std::move(patch));
}
}
