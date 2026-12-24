// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "online_lobby_roster.hpp"
#include "online_lobby_settings_callbacks.hpp"
#include "online_team_resources.hpp"
#include "online_team_select_policy.hpp"
#include "replus_color_palette_ui.hpp"

namespace JStarsOnlineTeamSelect {
using Unary=void(__attribute__((sysv_abi))*)(void*);
using UnaryInt=int(__attribute__((sysv_abi))*)(void*);
using Getter=uintptr_t(__attribute__((sysv_abi))*)();
using Seat=std::array<int,11>;
inline constexpr size_t SeatType=6;
inline constexpr int CharacterTypeOption=3;
inline uintptr_t base{},friendly_scene{},friendly_controller{};
inline JStarsTraining::EntryHook friendly_input_hook,settings_hook,update_hook,draw_hook,reset_hook,history_hook;
inline JStarsTraining::EntryHook palette_grid_hook;
inline thread_local unsigned native_depth{};
inline thread_local uintptr_t input_controller{};
struct Draft {
    Ticket ticket{};
    alignas(16) std::array<unsigned char,0x20> progress{};
    alignas(16) std::array<unsigned char,0x3e8> roster{};
    alignas(16) std::array<unsigned char,0x160> queue{};
    std::array<unsigned char,0x210> selector_scratch{};
    bool scratch_saved{};
    bool loading{};
    std::chrono::steady_clock::time_point load_started{};
};
inline Draft draft{};
struct PendingOpen {
    uint64_t room{},epoch{};
    uintptr_t scene{},controller{};
    std::chrono::steady_clock::time_point started{};
};
inline PendingOpen pending_open{};
struct NativeScope {
    JStarsOnlineTeamResources::Scope resources;
    std::array<unsigned char,0x210> caller_scratch{};
    bool swapped{};
    uintptr_t selection_roster=JStarsTraining::Live::tag_select_roster;
    unsigned setup_frames=JStarsTraining::Live::tag_setup_frames;
    decltype(JStarsTraining::Live::training_role_comparisons) comparisons=JStarsTraining::Live::training_role_comparisons;
    NativeScope(){
        swapped=native_depth++==0 && draft.scratch_saved;
        if(swapped){
            auto* scratch=reinterpret_cast<void*>(base+0x7e7c70);
            std::memcpy(caller_scratch.data(),scratch,caller_scratch.size());
            std::memcpy(scratch,draft.selector_scratch.data(),draft.selector_scratch.size());
        }
    }
    ~NativeScope(){
        // Shared selection hooks are also used by the private widget. Never
        // leave their navigation pointer referring to a disposed private card.
        JStarsTraining::Live::tag_select_roster=selection_roster;
        JStarsTraining::Live::tag_setup_frames=setup_frames;
        JStarsTraining::Live::training_role_comparisons=comparisons;
        if(swapped){
            auto* scratch=reinterpret_cast<void*>(base+0x7e7c70);
            std::memcpy(draft.selector_scratch.data(),scratch,draft.selector_scratch.size());
            std::memcpy(scratch,caller_scratch.data(),caller_scratch.size());
        }
        --native_depth;
    }
};
template<class T>inline T Read(uintptr_t p){return JStarsTraining::Live::Read<T>(p);}
template<class T>inline void Write(uintptr_t p,const T& value){std::memcpy(reinterpret_cast<void*>(p),&value,sizeof(value));}
template<class Fn>inline auto Function(size_t offset){return JStarsGuest::Cast<Fn>(base+offset);}
inline uintptr_t Address(const auto& value){return reinterpret_cast<uintptr_t>(value.data());}
inline bool Readable(uintptr_t p,size_t bytes){return JStarsTraining::Live::Readable(p,bytes);}
inline bool Writable(uintptr_t p,size_t bytes){return JStarsTraining::Live::Writable(p,bytes);}
// These replace the title's two leaf getters. Keep their ordinary path a
// single load; the already verified module mapping owns both pointer slots.
inline uintptr_t NativeProgress(){return *reinterpret_cast<const uintptr_t*>(base+0x7e7078);}
inline uintptr_t NativeRoster(){return *reinterpret_cast<const uintptr_t*>(base+0x7e7e90);}
inline uintptr_t __attribute__((sysv_abi)) Progress(){
    if(!native_depth)return NativeProgress();
    const auto caller=reinterpret_cast<uintptr_t>(__builtin_return_address(0));
    if(caller==base+0x104ed2 || caller==base+0x104f98){
        // These two reads in the selector updater dispatch whole-scene
        // transitions. A parent-owned selector keeps the parent's background
        // and skips changing the shared main-menu bank to map-select mode.
        // The widget and all other reads use the actual Player 1 context.
        alignas(16) static constexpr std::array<int,8> parent_owned_context{0,0,0,0,0,0,3,0};
        return Address(parent_owned_context);
    }
    return Address(draft.progress);
}
inline uintptr_t __attribute__((sysv_abi)) Roster(){return native_depth?Address(draft.roster):NativeRoster();}
inline void __attribute__((sysv_abi)) ResetOnline(void* object){
    if(!native_depth)JStarsGuest::Cast<Unary>(reset_hook.Original())(object);
}
inline void __attribute__((sysv_abi)) History(void* object,int scene){
    using Fn=void(__attribute__((sysv_abi))*)(void*,int);
    if(!native_depth)JStarsGuest::Cast<Fn>(history_hook.Original())(object,scene);
}
inline bool IsFriendlySettings(uintptr_t scene){
    return Readable(scene,0xe8) && Read<uintptr_t>(scene)==base+0x7c7aa0 && Read<int>(scene+0xe4)==6;
}
inline void RememberFriendlySettings(uintptr_t scene){
    if(!IsFriendlySettings(scene))return;
    friendly_scene=scene;
    friendly_controller=Read<uintptr_t>(scene+0xd8);
}
inline bool OwnsSettings(uintptr_t controller){
    return JStarsOnlineLobby::TeamsOnly() && controller && controller==friendly_controller &&
        IsFriendlySettings(friendly_scene) && Read<uintptr_t>(friendly_scene+0xd8)==controller &&
        Readable(controller,0x60);
}
inline Origin CurrentOrigin(){
    if(!OwnsSettings(friendly_controller))return {};
    // An initial member publication can occur before room IDs are assigned.
    // Refresh only from the active native worker while this verified Friendly
    // settings scene and the compatible room receipt both exist.
    if(!JStarsOnlineLobby::MemberContext()){
        JStarsOnlineLobby::RefreshContextFromFriendly(friendly_scene,
            JStarsOnline::lobby_room_id.load(std::memory_order_acquire),
            JStarsOnline::lobby_room_epoch.load(std::memory_order_acquire));
    }
    return {JStarsOnline::lobby_room_id.load(std::memory_order_acquire),
            JStarsOnline::lobby_room_epoch.load(std::memory_order_acquire),friendly_scene,friendly_controller,
            JStarsOnlineLobby::MemberContext(),JStarsOnlineLobby::LocalMemberId(),JStarsOnlineLobby::HostMemberId()};
}
inline bool Owns(){
    return draft.ticket.Owns(CurrentOrigin(),draft.ticket.child) &&
        Readable(draft.ticket.child,0x2e8) && Read<uintptr_t>(draft.ticket.child)==base+0x7be340 &&
        Read<uintptr_t>(draft.ticket.child+0x20)==Address(draft.queue);
}
inline Seat GetSeat(int seat){
    using Get=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    const auto p=Function<Get>(0x108460)(Address(draft.roster),seat);
    return Readable(p,sizeof(Seat))?Read<Seat>(p):Seat{};
}
inline void PutSeat(int seat,const Seat& record){
    using Get=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    const auto p=Function<Get>(0x108460)(Address(draft.roster),seat);
    if(Writable(p,sizeof(record)))Write(p,record);
    Write(base+0x7e7c70+seat*sizeof(Seat),record);
}
inline bool Support(int id){
    if(JStarsOnlineLobby::Playable(id))return true;
    for(const auto& option:JStarsTraining::QuickAssists)if(option.id==id)return true;
    return false;
}
inline int SavedCharacter(unsigned member,int fallback){
    const auto wrapper=Read<uintptr_t>(base+0x7f2790);
    const auto profile=Readable(wrapper,sizeof(uintptr_t))?Read<uintptr_t>(wrapper):0;
    return Readable(profile+0xc04+member*0x9c,sizeof(int))?Read<int>(profile+0xc04+member*0x9c):fallback;
}
inline void ShowSettings(uintptr_t controller,int state){
    using Show=void(__attribute__((sysv_abi))*)(uintptr_t,int,int);
    const auto owner=Read<uintptr_t>(controller+0x10);
    if(Readable(owner,sizeof(uintptr_t))){
        const auto fn=Read<uintptr_t>(Read<uintptr_t>(owner)+0x78);
        if(fn)JStarsGuest::Cast<Show>(fn)(owner,0,state);
    }
}
inline void Close(bool restore_settings){
    const auto child=draft.ticket.child,controller=draft.ticket.origin.controller;
    const bool same_origin=CurrentOrigin()==draft.ticket.origin;
    JStarsColorPaletteUi::ClosePrivateSelector(reinterpret_cast<void*>(child));
    draft.ticket.child=0;
    if(child){NativeScope scope;Function<Unary>(0xfc780)(reinterpret_cast<void*>(child));}
    draft.scratch_saved=false;
    draft.loading=false;
    JStarsOnlineTeamResources::Reset();
    if(restore_settings && same_origin && Readable(friendly_scene,0xe8) &&
       Read<uintptr_t>(friendly_scene+0xd8)==controller && Read<int>(friendly_scene+0xe4)==6 && Writable(controller+0x18,4)){
        ShowSettings(controller,1);Write<int>(controller+0x18,3);Write<int>(controller+0x4c,0);
    }
    draft.ticket={};
}
inline bool Open(uintptr_t controller){
    const auto origin=CurrentOrigin();
    if(!origin.Valid() || origin.controller!=controller || draft.ticket.child || draft.loading ||
       !Readable(NativeProgress(),draft.progress.size()) || !Writable(base+0x7e7c70,draft.selector_scratch.size()))return false;
    draft={};draft.ticket.origin=origin;
    std::memcpy(draft.progress.data(),reinterpret_cast<void*>(NativeProgress()),draft.progress.size());
    Write<int>(Address(draft.progress)+0x10,0);
    // Scene 14 with context 0 uses the ordinary Player 1 character selector.
    Write<int>(Address(draft.progress)+0x18,0);
    std::memcpy(draft.selector_scratch.data(),reinterpret_cast<void*>(base+0x7e7c70),draft.selector_scratch.size());
    draft.scratch_saved=true;
    draft.loading=true;draft.load_started=std::chrono::steady_clock::now();
    Write<int>(controller+0x18,4);
    NativeScope scope;
    if(!JStarsOnlineTeamResources::Begin()){Close(true);return false;}
    std::fputs("JSTARS_LOBBY_SELECT resources=loading native_preload=1\n",stderr);
    return true;
}
inline bool Construct(){
    if(!draft.loading || !JStarsOnlineTeamResources::Ready() ||
       CurrentOrigin()!=draft.ticket.origin)return false;
    const auto controller=draft.ticket.origin.controller;
    NativeScope scope;
    Function<Unary>(0x107430)(draft.roster.data());
    using Allocate=uintptr_t(__attribute__((sysv_abi))*)(size_t);
    const auto child=Function<Allocate>(0x3e8fb0)(0x2e8);
    if(!child)return false;
    using Construct=void(__attribute__((sysv_abi))*)(uintptr_t,uintptr_t);
    std::fputs("JSTARS_LOBBY_SELECT resources=ready constructing=1\n",stderr);
    Function<Construct>(0xfb880)(child,Address(draft.queue));
    draft.ticket.child=child;
    const auto selection=JStarsOnlineLobby::LocalSelection();
    const auto reserve_type=JStarsOnlineLobby::ReserveType(uint8_t(selection));
    const int chosen_lead_type=int(selection>>8)-1;
    const int lead_type=chosen_lead_type>=0?chosen_lead_type:Read<int>(controller+0x34);
    int lead=Read<int>(controller+0x20),support=Read<int>(controller+0x24),reserve=JStarsOnlineLobby::DecodeReserve(uint8_t(selection));
    if(!JStarsOnlineLobby::Playable(lead))lead=SavedCharacter(0,0);
    if(!Support(support))support=SavedCharacter(2,13);
    if(!JStarsOnlineLobby::Playable(reserve))reserve=SavedCharacter(1,5);
    if(!JStarsOnlineLobby::Playable(lead))lead=0;
    if(!Support(support))support=13;
    if(!JStarsOnlineLobby::Playable(reserve))reserve=5;
    for(int seat=0;seat<6;++seat){
        auto record=Read<Seat>(base+0x53b830+seat*sizeof(Seat));
        record[0]=Editable(seat)?0:1;record[1]=Editable(seat)?0:2;
        record[3]=Editable(seat)?0:1;record[4]=seat==0?0:2;
        if(seat==0)record[2]=lead;else if(seat==1)record[2]=reserve;else if(seat==4)record[2]=support;
        if(seat==0 && JStarsOnlineLobby::ValidType(lead_type))record[SeatType]=lead_type;
        if(seat==1 && reserve_type>=0)record[SeatType]=reserve_type;
        PutSeat(seat,record);
    }
    using Initialize=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    Function<Initialize>(0x106870)(child,0);
    // Keep the existing Friendly controller and its network heartbeat alive.
    // The private selector is never registered in the real scene queue.
    Write<int>(controller+0x18,4);
    draft.loading=false;
    std::fputs("JSTARS_LOBBY_SELECT open=1 context=player1 local_seats=0,1,4 opponent_locked=1\n",stderr);
    return true;
}
inline bool FadeComplete(){
    using Count=int(__attribute__((sysv_abi))*)(uintptr_t);
    using Busy=int(__attribute__((sysv_abi))*)(uintptr_t,int);
    const auto owner=Read<uintptr_t>(draft.ticket.child+0x58);
    if(!Readable(owner,sizeof(uintptr_t)))return false;
    const int count=JStarsGuest::Cast<Count>(Read<uintptr_t>(Read<uintptr_t>(owner)+0x88))(owner);
    if(count<0 || count>64)return false;
    for(int i=0;i<count;++i)if(Function<Busy>(0x2636b0)(owner,i))return false;
    return true;
}
inline bool Commit(){
    if(!Owns())return false;
    // Resolve native Random choices in the private roster, without the
    // native scene's Arcade destination or any battle construction branch.
    Function<Unary>(0xfca60)(reinterpret_cast<void*>(draft.ticket.child));
    const auto lead=GetSeat(0),reserve=GetSeat(1),support=GetSeat(4);
    if(!JStarsOnlineLobby::Playable(lead[2]) || !JStarsOnlineLobby::Playable(reserve[2]) || !Support(support[2]))return false;
    const auto controller=draft.ticket.origin.controller,online=Read<uintptr_t>(base+0x7ee450);
    if(!Writable(controller+0x20,0x28) || !Writable(online+8,0x28) ||
       !JStarsOnlineLobby::SetLocalSelection(reserve[2],lead[SeatType],reserve[SeatType]))return false;
    Write<int>(controller+0x20,lead[2]);Write<int>(controller+0x24,support[2]);
    Write<int>(controller+0x28,0);Write<int>(controller+0x2c,draft.ticket.origin.Team());
    Write<int>(controller+0x34,lead[SeatType]);
    // Exact data copy and fade state from native Settings Options (1c1278).
    // Its ordinary updater returns to the same lobby once the fade completes.
    std::memcpy(reinterpret_cast<void*>(online+8),reinterpret_cast<void*>(controller+0x20),0x28);
    Write<int>(controller+0x18,13);Write<int>(controller+0x4c,0);ShowSettings(controller,3);
    // Native Settings Finish releases the menu's pad focus and clears its
    // buffered input before the Friendly controller resumes the room screen.
    const auto manager=Read<uintptr_t>(base+0x7e6fe8);
    if(Readable(manager,0x178)){
        using GetPad=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
        const auto pads=Read<uintptr_t>(manager+0x170);
        const auto pad=pads?Function<GetPad>(0x262920)(pads,0):0;
        if(Readable(pad,sizeof(uintptr_t))){
            const auto table=Read<uintptr_t>(pad);
            using Focus=void(__attribute__((sysv_abi))*)(uintptr_t,int);
            JStarsGuest::Cast<Focus>(Read<uintptr_t>(table+0x68))(pad,0);
            JStarsGuest::Cast<void(__attribute__((sysv_abi))*)(uintptr_t)>(Read<uintptr_t>(table+0x70))(pad);
        }
    }
    std::fputs("JSTARS_LOBBY_SELECT finish=1 destination=same_friendly_lobby\n",stderr);
    return true;
}
inline bool LockSetupEdit(void* object){
    if(!native_depth || !draft.ticket.child || !Owns())return false;
    const auto popup=reinterpret_cast<uintptr_t>(object);
    if(!Readable(popup,0xcc) || Read<int>(popup+0x54)!=0 || unsigned(Read<int>(popup+0x4c))>1)return true;
    const auto options=JStarsTraining::Live::TagSetupOptions(popup);
    const auto cursor=Read<int>(popup+0xc8);
    const auto nav=Read<uintptr_t>(popup+0xc0);
    if(unsigned(cursor)>=options.size() || !Readable(nav+cursor*5+4,1))return true;
    const auto row=Read<uint8_t>(nav+cursor*5+4);
    return row>=options.size() || options[row]!=CharacterTypeOption;
}
inline void RequestOpen(uintptr_t controller){
    if(Open(controller))return;
    // Keep the native battle settings open while the rematch repopulates
    // its member IDs. Never pass through to the native single-card selector.
    Write<int>(controller+0x18,4);
    pending_open={JStarsOnline::lobby_room_id.load(),JStarsOnline::lobby_room_epoch.load(),
                  friendly_scene,controller,std::chrono::steady_clock::now()};
}
inline bool OpenFromSquare(uintptr_t controller){
    if(!OwnsSettings(controller))return false;
    using Device=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    const auto manager=Function<Getter>(0x2725f0)();
    const auto device=manager?Function<Device>(0x273c50)(manager,0):0;
    if(!Readable(device+0x3c,sizeof(uint32_t)) || !(Read<uint32_t>(device+0x3c)&0x10))return false;
    RequestOpen(controller);return true;
}
inline bool ShortcutAvailable(){return CurrentOrigin().Valid();}

struct StockPaletteOrigin {
    uintptr_t scene{}, controller{};
    uint64_t room{}, epoch{};
    bool operator==(const StockPaletteOrigin&) const = default;
};
inline StockPaletteOrigin stock_palette_origin;
inline JStarsColorPaletteUi::View stock_palette;

inline uintptr_t StockPaletteGuide(){
    // The native grid initializer (0x1c0af0) puts Confirm and Back on this guide.
    const auto manager=Read<uintptr_t>(base+0x7e6fe8);
    if(!Readable(manager,0x178))return 0;
    const auto list=Read<uintptr_t>(manager+0x170);
    if(!Readable(list,0x40))return 0;
    using Indexed=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    const auto guide=Function<Indexed>(0x262920)(list,0);
    return Readable(guide,0x494)?guide:0;
}
inline int StockPaletteCharacter(uintptr_t controller){
    // The fighter handler lets the series-confirm transition settle for
    // three ticks and checks roster widget readiness before using its cursor.
    if(Read<int>(controller+0x4c)<3)return -1;
    const auto owner=Read<uintptr_t>(controller+0x10);
    if(!Readable(owner,sizeof(uintptr_t)))return -1;
    const auto vtable=Read<uintptr_t>(owner);
    if(!Readable(vtable,0x88))return -1;
    using Indexed=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    const auto widget=Read<uintptr_t>(vtable+0x80);
    if(!widget)return -1;
    const auto grid=JStarsGuest::Cast<Indexed>(widget)(owner,1);
    if(!Readable(grid,0xe4+34*4*sizeof(int)) || Read<uintptr_t>(grid)!=base+0x7c8d40 ||
       !Readable(Read<uintptr_t>(grid+0x40),0x10))return -1;
    using Ready=int(__attribute__((sysv_abi))*)(uintptr_t);
    if(!Function<Ready>(0x1dfca0)(grid))return -1;
    // Bounds are the stock 34-row grid initialized at 0x1c2040. Use the
    // same hovered fighter/support getter as the stock confirmation code.
    const int64_t row=int64_t(Read<int>(grid+0x50))+Read<int>(grid+0x58);
    if(row<0 || row>=34 || unsigned(Read<int>(grid+0x54))>=4)return -1;
    using Character=int(__attribute__((sysv_abi))*)(uintptr_t);
    return Function<Character>(0x1c2e50)(grid);
}
inline StockPaletteOrigin CurrentStockPaletteOrigin(){
    return {friendly_scene,input_controller,
            JStarsOnline::lobby_room_id.load(std::memory_order_acquire),
            JStarsOnline::lobby_room_epoch.load(std::memory_order_acquire)};
}
inline void ClearStockPalette(){
    if(stock_palette.available){
        JStarsColorPaletteFooter::UpdateGuide(StockPaletteGuide(),base,false);
        JStarsColorPaletteUi::Publish({},GetTickCount64());
    }
    stock_palette={};
    stock_palette_origin={};
}
inline bool StockPaletteGridActive(uintptr_t controller){
    return JStarsColorPaletteUi::art_ready.load(std::memory_order_acquire) &&
        input_controller && controller==input_controller &&
        IsFriendlySettings(friendly_scene) && Read<uintptr_t>(friendly_scene+0xd8)==controller &&
        Readable(controller,0x60) && Read<int>(controller+0x18)==9 &&
        unsigned(Read<int>(controller+0x1c))<=1;
}
inline void __attribute__((sysv_abi)) PaletteGridInput(void* object){
    const auto original=JStarsGuest::Cast<Unary>(palette_grid_hook.Original());
    const auto controller=reinterpret_cast<uintptr_t>(object);
    if(!StockPaletteGridActive(controller)){
        original(object);
        return;
    }
    const auto origin=CurrentStockPaletteOrigin();
    if(stock_palette_origin!=origin)ClearStockPalette();
    const auto device=JStarsColorPaletteUi::Device(0);
    if(!Readable(device,0x84)){
        ClearStockPalette();
        original(object);
        return;
    }
    const auto now=GetTickCount64();
    if(stock_palette.open){
        JStarsColorPaletteUi::HandleOpenMenu(stock_palette,device);
        JStarsColorPaletteUi::Publish(stock_palette,now);
        return;
    }
    const auto character=StockPaletteCharacter(controller);
    constexpr uint32_t square=0x80;
    if(JStarsColorPalette::Count(character) && (Read<uint32_t>(device+0x3c)&square)){
        stock_palette_origin=origin;
        JStarsColorPaletteFooter::UpdateGuide(StockPaletteGuide(),base,true);
        stock_palette={.available=true,.open=true,.character=character,
                       .preset=JStarsColorPalette::Selected(character)};
        JStarsColorPaletteUi::Sound(0);
        JStarsColorPaletteUi::Publish(stock_palette,now);
        return;
    }
    original(object);
    if(!StockPaletteGridActive(controller)){
        ClearStockPalette();
        return;
    }
    const bool available=JStarsColorPalette::Count(StockPaletteCharacter(controller))!=0;
    JStarsColorPaletteFooter::UpdateGuide(StockPaletteGuide(),base,available);
    stock_palette_origin=origin;
    stock_palette={.available=available};
    JStarsColorPaletteUi::Publish(stock_palette,now);
}
inline void __attribute__((sysv_abi)) FriendlyInput(void* object){
    const auto scene=reinterpret_cast<uintptr_t>(object);
    RememberFriendlySettings(scene);
    const auto previous=std::exchange(input_controller,IsFriendlySettings(scene)?friendly_controller:0);
    if(stock_palette.available && (!StockPaletteGridActive(input_controller) ||
                                  stock_palette_origin!=CurrentStockPaletteOrigin()))ClearStockPalette();
    JStarsGuest::Cast<Unary>(friendly_input_hook.Original())(object);
    input_controller=previous;
}
inline void __attribute__((sysv_abi)) SettingsInput(void* object){
    const auto controller=reinterpret_cast<uintptr_t>(object);
    if(pending_open.controller==controller && OwnsSettings(controller))return;
    if(draft.loading && controller==draft.ticket.origin.controller){
        if(CurrentOrigin()!=draft.ticket.origin)Close(false);
        return;
    }
    if(draft.ticket.child && controller==draft.ticket.origin.controller){
        if(!Owns()){Close(true);return;}
        NativeScope scope;
        if(Read<int>(draft.ticket.child+0x70)==9){
            if(FadeComplete()){
                const bool finish=Read<int>(draft.ticket.child+0x74)==0;
                const bool committed=finish && Commit();Close(!committed);
            }
        } else {
            auto* child = reinterpret_cast<void*>(draft.ticket.child);
            JStarsColorPaletteUi::PrivateSelectorScope palette_scope(child);
            Function<Unary>(0x106310)(child);
        }
        return;
    }
    if(controller==input_controller &&
       Read<int>(controller+0x18)==4 && unsigned(Read<int>(controller+0x1c))<=1 &&
       OpenFromSquare(controller))return;
    const int before=Read<int>(controller+0x18),row=Read<int>(controller+0x1c);
    const auto original=JStarsGuest::Cast<Unary>(settings_hook.Original());
    if(JStarsOnlineLobbySettings::around_input)JStarsOnlineLobbySettings::around_input(object,original);
    else original(object);
    // This caller is the captured Friendly dispatcher. Ranked uses another
    // caller; ordinary Arcade has neither this controller nor an origin ticket.
    if(controller==input_controller &&
       before==4 && (row==0 || row==1) && Read<int>(controller+0x18)==5 && OwnsSettings(controller))
        RequestOpen(controller);
}
inline int __attribute__((sysv_abi)) Update(void* object){
    const auto controller=reinterpret_cast<uintptr_t>(object);
    if(pending_open.controller==controller){
        const bool current=OwnsSettings(controller) && pending_open.scene==friendly_scene &&
            pending_open.room==JStarsOnline::lobby_room_id.load() &&
            pending_open.epoch==JStarsOnline::lobby_room_epoch.load();
        if(!current || std::chrono::steady_clock::now()-pending_open.started>std::chrono::seconds(2)){
            pending_open={};
        }else{
            if(CurrentOrigin().Valid()){
                pending_open={};
                if(Open(controller))return 0;
            }else return 0;
        }
    }
    if(draft.loading && controller==draft.ticket.origin.controller){
        if(CurrentOrigin()!=draft.ticket.origin){
            Close(false);return JStarsGuest::Cast<UnaryInt>(update_hook.Original())(object);
        }
        const auto status=JStarsOnlineTeamResources::Poll();
        if(status==JStarsOnlineTeamResources::Status::Ready){
            if(!Construct())Close(true);
        }else if(status==JStarsOnlineTeamResources::Status::Failed ||
                 std::chrono::steady_clock::now()-draft.load_started>std::chrono::seconds(30)){
            std::fputs("JSTARS_LOBBY_SELECT resources=failed returned_to_settings=1\n",stderr);
            Close(true);
        }
        return 0;
    }
    if(draft.ticket.child && controller==draft.ticket.origin.controller){
        if(!Owns()){Close(true);return JStarsGuest::Cast<UnaryInt>(update_hook.Original())(object);}
        NativeScope scope;Function<Unary>(0x104ea0)(reinterpret_cast<void*>(draft.ticket.child));return 0;
    }
    return JStarsGuest::Cast<UnaryInt>(update_hook.Original())(object);
}
inline void __attribute__((sysv_abi)) Draw(void* object){
    const auto scene=reinterpret_cast<uintptr_t>(object);
    RememberFriendlySettings(scene);
    if(draft.loading && scene==draft.ticket.origin.scene && CurrentOrigin()!=draft.ticket.origin)Close(false);
    if(draft.ticket.child && scene==draft.ticket.origin.scene){
        if(!Owns())Close(true);
        else{NativeScope scope;Function<Unary>(0x106850)(reinterpret_cast<void*>(draft.ticket.child));return;}
    }
    JStarsGuest::Cast<Unary>(draw_hook.Original())(object);
}
inline JStarsMods::Patch GetterPatch(size_t rva,const char* prefix,uintptr_t target){
    auto before=JStarsMods::Hex(prefix),after=before;
    const auto jump=JStarsMods::Hex("ff25000000000000000000000000");
    std::fill(after.begin(),after.end(),0x90);std::copy(jump.begin(),jump.end(),after.begin());
    std::memcpy(after.data()+6,&target,sizeof(target));return {"online:lobby-owned-selector",rva,std::move(before),std::move(after)};
}
inline void Prepare(uintptr_t address,size_t size){
    if(!JStarsOnline::friendly_formats)return;
    base=address;
    JStarsOnlineTeamResources::Prepare(address,size);
    const auto add=[&](auto& hook,size_t rva,const char* prefix,auto callback){
        auto patch=hook.Prepare(address,size,rva,JStarsMods::Hex(prefix),reinterpret_cast<uintptr_t>(callback));
        patch.owner="online:lobby-owned-selector";JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(settings_hook,0x1c0e30,"554889e5415741564154534989fc",&SettingsInput);
    if(JStarsColorPalette::enabled)
        add(palette_grid_hook,0x1c1580,"554889e54157415641554154534883ec28",&PaletteGridInput);
    add(friendly_input_hook,0x1a35a0,"554889e553504889fbe8f2bf1000",&FriendlyInput);
    add(update_hook,0x1c0790,"554889e54156534889fb488b7b10",&Update);
    add(draw_hook,0x1a3c10,"554889e553504889fb488bbb90000000",&Draw);
    add(reset_hook,0x1ac1a0,"c70700000000c7470400000000c7473002000000",&ResetOnline);
    add(history_hook,0xde320,"554889e54157415641545389f34989fe",&History);
    JStarsMods::plan.patches.push_back(GetterPatch(0xde310,"488d05618d7000488b00c30f1f440000",JStarsGuest::Address(&Progress)));
    JStarsMods::plan.patches.push_back(GetterPatch(0x108610,"488d0579f86d00488b00c30f1f440000",JStarsGuest::Address(&Roster)));
    JStarsTraining::Live::online_setup_edit_locked=&LockSetupEdit;
}
}
