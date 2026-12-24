// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_runtime.hpp"

namespace JStarsLobbyTrace {
inline uintptr_t base{};
inline std::atomic<unsigned> reports{};
inline JStarsTraining::EntryHook queue_hook,css_hook,settings_hook,member_hook;
inline bool Enabled(){
    wchar_t value[4]{};
    return GetEnvironmentVariableW(L"JSTARS_LOBBY_TRACE",value,4)==1 && value[0]==L'1';
}
inline bool Admit(){return reports.fetch_add(1,std::memory_order_relaxed)<400;}
inline uintptr_t Offset(void* caller){
    const auto address=reinterpret_cast<uintptr_t>(caller);
    return address>=base && address-base<0x900000?address-base:0;
}
template<class T>inline T Read(uintptr_t address){return JStarsTraining::Live::Read<T>(address);}
inline void Snapshot(){
    // Read existing singleton pointers directly. Calling the lobby getter can
    // allocate its singleton, which an observation must never do.
    const auto progress=Read<uintptr_t>(base+0x7e7078);
    if(JStarsTraining::Live::Readable(progress,0x1c))
        std::fprintf(stderr,"JSTARS_LOBBY_TRACE progress mode=%d context=%d\n",Read<int>(progress+0x10),Read<int>(progress+0x18));
    const auto online=Read<uintptr_t>(base+0x7ee450);
    if(JStarsTraining::Live::Readable(online,0x144)){
        std::fprintf(stderr,"JSTARS_LOBBY_TRACE profile lead=%d support=%d team=%d host=%d\n",
            Read<int>(online+8),Read<int>(online+0xc),Read<int>(online+0x14),Read<int>(online+0x140));
        for(unsigned i=0;i<4;++i){const auto row=online+0x68+i*0x24;
            std::fprintf(stderr,"JSTARS_LOBBY_TRACE row=%u character=%u team=%u cpu=%u source=%u\n",
                i,Read<uint16_t>(row+0xe),Read<uint8_t>(row+0x16),Read<uint8_t>(row+0x1a),Read<uint8_t>(row+0x17));
        }
    }
}
inline void __attribute__((sysv_abi)) Queue(void* object,int scene,int command){
    using Fn=void(__attribute__((sysv_abi))*)(void*,int,int);
    if(Admit()){
        std::fprintf(stderr,"JSTARS_LOBBY_TRACE queue scene=%d command=%d caller=%llx\n",scene,command,
                     static_cast<unsigned long long>(Offset(__builtin_return_address(0))));
    }
    JStarsGuest::Cast<Fn>(queue_hook.Original())(object,scene,command);
}
inline void __attribute__((sysv_abi)) Css(void* object){
    using Fn=void(__attribute__((sysv_abi))*)(void*);
    const auto address=reinterpret_cast<uintptr_t>(object);
    const int before=Read<int>(address+0x70);
    const auto closed=Read<uint8_t>(address+0x37);
    static thread_local const void* previous{};
    static thread_local int previous_state=-1;
    if((previous!=object || previous_state!=before) && Admit()){
        previous=object;previous_state=before;
        std::fprintf(stderr,"JSTARS_LOBBY_TRACE full-css state=%d caller=%llx\n",before,
                     static_cast<unsigned long long>(Offset(__builtin_return_address(0))));Snapshot();
    }
    JStarsGuest::Cast<Fn>(css_hook.Original())(object);
    if((Read<int>(address+0x70)!=before || Read<uint8_t>(address+0x37)!=closed) && Admit()){
        std::fprintf(stderr,"JSTARS_LOBBY_TRACE full-css after=%d closed=%u\n",Read<int>(address+0x70),Read<uint8_t>(address+0x37));Snapshot();
    }
}
inline void __attribute__((sysv_abi)) Settings(void* object){
    using Fn=void(__attribute__((sysv_abi))*)(void*);
    const auto address=reinterpret_cast<uintptr_t>(object);
    const int before=Read<int>(address+0x18),row=Read<int>(address+0x1c);
    JStarsGuest::Cast<Fn>(settings_hook.Original())(object);
    if((before!=Read<int>(address+0x18) || row!=Read<int>(address+0x1c)) && Admit()){
        std::fprintf(stderr,"JSTARS_LOBBY_TRACE settings state=%d->%d row=%d->%d style=%d caller=%llx\n",
            before,Read<int>(address+0x18),row,Read<int>(address+0x1c),Read<int>(address+0x54),
            static_cast<unsigned long long>(Offset(__builtin_return_address(0))));Snapshot();
    }
}
inline void __attribute__((sysv_abi)) Member(void* object,void* output,int variant){
    using Fn=void(__attribute__((sysv_abi))*)(void*,void*,int);
    JStarsGuest::Cast<Fn>(member_hook.Original())(object,output,variant);
    if(JStarsTraining::Live::Readable(reinterpret_cast<uintptr_t>(output),0x24) && Admit()){
        const auto row=reinterpret_cast<uintptr_t>(output);
        std::fprintf(stderr,"JSTARS_LOBBY_TRACE member variant=%d character=%u team=%u cpu=%u padding=%u\n",
            variant,Read<uint16_t>(row+0xe),Read<uint8_t>(row+0x16),Read<uint8_t>(row+0x1a),Read<uint8_t>(row+0x1b));Snapshot();
    }
}
inline void Prepare(uintptr_t address,size_t size,bool fixture=false){
    if(!fixture && !Enabled())return;
    base=address;
    const auto add=[&](auto& hook,size_t rva,const char* prefix,auto callback){
        auto patch=hook.Prepare(address,size,rva,JStarsMods::Hex(prefix),reinterpret_cast<uintptr_t>(callback));
        patch.owner="diagnostic:lobby-navigation";JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(queue_hook,0x2b12d0,"486387400100008974c74048638740010000",&Queue);
    add(css_hook,0x106310,"554889e54157415653504989fe418b4670",&Css);
    add(settings_hook,0x1c0e30,"554889e5415741564154534989fc",&Settings);
    add(member_hook,0x2b7410,"554889e54157415641554154534883ec18",&Member);
    std::fputs("JSTARS_LOBBY_TRACE enabled=1 read_only=1 gameplay_changes=0\n",stderr);
}
}
