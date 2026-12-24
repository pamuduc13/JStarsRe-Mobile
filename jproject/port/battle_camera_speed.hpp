// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "battle_control_settings.hpp"
#include "gallery_replay_native.hpp"
#include "network_gameplay_input.hpp"

namespace JStarsBattleCamera {
inline bool enabled{};
inline uintptr_t base{};
inline std::array<std::atomic<uint8_t>,24> actor_profiles{};

constexpr uint8_t MaxProfile=81;
constexpr float Scale(int speed){
    return speed>=1 && speed<=9 ? 1.f+(speed-5)*.125f : 1.f;
}
constexpr uint8_t Encode(int horizontal,int vertical){
    return horizontal>=1 && horizontal<=9 && vertical>=1 && vertical<=9 &&
        (horizontal!=5 || vertical!=5) ? uint8_t(1+(horizontal-1)*9+(vertical-1)) : 0;
}
constexpr float DecodeScale(uint8_t profile,bool vertical){
    if(!profile || profile>MaxProfile)return 1.f;
    return Scale(1+(vertical?(profile-1)%9:(profile-1)/9));
}
inline uint8_t PlayerProfile(int player){
    const auto profile=JStarsBattleControls::Get(player);
    return Encode(profile.horizontal_speed,profile.vertical_speed);
}
inline void Assign(int actor,uint8_t profile){
    if(static_cast<unsigned>(actor)<actor_profiles.size())
        actor_profiles[actor].store(profile<=MaxProfile?profile:0,std::memory_order_relaxed);
}
inline uint8_t Assigned(int actor){
    return static_cast<unsigned>(actor)<actor_profiles.size()?
        actor_profiles[actor].load(std::memory_order_relaxed):0;
}
inline void Reset(){
    for(auto& profile:actor_profiles)profile.store(0,std::memory_order_relaxed);
}

// The 12-byte native synchronized record ends with flags. Native publishers
// own its low two bits, and native readers test only those two flags. Keep the
// entire word untouched at the stock setting.
constexpr uint32_t NetworkMark=0x4a430000u;
constexpr uint32_t NetworkMask=0xffffff00u;
constexpr uint32_t AddNetworkProfile(uint32_t flags,uint8_t profile){
    if((flags&NetworkMask)!=0 || !profile || profile>MaxProfile)return flags;
    return flags|NetworkMark|(uint32_t(profile)<<8);
}
constexpr uint8_t NetworkProfile(uint32_t flags){
    const auto profile=uint8_t(flags>>8);
    return (flags&0xffff0000u)==NetworkMark && profile<=MaxProfile ? profile : 0;
}
inline void WriteNetworkProfile(void* packet,int player){
    if(!enabled)return;
    const auto profile=PlayerProfile(player);
    if(!profile)return;
    auto* tail=static_cast<unsigned char*>(packet)+8;
    uint32_t flags{};
    std::memcpy(&flags,tail,sizeof(flags));
    flags=AddNetworkProfile(flags,profile);
    std::memcpy(tail,&flags,sizeof(flags));
}
struct NetworkSample {
    inline static thread_local NetworkSample* current{};
    NetworkSample* previous=current;
    const void* source;
    uint8_t profile{};
    explicit NetworkSample(const void* input):source(input){current=this;}
    ~NetworkSample(){current=previous;}
};
inline void __attribute__((sysv_abi)) CaptureNetworkProfile(const void* input,uint32_t flags){
    const auto capture=NetworkSample::current;
    if(capture && input==capture->source)capture->profile=NetworkProfile(flags);
}

template<bool Vertical>
float __attribute__((sysv_abi)) Adjust(const void* camera,float delta){
    // Follow-camera objects name their native actor at +0xf4. Profile ownership
    // comes from that actor's battle input and therefore follows Tag swaps.
    const auto* bytes=static_cast<const unsigned char*>(camera);
    uintptr_t type{};
    std::memcpy(&type,bytes,sizeof(type));
    if(type!=base+0x7b11b0)return delta;
    int actor;
    std::memcpy(&actor,bytes+0xf4,sizeof(actor));
    const auto speed=Assigned(actor);
    return speed ? delta*DecodeScale(speed,Vertical) : delta;
}

namespace Detail {
using namespace JStarsGalleryReplayNative::Detail;
using JStarsGalleryReplayNative::Bytes;
inline void Address(Bytes& code,uintptr_t address){
    const auto* bytes=reinterpret_cast<const unsigned char*>(&address);
    code.insert(code.end(),bytes,bytes+sizeof(address));
}
inline void Call(Bytes& code,uintptr_t address){
    Append(code,JStarsMods::Hex("ff1502000000eb08"));
    Address(code,address);
}
inline void Add(uintptr_t image,size_t size,size_t site,Bytes original,Bytes bridge){
    JStarsMods::Require(site<=size && original.size()<=size-site &&
        std::memcmp(reinterpret_cast<const void*>(image+site),original.data(),original.size())==0,
        "battle camera native instruction mismatch");
    Append(bridge,Jump(image+site+original.size()));
    auto replacement=Bytes(original.size(),0x90);
    const auto jump=Jump(Executable(bridge));
    std::copy(jump.begin(),jump.end(),replacement.begin());
    JStarsMods::plan.patches.push_back({"battle-controls:camera-speed",site,std::move(original),std::move(replacement)});
}
inline void Angle(uintptr_t image,size_t size,size_t site,const char* original,uintptr_t callback){
    auto before=JStarsMods::Hex(original);
    auto bridge=JStarsMods::Hex("4c89e7"); // mov rdi,r12 (camera); xmm0 holds the native angle delta
    Call(bridge,callback);
    Append(bridge,std::span(before).first(10)); // accumulate yaw/pitch
    // Rebuild the two RIP-relative native operations before its original wrap
    // and pitch limits. The callback never sees or edits the controller packet.
    Append(bridge,JStarsMods::Hex("48b8"));Address(bridge,image+0x55fd70);
    Append(bridge,JStarsMods::Hex("c5fa590848b8"));Address(bridge,image+0x55fd74);
    Append(bridge,JStarsMods::Hex("c5f25808"));
    Add(image,size,site,std::move(before),std::move(bridge));
}
}
inline void Prepare(uintptr_t image,size_t size){
    if(!enabled)return;
    base=image;
    JStarsNetworkInput::RegisterBattleReset(&Reset);
    Detail::Angle(image,size,0x49ba2,"c4c17a58842424020000c5fa590dbc615100c5f2580db8615100",
        reinterpret_cast<uintptr_t>(&Adjust<false>));
    Detail::Angle(image,size,0x49c37,"c4c17a58842420020000c5fa590d27615100c5f2580d23615100",
        reinterpret_cast<uintptr_t>(&Adjust<true>));
    if(!JStarsNetworkInput::connection_online)return;
    // Route 2 applies its source-to-schedule mapping here. Read the flag word
    // from the very same input record as the original eight input bytes.
    auto before=JStarsMods::Hex("488d0480498b848768010000488945c8");
    Detail::Bytes bridge(before.begin(),before.begin()+4);
    Detail::Append(bridge,JStarsMods::Hex("418bb48770010000")); // mov esi,[r15+rax*4+0x170]
    Detail::Append(bridge,std::span(before).subspan(4));
    Detail::Append(bridge,JStarsMods::Hex("4c89f7")); // mov rdi,r14 (actor input)
    Detail::Call(bridge,JStarsGuest::Address(&CaptureNetworkProfile));
    Detail::Add(image,size,0x84f70,std::move(before),std::move(bridge));
}
}
