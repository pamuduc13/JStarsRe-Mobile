// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "auto_lock_on.hpp"
#include "battle_camera_speed.hpp"
#include "replus_jump_startup.hpp"
#include "native_input_latency.hpp"

namespace JStarsAutoLockControls {
using JStarsMotionProbe::Field;
inline uintptr_t base{};
inline JStarsTraining::EntryHook packet_hook;
inline JStarsTraining::EntryHook network_packet_hook;
// Compatibility for older launch entry points. SELECT no longer has an
// Auto-Lock action; the native packet and native camera remain authoritative.
inline void (*observe_select)(int,bool){};
struct Packet {
    uint32_t commands{};
    uint8_t left_x{127},left_y{127},right_x{127},right_y{127};
};
static_assert(sizeof(Packet)==8);
inline constexpr uint32_t Guard=1u<<8, Directions=0xf;
struct Seat { int actor{-1}; };
inline std::array<Seat,4> seats{};
inline bool ActiveActor(int actor,int player,uint64_t pair) {
    if(static_cast<unsigned>(actor)>=24||static_cast<unsigned>(player)>=seats.size())return false;
    if(!pair)return true;
    const auto decode=[&](unsigned shift){return static_cast<int>((pair>>shift)&0xfff)-1;};
    return actor!=decode(12) && actor!=decode(36);
}
inline void Remap(Packet& packet,int actor,int player,unsigned,bool,uintptr_t source=0) {
    if(static_cast<unsigned>(player)>=seats.size()||static_cast<unsigned>(actor)>=24)return;
    auto& seat=seats[player];
    if(seat.actor!=actor){JStarsAutoLock::ClearCameraMotion(seat.actor);seat.actor=actor;}
    const float x=(static_cast<int>(packet.right_x)*2.f/255.f)-1.f;
    const float y=(static_cast<int>(packet.right_y)*2.f/255.f)-1.f;
    JStarsAutoLock::ObserveCameraMotion(actor,source,std::max(std::abs(x),std::abs(y))>.25f);
    // Observation only: preserve all command bits and both sticks, including
    // camera inversion, Guard+LS sidesteps, SELECT, replay and online packets.
}
inline const void* SelectStepBranch(const void*) { return nullptr; }
using Build=void (__attribute__((sysv_abi)) *)(Packet*,uintptr_t,const void*,const void*,const void*);
inline uint32_t Buttons(const void* device){
    using Get=uint32_t(__attribute__((sysv_abi))*)(const void*);
    return JStarsGuest::Cast<Get>(base+0x34fc80)(device);
}
inline uint32_t WithoutBoundDpad(uint32_t commands,const void* stock_bindings){
    // Suppress original D-pad communication slots in Tag. A rebound normal or
    // chord may still use the D-pad in an unrelated slot, even on the same key.
    for(unsigned i=0;i<JStarsBattleButtons::Bindings{}.size();++i)
        if(Field<uint32_t>(stock_bindings,i*4)&JStarsBattleButtons::NativeDpad)commands&=~(1u<<i);
    return commands;
}
inline void __attribute__((noinline,sysv_abi)) BuildPacket(Packet* packet,uintptr_t unused,
        const void* device,const void* bindings,const void* options) {
    const auto original=JStarsGuest::Cast<Build>(packet_hook.Original());
    const auto caller=reinterpret_cast<uintptr_t>(__builtin_return_address(0))-base;
    if(caller!=0x84f3e||!packet||!device||!options){
        original(packet,unused,device,bindings,options);return;
    }
    const auto state=reinterpret_cast<uintptr_t>(options)-0x37c;
    // 84f39 passes both fields of the same live 84e20 input object.
    if(reinterpret_cast<uintptr_t>(bindings)!=state+0x2f8){
        original(packet,unused,device,bindings,options);return;
    }
    const int player=Field<int>(reinterpret_cast<void*>(state),8);
    const int actor=Field<int>(reinterpret_cast<void*>(state),0xc);
    const int route=Field<int>(reinterpret_cast<void*>(state),0x14);
    JStarsBattleButtons::Bindings effective;
    const void* selected=bindings;
    uint32_t buttons=0;
    const bool local_action=route==1 && !JStarsNetworkInput::enabled &&
        !JStarsGalleryReplayInput::Playing() && unsigned(player)<4;
    if(local_action){
        buttons=Buttons(device);
        selected=JStarsBattleButtons::SelectBindings(bindings,effective,JStarsBattleControls::Get(player),
            buttons,JStarsLatency::replus_guard_priority);
    }
    original(packet,unused,device,selected,options);
    if(local_action && (buttons&JStarsBattleButtons::NativeDpad) &&
       JStarsTraining::Live::OwnsBattleTagPad(player))
        packet->commands=WithoutBoundDpad(packet->commands,bindings);
    JStarsNativeInputLatency::Packet("native_packet_local",packet,actor);
    if(!JStarsAutoLock::Configured() || !JStarsAutoLock::PlayerEnabled(player)){
        JStarsAutoLock::ClearCameraMotion(actor);return;
    }
    // Online publication uses the distinct native 85ac0 builder. Do not spend
    // a queued request on this actor-local/offline producer.
    if(JStarsNetworkInput::enabled)return;
    if(route!=1||
       !ActiveActor(actor,player,JStarsTraining::Live::tag_active_pair.load(std::memory_order_acquire))||
       !JStarsAutoLock::Gameplay()){
        JStarsAutoLock::ClearCameraMotion(actor);return;
    }
    Remap(*packet,actor,player,Field<unsigned>(options,0),false,state);
}
using NetworkBuild=void (__attribute__((sysv_abi)) *)(Packet*,const void*,const void*);
inline bool NetworkTagOwnsDpad(){
    if(!JStarsNetworkInput::tag_enabled)return false;
    const auto pair=JStarsTraining::Live::tag_active_pair.load(std::memory_order_acquire);
    if(!pair)return false;
    using Slots=void(__attribute__((sysv_abi))*)(int*,int*);
    using Resolve=int(__attribute__((sysv_abi))*)(int,int);
    using Flag=int(__attribute__((sysv_abi))*)(int);
    int local_slot=-1;JStarsGuest::Cast<Slots>(base+0x3c370)(&local_slot,nullptr);
    if(local_slot<0)return false;
    const int actor=JStarsGuest::Cast<Resolve>(base+0x3b740)(local_slot,0);
    const auto decode=[&](unsigned shift){return int((pair>>shift)&0xfff)-1;};
    const bool owns=(actor==decode(0)&&decode(12)>=0)||(actor==decode(24)&&decode(36)>=0);
    return owns && !JStarsGuest::Cast<Flag>(base+0x3c5a0)(0) &&
        !JStarsGuest::Cast<Flag>(base+0x3c5a0)(1);
}
inline void __attribute__((noinline,sysv_abi)) BuildNetworkPacket(Packet* packet,
        const void* device,const void* bindings){
    const auto original=JStarsGuest::Cast<NetworkBuild>(network_packet_hook.Original());
    const auto caller=reinterpret_cast<uintptr_t>(__builtin_return_address(0))-base;
    struct ObserveOnReturn {
        const Packet* packet;uintptr_t caller;
        ~ObserveOnReturn(){if(caller==0x2e91de || caller==0x2e9277)JStarsNativeInputLatency::NetworkPacket(packet,caller);}
    } observation{packet,caller};
    if(!JStarsNetworkInput::enabled || !packet || !device ||
       (caller!=0x2e91de && caller!=0x2e9277) ||
       reinterpret_cast<uintptr_t>(bindings)!=base+0x80935c){
        original(packet,device,bindings);return;
    }
    // Native publisher 2e9520 binds pad index zero (ab2b6), and 85ac0 reads
    // only the first local slot for camera inversion (85b56). Each online
    // client publishes this one local participant, independently of actor ID.
    const auto profile=JStarsBattleControls::Get(0);
    const auto buttons=Buttons(device);
    JStarsBattleButtons::Bindings effective;
    const auto* selected=JStarsBattleButtons::SelectBindings(bindings,effective,profile,buttons,
        JStarsLatency::replus_guard_priority);
    original(packet,device,selected);
    JStarsBattleCamera::WriteNetworkProfile(packet,0);
    if((!JStarsAutoLock::Configured() && !JStarsNetworkInput::tag_enabled) ||
       !JStarsAutoLock::Gameplay())return;
    const bool tag_owns_dpad=NetworkTagOwnsDpad();
    const auto commands=tag_owns_dpad?WithoutBoundDpad(packet->commands,bindings):packet->commands;
    const auto tag=tag_owns_dpad?JStarsBattleButtons::TagDirections(buttons,profile,true):0u;
    if(!JStarsAutoLock::PlayerEnabled(0))
        JStarsNetworkInput::lock_requests[0].store(false,std::memory_order_relaxed);
    packet->commands=JStarsNetworkInput::EncodeLocal(commands,tag,0);
    // The caller subsequently appends its native +8 flags and submits all
    // twelve bytes. Command bits have already been canonicalized from the
    // sender's profile. The remote reader never consults its local profile.
}
inline void Prepare(uintptr_t address,size_t size) {
    JStarsNativeInputLatency::Prepare(address,size,JStarsNetworkInput::connection_online);
    base=address;
    JStarsAutoLock::base=address;
    for(auto& seat:seats)seat.actor=-1;
    for(int actor=0;actor<24;++actor)JStarsAutoLock::ClearCameraMotion(actor);
    // No sidestep-selector or follow-camera hook belongs to Auto-Lock now.
    auto patch=packet_hook.Prepare(base,size,0x85300,
        JStarsMods::Hex("554889e54157415641554154534883ec38"),JStarsGuest::Address(&BuildPacket));
    patch.owner="builtin:local-battle-bindings";JStarsMods::plan.patches.push_back(std::move(patch));
    if(JStarsNetworkInput::enabled || JStarsNetworkInput::connection_online){
        auto network=network_packet_hook.Prepare(base,size,0x85ac0,
            JStarsMods::Hex("554889e54157415641554154534883ec38"),JStarsGuest::Address(&BuildNetworkPacket));
        network.owner="replus:synchronized-native-input-publication";
        JStarsMods::plan.patches.push_back(std::move(network));
    }
}
}
