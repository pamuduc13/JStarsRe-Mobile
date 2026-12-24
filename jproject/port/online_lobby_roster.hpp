// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_runtime.hpp"
#include "training_quick_select.hpp"

namespace JStarsOnlineLobby {
// This is lobby metadata, not another gameplay packet or a battle-time patch.
// The native member record carries the lead type. Byte 27 packs the reserve's
// character ID and type and the saved palette in palette-enabled rooms.
using Member = std::array<uint8_t,36>;
using Roster = std::array<uint8_t,92>;
inline constexpr size_t MemberType=0x17, MemberReserve=0x1b, WireStride=20, WireType=0x0b;
inline uintptr_t base{};
inline size_t image_size{};
inline std::atomic<uint16_t> local_selection{};
inline std::atomic<uintptr_t> member_context{};
inline std::atomic<uint16_t> context_owner{},context_local{};
inline std::atomic<uint64_t> choice_room{},choice_epoch{};
inline thread_local uintptr_t producing_worker{};
inline JStarsTraining::EntryHook member_hook,producer_hook,submit_hook,palette_receive_hook;

template<class T>inline T Field(const uint8_t* bytes,size_t offset){
    T result{};std::memcpy(&result,bytes+offset,sizeof(result));return result;
}
template<class T>inline void Store(uint8_t* bytes,size_t offset,T value){
    std::memcpy(bytes+offset,&value,sizeof(value));
}
inline bool Playable(int id){
    for(const auto& fighter:JStarsTraining::QuickFighters)if(fighter.id==id)return true;
    return false;
}
inline bool ValidType(int type){return unsigned(type)<3;}
inline constexpr int ReserveCharacterSlots=42;
static_assert(ReserveCharacterSlots*3<=128);
inline uint8_t EncodeReserve(int id,int type=0){
    return unsigned(id)<ReserveCharacterSlots && Playable(id) && ValidType(type)?
        uint8_t(0x80 | (type*ReserveCharacterSlots+id)):0;
}
inline int DecodeReserve(uint8_t value){
    const int code=value&0x7f,id=code%ReserveCharacterSlots;
    return (value&0x80) && ValidType(code/ReserveCharacterSlots) && Playable(id)?id:-1;
}
inline int ReserveType(uint8_t value){return DecodeReserve(value)>=0?(value&0x7f)/ReserveCharacterSlots:-1;}
// Called at native Friendly/Ranked entry and successful room departure. Never
// retain a member pointer or another room's choice across matchmaking sessions.
inline void ResetSession(){
    member_context.store(0,std::memory_order_release);
    context_owner=0;context_local=0;local_selection=0;
}
inline void SyncIdentity(){
    const auto room=JStarsOnline::lobby_room_id.load(std::memory_order_acquire);
    const auto epoch=JStarsOnline::lobby_room_epoch.load(std::memory_order_acquire);
    if(choice_room.load()!=room || choice_epoch.load()!=epoch){
        ResetSession();choice_room=room;choice_epoch=epoch;
    }
}
inline bool SetLocalSelection(int id,int lead_type,int reserve_type){
    SyncIdentity();
    if((id!=307 && !Playable(id)) || !ValidType(reserve_type) ||
       (lead_type!=-1 && !ValidType(lead_type)) || !choice_room.load())return false;
    local_selection.store(uint16_t((lead_type+1)<<8)|EncodeReserve(id,reserve_type),std::memory_order_release);
    return true;
}
inline uint16_t LocalSelection(){SyncIdentity();return local_selection.load(std::memory_order_acquire);}
inline int LocalReserve(){return DecodeReserve(uint8_t(LocalSelection()));}
inline bool SetLocalReserve(int id){
    const auto selection=LocalSelection();
    const auto type=ReserveType(uint8_t(selection));
    return SetLocalSelection(id,int(selection>>8)-1,type<0?0:type);
}
inline void PublishSelection(uint8_t* row,uint16_t selection){
    row[MemberReserve]=uint8_t(selection);
    const int lead_type=int(selection>>8)-1;
    if(ValidType(lead_type))row[MemberType]=uint8_t(lead_type);
}
inline bool TeamsOnly(){
    return JStarsOnline::friendly_formats &&
        JStarsOnline::lobby_room_id.load()!=0 &&
        !JStarsOnline::native_room_confirmed.load() && !JStarsOnline::duel_room_confirmed.load();
}
inline bool FixedSides(){
    return TeamsOnly() || (JStarsOnline::friendly_formats &&
        JStarsOnline::ConfirmedDuelRoom());
}
template<class T>inline T Read(uintptr_t address){return JStarsTraining::Live::Read<T>(address);}
inline uintptr_t MemberContext(){
    SyncIdentity();
    const auto context=member_context.load(std::memory_order_acquire);
    return TeamsOnly() && JStarsTraining::Live::Readable(context,0x7c) &&
        Read<uint16_t>(context+0x5c)==context_owner.load() &&
        Read<uint16_t>(context+0x5e)==context_local.load() ? context:0;
}
inline uint16_t LocalMemberId(){const auto context=MemberContext();return context?Read<uint16_t>(context+0x5e):0;}
inline uint16_t HostMemberId(){const auto context=MemberContext();return context?Read<uint16_t>(context+0x5c):0;}
inline bool LocalIsHost(){const auto local=LocalMemberId();return local && local==HostMemberId();}
inline int LocalTeam(){return LocalMemberId() && HostMemberId() ? (LocalIsHost()?0:1):-1;}
inline void ObserveContext(uintptr_t context){
    SyncIdentity();
    if(!JStarsTraining::Live::Readable(context,0x7c) || Read<int>(context+0x60)<6)return;
    const auto owner=Read<uint16_t>(context+0x5c),local=Read<uint16_t>(context+0x5e);
    if(!owner || !local)return;
    const auto previous=member_context.load(std::memory_order_acquire);
    if(previous && (owner!=context_owner.load() || local!=context_local.load()))local_selection=0;
    context_owner=owner;context_local=local;
    member_context.store(context,std::memory_order_release);
}
// Call ONLY from the verified Friendly controller's active-room (state 6)
// branch. The caller supplies its current room ticket, never an Arcade or
// generic CSS object. This covers initial member publication before native
// matchmaking assigns its IDs without an unrestricted singleton fallback.
inline bool RefreshContextFromFriendly(uintptr_t friendly,uint64_t room,uint64_t epoch){
    if(!TeamsOnly() || !room || room!=JStarsOnline::lobby_room_id.load() ||
       epoch!=JStarsOnline::lobby_room_epoch.load() || !base ||
       !JStarsTraining::Live::Readable(friendly,0xe8) || Read<int>(friendly+0xe4)!=6 ||
       !JStarsTraining::Live::Readable(base+0x808e88,sizeof(uintptr_t)))return false;
    const auto worker=Read<uintptr_t>(base+0x808e88);
    if(!JStarsTraining::Live::Readable(worker,0x20))return false;
    const auto context=Read<uintptr_t>(worker+8);
    if(!JStarsTraining::Live::Readable(context,0x7c) || Read<int>(context+0x60)<6 ||
       !Read<uint16_t>(context+0x5c) || !Read<uint16_t>(context+0x5e))return false;
    ObserveContext(context);return MemberContext()==context;
}

inline bool GetMember(uintptr_t context,uint16_t id,Member& out){
    if(!context || !id || !base || !JStarsTraining::Live::Readable(context,0x7c))return false;
    using Fn=int(__attribute__((sysv_abi))*)(void*,uint16_t,void*,int);
    return JStarsGuest::Cast<Fn>(base+0x2dcd10)(reinterpret_cast<void*>(context),id,out.data(),int(out.size()))!=0 &&
        Field<uint16_t>(out.data(),8)==id && out[0x1a]==0;
}
inline int ReserveForMember(uint16_t id){
    if(!id || !TeamsOnly())return -1;
    if(id==LocalMemberId() && Playable(LocalReserve()))return LocalReserve();
    Member row{};
    if(!GetMember(MemberContext(),id,row))return -1;
    const auto reserve=row[MemberReserve];
    return DecodeReserve(JStarsOnlinePalette::Active()?JStarsOnlinePalette::PublishedReserve(reserve):reserve);
}

// Keep every native human record, CPU record and participant identity. Only
// put humans first, then CPUs, and select each CPU's hero. The native builder
// scans the human prefix to find the local member, then groups rows by team
// into actor slots [host,host CPU,guest,guest CPU]. Interleaving CPUs into that
// human prefix would violate the native lookup and lose the guest's owner.
// The CPU records retain their native source/controller/skill defaults.
inline bool Normalize(Roster& packet,uint16_t owner,uint16_t guest,
                      const Member& host_choice,const Member& guest_choice){
    // A Friendly room may start with just its host and three native CPU
    // records. Keep that human prefix and choose only the host's reserve;
    // there is no guest member or remote selection to fabricate.
    const unsigned humans=guest?2:1,expected_cpus=4-humans;
    if(!owner || owner==guest || Field<uint16_t>(host_choice.data(),8)!=owner || host_choice[0x1a] ||
       (guest && (Field<uint16_t>(guest_choice.data(),8)!=guest || guest_choice[0x1a])))return false;
    std::array<int,2> human{-1,-1};std::array<int,3> cpu{-1,-1,-1};unsigned cpus=0;
    for(int i=0;i<4;++i){
        const auto* row=packet.data()+i*WireStride;
        if(row[0x10]){if(cpus==expected_cpus)return false;cpu[cpus++]=i;continue;}
        const auto id=Field<uint16_t>(row,0x12);
        const int role=id==owner?0:guest && id==guest?1:-1;
        if(role<0 || human[role]>=0)return false;
        human[role]=i;
    }
    if(cpus!=expected_cpus || human[0]<0 || (guest && human[1]<0))return false;
    Roster next=packet;
    for(unsigned team=0;team<humans;++team){
        auto* lead=next.data()+team*WireStride;
        std::memcpy(lead,packet.data()+human[team]*WireStride,WireStride);
        lead[0xa]=uint8_t(team);lead[0x11]=0;
        const auto& choice=team?guest_choice:host_choice;
        if(DecodeReserve(choice[MemberReserve])>=0 && ValidType(choice[MemberType]))
            lead[WireType]=choice[MemberType];
    }
    for(unsigned index=0;index<cpus;++index){
        auto* reserve=next.data()+(humans+index)*WireStride;
        std::memcpy(reserve,packet.data()+cpu[index]*WireStride,WireStride);
        const unsigned team=guest?index:(index?1:0);
        reserve[0xa]=uint8_t(team);reserve[0x11]=0;
        // In a host-only room only its first CPU is an editable reserve. Both
        // native Blue CPU heroes, variants and sources remain unchanged.
        if(!guest && index)continue;
        const auto& choice=team?guest_choice:host_choice;
        const int selected=DecodeReserve(choice[MemberReserve]);
        if(selected>=0){
            Store<uint16_t>(reserve,8,uint16_t(selected));
            reserve[WireType]=uint8_t(ReserveType(choice[MemberReserve]));
        }
    }
    for(unsigned team=0;team<humans;++team){
        const auto& choice=team?guest_choice:host_choice;
        const auto support=Field<uint16_t>(choice.data(),0x10);
        const bool support_valid=Playable(support) || std::ranges::any_of(JStarsTraining::QuickAssists,
            [&](const auto& option){return option.id==support;});
        if(support_valid){Store<uint16_t>(next.data(),80+team*4,support);next[82+team*4]=choice[0x12];}
    }
    packet=next;return true;
}

inline void __attribute__((sysv_abi)) PublishMember(void* object,void* output,int channel){
    using Fn=void(__attribute__((sysv_abi))*)(void*,void*,int);
    JStarsGuest::Cast<Fn>(member_hook.Original())(object,output,channel);
    const bool palette=JStarsOnlinePalette::Active();
    if((!FixedSides() && !palette) || channel!=0 ||
       !JStarsTraining::Live::Readable(reinterpret_cast<uintptr_t>(output),36) ||
       !JStarsTraining::Live::Readable(reinterpret_cast<uintptr_t>(object),0x20))return;
    auto* row=static_cast<uint8_t*>(output);
    // Native output leaves this padding uninitialized. Stamp it on EVERY
    // custom-Teams publication, including when no reserve has been chosen.
    const auto context=Read<uintptr_t>(reinterpret_cast<uintptr_t>(object)+8);
    const bool teams=TeamsOnly();
    if(teams){
        ObserveContext(context);
        PublishSelection(row,LocalSelection());
    }
    if(!JStarsTraining::Live::Readable(context,0x7c))return;
    const auto local=Read<uint16_t>(context+0x5e),owner=Read<uint16_t>(context+0x5c);
    if(local && owner && Field<uint16_t>(row,8)==local && row[0x1a]==0){
        if(FixedSides())row[0x16]=local==owner?0:1;
        if(palette)row[MemberReserve]=JStarsOnlinePalette::PublishPreference(teams?row[MemberReserve]:0,
            JStarsColorPalette::Selected(JStarsColorPalette::Bobobo)==1);
    }
}
inline void __attribute__((sysv_abi)) Produce(void* object){
    using Fn=void(__attribute__((sysv_abi))*)(void*);
    const auto previous=producing_worker;
    producing_worker=FixedSides() || JStarsOnlinePalette::Active()?reinterpret_cast<uintptr_t>(object):0;
    JStarsGuest::Cast<Fn>(producer_hook.Original())(object);
    producing_worker=previous;
}
inline bool NormalizeForWorker(uintptr_t worker,void* context,const void* input,int length,Roster& result){
    if(!FixedSides() || !worker || length!=int(result.size()) || !input ||
       !JStarsTraining::Live::Readable(worker,0x20) ||
       reinterpret_cast<uintptr_t>(context)!=Read<uintptr_t>(worker+0x18))return false;
    const auto members=Read<uintptr_t>(worker+8);
    if(!JStarsTraining::Live::Readable(members,0x7c))return false;
    const auto owner=Read<uint16_t>(members+0x5c),local=Read<uint16_t>(members+0x5e);
    if(!owner || local!=owner)return false;
    using Count=int(__attribute__((sysv_abi))*)(void*);
    using Id=uint16_t(__attribute__((sysv_abi))*)(void*,int);
    const int count=JStarsGuest::Cast<Count>(base+0x2df380)(reinterpret_cast<void*>(members));
    if(count<1 || count>2 || (JStarsOnline::ConfirmedDuelRoom() && count!=2))return false;
    uint16_t guest=0;bool found_owner=false;
    for(int i=0;i<count;++i){
        const auto id=JStarsGuest::Cast<Id>(base+0x2df390)(reinterpret_cast<void*>(members),i);
        if(!id)return false;
        if(id==owner){if(found_owner)return false;found_owner=true;}else{if(guest)return false;guest=id;}
    }
    if(!found_owner || (count==2 && !guest))return false;
    Member host_choice{},guest_choice{};
    if(!GetMember(members,owner,host_choice) || (guest && !GetMember(members,guest,guest_choice)))return false;
    // The title's cached local member record can precede the last UI commit.
    // The host owns this choice already; do not wait for its next metadata
    // publication before constructing the roster. Remote choices still come
    // exclusively from the synchronized native member records.
    if(TeamsOnly()){
        ObserveContext(members);
        if(JStarsOnlinePalette::Active()){
            host_choice[MemberReserve]=JStarsOnlinePalette::PublishedReserve(host_choice[MemberReserve]);
            guest_choice[MemberReserve]=JStarsOnlinePalette::PublishedReserve(guest_choice[MemberReserve]);
        }
        if(const auto selection=LocalSelection();selection)PublishSelection(host_choice.data(),selection);
    }else{
        host_choice[MemberReserve]=guest_choice[MemberReserve]=0;
    }
    std::memcpy(result.data(),input,result.size());
    return Normalize(result,owner,guest,host_choice,guest_choice);
}

inline bool StampPalettes(uintptr_t worker,void* context,Roster& roster){
    using JStarsTraining::Live::Readable;
    if(!JStarsOnlinePalette::Active() || !Readable(worker,0x20) ||
       reinterpret_cast<uintptr_t>(context)!=Read<uintptr_t>(worker+0x18))return false;
    const auto members=Read<uintptr_t>(worker+8);
    if(!Readable(members,0x7c))return false;
    const auto owner=Read<uint16_t>(members+0x5c);
    if(!owner || Read<uint16_t>(members+0x5e)!=owner)return false;
    using Count=int(__attribute__((sysv_abi))*)(void*);
    using Id=uint16_t(__attribute__((sysv_abi))*)(void*,int);
    auto* native=reinterpret_cast<void*>(members);
    const int count=JStarsGuest::Cast<Count>(base+0x2df380)(native);
    std::array<JStarsOnlinePalette::Preference,4> preferences{};
    if(count<1 || unsigned(count)>preferences.size())return false;
    preferences.front()={owner,uint8_t(JStarsColorPalette::Selected(JStarsColorPalette::Bobobo))};
    unsigned size=1;
    for(int i=0;i<count;++i){
        const auto id=JStarsGuest::Cast<Id>(base+0x2df390)(native,i);
        if(id==owner)continue;
        Member choice{};
        const auto seen=std::span(preferences).first(size);
        if(!id || size>=preferences.size() || !GetMember(members,id,choice) ||
           std::ranges::find(seen,id,&JStarsOnlinePalette::Preference::member)!=seen.end())return false;
        preferences[size++]={id,uint8_t(JStarsOnlinePalette::WantsRed(choice[MemberReserve]))};
    }
    return size==unsigned(count) && JStarsOnlinePalette::Stamp(roster,std::span(preferences).first(size));
}

inline void* __attribute__((sysv_abi)) ReceivePaletteRoster(void* context,void* output){
    using Fn=void*(__attribute__((sysv_abi))*)(void*,void*);
    const auto before=JStarsOnlinePalette::CurrentRoom();
    const bool capture=JStarsOnlinePalette::Active() &&
        reinterpret_cast<uintptr_t>(__builtin_return_address(0))==base+0x2b8a57 &&
        Read<int>(reinterpret_cast<uintptr_t>(context)+0x18)==int(JStarsOnlinePalette::RosterBytes);
    auto* result=JStarsGuest::Cast<Fn>(palette_receive_hook.Original())(context,output);
    if(capture)
        JStarsOnlinePalette::Capture(std::span<const uint8_t,JStarsOnlinePalette::RosterBytes>(
            static_cast<const uint8_t*>(output),JStarsOnlinePalette::RosterBytes),before);
    return result;
}

inline void __attribute__((sysv_abi)) Submit(void* context,const void* input,int length){
    using Fn=void(__attribute__((sysv_abi))*)(void*,const void*,int);
    Roster roster{};
    const bool caller=reinterpret_cast<uintptr_t>(__builtin_return_address(0))==base+0x2b86d3;
    const bool normalized=caller && NormalizeForWorker(producing_worker,context,input,length,roster);
    if(!normalized && caller && producing_worker && input && length==int(roster.size()) &&
       JStarsOnlinePalette::Active())std::memcpy(roster.data(),input,roster.size());
    const bool stamped=caller && producing_worker && input && length==int(roster.size()) &&
        StampPalettes(producing_worker,context,roster);
    if(normalized){
        unsigned humans=0;for(unsigned i=0;i<4;++i)humans+=roster[i*WireStride+0x10]==0;
        std::fprintf(stderr,"JSTARS_LOBBY_ROSTER host=red guest=%s human_members=%u cpu_partners=%u red_reserve=%u blue_reserve=%u bytes=92\n",
            humans==2?"blue":"none",humans,4-humans,
            Field<uint16_t>(roster.data()+(humans==2?2:1)*WireStride,8),
            Field<uint16_t>(roster.data()+3*WireStride,8));
    }
    JStarsGuest::Cast<Fn>(submit_hook.Original())(context,normalized || stamped?roster.data():input,length);
}
inline void Prepare(uintptr_t address,size_t size){
    if(!JStarsOnline::friendly_formats)return;
    base=address;image_size=size;
    const auto add=[&](auto& hook,size_t rva,const char* prefix,auto callback){
        auto patch=hook.Prepare(address,size,rva,JStarsMods::Hex(prefix),reinterpret_cast<uintptr_t>(callback));
        patch.owner="online:lobby-team-roster";JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(member_hook,0x2b7410,"554889e54157415641554154534883ec18",&PublishMember);
    add(producer_hook,0x2b7880,"554889e54157415641554154534881e4e0ffffff",&Produce);
    add(submit_hook,0x2e00d0,"554889e553504889fbc7436800000000",&Submit);
    if(JStarsColorPalette::enabled)
        add(palette_receive_hook,0x2e01e0,"554889e5488b4730486357184889f7",&ReceivePaletteRoster);
    // This block runs only after the host confirms the native solo start
    // prompt. Keep the Ready input, paired start, and save-wait state native.
    constexpr size_t solo_start=0x1a649c,update_tail=0x1a67e5;
    auto before=JStarsMods::Hex(
        "488b45a0488b7808e827681300488b5dc0c783ec00000008000000"
        "e824600d00be0200000031d24889c7e8756a0d00be110000004889dfe8a8d8ffffe908030000");
    auto after=JStarsMods::Hex("488b7da0488b75c048b80000000000000000ffd0e900000000");
    const auto start=JStarsGuest::Address(&JStarsTraining::Live::OnlineStartSoloLobby);
    const auto tail_offset=int32_t(update_tail-(solo_start+after.size()));
    std::memcpy(after.data()+10,&start,sizeof(start));
    std::memcpy(after.data()+after.size()-4,&tail_offset,sizeof(tail_offset));
    after.resize(before.size(),0x90);
    JStarsMods::plan.patches.push_back({"online:lobby-duel-solo-start",solo_start,std::move(before),std::move(after)});
    add(JStarsTraining::Live::online_duel_resources_hook,0x1d8b60,"554889e541574156534883ec184c8b3564b26000",
        &JStarsTraining::Live::OnlineDuelStartResources);
}
}
