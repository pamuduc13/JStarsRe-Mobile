// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "online_lobby_roster.hpp"
#include "online_team_select_policy.hpp"

// Use the Friendly controller's existing picker, fades, pad focus and owned
// resource banks. The full Arcade overlay remains preserved in source/checkpoint
// but is not installed: creating a second scene over a live lobby corrupted
// rendering and was followed by a native allocator free-list crash.
namespace JStarsOnlineTeamPicker {
using Unary=void(__attribute__((sysv_abi))*)(void*);
using UpdateFn=int(__attribute__((sysv_abi))*)(void*);
using Origin=JStarsOnlineTeamSelect::Origin;
inline uintptr_t base{},friendly_scene{},friendly_controller{};
inline JStarsTraining::EntryHook input_hook,details_hook,update_hook,draw_hook;
struct Edit {
    Origin origin{};
    std::array<unsigned char,0x28> settings{};
    int row{};
    bool active{};
};
inline Edit edit{};
template<class T>inline T Read(uintptr_t p){return JStarsTraining::Live::Read<T>(p);}
template<class T>inline void Write(uintptr_t p,const T& value){std::memcpy(reinterpret_cast<void*>(p),&value,sizeof(value));}
template<class Fn>inline auto Function(size_t offset){return JStarsGuest::Cast<Fn>(base+offset);}
inline bool Readable(uintptr_t p,size_t bytes){return JStarsTraining::Live::Readable(p,bytes);}
inline bool Writable(uintptr_t p,size_t bytes){return JStarsTraining::Live::Writable(p,bytes);}
inline Origin CurrentOrigin(){
    if(!JStarsOnlineLobby::TeamsOnly() || !Readable(friendly_scene,0xe8) ||
       Read<uintptr_t>(friendly_scene)!=base+0x7c7aa0 || Read<int>(friendly_scene+0xe4)!=6 ||
       Read<uintptr_t>(friendly_scene+0xd8)!=friendly_controller || !Readable(friendly_controller,0x60))return {};
    if(!JStarsOnlineLobby::MemberContext())JStarsOnlineLobby::RefreshContextFromFriendly(friendly_scene,
        JStarsOnline::lobby_room_id.load(),JStarsOnline::lobby_room_epoch.load());
    return {JStarsOnline::lobby_room_id.load(),JStarsOnline::lobby_room_epoch.load(),friendly_scene,
        friendly_controller,JStarsOnlineLobby::MemberContext(),JStarsOnlineLobby::LocalMemberId(),JStarsOnlineLobby::HostMemberId()};
}
inline bool Owns(uintptr_t controller){return edit.active && controller==edit.origin.controller && CurrentOrigin()==edit.origin;}
inline void Restore(){
    if(Owns(edit.origin.controller) && Writable(edit.origin.controller+0x1c,4+edit.settings.size())){
        Write<int>(edit.origin.controller+0x1c,edit.row);
        std::memcpy(reinterpret_cast<void*>(edit.origin.controller+0x20),edit.settings.data(),edit.settings.size());
    }
    edit={};
}
inline uintptr_t InputDevice(){
    using Get=uintptr_t(__attribute__((sysv_abi))*)();
    using Device=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    const auto manager=Function<Get>(0x2725f0)();
    return manager?Function<Device>(0x273c50)(manager,0):0;
}
inline bool ShortcutAvailable(){return CurrentOrigin().Valid();}
inline void __attribute__((sysv_abi)) Input(void* object){
    const auto controller=reinterpret_cast<uintptr_t>(object);
    const auto origin=CurrentOrigin();
    if(edit.active && !Owns(edit.origin.controller))edit={};
    // Square is title UI bit0x10, not a physical controller read. Only the
    // captured Friendly settings dispatcher may create a reserve transaction.
    if(!edit.active && origin.Valid() && origin.controller==controller &&
       reinterpret_cast<uintptr_t>(__builtin_return_address(0))==base+0x1a3bfd &&
       Read<int>(controller+0x18)==4 && unsigned(Read<int>(controller+0x1c))<=1){
        const auto input=InputDevice();
        if(Readable(input,0x84) && Writable(input+0x3c,4) && (Read<uint32_t>(input+0x3c)&0x10)){
            const auto confirm=Read<uint32_t>(input+0x7c);
            const auto edges=Read<uint32_t>(input+0x3c);
            if(confirm && Writable(controller+0x1c,4+edit.settings.size())){
                edit.origin=origin;edit.active=true;
                edit.row=Read<int>(controller+0x1c);
                std::memcpy(edit.settings.data(),reinterpret_cast<void*>(controller+0x20),edit.settings.size());
                const int selected=JStarsOnlineLobby::LocalReserve();
                // The stock picker uses the current row to choose the fighter
                // or support roster. Always use the fighter roster for a tag.
                Write<int>(controller+0x1c,0);
                Write<int>(controller+0x20,JStarsOnlineLobby::Playable(selected)?selected:307);
                // Drive the exact native Confirm path once, then restore its
                // UI sample. No gameplay input, scene queue or bank is changed.
                Write<uint32_t>(input+0x3c,(edges&~uint32_t(0x10))|confirm);
                JStarsGuest::Cast<Unary>(input_hook.Original())(object);
                Write<uint32_t>(input+0x3c,edges);
                if(Read<int>(controller+0x18)!=5)Restore();
                else std::fputs("JSTARS_LOBBY_PICKER open=tag native_resources=1\n",stderr);
                return;
            }
        }
    }
    JStarsGuest::Cast<Unary>(input_hook.Original())(object);
}
inline void __attribute__((sysv_abi)) Details(void* object){
    const auto controller=reinterpret_cast<uintptr_t>(object);
    const bool owned=Owns(controller);
    const int before=owned?Read<int>(controller+0x18):0;
    JStarsGuest::Cast<Unary>(details_hook.Original())(object);
    // Native details Confirm writes the final hero and enters state8. Cancel
    // returns to state9 without committing. Discard temporary team/equipment
    // fields: a reserve transports one hero ID, with its native CPU defaults.
    if(owned && Owns(controller) && before==10 && Read<int>(controller+0x18)==8){
        const int selected=Read<int>(controller+0x20);
        if(JStarsOnlineLobby::SetLocalReserve(selected))
            std::fprintf(stderr,"JSTARS_LOBBY_PICKER committed_tag=%d team=%d\n",selected,edit.origin.Team());
        Restore();
    }
}
inline int __attribute__((sysv_abi)) Update(void* object){
    const auto controller=reinterpret_cast<uintptr_t>(object);
    if(edit.active){
        if(!Owns(edit.origin.controller))edit={};
        else if(controller==edit.origin.controller){
            const int state=Read<int>(controller+0x18);
            if(state==8 || state==3 || state==4 || state>=12)Restore();
        }
    }
    return JStarsGuest::Cast<UpdateFn>(update_hook.Original())(object);
}
inline void __attribute__((sysv_abi)) Draw(void* object){
    const auto scene=reinterpret_cast<uintptr_t>(object);
    if(Readable(scene,0xe8) && Read<uintptr_t>(scene)==base+0x7c7aa0){
        friendly_scene=scene;friendly_controller=Read<uintptr_t>(scene+0xd8);
    }
    if(edit.active && !Owns(edit.origin.controller))edit={};
    JStarsGuest::Cast<Unary>(draw_hook.Original())(object);
}
inline void Prepare(uintptr_t address,size_t size){
    if(!JStarsOnline::friendly_formats)return;
    base=address;
    const auto add=[&](auto& hook,size_t rva,const char* prefix,auto callback){
        auto patch=hook.Prepare(address,size,rva,JStarsMods::Hex(prefix),reinterpret_cast<uintptr_t>(callback));
        patch.owner="online:lobby-native-picker";JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(input_hook,0x1c0e30,"554889e5415741564154534989fc",&Input);
    add(details_hook,0x1c1920,"554889e5415741564155415453504889fb",&Details);
    add(update_hook,0x1c0790,"554889e54156534889fb488b7b10",&Update);
    add(draw_hook,0x1a3c10,"554889e553504889fb488bbb90000000",&Draw);
}
}
