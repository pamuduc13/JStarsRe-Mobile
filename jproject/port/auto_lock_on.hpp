// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_runtime.hpp"
#include "replus_motion_probe.hpp"
#include "menu_text_viewport.hpp"
#include "battle_control_settings.hpp"
#include <numbers>

namespace JStarsAutoLock {
inline bool enabled{};
inline bool use_profiles{};
inline bool Configured() { return use_profiles || enabled; }
inline bool PlayerEnabled(int player) {
    if(static_cast<unsigned>(player)>=4)return false;
    return use_profiles?JStarsBattleControls::Get(player).auto_lock:enabled;
}
inline bool OfflinePlayerEnabled(int actor,int player,uint8_t site) {
    if(!use_profiles)return PlayerEnabled(player);
    // Gallery applies the option observed by this fighter during the match.
    return JStarsGalleryReplayInput::Sample(actor,JStarsGalleryReplayInput::Signal::AutoLockEnabled,site,
        [&]{return PlayerEnabled(player);})!=0;
}
inline uintptr_t base{};
inline JStarsTraining::EntryHook set_hook,update_hook,cpu_lock_packet_hook,guard_refresh_hook;
inline struct GuardPruneBridge {
    void* code{};
    ~GuardPruneBridge(){if(code)VirtualFree(code,0,MEM_RELEASE);}
} guard_prune_bridge;
using JStarsMotionProbe::Field;
using Set = void (__attribute__((sysv_abi)) *)(void*, int);
using Update = void (__attribute__((sysv_abi)) *)(void*);
using Lookup = uintptr_t (__attribute__((sysv_abi)) *)(uintptr_t, int);
using Scene = uintptr_t (__attribute__((sysv_abi)) *)();

struct Point { float x{}, y{}, z{}; };
inline Point Sub(Point a, Point b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
inline float Dot(Point a,Point b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline Point Cross(Point a,Point b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
inline bool Normalize(Point& p) {
    const float length=std::sqrt(Dot(p,p));
    if(!std::isfinite(length)||length<.0001f)return false;
    p={p.x/length,p.y/length,p.z/length};return true;
}
inline bool OnScreen(Point eye,Point aim,Point target,float fov,float roll,float aspect) {
    if(!(fov>1.f&&fov<179.f&&aspect>.1f&&aspect<10.f)||!std::isfinite(roll))return false;
    auto forward=Sub(aim,eye);
    if(!Normalize(forward))return false;
    auto right=Cross(forward,{0,1,0});
    if(!Normalize(right))return false;
    const auto up=Cross(right,forward), delta=Sub(target,eye);
    const float depth=Dot(delta,forward);
    if(!(depth>.1f&&depth<1000.f))return false;
    const float x=Dot(delta,right),y=Dot(delta,up);
    const float c=std::cos(roll),s=std::sin(roll);
    const float half_height=depth*std::tan(fov*std::numbers::pi_v<float>/360.f);
    return std::abs(x*c+y*s)<half_height*aspect && std::abs(y*c-x*s)<half_height;
}

inline int LocalPlayer(int id) {
    if(JStarsNetworkInput::enabled){
        using Slots=void(__attribute__((sysv_abi))*)(int*,int*);
        using Actor=int(__attribute__((sysv_abi))*)(int,int);
        int slots[2]{-1,-1};JStarsGuest::Cast<Slots>(base+0x3c370)(&slots[0],&slots[1]);
        for(int player=0;player<2;++player)if(slots[player]>=0 &&
            JStarsGuest::Cast<Actor>(base+0x3b740)(slots[player],0)==id)return player;
        return -1;
    }
    using Input=const void* (__attribute__((sysv_abi)) *)(int);
    const auto input=JStarsGuest::Cast<Input>(base+0x3b7d0)(id);
    if(!input||Field<uintptr_t>(input,0)!=base+0x7b1e20||Field<int>(input,0x20c)!=id)return -1;
    const auto role=JStarsGalleryReplayInput::EffectiveRole(id,Field<int>(input,0x214),Field<int>(input,0x208));
    return role.route==1 && static_cast<unsigned>(role.device)<4?role.device:-1;
}

inline int Human(void* component,int* player=nullptr) {
    if(!component||Field<uintptr_t>(component,0)!=base+0x7b1bf0)return -1;
    const auto node=Field<const void*>(component,0x10);
    const int id=node?Field<int>(node,8):-1;
    if(static_cast<unsigned>(id)>=24)return -1;
    const int seat=LocalPlayer(id);
    if(player)*player=seat;
    return seat>=0?id:-1;
}
inline bool Gameplay() {
    using Active=int (__attribute__((sysv_abi)) *)();
    using Mode=int (__attribute__((sysv_abi)) *)(int);
    return JStarsGuest::Cast<Active>(base+0x3c5e0)() &&
           JStarsGuest::Cast<Mode>(base+0x3ef50)(0);
}
inline int Target(const void* node) {
    const auto payload=node?Field<const void*>(node,0x10):nullptr;
    return payload?Field<int>(payload,0):-1;
}
inline bool ReadMotion(int target,std::array<int,0x170/sizeof(int)>& motion) {
    using namespace JStarsTraining::Live;
    const auto controller=TagFighterComponent(base,target,4,0x7b13c0);
    if(!controller)return false;
    const auto actor=Read<uintptr_t>(controller+0x28);
    return ReadBattleField(actor,0,motion) && motion[8/sizeof(int)]==target;
}
inline bool PerfectGuard(int target) {
    std::array<int,0x170/sizeof(int)> motion{};
    if(ReadMotion(target,motion) && motion[0xb4/sizeof(int)]==21)return true;
    // The model runner publishes the selected guard graph separately from
    // the motion controller. Synchronized dispatch can update either first.
    const auto model=JStarsTraining::Live::TagFighterComponent(base,target,3,0x7b1340);
    return model && JStarsTraining::Live::Read<int>(model+0x594)==21;
}
inline bool KeepsLockDuringMovement(int target) {
    std::array<int,0x170/sizeof(int)> motion{};
    if(!ReadMotion(target,motion))return false;
    const int action=motion[0xb4/sizeof(int)],clip=motion[0x158/sizeof(int)];
    // Action 21 is the native successful Perfect Guard graph. Some fighters
    // have no visible animation clip during the vanish, so use its action ID.
    if(JStarsMotionProbe::IsGuardSidestep(action,clip) || action==21)return true;
    const int movement=motion[0x16c/sizeof(int)];
    const bool backward_run=action==10 && clip==39 && movement==6;
    if(!backward_run && clip!=57 && clip!=58)return false;
    using Character=int(__attribute__((sysv_abi))*)(int);
    const int character=JStarsGuest::Cast<Character>(base+0x3cd40)(target);
    // Kenshin's powered retreat uses the stock backward-run pose. Its
    // combat protection also must not be treated as concealment.
    return (character==22 && backward_run) ||
           JStarsMotionProbe::IsTsunaAirSidestep(action,clip,movement,character);
}

using FighterLookup=const void* (__attribute__((sysv_abi)) *)(int);
using FighterFlag=int (__attribute__((sysv_abi)) *)(const void*,int);
inline const void* Fighter(int target) {
    return JStarsGuest::Cast<FighterLookup>(base+0x3b980)(target);
}
inline FighterFlag Flag(const void* fighter) {
    const auto* type=fighter?Field<const void*>(fighter,0):nullptr;
    return type?Field<FighterFlag>(type,0x30):nullptr;
}
inline bool GuardLockRetained(int target) {
    using namespace JStarsTraining::Live;
    if(static_cast<unsigned>(target)>=24 || TagReserveSeat(target) || TagHiddenTrap(target) || !PerfectGuard(target))return false;
    const auto transform=TagFighterComponent(base,target,0,0x7b1840);
    // Transform +84 is the native render-visibility mask. The two ordinary
    // animation visibility reasons are reset by native messages 20/3c/40.
    // Other reasons (including a benched/trapped fighter) must still exclude it.
    if(!transform || (Read<uint32_t>(transform+0x84)&~3u) ||
       (Read<uint32_t>(transform+0x80)&(1u<<TagInactiveTransformReason)))return false;
    const auto* fighter=Fighter(target);
    const auto flag=Flag(fighter);
    return flag && !flag(fighter,5);
}
inline bool Concealed(int target,bool existing_lock=false) {
    using namespace JStarsTraining::Live;
    if (static_cast<unsigned>(target)>=24) return false;
    if(existing_lock && GuardLockRetained(target))return false;
    const auto transform=TagFighterComponent(base,target,0,0x7b1840);
    if (transform && Read<uint32_t>(transform+0x84)!=0) return true;
    const auto* fighter=Fighter(target);
    const auto flag=Flag(fighter);
    // The native list excludes flag 14. A combat-only flag 13 during an
    // authored dodge must not be promoted to a lock-breaking visibility loss.
    return flag && (flag(fighter,14)!=0 || (flag(fighter,13)!=0 && !KeepsLockDuringMovement(target)));
}

inline bool HeadConcealed(const void* component) {
    if (!component || Field<uintptr_t>(component,0)!=base+0x7b1bf0) return false;
    const int target=Target(Field<const void*>(component,0x1f8));
    const int resolved=JStarsTraining::Live::ResolveTagTarget(reinterpret_cast<uintptr_t>(component),target);
    return Concealed(resolved,Field<int>(component,0x28)!=0 && target==resolved);
}
inline bool Available(int actor,int target,bool existing_lock=false) {
    using namespace JStarsTraining::Live;
    if(target<0||target>=24||target==actor||Concealed(target,existing_lock))return false;
    // The native list has already applied team, KO, range and concealment
    // pruning. Recheck presence flags for direct/manual setter callers too.
    const auto* fighter=Fighter(target);
    const auto flag=Flag(fighter);
    return flag && !flag(fighter,5) && (!flag(fighter,14) || (existing_lock && GuardLockRetained(target)));
}

// Stock 69850 removes owned list records before its caller performs ordinary
// L1 handling or UpdateLock. Preserve only the already-locked head through
// a Perfect Guard vanish. KO, a real range failure, incompatible class and
// unrelated visibility reasons still reach the original removal path.
inline int __attribute__((sysv_abi)) RetainGuardPruneHead(const void* component,const void* node,
        const void* perception,const void* observer_class,const void* parameter,int rank,int previous_target) {
    if(!Field<int>(component,0x28) || node!=Field<const void*>(component,0x1f8))return 0;
    const int target=Target(node);
    if(target!=previous_target || !GuardLockRetained(target))return 0;
    const auto owner=Field<const void*>(component,0x10);
    if(!owner || Field<int>(owner,8)==target || !observer_class || !parameter)return 0;
    const auto* fighter=Fighter(target);
    using Class=const int* (__attribute__((sysv_abi)) *)(const void*);
    const auto get_class=Field<Class>(Field<const void*>(fighter,0),0x120);
    const auto* target_class=get_class?get_class(fighter):nullptr;
    if(!target_class || (Field<int>(observer_class,0)==0 && *target_class==2))return 0;
    if(rank>=0){
        const auto count=Field<int>(perception,0);
        if(rank>=count || count>8)return 0;
        const auto distance=Field<float>(perception,8+size_t(rank)*24);
        if(!(distance<=Field<float>(parameter,0)) && !Field<int>(perception,0x10+size_t(rank)*24))return 0;
    }
    return 1;
}

inline void PrepareGuardPrune(uintptr_t image,size_t size) {
    constexpr size_t site=0x69a50, resume=0x69a60, retained=0x69b0f;
    const auto original=JStarsMods::Hex("488b014885c00f84b3000000488d4808");
    JStarsMods::Require(!guard_prune_bridge.code && site+original.size()<=size &&
        std::memcmp(reinterpret_cast<const void*>(image+site),original.data(),original.size())==0,
        "native target-list removal changed");
    // R14 is the candidate node and R13d its native perception index. The
    // component, perception, observer class, lock parameter and the target
    // selected before pruning are native stack locals. RCX is used by the
    // displaced list-unlink search; preserve it and RDX and keep the SysV call
    // stack aligned when passing the seventh argument. Both continuations
    // overwrite the remaining volatile state before using it.
    auto code=JStarsMods::Hex(
        "5152488b7db84c89f6488b55c0488b4db04c8b45a84589e9"
        "4883ec108b45a489042448b80000000000000000ffd04883c4105a5985c0751a"
        "488b014885c07412488d4808ff25000000000000000000000000"
        "ff25000000000000000000000000");
    const auto callback=JStarsGuest::Address(&RetainGuardPruneHead);
    const auto next=image+resume, keep=image+retained;
    std::memcpy(code.data()+36,&callback,sizeof(callback));
    std::memcpy(code.data()+74,&next,sizeof(next));
    std::memcpy(code.data()+88,&keep,sizeof(keep));
    guard_prune_bridge.code=VirtualAlloc(nullptr,code.size(),MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    JStarsMods::Require(guard_prune_bridge.code,"native guard-lock bridge allocation failed");
    std::memcpy(guard_prune_bridge.code,code.data(),code.size());DWORD protection{};
    JStarsMods::Require(VirtualProtect(guard_prune_bridge.code,code.size(),PAGE_EXECUTE_READ,&protection) &&
        FlushInstructionCache(GetCurrentProcess(),guard_prune_bridge.code,code.size()),"native guard-lock bridge sealing failed");
    auto entry=JStarsMods::Hex("ff250000000000000000000000009090");
    std::memcpy(entry.data()+6,&guard_prune_bridge.code,sizeof(guard_prune_bridge.code));
    JStarsMods::plan.patches.push_back({"battle:perfect-guard-retain-lock",site,original,std::move(entry)});
}
inline void __attribute__((sysv_abi)) RefreshGuardTargets(void* component) {
    // The native refresh can rebuild the entire owned list on a perception
    // reset, before 69850 has a chance to retain the guarding opponent.
    // Keep that list through the guard graph; normal prune still checks KO,
    // range and class, and deliberate synchronized L1 remains available.
    if(component && Field<int>(component,0x28)){
        const auto owner=Field<const void*>(component,0x10);
        const auto* fighter=owner?Fighter(Field<int>(owner,8)):nullptr;
        const auto flag=Flag(fighter);
        const int target=Target(Field<const void*>(component,0x1f8));
        if(flag && !flag(fighter,4) && !flag(fighter,5) && GuardLockRetained(target))return;
    }
    JStarsGuest::Cast<Update>(guard_refresh_hook.Original())(component);
}
inline void PrepareGuardRefresh(uintptr_t image,size_t size){
    auto patch=guard_refresh_hook.Prepare(image,size,0x69380,
        JStarsMods::Hex("554889e54157415641554154534883ec58"),JStarsGuest::Address(&RefreshGuardTargets));
    patch.owner="battle:perfect-guard-retain-refresh";
    JStarsMods::plan.patches.push_back(std::move(patch));
}
inline bool CameraVisible(int actor,int target) {
    using namespace JStarsTraining::Live;
    using Component=uintptr_t (__attribute__((sysv_abi)) *)(uintptr_t,int,int);
    const auto entities=Read<uintptr_t>(base+0x7e5bb8);
    if(!entities||static_cast<unsigned>(actor)>=(Read<unsigned>(entities+0x98)>>1))return false;
    const auto component=JStarsGuest::Cast<Component>(base+0x8b0e0)(entities,actor,5);
    if(!component||Read<uintptr_t>(component)!=base+0x7b26d0)return false;
    const auto scene=JStarsGuest::Cast<Scene>(base+0xd7a00)();
    if(!scene)return false;
    const auto cameras=Read<uintptr_t>(scene+0x20),views=Read<uintptr_t>(scene+0x28);
    if(!Readable(Read<uintptr_t>(cameras+8),0x24)||!Readable(Read<uintptr_t>(views+8),0x24))return false;
    const auto view=JStarsGuest::Cast<Lookup>(base+0x2871b0)(views,Read<int>(component+0x28));
    if(!view)return false;
    // Use this player's currently bound camera, including Free Camera. Never
    // borrow the other split-screen player's view or the renderer's last view.
    const int camera_id=Read<int>(view+0x90);
    const auto camera=camera_id>0?JStarsGuest::Cast<Lookup>(base+0x2682b0)(cameras,camera_id):0;
    if(!Readable(camera,0xcc))return false;
    alignas(16) JStarsMotionProbe::CloneTransform transform{};
    using Transform=int (__attribute__((sysv_abi)) *)(void*,int);
    if(!JStarsGuest::Cast<Transform>(base+0x3d0e0)(transform.data(),target))return false;
    const auto point=[&](size_t offset){return Point{Read<float>(camera+offset),Read<float>(camera+offset+4),Read<float>(camera+offset+8)};};
    const auto resolution=JStarsGraphics::guest_resolution.value_or(JStarsGraphics::WindowSize{1280,720});
    float aspect=float(resolution.width)/resolution.height;
    // Native split gameplay has a separate 16:9 camera per seat; the source
    // canvas carries both. Its camera rectangles also cover ultrawide output.
    const auto layout=JStarsDualView::Snapshot();
    const int player=LocalPlayer(actor);
    if(layout.active&&!layout.mirrored&&static_cast<unsigned>(player)<2){
        const auto rect=layout.cameras[player];
        if(rect.bottom>rect.top)aspect*= (rect.right-rect.left)/(rect.bottom-rect.top);
    } else {
        const auto config=Read<uintptr_t>(base+0x7e4fe8);
        if(config&&Read<int>(config+0x18)==1)aspect=16.f/9.f;
    }
    return OnScreen(point(0x90),point(0xa0),{transform[12],transform[13]+1.f,transform[14]},
                    Read<float>(camera+0xc8),Read<float>(camera+0xc0),aspect);
}
inline bool Visible(int actor,int target) {
    return Available(actor,target) &&
        JStarsGalleryReplayInput::Sample(actor,JStarsGalleryReplayInput::Signal::LockVisible,
            static_cast<uint8_t>(target),[&]{return CameraVisible(actor,target);})!=0;
}
inline bool BlockManualUnlock(uintptr_t caller,bool locked,bool has_target) {
    return caller==0x6920c&&locked&&has_target;
}
struct RevealState {
    const void* component{};
    int selected{-1},camera_target{-1};
    std::array<bool,24> needs_view{};
    void Lost() {
        if(static_cast<unsigned>(selected)<needs_view.size())needs_view[selected]=true;
        if(static_cast<unsigned>(camera_target)<needs_view.size())needs_view[camera_target]=true;
        selected=camera_target=-1;
    }
    bool Accept(int target,bool visible) {
        if(static_cast<unsigned>(target)>=needs_view.size())return false;
        if(visible)needs_view[target]=false;
        return !needs_view[target];
    }
};
struct CameraMotionState {
    std::atomic<uintptr_t> source{};
    std::atomic<bool> moving{};
};
inline std::array<CameraMotionState,24> camera_motion{};
inline void ClearCameraMotion(int actor) {
    if(static_cast<unsigned>(actor)>=camera_motion.size())return;
    camera_motion[actor].moving.store(false,std::memory_order_relaxed);
    camera_motion[actor].source.store(0,std::memory_order_relaxed);
}
inline void ObserveCameraMotion(int actor,uintptr_t source,bool moving) {
    if(static_cast<unsigned>(actor)>=camera_motion.size())return;
    camera_motion[actor].source.store(source,std::memory_order_relaxed);
    camera_motion[actor].moving.store(moving,std::memory_order_relaxed);
}
inline bool LiveCameraMoving(int actor) {
    if(static_cast<unsigned>(actor)>=camera_motion.size()||
       !camera_motion[actor].moving.load(std::memory_order_relaxed))return false;
    const auto source=camera_motion[actor].source.load(std::memory_order_relaxed);
    if(!JStarsTraining::Live::Readable(source,0x18)||
       Field<int>(reinterpret_cast<void*>(source),0xc)!=actor||
       Field<int>(reinterpret_cast<void*>(source),0x14)!=1){ClearCameraMotion(actor);return false;}
    return true;
}
inline bool CameraMoving(int actor) {
    return JStarsGalleryReplayInput::Sample(actor,JStarsGalleryReplayInput::Signal::LockCameraMotion,0,
        [&]{return LiveCameraMoving(actor);})!=0;
}
inline thread_local std::array<RevealState,24> reveals;
inline RevealState& Reveal(int actor,void* component) {
    auto& state=reveals[actor];
    if(state.component!=component)state=RevealState{component};
    return state;
}
inline void __attribute__((noinline,sysv_abi)) SetLock(void* component,int locked) {
    const auto native=JStarsGuest::Cast<Set>(set_hook.Original());
    if(locked && HeadConcealed(component)){
        const unsigned count=std::min(Field<unsigned>(component,0x208),8u);
        for(unsigned i=1;i<count && HeadConcealed(component);++i)
            JStarsGuest::Cast<Update>(base+0x69c10)(component);
        if(HeadConcealed(component)){native(component,0);return;}
    }
    const auto caller=reinterpret_cast<uintptr_t>(__builtin_return_address(0))-base;
    if(!locked && JStarsLatency::enabled.load(std::memory_order_relaxed) &&
       Field<uintptr_t>(component,0)==base+0x7b1bf0 && Field<int>(component,0x28)){
        const auto node=Field<const void*>(component,0x10);
        const auto source=caller<0x840000?caller:0;
        JStarsLatency::Record("lock_release_request",node?Field<int>(node,8):-1,
            Target(Field<const void*>(component,0x1f8)),source);
    }
    if(!Configured() || JStarsGalleryReplayInput::SimulatedOnline()){native(component,locked);return;}
    int player=-1;
    const int actor=Human(component,&player);
    if(actor>=0&&Gameplay()&&OfflinePlayerEnabled(actor,player,0)){
        const auto head=Field<const void*>(component,0x1f8);
        const bool moving=CameraMoving(actor);
        auto& state=Reveal(actor,component);
        if(!locked&&BlockManualUnlock(caller,Field<int>(component,0x28)!=0,Target(head)>=0)){
            if(!moving)return;
            // Voluntary camera motion may relock the known opponent even if
            // the player rotates away. Scripted/concealment loss never takes
            // this route and still requires the opponent to be seen again.
            state.camera_target=Target(head);state.selected=-1;
        } else if(!locked&&(Field<int>(component,0x28)||state.camera_target>=0))state.Lost();
        if(locked&&caller>=0x690c0&&caller<0x69290&&
           (moving||(!Field<int>(component,0x28)&&!Visible(actor,Target(head)))))return;
    }
    native(component,locked);
}
inline int CandidateIndex(void* component,int target) {
    const unsigned count=std::min(Field<unsigned>(component,0x208),24u);
    auto node=Field<const void*>(component,0x1f8);
    for(unsigned rotate=0;node&&rotate<count;node=Field<const void*>(node,8),++rotate){
        if(Target(node)!=target)continue;
        return static_cast<int>(rotate);
    }
    return -1;
}
inline bool SelectCandidate(void* component,int target) {
    const int index=CandidateIndex(component,target);
    if(index<0)return false;
    for(int i=0;i<index;++i)JStarsGuest::Cast<Update>(base+0x69c10)(component);
    return true;
}
inline void __attribute__((sysv_abi)) UpdateLock(void* component) {
    // Native pruning runs first, so a remembered camera target cannot bypass
    // concealment, KO, range or team filtering when the right stick is released.
    JStarsGuest::Cast<Update>(update_hook.Original())(component);
    if(Field<int>(component,0x28) && HeadConcealed(component)) {
        const auto node=Field<const void*>(component,0x10);
        JStarsLatency::Record("lock_release_concealment",node?Field<int>(node,8):-1,
            Target(Field<const void*>(component,0x1f8)));
        JStarsGuest::Cast<Set>(set_hook.Original())(component,0);
    }
    // The recorded synchronized command carries each accepted online lock
    // request. The local presentation must not enqueue one during playback.
    if(!Configured() || JStarsGalleryReplayInput::ReplayingOnline())return;
    int player=-1;
    const int actor=Human(component,&player);
    if(actor<0||!Gameplay())return;
    const bool network=JStarsNetworkInput::enabled.load(std::memory_order_relaxed);
    if(!(network?PlayerEnabled(player):OfflinePlayerEnabled(actor,player,1))){
        Reveal(actor,component)=RevealState{component};
        return;
    }
    auto& state=Reveal(actor,component);
    if(network){
        using Input=const void*(__attribute__((sysv_abi))*)(int);
        const auto* input=JStarsGuest::Cast<Input>(base+0x3b7d0)(actor);
        if(!input || Field<uintptr_t>(input,0)!=base+0x7b1e20)return;
        const bool moving=std::max(std::abs(Field<float>(input,0x4f0)),std::abs(Field<float>(input,0x4f4)))>.25f;
        const int candidate=Target(Field<const void*>(component,0x1f8));
        if(Field<int>(component,0x28)){state.selected=candidate;state.camera_target=-1;return;}
        if(moving){state.camera_target=state.selected;return;}
        if(state.selected>=0 && state.camera_target<0)state.Lost();
        if(Available(actor,candidate) &&
           ((candidate==state.camera_target && !state.needs_view[candidate]) || CameraVisible(actor,candidate))){
            state.Accept(candidate,true);
            JStarsNetworkInput::RequestLock(player);
        }
        return; // Request native lock through the synchronized packet, never local world mutation.
    }
    if(CameraMoving(actor)){
        if(Field<int>(component,0x28)){
            state.camera_target=Target(Field<const void*>(component,0x1f8));
            state.selected=-1;
            JStarsGuest::Cast<Set>(set_hook.Original())(component,0);
        }
        if(state.camera_target>=0&&(!Available(actor,state.camera_target)||
           CandidateIndex(component,state.camera_target)<0))state.Lost();
        return;
    }
    if(!Field<int>(component,0x28)&&state.selected>=0)state.Lost();
    const unsigned count=std::min(Field<unsigned>(component,0x208),24u);
    if(!Field<int>(component,0x28)){
        bool restored=false;
        const int target=state.camera_target;
        if(static_cast<unsigned>(target)<24&&Available(actor,target)&&
           state.Accept(target,!state.needs_view[target]||Visible(actor,target))&&SelectCandidate(component,target)){
            JStarsGuest::Cast<Set>(set_hook.Original())(component,1);restored=true;
        }
        state.camera_target=-1;
        if(!restored){
            unsigned rotate=0;
            for(auto node=Field<const void*>(component,0x1f8);node&&rotate<count;node=Field<const void*>(node,8),++rotate){
                const int candidate=Target(node);
                if(!Visible(actor,candidate))continue;
                state.Accept(candidate,true);
                for(unsigned i=0;i<rotate;++i)JStarsGuest::Cast<Update>(base+0x69c10)(component);
                JStarsGuest::Cast<Set>(set_hook.Original())(component,1);break;
            }
        }
    } else {
        bool accepted=false;
        for(unsigned i=0;i<count;++i){
            const int target=Target(Field<const void*>(component,0x1f8));
            if(Available(actor,target,i==0)&&state.Accept(target,!state.needs_view[target]||Visible(actor,target))){accepted=true;break;}
            JStarsGuest::Cast<Update>(base+0x69c10)(component);
        }
        if(!accepted)JStarsGuest::Cast<Set>(set_hook.Original())(component,0);
    }
    state.selected=Field<int>(component,0x28)?Target(Field<const void*>(component,0x1f8)):-1;
}
inline void InheritTagTarget(int actor,int target) {
    if(static_cast<unsigned>(actor)>=reveals.size())return;
    ClearCameraMotion(actor);
    auto& state=reveals[actor];
    state.selected=target;state.camera_target=-1;
    // The handoff has just resolved/pruned this target with the native list.
    // Its temporary clear/relock is not an ability concealing the opponent.
    if(static_cast<unsigned>(target)<state.needs_view.size())state.needs_view[target]=false;
}
inline constexpr uint32_t LockCommand=1u<<12;
using CpuLockPacket=void(__attribute__((sysv_abi))*)(void*,int);
inline void __attribute__((noinline,sysv_abi)) ProduceCpuLockPacket(void* packet,int source){
    JStarsGuest::Cast<CpuLockPacket>(cpu_lock_packet_hook.Original())(packet,source);
    // The CPU producer returns directly to the native sampler, which then
    // records the command and derives press/release/hold counters. Filtering
    // here also makes new Gallery recordings carry the exact command used.
    if(reinterpret_cast<uintptr_t>(__builtin_return_address(0))!=base+0x84f8f)return;
    const uint32_t command=Field<uint32_t>(packet,0);
    if(!(command&LockCommand))return;
    using namespace JStarsTraining::Live;
    const auto ai=NativeCpuAi(source);
    const int actor=TagAiActor(ai);
    if(actor<0 || TagReserveSeat(actor))return;
    const auto component=TagLockComponent(actor);
    if(!component || !Read<int>(component+0x28))return;
    const int target=TagLockCandidate(component);
    if(!Available(actor,target,true))return;
    const int intended=CpuTagTarget(ai);
    if(intended>=0 && intended!=target && CandidateIndex(reinterpret_cast<void*>(component),intended)>=0)
        return;
    // A repeat press would rotate the already-correct native target on
    // release. Let CPU requests acquire or move to a real new opponent.
    const auto filtered=command&~LockCommand;
    std::memcpy(packet,&filtered,sizeof(filtered));
    JStarsLatency::Record("cpu_lock_redundant",actor,target,intended);
}

inline void Prepare(uintptr_t address,size_t size) {
    base=address;
    if(Configured())JStarsTraining::Live::tag_target_inherited=&InheritTagTarget;
    auto add=[&](JStarsTraining::EntryHook& hook,size_t rva,const char* bytes,uintptr_t callback){
        auto patch=hook.Prepare(base,size,rva,JStarsMods::Hex(bytes),callback);
        patch.owner="launcher:auto-lock-on";JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(set_hook,0x692a0,"554889e541574156535089f34989ff",JStarsGuest::Address(&SetLock));
    add(update_hook,0x69db0,"554889e54157415641554154534883ec28",JStarsGuest::Address(&UpdateLock));
    PrepareGuardPrune(base,size);
    if(!JStarsMotionProbe::persistent_clone_hooks)PrepareGuardRefresh(base,size);
    if(JStarsMotionProbe::fast_r2_animations){
        auto patch=cpu_lock_packet_hook.Prepare(address,size,0x85430,
            JStarsMods::Hex("554889e541574156534883ec3889f0"),JStarsGuest::Address(&ProduceCpuLockPacket));
        patch.owner="replus:cpu-lock-input";
        JStarsMods::plan.patches.push_back(std::move(patch));
    }
}
}
