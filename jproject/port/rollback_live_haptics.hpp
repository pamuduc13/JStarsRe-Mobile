// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_haptic_hooks.hpp"
#include "rollback_live_output.hpp"
#include "rollback_world_writers.hpp"

namespace JStarsRollback::LiveOutput::NativeHaptics {

using Motor=WorldWriters::Guard<0x350010,void,void*,const void*>;
using Constructor=WorldWriters::Guard<0x2724b0,void,void*,int>;
using Destructor=WorldWriters::Guard<0x34f030,void,void*>;
using ForcedOutput=WorldWriters::Guard<0x85220,void,void*>;
using Lookup=void* (__attribute__((sysv_abi)) *)(int);
using Enabled=int (__attribute__((sysv_abi)) *)(void*);
inline uintptr_t title{};
inline Lookup resolve_device{};
inline Enabled vibration_enabled{};

struct DeviceEpisode {
    uintptr_t device{};
    uint64_t generation{};
};
inline std::array<DeviceEpisode,16> devices;
inline std::mutex device_lifetime;
inline uint64_t next_generation{};

struct OutputRoute {
    int player;
    bool check_enabled;
    inline static thread_local const OutputRoute* current{};
    const OutputRoute* previous=current;

    OutputRoute(const void* input,bool gated) noexcept
        :player(WorldWriters::Code::CopyField<int>(input,8)),check_enabled(gated){current=this;}
    ~OutputRoute(){current=previous;}
};

inline void __attribute__((sysv_abi)) Construct(void* device,int slot) {
    const auto address=uintptr_t(device);
    std::lock_guard lock(device_lifetime);
    const auto existing=std::ranges::find(devices,address,&DeviceEpisode::device);
    if(existing!=devices.end())*existing={};
    Constructor::original(device,slot);
    const auto empty=std::ranges::find(devices,uintptr_t{},&DeviceEpisode::device);
    if(empty!=devices.end()&&next_generation!=UINT64_MAX)*empty={address,++next_generation};
}

inline void __attribute__((sysv_abi)) Destroy(void* device) {
    {
        std::lock_guard lock(device_lifetime);
        const auto existing=std::ranges::find(devices,uintptr_t(device),&DeviceEpisode::device);
        if(existing!=devices.end())*existing={};
    }
    Destructor::original(device);
}

inline void Deliver(const Intent& intent) noexcept {
    std::lock_guard lock(device_lifetime);
    const auto stored=std::ranges::find(devices,intent.owner,&DeviceEpisode::device);
    if(stored==devices.end()||stored->generation!=intent.generation)return;
    auto* device=resolve_device(intent.arguments[0]);
    if(uintptr_t(device)==intent.owner&&(!intent.arguments[1]||vibration_enabled(device)))
        Motor::original(device,intent.vectors[0].data());
}

inline void __attribute__((sysv_abi)) Envelope(void* device,const void* motors) {
    const auto caller=uintptr_t(__builtin_return_address(0));
    const auto* route=OutputRoute::current;
    if(route&&(caller==title+0x851db||caller==title+0x85252)&&Journal::Active()){
        Intent intent{&Deliver,uintptr_t(device),{route->player,route->check_enabled,0,0}};
        {
            std::lock_guard lock(device_lifetime);
            const auto stored=std::ranges::find(devices,intent.owner,&DeviceEpisode::device);
            if(stored!=devices.end()&&route->player>=0&&route->player<4&&motors){
                intent.generation=stored->generation;
                std::memcpy(intent.vectors[0].data(),motors,3*sizeof(float));
            }
        }
        if(intent.generation){Journal::Record(intent);return;}
        if(Journal::Replaying())return;
    }
    Motor::original(device,motors);
}

inline void __attribute__((sysv_abi)) Gated(void* input) {
    if(!Journal::Active()){HapticHooks::Process(input);return;}
    const OutputRoute route(input,true);
    HapticHooks::original(input);
}

inline void __attribute__((sysv_abi)) Forced(void* input) {
    if(!Journal::Active()){ForcedOutput::original(input);return;}
    const OutputRoute route(input,false);
    ForcedOutput::original(input);
}

template<class Hook>
inline void PrepareCall(uintptr_t image,size_t size,uintptr_t entry,const char* prefix,
                        size_t before_call,uintptr_t callee,typename Hook::Function wrapper){
    const auto verified=JStarsMods::Hex(prefix);
    Bytes bridge(verified.begin(),verified.begin()+before_call);
    const auto call=JStarsMods::Hex("ff1502000000eb08");
    bridge.insert(bridge.end(),call.begin(),call.end());
    const auto at=bridge.size();
    bridge.resize(at+sizeof(callee));
    std::memcpy(bridge.data()+at,&callee,sizeof(callee));
    WorldWriters::Jump(bridge,image+entry+verified.size());
    Hook::PrepareRelocated(image,size,prefix,"rollback:haptic-native-owner",std::move(bridge),wrapper);
}

inline void Prepare(uintptr_t image,size_t size){
    using WorldWriters::Code::RequireCode;
    using JStarsMods::Hex;
    title=image;
    RequireCode(image,size,0x851d6,Hex("e835ae2c0080a36c030000fd"));
    RequireCode(image,size,0x8524d,Hex("e8bead2c0080a36c030000fd"));
    RequireCode(image,size,0x34ff80,Hex("8b87c8020000c3"));
    RequireCode(image,size,0x5892d0,Hex("0000803f"));
    resolve_device=JStarsGuest::Cast<Lookup>(image+0x3d040);
    vibration_enabled=JStarsGuest::Cast<Enabled>(image+0x34ff80);
    HapticHooks::Prepare(image,size,&Gated);
    PrepareCall<ForcedOutput>(image,size,0x85220,"554889e54156534889fb8b7b08e80e7efbff",13,image+0x3d040,&Forced);
    PrepareCall<Constructor>(image,size,0x2724b0,"554889e553504889fbe8f2c90d00",9,image+0x34eeb0,&Construct);
    Destructor::Prepare(image,size,"554889e541574156534883ec184889fb","rollback:haptic-device-retire",&Destroy);

    // Replace the PC-relative load of the verified 1.0 constant with a
    // register move. The resumed body overwrites rax before reading it.
    auto motor=Hex("c5f857c0c5fa5f4e04b80000803fc5f96ed0");
    WorldWriters::Jump(motor,image+0x350021);
    Motor::PrepareRelocated(image,size,"c5f857c0c5fa5f4e04c5fa1015af922300","rollback:confirmed-native-vibration",
                           std::move(motor),&Envelope);
}

}
