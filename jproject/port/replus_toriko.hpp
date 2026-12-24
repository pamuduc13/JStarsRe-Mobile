// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include <numbers>
#include "character_charge.hpp"
#include "replus_ace_sasuke.hpp"
#include "replus_kenshin_cancel.hpp"

namespace JStarsToriko {
using JStarsMotionProbe::Field;
using JStarsAceSasuke::Put;
using JStarsAceSasuke::Action;
constexpr int Character = 13, PerfectGuard = 21, Nail = 88, Knife = 89, Fork = 90;
constexpr int ThirdSquare = 25, ThirdSquareImpact = 89, ThirdSquareRecovery = 90;
constexpr int FirstSquare = 23, SecondSquare = 24;
constexpr int KnifeStartup = 315, KnifeKick = 316, KnifeRecovery = 317;
constexpr float KnifeStartupFrames = 16.f, KnifeFollowFrame = 51.f;
constexpr float ThirdSquareLastActiveFrame = 29.f;
constexpr int NailStep = 91, NailStrike = 92, EatMeat = 93, EatMeatRecovery = 94;
constexpr int MaxNailVariant = 2, StockKnifeLink = 1, HorizontalVariant = 2;
// The captured finisher has 11 startup frames before the strike clip.
constexpr float HorizontalStartFrame = 50.f - 11.f;
constexpr float HorizontalReleaseSeconds = 12.f / 60.f;
constexpr uint8_t HorizontalGroup = 6;
constexpr size_t KnifeAssetSize = 880;
constexpr uint64_t KnifeAssetHash = 0x4f98dc7223a6f7b4ull;
constexpr float AttackPlayback = 1.15f;
constexpr size_t Slots = JStarsMotionProbe::battle_entity_slots;

enum class Enhancement { None, KnifeCone, HorizontalKnife, MirrorFork, MaxNail, GuardCrumple };
struct KnifeLaunch {
    void* manager{};
    const void* row{};
};
struct Player {
    const void* fighter{};
    const void* model{};
    int action{-1};
    bool charged{};
    bool faster{};
    bool can_follow_knife{};
    bool follow_released{};
    bool follow_buffered{};
    bool follow_requested{};
    bool square_circle_buffered{};
    bool square_knockback{};
    unsigned square_chain{};
    Enhancement effect{};
    KnifeLaunch knife_launch{};
};
struct Slot {
    Player player;
    std::atomic<const void*> animation{};
};
inline std::array<Slot,Slots> slots{};
inline std::mutex state_mutex;
inline uintptr_t base{};
inline JStarsTraining::EntryHook launch_hook, knife_effect_hook;
using NativeLaunch=void(__attribute__((sysv_abi))*)(void*,const void*,const void*);
inline void (*around_projectile_launch)(void*,const void*,const void*,NativeLaunch){};
inline void (*previous_reset)(){};
inline void (*previous_motion)(void*){};
inline void (*previous_track)(const void*,const void*){};
inline float (*previous_scale)(const void*){};
inline float (*previous_clock)(const void*){};
inline bool (*previous_branch)(void*,const void*){};
inline bool (*previous_selected_action)(const void*,void*){};
inline const void* (*previous_resource)(void*,const void*){};

template<class Fn> inline auto Native(uintptr_t rva) { return JStarsGuest::Cast<Fn>(base+rva); }
using PointerLookup = const void* (__attribute__((sysv_abi)) *)(int);
using Position = int (__attribute__((sysv_abi)) *)(float*,int);

inline const void* Fighter(int id) {
    if (static_cast<unsigned>(id)>=Slots) return nullptr;
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
    return fighter && Field<int>(fighter,0x3c)==Character && Field<int>(fighter,0xac)>0 ?
        fighter : nullptr;
}
inline const void* Model(int id) {
    return JStarsMotionProbe::LandingComponent(id,3,0x7b1340);
}
inline std::vector<unsigned char> BuildKnife(std::span<const unsigned char> stock) {
    using namespace JStarsEffortAction;
    Tables tables;
    if(!SplitTables(stock,tables))return {};
    const auto entry=Field<Group>(tables[0].data(),0);
    if(entry.kind!=1 || entry.edge_count!=2 || tables[0].size()!=HorizontalGroup*sizeof(Group))return {};
    std::vector<Group> groups;
    std::vector<Edge> edges;
    std::vector<unsigned char> poses(tables[5].begin(),tables[5].end());
    for(size_t i=0;i<tables[0].size();i+=sizeof(Group))groups.push_back(Field<Group>(tables[0].data(),i));
    for(size_t i=0;i<tables[1].size();i+=sizeof(Edge))edges.push_back(Field<Edge>(tables[1].data(),i));
    const auto entry_edges=std::array{edges[entry.first_edge],edges[entry.first_edge+1]};
    const auto first=static_cast<uint8_t>(groups.size());
    groups[0].first_edge=static_cast<uint16_t>(edges.size());
    groups[0].edge_count=3;
    edges.insert(edges.end(),entry_edges.begin(),entry_edges.end());
    edges.push_back({first,0,LocalEdge,0,0});
    constexpr std::array clips{ThirdSquareImpact,ThirdSquareRecovery};
    const auto recovery_pose=tables[5].subspan(2*Widths[5],Widths[5]);
    for(unsigned phase=0;phase<clips.size();++phase) {
        const auto record=poses.size()/Widths[5];
        // The stock recovery row carries no melee or projectile launch records.
        poses.insert(poses.end(),recovery_pose.begin(),recovery_pose.end());
        Put(poses.data(),record*Widths[5],int16_t(clips[phase]));
        groups.push_back({2,uint16_t(record),uint16_t(edges.size()),1});
        const bool recovery=phase==clips.size()-1;
        edges.push_back({recovery?uint8_t{0}:uint8_t(first+phase+1),0,recovery?uint16_t{0}:LocalEdge,0,1});
    }
    tables[0]={reinterpret_cast<const unsigned char*>(groups.data()),groups.size()*sizeof(Group)};
    tables[1]={reinterpret_cast<const unsigned char*>(edges.data()),edges.size()*sizeof(Edge)};
    tables[5]=poses;
    std::vector<unsigned char> result;
    Append(result,Signature);
    for(size_t i=0;i<tables.size();++i) {
        Append(result,static_cast<uint32_t>(tables[i].size()/Widths[i]));
        result.insert(result.end(),tables[i].begin(),tables[i].end());
    }
    return result;
}

inline const void* KnifeResource(std::span<const unsigned char> stock) {
    if(stock.size()<KnifeAssetSize || Field<uint32_t>(stock.data(),0)!=JStarsEffortAction::Signature ||
       Field<uint32_t>(stock.data(),4)!=6 ||
       JStarsMotionProbe::SaikiAssetFingerprint(stock.data(),KnifeAssetSize)!=KnifeAssetHash)return nullptr;
    static const auto replacement=BuildKnife(stock.first(KnifeAssetSize));
    return replacement.empty()?nullptr:replacement.data();
}

inline const void* ReplaceResource(void* runner,const void* stock) {
    const auto* prior=previous_resource?previous_resource(runner,stock):stock;
    if(!stock || prior!=stock || !runner || Field<uint32_t>(stock,4)!=6)return prior;
    const auto* model=static_cast<const unsigned char*>(runner)-0x7c0;
    if(Field<uintptr_t>(model,0)!=base+0x7b1340)return prior;
    const int id=Field<int>(Field<const void*>(model,0x10),8);
    const void* owner_runner=nullptr;
    const auto native=Fighter(id)?JStarsEffortAction::StockAsset(id,Knife,&owner_runner):
        std::span<const unsigned char>{};
    if(owner_runner==runner && native.data()==stock)
        if(const auto* replacement=KnifeResource(native))return replacement;
    return prior;
}

inline Player& Current(int id,const void* fighter,const void* model) {
    auto& slot=slots[id];
    if(slot.player.fighter!=fighter || slot.player.model!=model) {
        slot.player={fighter,model};
        slot.animation=nullptr;
    }
    return slot.player;
}
inline void Reset() {
    if(previous_reset)previous_reset();
    std::scoped_lock lock(state_mutex);
    for(auto& slot:slots){slot.player={};slot.animation=nullptr;}
}

inline bool FourthSquareActive(int id,const void* fighter,const void* model) {
    if(unsigned(id)>=Slots || !fighter || Field<int>(fighter,0x3c)!=Character)return false;
    std::scoped_lock lock(state_mutex);
    const auto& state=slots[id].player;
    return state.fighter==fighter && state.model==model && state.action==Knife &&
        !state.can_follow_knife && state.effect!=Enhancement::HorizontalKnife;
}

inline bool FourthSquareHit(const void* hit) {
    if (Field<int>(hit,0x84)!=Knife) return false;
    const int source=Field<int>(hit,Field<int>(hit,0x0c)==0 ? 0 : 4);
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(source);
    return fighter && FourthSquareActive(source,fighter,Model(source));
}

inline JStarsBurstTypes::TorikoNailResponse NailContact(const void* hit) {
    using JStarsBurstTypes::TorikoNailResponse;
    if (Field<int>(hit,0x84)!=NailStrike || Field<int>(hit,0x0c)!=0 || Field<int>(hit,0x14)!=1)
        return TorikoNailResponse::None;
    const int source=Field<int>(hit,0);
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(source);
    if (!fighter || Field<int>(fighter,0x3c)!=Character) return TorikoNailResponse::None;
    // All Nail Punch routes use bundle 24, row 0 for the opening strike.
    // The later loops and finishers have distinct attack records, including
    // the Max Nail branch. A missed opener does not promote a later hit.
    const auto* opening=JStarsEffortStrike::Bundle(Native<PointerLookup>(0x3f0e0)(source),24);
    return opening && Field<const void*>(hit,0xa0)==opening
        ? TorikoNailResponse::Opening : TorikoNailResponse::FollowUp;
}

inline bool AttackAction(int action) {
    return (action>=23 && action<=46) || (action>=Nail && action<=NailStrike) ||
        action==107 || action==108 || action==131;
}
inline const void* Context(const void* model) {
    const auto* context=Field<const void*>(model,0x890);
    return context && Field<uintptr_t>(context,0)==base+0x7aef10 ? context : nullptr;
}

inline bool ChargeExit(const void* context,const void* edge) {
    const auto* pose=Field<const void*>(context,0x50);
    const auto* resource=Field<const void*>(context,0x30);
    const auto* group=Field<const void*>(context,0x38);
    if(!pose || !resource || !group || Field<uint8_t>(edge,0)!=0)return false;
    const auto* edges=Field<const unsigned char*>(resource,0x20);
    const auto first=Field<uint16_t>(group,4);
    const auto count=Field<uint16_t>(group,6);
    const auto limit=Field<uint32_t>(resource,0x28)/2;
    if(!edges || first+count>limit || !count)return false;
    bool owned=false;
    for(unsigned n=0;n<count;++n)owned|=edge==edges+(first+n)*8;
    if(!owned)return false;
    const int clip=Field<int16_t>(pose,0);
    const auto selector=Field<uint8_t>(edge,1);
    const int action=Action(context);
    // Toriko uses his Eat Meat resource branch for native stamina charge.
    // Some full-release paths exit the loop directly. An interrupted action
    // never traverses one of these authored exits.
    if(action==EatMeat || action==EatMeatRecovery)
        return selector==0 && (clip==326 || (action==EatMeat && clip==325));
    return action==83 && ((clip==14 && selector==0) || (clip==15 && selector==1));
}
inline bool OnBranch(void* runner,const void* edge) {
    if(previous_branch && previous_branch(runner,edge))return true;
    const auto* context=edge ? Field<const void*>(runner,0xd0):nullptr;
    if(!context || Field<uintptr_t>(context,0)!=base+0x7aef10)return false;
    const int id=Field<int>(context,8);
    const int action=Action(context);
    if(action!=83 && action!=EatMeat && action!=EatMeatRecovery)return false;
    const auto* fighter=Fighter(id);
    if(!fighter || JStarsLimitBurst::bursts[id].phase!=JStarsLimitBurst::Phase::Idle)return false;
    const auto* model=Model(id);
    if(!model || static_cast<const unsigned char*>(model)+0x7c0!=runner ||
       !ChargeExit(context,edge))return false;
    std::scoped_lock lock(state_mutex);
    Current(id,fighter,model).charged=true;
    JStarsLatency::Record("toriko_charge_ready",id,action,0);
    return false;
}

inline bool ContinuesNail(const Player& state,int action) {
    return state.effect==Enhancement::MaxNail &&
        (action==Nail || action==NailStep || action==NailStrike);
}

inline bool SelectAction(const void* model,void* descriptor) {
    if(previous_selected_action && previous_selected_action(model,descriptor))return true;
    if(Field<int>(descriptor,4)!=NailStrike)return false;
    const auto* owner=Field<const void*>(model,0x10);
    const int id=owner?Field<int>(owner,8):-1;
    const auto* fighter=Fighter(id);
    if(!fighter)return false;
    std::scoped_lock lock(state_mutex);
    if(ContinuesNail(Current(id,fighter,model),Field<int>(model,0x594)))
        Put(descriptor,0,MaxNailVariant);
    return false;
}

inline bool CrumpleAttacker(int id,int source,const void* fighter) {
    if(source==id || static_cast<unsigned>(source)>=Slots)return false;
    const auto* attacker=JStarsMotionProbe::FindFighterComponent(source);
    const auto* model=Model(source);
    if(!attacker || !model || Field<int>(attacker,0xac)<=0 ||
       Field<int>(attacker,0x28)==Field<int>(fighter,0x28))return false;
    const int action=Field<int>(model,0x594);
    if(action>=53 && action<=68)return false;
    const auto* row=JStarsMotionProbe::NativeActionRow(source,53);
    if(!row)return false;
    alignas(16) std::array<unsigned char,0xa0> response{};
    JStarsMotionProbe::DescribeActorAction(response.data(),source,0,row);
    Put(response.data(),0x20,id);
    using Event=void(__attribute__((sysv_abi))*)(int,int,int,const void*,uintptr_t,uint64_t);
    Native<Event>(0x3c730)(0x17,source,source,response.data(),0,0);
    JStarsLatency::Record("toriko_perfect_guard_crumple",id,source,53);
    return true;
}

inline int Start(void* model,const void* descriptor,JStarsMotionProbe::ModelStart original) {
    if(!descriptor || Field<uintptr_t>(model,0)!=base+0x7b1340)return original(model,descriptor);
    const auto* owner=Field<const void*>(model,0x10);
    const int id=owner?Field<int>(owner,8):-1;
    const auto* fighter=Fighter(id);
    if(!fighter)return original(model,descriptor);
    const int action=Field<int>(descriptor,4);
    const int previous=Field<int>(model,0x594);
    const int attacker=Field<int>(descriptor,0x20);
    const int variant=Field<int>(descriptor,0);
    const bool regular_knife=action==Knife && variant==0;
    bool charged{},continuation{},follow{},speed{};
    Enhancement route{};
    {
        std::scoped_lock lock(state_mutex);
        auto& state=Current(id,fighter,model);
        charged=state.charged;
        follow=action==Knife && state.follow_requested && previous==Knife &&
            variant==StockKnifeLink;
        continuation=(action==NailStrike || action==NailStep) &&
            ContinuesNail(state,previous);
        if(follow)route=Enhancement::HorizontalKnife;
        else if(continuation || (charged && action==Nail))route=Enhancement::MaxNail;
        else if(charged && regular_knife)route=Enhancement::KnifeCone;
        else if(charged && action==Fork)route=Enhancement::MirrorFork;
        else if(charged && action==PerfectGuard)route=Enhancement::GuardCrumple;
        // Nail's opening hit registers on the stock strike boundary.
        // Advancing that phase early can select recovery before contact.
        speed=!follow && !(continuation && action==NailStrike) &&
            ((charged && AttackAction(action)) || (state.faster && continuation) ||
             route==Enhancement::GuardCrumple);
    }
    alignas(16) std::array<unsigned char,0xa0> horizontal{};
    if(follow) {
        std::memcpy(horizontal.data(),descriptor,horizontal.size());
        Put(horizontal.data(),0,HorizontalVariant);
        descriptor=horizontal.data();
    }
    const int result=original(model,descriptor);
    const auto* context=Context(model);
    if(follow) {
        const auto* pose=Field<const void*>(context,0x50);
        if(!pose || Field<int16_t>(pose,0)!=ThirdSquareImpact)return result;
        JStarsLatency::Record("toriko_horizontal_knife_pose",id,Knife,ThirdSquareImpact);
    }
    if(!context || Action(context)!=action || Field<int>(model,0x594)!=action ||
       (!result && previous==action && !follow))return result;
    const bool committed_guard=route==Enhancement::GuardCrumple &&
        CrumpleAttacker(id,attacker,fighter);
    if(route==Enhancement::GuardCrumple && !committed_guard)route=Enhancement::None;
    {
        std::scoped_lock lock(state_mutex);
        auto& state=Current(id,fighter,model);
        if(action==FirstSquare && !JStarsEffortAction::OwnsRetaliation(id))
            state.square_chain=1;
        else if(action>=SecondSquare && action<=ThirdSquare && state.action==previous &&
                previous==action-1 && state.square_chain==static_cast<unsigned>(action-FirstSquare))
            ++state.square_chain;
        else
            state.square_chain=0;
        if(!follow)state.knife_launch={};
        state.action=action;
        state.effect=route;
        state.faster=speed;
        state.can_follow_knife=regular_knife;
        state.follow_requested=false;
        state.follow_released=false;
        state.follow_buffered=false;
        state.square_circle_buffered=false;
        state.square_knockback=false;
        if(route!=Enhancement::None && !continuation && charged)state.charged=false;
        if(!speed)slots[id].animation=nullptr;
    }
    if(route!=Enhancement::None)JStarsLatency::Record("toriko_skill_route",id,action,static_cast<int>(route));
    return result;
}

inline void Track(const void* runner,const void* context) {
    if(previous_track)previous_track(runner,context);
    const int id=Field<int>(context,8);
    if(static_cast<unsigned>(id)>=Slots)return;
    const auto* model=Model(id);
    if(!model || runner!=static_cast<const unsigned char*>(model)+0x7c0)return;
    const auto* fighter=Fighter(id);
    if(!fighter)return;
    bool speed{};
    {
        std::scoped_lock lock(state_mutex);
        const auto& state=Current(id,fighter,model);
        speed=state.faster && state.action==Action(context);
    }
    using State=const void*(__attribute__((sysv_abi))*)(const void*);
    const auto* presentation=speed?Native<PointerLookup>(0x3cec0)(id):nullptr;
    slots[id].animation=presentation?Native<State>(0x321ef0)(presentation):nullptr;
}
inline float AnimationScale(const void* state) {
    const float inherited=previous_scale?previous_scale(state):1.f;
    if(state)for(const auto& slot:slots)
        if(slot.animation.load(std::memory_order_relaxed)==state)return inherited*AttackPlayback;
    return inherited;
}
inline float ClockScale(const void* context) {
    const float inherited=previous_clock?previous_clock(context):1.f;
    if(Field<uintptr_t>(context,0)!=base+0x7aef10)return inherited;
    const int id=Field<int>(context,8);
    if(static_cast<unsigned>(id)>=Slots || !slots[id].animation.load(std::memory_order_relaxed))
        return inherited;
    std::scoped_lock lock(state_mutex);
    const auto& state=slots[id].player;
    return state.model && state.faster && Field<const void*>(state.model,0x890)==context &&
        state.action==Action(context)?inherited*AttackPlayback:inherited;
}

inline bool KnifeFollowOpen(int clip,float elapsed) {
    return clip==KnifeRecovery || (clip==KnifeKick && std::isfinite(elapsed) &&
        KnifeStartupFrames+elapsed*60.f>KnifeFollowFrame+0.0001f);
}

inline float PhaseSeconds(const void* context) {
    using Elapsed=float(__attribute__((sysv_abi))*)(const void*);
    return Native<Elapsed>(0x2f2c50)(static_cast<const unsigned char*>(context)+0x10);
}

inline int HorizontalPhase(const void* context);
inline void ReleaseHorizontalKnife(int id,const void* fighter,const void* model,const void* context);

inline void Tick(void* actor) {
    if(previous_motion)previous_motion(actor);
    const int action=Field<int>(actor,0xb4);
    if(action!=Knife && action!=ThirdSquare)return;
    const int id=Field<int>(actor,8);
    const auto* fighter=Fighter(id);
    auto* model=const_cast<void*>(fighter?Model(id):nullptr);
    const auto* context=model?Context(model):nullptr;
    const auto* pose=context?Field<const void*>(context,0x50):nullptr;
    if(!pose || Action(context)!=action || Field<int>(model,0x594)!=action)return;
    const int clip=Field<int16_t>(pose,0);
    if(action==Knife && clip==ThirdSquareImpact && HorizontalPhase(context)==0) {
        ReleaseHorizontalKnife(id,fighter,model,context);
        return;
    }
    if(!(Field<float>(actor,0xbe4)>0.f) ||
       Field<int>(fighter,0xb8)<=0 || JStarsMotionProbe::StaminaBroken(id))return;
    const auto* input=JStarsMotionProbe::LocalBattleInput(id);
    if(!input)return;
    using Command=int(__attribute__((sysv_abi))*)(const void*,int);
    const auto command=Field<Command>(Field<const void*>(input,0),0x60);
    const bool pressed=command(input,17)!=0;
    const bool neutral_pressed=pressed && !command(input,18) && !command(input,19);
    if(action==ThirdSquare) {
        if(clip!=ThirdSquareImpact && clip!=ThirdSquareRecovery)return;
        const bool end_lag=clip==ThirdSquareRecovery ||
            PhaseSeconds(context)>=ThirdSquareLastActiveFrame/60.f;
        {
            std::scoped_lock lock(state_mutex);
            auto& state=Current(id,fighter,model);
            if(state.action!=ThirdSquare || state.square_chain!=3)return;
            if(neutral_pressed)state.square_circle_buffered=true;
            if(!end_lag || !state.square_circle_buffered || !state.square_knockback)return;
        }
        if(JStarsKenshinCancel::StartSpecial(model,id,ThirdSquare,Knife,"toriko_third_square_circle")) {
            std::scoped_lock lock(state_mutex);
            Current(id,fighter,model).square_circle_buffered=false;
        }
        return;
    }
    if(clip<KnifeStartup || clip>KnifeRecovery)return;
    const float elapsed=clip==KnifeKick?PhaseSeconds(context):0.f;
    const bool held=(Field<uint32_t>(input,0x21c)&(1u<<17))!=0;
    {
        std::scoped_lock lock(state_mutex);
        auto& state=Current(id,fighter,model);
        if(state.action!=Knife || !state.can_follow_knife || state.follow_requested)return;
        if(state.follow_released && neutral_pressed)state.follow_buffered=true;
        if(!held && !pressed)state.follow_released=true;
        if(!state.follow_buffered || !KnifeFollowOpen(clip,elapsed))return;
        state.follow_requested=true;
    }
    if(!KnifeResource(JStarsEffortAction::StockAsset(id,Knife)) ||
       !JStarsKenshinCancel::StartSpecial(model,id,Knife,Knife,"toriko_horizontal_knife",
                                        ThirdSquare,StockKnifeLink)) {
        std::scoped_lock lock(state_mutex);
        Current(id,fighter,model).follow_requested=false;
    }
}

enum class Placement { Native, KnifeLeft, KnifeRight, ForkOriginal, ForkMirror, KnifeHorizontal };
struct ForkLaunch {
    alignas(16) std::array<float,4> root{};
    std::array<float,4> origin{}, direction{};
    float yaw{};
    bool captured{};
};
struct LaunchPlacement {
    const void* row{};
    int id{-1};
    Placement placement{};
    ForkLaunch* fork{};
};
inline thread_local LaunchPlacement placement{};

inline void ObserveHit(const void* hit) {
    if(Field<int>(hit,0x84)!=ThirdSquare || !JStarsKenshinCancel::HitstunContact(hit))return;
    const int reaction=Field<int>(hit,0x10);
    if(reaction<55 || reaction>59)return;
    const int id=Field<int>(hit,0);
    const auto* fighter=Fighter(id);
    const auto* model=fighter?Model(id):nullptr;
    if(!model || Field<int>(model,0x594)!=ThirdSquare)return;
    // Bundle 2 row 2 is the opening hit at frame 3. Row 1 is
    // the frame-26 knockback that closes the third Square.
    const auto* bundle=JStarsEffortStrike::Bundle(Native<PointerLookup>(0x3f0e0)(id),2);
    if(!bundle || Field<const void*>(hit,0xa0)!=bundle+JStarsEffortStrike::RecordSize)return;
    std::scoped_lock lock(state_mutex);
    auto& state=Current(id,fighter,model);
    if(state.action==ThirdSquare && state.square_chain==3){
        state.square_knockback=true;
        JStarsLatency::Record("toriko_third_square_knockback",id,reaction);
    }
}

inline std::array<float,4> Axis(const void* packet) {
    auto axis=Field<std::array<float,4>>(packet,0x30);
    const float length=std::hypot(axis[0],axis[2]);
    if(!(std::isfinite(length) && length>.001f))return {};
    return {axis[2]/length,0.f,-axis[0]/length,0.f};
}
inline bool Place(void* packet,Placement mode,const std::array<float,4>& root,float yaw=0.f) {
    auto direction=Field<std::array<float,4>>(packet,0x30);
    if(mode==Placement::KnifeLeft || mode==Placement::KnifeRight) {
        constexpr float cosine=.99619470f, sine=.08715574f; // Five degrees per side.
        const float sign=mode==Placement::KnifeLeft?-sine:sine;
        const float x=direction[0],z=direction[2];
        direction[0]=x*cosine+z*sign;
        direction[2]=z*cosine-x*sign;
        Put(packet,0x30,direction);
        return true;
    }
    auto origin=Field<std::array<float,4>>(packet,0);
    if(mode==Placement::ForkMirror) {
        // Reflect only Toriko's lateral spawn offset. Both copies retain
        // the same forward heading even when the native aim is off-axis.
        const float right_x=std::cos(yaw), right_z=-std::sin(yaw);
        const float side=(origin[0]-root[0])*right_x+(origin[2]-root[2])*right_z;
        origin[0]-=2.f*side*right_x;
        origin[2]-=2.f*side*right_z;
    } else if(mode==Placement::KnifeHorizontal) {
        const auto axis=Axis(packet);
        if(axis[0]==0.f && axis[2]==0.f)return false;
        origin[1]=root[1]+1.25f;
        direction[1]=0.f;
        direction[0]=-axis[2];
        direction[2]=axis[0];
        Put(packet,0x30,direction);
        Put(packet,0x50,Field<float>(packet,0x50)+std::numbers::pi_v<float>*.5f);
    } else return false;
    for(unsigned offset:{0u,0x10u,0x20u})Put(packet,offset,origin);
    return true;
}
inline void AdjustPacket(void* packet,const void* row,const void*,const void*) {
    if(row!=placement.row || placement.placement==Placement::Native)return;
    if(placement.placement==Placement::ForkOriginal) {
        auto& fork=*placement.fork;
        fork.origin=Field<std::array<float,4>>(packet,0);
        fork.direction=Field<std::array<float,4>>(packet,0x30);
        fork.captured=true;
        return;
    }
    if(placement.placement==Placement::ForkMirror) {
        const auto& fork=*placement.fork;
        Put(packet,0,fork.origin);
        Put(packet,0x30,fork.direction);
        Place(packet,Placement::ForkMirror,fork.root,fork.yaw);
        return;
    }
    alignas(16) std::array<float,4> root{};
    if(placement.placement==Placement::KnifeHorizontal &&
       !Native<Position>(0x3d1d0)(root.data(),placement.id))return;
    Place(packet,placement.placement,root);
}

inline int HorizontalPhase(const void* context) {
    if(Action(context)!=Knife)return -1;
    const auto* resource=Field<const void*>(context,0x30);
    const auto* group=Field<const void*>(context,0x38);
    const auto* pose=Field<const void*>(context,0x50);
    if(!group || !pose || Field<uint32_t>(resource,0x18)!=2*(HorizontalGroup+2))return -1;
    const int phase=Field<int16_t>(pose,0)-ThirdSquareImpact;
    const auto* groups=Field<const unsigned char*>(resource,0x10);
    return unsigned(phase)<2 && groups &&
        group==groups+(HorizontalGroup+phase)*sizeof(JStarsEffortAction::Group)?phase:-1;
}

inline bool SeekHorizontalClip(void* timeline) {
    auto* body=static_cast<unsigned char*>(timeline)-0x908;
    const int id=Field<int>(timeline,8);
    if(unsigned(id)>=Slots || Field<uintptr_t>(body,0)!=base+0x7b1490 ||
       Field<int>(body,0xb78)!=id || Field<int>(body,0xb84)!=ThirdSquareImpact || !Fighter(id))
        return false;
    const auto* model=Model(id);
    if(HorizontalPhase(model?Context(model):nullptr)!=0)return false;

    using State=void*(__attribute__((sysv_abi))*)(const void*);
    const auto* render=Native<PointerLookup>(0x3cec0)(id);
    auto* state=render?Native<State>(0x321ef0)(render):nullptr;
    auto* slot=Field<unsigned char*>(state,0x20);
    const auto* clip=Field<const void*>(slot,0);
    if(!clip || !(Field<float>(clip,0x38)>HorizontalStartFrame))return false;
    if(Field<float>(slot,8)>=HorizontalStartFrame)return true;
    Put(slot,8,HorizontalStartFrame);
    Put(slot,0xc,HorizontalStartFrame);
    return true;
}

inline void __attribute__((sysv_abi)) BindKnifeEffects(void* timeline,const void* native) {
    using Bind=void(__attribute__((sysv_abi))*)(void*,const void*);
    // The skeletal clip is installed here. Begin at the requested frame
    // before the game samples the first pose or queues its earlier effects.
    if(reinterpret_cast<uintptr_t>(__builtin_return_address(0))==base+0x544b6 &&
       SeekHorizontalClip(timeline))native=nullptr;
    JStarsGuest::Cast<Bind>(knife_effect_hook.Original())(timeline,native);
}

inline void ReleaseHorizontalKnife(int id,const void* fighter,const void* model,const void* context) {
    const float elapsed=PhaseSeconds(context);
    if(!(elapsed>=HorizontalReleaseSeconds-0.00001f)) {
        // The presentation event can arrive after the action is committed.
        // Also seek on its first battle updates if it is already installed.
        if(elapsed<=2.f/60.f) {
            auto* body=const_cast<unsigned char*>(static_cast<const unsigned char*>(
                JStarsMotionProbe::LandingComponent(id,2,0x7b1490)));
            if(body)SeekHorizontalClip(body+0x908);
        }
        return;
    }
    KnifeLaunch launch{};
    {
        std::scoped_lock lock(state_mutex);
        auto& state=Current(id,fighter,model);
        if(state.action!=Knife || state.effect!=Enhancement::HorizontalKnife)return;
        launch=std::exchange(state.knife_launch,KnifeLaunch{});
    }
    if(!launch.manager || Field<int>(launch.manager,8)!=id ||
       Field<uintptr_t>(launch.manager,0)!=base+0x7b2de0)return;
    // Reuse the manager and immutable blade record from this cast's first
    // Flying Leg Knife. Both peers release through the battle action clock.
    struct Restore{LaunchPlacement previous=placement;~Restore(){placement=previous;}} restore;
    placement={launch.row,id,Placement::KnifeHorizontal};
    const auto original=JStarsGuest::Cast<NativeLaunch>(launch_hook.Original());
    if(around_projectile_launch)around_projectile_launch(launch.manager,launch.row,nullptr,original);
    else original(launch.manager,launch.row,nullptr);
    JStarsLatency::Record("toriko_horizontal_knife_release",id,Knife,12);
}

inline void __attribute__((sysv_abi)) LaunchBody(void* manager,const void* row,const void* parent) {
    const auto original=JStarsGuest::Cast<NativeLaunch>(launch_hook.Original());
    if(!row || Field<int16_t>(row,0)!=1)return original(manager,row,parent);
    const int effect=Field<int16_t>(row,2);
    if(effect!=12 && effect!=13)return original(manager,row,parent);
    const int id=Field<int>(manager,8);
    const auto* fighter=Fighter(id);
    const auto* model=fighter?Model(id):nullptr;
    if(!model)return original(manager,row,parent);
    const int action=Field<int>(model,0x594);
    const bool knife=action==Knife && effect==12 && Field<float>(row,0xc)>2.f;
    Enhancement route{};
    {
        std::scoped_lock lock(state_mutex);
        auto& state=Current(id,fighter,model);
        if(state.action==action){
            route=state.effect;
            if(knife && state.can_follow_knife)state.knife_launch={manager,row};
        }
    }
    struct Restore{LaunchPlacement previous=placement;~Restore(){placement=previous;}} restore;
    placement={row,id,Placement::Native};
    ForkLaunch fork;
    alignas(16) std::array<float,4> facing{};
    if(action==Fork && effect==13 && route==Enhancement::MirrorFork && Field<float>(row,0xc)>0.f &&
       Native<Position>(0x3d1d0)(fork.root.data(),id) &&
       Native<Position>(0x3d250)(facing.data(),id) && std::isfinite(facing[1])) {
        fork.yaw=facing[1];
        placement.placement=Placement::ForkOriginal;
        placement.fork=&fork;
    }
    original(manager,row,parent);
    if(knife && route==Enhancement::KnifeCone) {
        placement.placement=Placement::KnifeLeft;
        original(manager,row,parent);
        placement.placement=Placement::KnifeRight;
        original(manager,row,parent);
    } else if(fork.captured) {
        // The fork is made of several native collision members. Duplicate
        // each launch member and let its own phase changes run normally.
        placement.placement=Placement::ForkMirror;
        original(manager,row,parent);
    }
}

inline void __attribute__((sysv_abi)) Launch(void* manager,const void* row,const void* parent) {
    if(around_projectile_launch)around_projectile_launch(manager,row,parent,&LaunchBody);
    else LaunchBody(manager,row,parent);
}

inline void Prepare(uintptr_t address,size_t size) {
    if(!JStarsMotionProbe::fast_r2_animations)return;
    base=address;
    using namespace JStarsMotionProbe;
    previous_reset=JStarsAceSasuke::reset_extra_character_state;
    JStarsAceSasuke::reset_extra_character_state=&Reset;
    previous_branch=JStarsEffortAction::additional_branch;
    JStarsEffortAction::additional_branch=&OnBranch;
    previous_selected_action=intercept_selected_action;
    intercept_selected_action=&SelectAction;
    previous_motion=after_motion;after_motion=&Tick;
    previous_track=track_extra_animation;track_extra_animation=&Track;
    previous_scale=extra_animation_scale;extra_animation_scale=&AnimationScale;
    previous_clock=action_clock_scale;action_clock_scale=&ClockScale;
    dispatch_model_start=&Start;
    previous_resource=replace_action_resource;replace_action_resource=&ReplaceResource;
    auto effects=knife_effect_hook.Prepare(base,size,0x4b280,
        JStarsMods::Hex("554889e54156534889f34989fe498d7e10"),uintptr_t(&BindKnifeEffects));
    effects.owner="replus:toriko-knife-effects";
    JStarsMods::plan.patches.push_back(std::move(effects));
    JStarsKenshinCancel::observe_resolved_hit=&ObserveHit;
    JStarsBurstTypes::toriko_fourth_square=&FourthSquareHit;
    JStarsBurstTypes::toriko_nail_contact=&NailContact;
    JStarsAceSasuke::adjust_spawn_packet=&AdjustPacket;
    auto patch=launch_hook.Prepare(base,size,0x82aa0,
        JStarsMods::Hex("554889e54157415641554154534881ec48010000"),JStarsGuest::Address(&Launch));
    patch.owner="replus:toriko-specials";
    JStarsMods::plan.patches.push_back(std::move(patch));
}
}
