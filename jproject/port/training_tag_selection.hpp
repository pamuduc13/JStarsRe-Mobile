// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
// Included within JStarsTraining::Live after native memory and selection helpers.
// The room-owned selector may lock setup rows without installing another hook
// on this native editor. Ordinary Training/Arcade calls retain their behavior.
inline bool (*online_setup_edit_locked)(void*){};
inline bool TrainingRoleSelection(){
    return enabled && tag_players.load(std::memory_order_relaxed) && !tag_clock &&
        session.phase()!=Phase::Inactive;
}
inline bool CampaignRoleSelection(){
    return tag_select_roster && !tag_clock && campaign_tag_choice.context &&
        CampaignTagContext()==campaign_tag_choice.context;
}
inline bool EditableTagSelection(){return TrainingRoleSelection() || CampaignRoleSelection();}
inline bool EditableTagSeat(int seat){
    return TrainingRoleSelection() ? (seat==JStarsTag::Teams[0].partner || seat==JStarsTag::Teams[1].partner)
                                   : CampaignRoleSelection() && seat==JStarsTag::Teams[0].partner;
}
inline int TrainingPartnerTeam(int seat){return seat==JStarsTag::Teams[0].partner?0:seat==JStarsTag::Teams[1].partner?1:-1;}
inline bool SelectionSeatIsTag(int seat){
    const int team=TrainingPartnerTeam(seat);
    if(CampaignRoleSelection())return team==0 && campaign_tag_choice.selected;
    return team>=0 && tag_players && (!TrainingRoleSelection() || training_tag_partners[size_t(team)]);
}
struct TrainingRoleComparison {uintptr_t popup{};int seat=-1;bool previous_tag{};};
inline std::array<TrainingRoleComparison,2> training_role_comparisons{};
inline void ResetTrainingRoleComparisons(){training_role_comparisons={};}
inline void __attribute__((sysv_abi)) TagCardRole(void* object,int slot){
    using Update=void(__attribute__((sysv_abi))*)(void*,int);
    using Context=uintptr_t(__attribute__((sysv_abi))*)(void*);
    using FindLabel=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    using FindNode=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,uint32_t);
    using SetLabel=void(__attribute__((sysv_abi))*)(uintptr_t,const char16_t*);
    using SetVisible=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    std::lock_guard lock(gate);
    JStarsGuest::Cast<Update>(tag_card_role_hook.Original())(object,slot);
    if(tag_clock || !SelectionSeatIsTag(slot))return;

    // This formatter addresses the displayed card directly. Both controllers
    // share it and the authored role text, so controller focus cannot move the label.
    const auto getter=Read<uintptr_t>(Read<uintptr_t>(reinterpret_cast<uintptr_t>(object))+0xa8);
    const auto context=getter?JStarsGuest::Cast<Context>(getter)(object):0;
    if(!context)return;
    const auto label=Function<FindLabel>(0x1fa950)(context,slot+6);
    if(label)Function<SetLabel>(0x205790)(label,u"Tag");
    // Native CPU cards author a second CPU label next to their difficulty
    // block. Clear that text with the stars; the original formatter restores
    // both as soon as this card is changed back to native CPU.
    const auto cpu_label=Function<FindLabel>(0x1fa950)(context,slot+10);
    if(cpu_label)Function<SetLabel>(0x205790)(cpu_label,u"");

    const auto root=Read<uintptr_t>(context+8);
    const auto stars=root?Function<FindNode>(0x1fc070)(root,Read<uint32_t>(base+0x7e84c0+slot*4)):0;
    if(stars)Function<SetVisible>(0x200680)(stars,0);
}

inline std::span<const int> TagSetupOptions(uintptr_t popup){
    const auto table=Read<uintptr_t>(popup+0xa8);
    const auto count=Read<int>(popup+0xb0);
    if((table!=base+0x53beb0 || count!=5) && (table!=base+0x53bef0 || count!=6))return {};
    if(!Readable(table,count*sizeof(int)))return {};
    return {reinterpret_cast<const int*>(table),size_t(count)};
}

inline void __attribute__((sysv_abi)) TagSelectRosterExchange(void* object,void* settings){
    using Exchange=void(__attribute__((sysv_abi))*)(void*,void*);
    std::lock_guard lock(gate);
    const auto original=JStarsGuest::Cast<Exchange>(tag_select_roster_hook.Original());
    const int players=tag_players.load(std::memory_order_relaxed);
    const auto packet=reinterpret_cast<uintptr_t>(settings);
    if(const int context=CampaignTagContext();context && (!tag_clock || !BattleContainsClock(tag_clock)) && Writable(packet,0x130)){
        if(tag_clock){
            if(tag_player_only)RestoreTagLocalSlot();
            ResetTagObservation();tag_clock=0;tag_players=0;tag_player_only=false;
        }
        if(campaign_tag_choice.context!=context){campaign_tag_choice={};campaign_tag_choice.context=context;ResetTrainingRoleComparisons();}
        tag_select_roster=reinterpret_cast<uintptr_t>(object);
        // The stock class remains CPU in the copied packet. Only a selected
        // native CPU partner can become Tag; scenario-imposed roles pass through.
        const auto partner=packet+0xc+JStarsTag::Teams[0].partner*0x2c;
        if(Read<int>(partner+0x10)!=JStarsTag::NativeCpuPlayer)campaign_tag_choice.selected=false;
        original(object,settings);
        const auto leader=packet+0xc+JStarsTag::Teams[0].leader*0x2c;
        // Keep exact selected character IDs as the round admission proof.
        campaign_tag_choice.leader=Read<int>(leader+4)!=2?Read<int>(leader+8):-1;
        campaign_tag_choice.partner=Read<int>(partner+4)!=2 && Read<int>(partner+0x10)==JStarsTag::NativeCpuPlayer
            ?Read<int>(partner+8):-1;
        return;
    }
    if(!players || tag_clock || !Writable(packet,0x130)){
        original(object,settings);
        return;
    }
    tag_select_roster=reinterpret_cast<uintptr_t>(object);
    // The roster copies this packet into its live rows at object + 0x4c,
    // redraws the cards, then returns the updated packet to selection.
    const auto fix_roles=[&](){
        for(int seat=0;seat<4;++seat){
            if(TrainingRoleSelection() && !SelectionSeatIsTag(seat))continue;
            const int role=*JStarsTag::FixedPlayerRole(players,seat);
            auto* field=reinterpret_cast<void*>(packet+0x1c+seat*0x2c);
            std::memcpy(field,&role,sizeof(role));
        }
    };
    fix_roles();
    original(object,settings);
    fix_roles();
}

inline int TagSelectedSeat(int controller){
    if(controller<0 || controller>=(CampaignRoleSelection()?1:tag_players.load(std::memory_order_relaxed)) ||
       tag_clock || !tag_select_roster)return -1;
    // The same per-controller navigation table feeds the native card preview at
    // 0x10f910. The popup's own +0x54 identifies a controller, not a card.
    const auto nav=tag_select_roster+0x3f0+controller*0x28;
    const int index=Read<int>(nav+8);
    if(index<0 || index>=6)return -1;
    const auto table=Read<uintptr_t>(nav);
    if(!table || !Readable(table+index*5+4,1))return -1;
    return Read<int8_t>(table+index*5+4);
}

inline int TagPopupSeat(uintptr_t popup){
    return TagSelectedSeat(Read<int>(popup+0x54));
}

inline bool TagPlayerLocked(uintptr_t popup,int seat){
    if(EditableTagSelection())return false;
    return JStarsTag::LockPlayerOption(tag_players && !tag_clock,seat,TagSetupOptions(popup));
}

inline bool TrainingRoleRow(uintptr_t popup,int seat){
    if(!EditableTagSeat(seat))return false;
    const auto options=TagSetupOptions(popup);
    const int cursor=Read<int>(popup+0xc8);
    const auto navigation=Read<uintptr_t>(popup+0xc0);
    if(cursor<0 || size_t(cursor)>=options.size() || !Readable(navigation+size_t(cursor)*5,5))return false;
    const auto row=Read<uint8_t>(navigation+size_t(cursor)*5+4);
    return row<options.size() && options[row]==JStarsTag::PlayerOption;
}

inline void ApplyTagSetupLabels(uintptr_t popup,bool comparison){
    const int seat=TagPopupSeat(popup),team=TrainingPartnerTeam(seat);
    if(team<0 || (EditableTagSelection()? !EditableTagSeat(seat) : !TagPlayerLocked(popup,seat)))return;
    const int controller=Read<int>(popup+0x54);
    const bool current_tag=SelectionSeatIsTag(seat);
    bool previous_tag=current_tag;
    if(EditableTagSelection() && unsigned(controller)<training_role_comparisons.size()){
        const auto& previous=training_role_comparisons[controller];
        if(previous.popup==popup && previous.seat==seat)previous_tag=previous.previous_tag;
    }
    if(!current_tag && (!comparison || !previous_tag))return;
    using GetContext=uintptr_t(__attribute__((sysv_abi))*)(void*);
    using GetLabel=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int);
    using SetLabel=void(__attribute__((sysv_abi))*)(uintptr_t,const char16_t*);
    const auto getter=Read<uintptr_t>(Read<uintptr_t>(popup)+0xa8);
    if(!getter)return;
    const auto context=JStarsGuest::Cast<GetContext>(getter)(reinterpret_cast<void*>(popup));
    if(!context)return;
    const auto set=[&](int index){
        if(const auto label=Function<GetLabel>(0x1fa950)(context,index))Function<SetLabel>(0x205790)(label,u"Tag");
    };
    if(current_tag)set(0);
    if(comparison && previous_tag)set(6);
}

inline void __attribute__((sysv_abi)) TagSetupExchange(void* object,void* settings){
    using Exchange=void(__attribute__((sysv_abi))*)(void*,void*);
    std::lock_guard lock(gate);
    const auto popup=reinterpret_cast<uintptr_t>(object);
    const auto record=reinterpret_cast<uintptr_t>(settings);
    const auto player=record+0x14;
    const int seat=TagSelectedSeat(Read<int>(record+8));
    const auto role=JStarsTag::FixedPlayerRole(tag_players.load(std::memory_order_relaxed),seat);
    const bool training=TrainingRoleSelection();
    const bool campaign=CampaignRoleSelection();
    if(campaign && EditableTagSeat(seat) && Read<int>(player)!=JStarsTag::NativeCpuPlayer)
        campaign_tag_choice.selected=false;
    const int controller=Read<int>(record+8);
    if((training || campaign) && unsigned(controller)<training_role_comparisons.size()){
        auto& previous=training_role_comparisons[controller];
        if(previous.popup!=popup || previous.seat!=seat || Read<int>(record+4)==1)
            previous={popup,seat,SelectionSeatIsTag(seat)};
    }
    const bool force=training?SelectionSeatIsTag(seat):TagPlayerLocked(popup,seat);
    if(role && force && Writable(player,sizeof(int)))std::memcpy(reinterpret_cast<void*>(player),&*role,sizeof(int));
    if(campaign && EditableTagSeat(seat) && SelectionSeatIsTag(seat) && Writable(player,sizeof(int))){
        const int cpu=JStarsTag::NativeCpuPlayer;std::memcpy(reinterpret_cast<void*>(player),&cpu,sizeof(cpu));
    }
    JStarsGuest::Cast<Exchange>(tag_setup_hook.Original())(object,settings);
    if((training || campaign) && SelectionSeatIsTag(seat) && Writable(player,sizeof(int))){
        const int cpu=JStarsTag::NativeCpuPlayer;std::memcpy(reinterpret_cast<void*>(player),&cpu,sizeof(cpu));
    }
}

inline int __attribute__((sysv_abi)) TagPlayerEdit(void* object,int direction){
    using Edit=int(__attribute__((sysv_abi))*)(void*,int);
    std::lock_guard lock(gate);
    if(online_setup_edit_locked && online_setup_edit_locked(object))return 0;
    const auto popup=reinterpret_cast<uintptr_t>(object);
    const int seat=TagPopupSeat(popup);
    if(TrainingRoleRow(popup,seat) && Writable(popup+0x60,sizeof(int))){
        const int controller=Read<int>(popup+0x54),native_role=Read<int>(popup+0x60);
        if(unsigned(controller)<training_role_comparisons.size() && native_role>=0 && native_role<=2){
            const size_t team=size_t(TrainingPartnerTeam(seat));
            if(CampaignRoleSelection()){
                // Campaign modes cannot add a second human to the fixed solo
                // lineup. Toggle Tag/CPU while retaining one native CPU class.
                if(native_role!=JStarsTag::NativeCpuPlayer)
                    return JStarsGuest::Cast<Edit>(tag_player_edit_hook.Original())(object,direction);
                const bool old_tag=campaign_tag_choice.selected;
                const int changed=JStarsGuest::Cast<Edit>(tag_player_edit_hook.Original())(object,direction);
                if(!changed)return changed;
                campaign_tag_choice.selected=!old_tag;
                training_role_comparisons[controller]={popup,seat,old_tag};
                const int cpu=JStarsTag::NativeCpuPlayer;
                std::memcpy(reinterpret_cast<void*>(popup+0x60),&cpu,sizeof(cpu));
                JStarsGuest::Cast<Unary>(tag_compare_text_hook.Original())(object);
                ApplyTagSetupLabels(popup,true);
                return changed;
            }
            const bool old_tag=training_tag_partners[team];
            const int current=old_tag?0:native_role==JStarsTag::NativeCpuPlayer?2:1;
            const int next=(current+(direction==0?1:2))%3;
            const int next_role=next==1?controller:JStarsTag::NativeCpuPlayer;
            const int changed=JStarsGuest::Cast<Edit>(tag_player_edit_hook.Original())(object,direction);
            if(!changed)return changed;
            training_role_comparisons[controller]={popup,seat,old_tag};
            training_tag_partners[team]=next==0;
            std::memcpy(reinterpret_cast<void*>(popup+0x60),&next_role,sizeof(next_role));
            JStarsGuest::Cast<Unary>(tag_compare_text_hook.Original())(object);
            ApplyTagSetupLabels(popup,true);
            SaveTrainingRoleChoices();
            return changed;
        }
    }
    if(TagPlayerLocked(popup,seat)){
        const auto options=TagSetupOptions(popup);
        const auto cursor=Read<int>(popup+0xc8);
        const auto navigation=Read<uintptr_t>(popup+0xc0);
        if(cursor>=0 && size_t(cursor)<options.size() && Readable(navigation+cursor*5,5)){
            const auto row=Read<uint8_t>(navigation+cursor*5+4);
            if(row<options.size() && options[row]==JStarsTag::PlayerOption)return 0;
        }
    }
    // Every successful native row edit backs up the entire popup record, not
    // only its class. Keep the custom class in that same previous-row snapshot.
    // Otherwise editing CPU difficulty after Tag -> CPU could display Tag as
    // the previous class even though the native previous row is already CPU.
    const int controller=Read<int>(popup+0x54);
    const bool compare=EditableTagSeat(seat) &&
        unsigned(controller)<training_role_comparisons.size();
    TrainingRoleComparison previous{};
    if(compare){
        previous=training_role_comparisons[controller];
        training_role_comparisons[controller]={popup,seat,SelectionSeatIsTag(seat)};
    }
    const int changed=JStarsGuest::Cast<Edit>(tag_player_edit_hook.Original())(object,direction);
    if(compare && !changed)training_role_comparisons[controller]=previous;
    return changed;
}

template<EntryHook& Hook,bool Comparison>
inline void __attribute__((sysv_abi)) TagSetupText(void* object){
    std::lock_guard lock(gate);
    JStarsGuest::Cast<Unary>(Hook.Original())(object);
    ApplyTagSetupLabels(reinterpret_cast<uintptr_t>(object),Comparison);
}
