// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_runtime.hpp"
#include "stage_trace.hpp"
#include <unordered_map>

namespace JStarsDestroyedStage {
using JStarsMotionProbe::Field;
inline bool enabled{};
inline bool force_destroyed{};
inline uintptr_t base{};
inline JStarsTraining::EntryHook bind_hook,render_hook,confirm_hook;
using NativeWorldBind=void(__attribute__((sysv_abi))*)(void*);
inline void (*around_world_bind)(void*,NativeWorldBind){};
inline JStarsTraining::EntryHook spear_update_hook,spear_timer_hook,spear_draw_hook;
inline JStarsTraining::EntryHook intact_impact_hook,linked_impact_hook;
inline std::atomic_bool kameari_impact_policy{};
inline std::mutex gate;
inline std::array<std::atomic<uint32_t>,2> pad{},confirm_buttons{};
inline int panel_state{},preview_map{-1},selected_map{-1},loaded_map{-1};
inline std::atomic<uintptr_t> preview_context{};
inline bool selected_destroyed{},active{};
inline std::atomic_bool collision_policy_ready{},suppress_spears{};
inline std::atomic_uint suppressed_spear_phases{};
enum class Piece { Removed, Rubble, Native };
struct Actor { const void* source{}; int kind{}; Piece piece{}; };
inline std::unordered_map<const void*,Actor> actors;
inline std::unordered_map<const void*,Piece> groups,models;
inline constexpr uint32_t R1=0x800,Confirm=0x4000,Back=0x2000;

inline constexpr bool Supported(int map) {
    switch(map){case 1:case 2:case 4:case 5:case 7:case 8:case 9:case 10:return true;default:return false;}
}
inline constexpr std::string_view Name(int map) {
    switch(map){
    case 1:return "Hidden Leaf Village";case 2:return "Alabasta";
    case 4:return "Penguin Village";case 5:return "Kameari Police Station";
    case 7:return "Soul Society";case 8:return "Inferno Crags";
    case 9:return "Dark Tournament Stadium";case 10:return "Otokojuku";default:return {};
    }
}
inline void ObservePad(int player,uint32_t buttons) {
    if(!enabled || player<0 || player>=int(pad.size()))return;
    const auto pressed=buttons & ~pad[player].exchange(buttons,std::memory_order_relaxed);
    if(pressed&Confirm)confirm_buttons[player].store(buttons,std::memory_order_relaxed);
}
inline void AcceptStage(int map,int player=0) {
    std::lock_guard lock(gate);
    selected_map=map;
    const auto latched=confirm_buttons[player].load(std::memory_order_relaxed);
    const auto buttons=latched?latched:pad[player].load(std::memory_order_relaxed);
    // This menu can run before the native battle configuration is replaced.
    // Use the current Free Battle selection context, as Training does.
    using Get=uintptr_t(__attribute__((sysv_abi))*)();
    const bool local=!JStarsNetworkInput::connection_online ||
        JStarsTraining::Live::LocalQuickSelectContext(JStarsGuest::Cast<Get>(base+0xde310)());
    selected_destroyed=enabled && local && Supported(map) && (force_destroyed || (buttons&R1));
    std::printf("JSTARS_DESTROYED_STAGE selected map=%d destroyed=%d buttons=%u\n",map,int(selected_destroyed),buttons);
    std::fflush(stdout);
    JStarsLatency::Record("stage_variant_selected",map,selected_destroyed,buttons);
}
// 191370 calls 190a00 only after native Confirm acceptance in the inner
// Stage / BGM / Time selector. Section zero is Stage; other sections must not
// overwrite the accepted variant. Preserve the modifier from the input edge,
// even if it is released before the later presentation/loading animation.
inline void __attribute__((sysv_abi)) ConfirmStage(void* menu) {
    const int row=Field<int>(menu,0x88);
    const auto* navigation=Field<const unsigned char*>(menu,0x80);
    // The pinned section table 53cab4 is {0,1,2,0,1,2}; both authored
    // Stage row IDs (0 and 3) map to section zero.
    const int item=row>=0 && row<100 && navigation?navigation[row*5+4]:-1;
    const bool stage=item==0 || item==3;
    using Native=void(__attribute__((sysv_abi))*)(void*);
    JStarsGuest::Cast<Native>(confirm_hook.Original())(menu);
    if(stage)AcceptStage(Field<int>(menu,0xa8));
}
// This is the post-selection stage presentation, NOT the interactive selector.
// No retained panel pointer is dereferenced by input or rendering threads.
inline void Preview(void* panel) {
    std::lock_guard lock(gate);
    const int state=Field<int>(panel,0x48),map=Field<int>(panel,0x4c);
    panel_state=state;preview_map=map;preview_context=0;
    if(state==1 || state==2 || state==3){
        using Context=const void*(__attribute__((sysv_abi))*)(void*);
        const auto table=Field<uintptr_t>(panel,0);
        const auto getter=Field<uintptr_t>(reinterpret_cast<const void*>(table),0xa8);
        if(getter){
            const auto* context=JStarsGuest::Cast<Context>(getter)(panel);
            if(context)preview_context=Field<uintptr_t>(context,8);
        }
    }
}
inline std::string Label(uintptr_t context) {
    std::lock_guard lock(gate);
    if(!enabled || !context || context!=preview_context || (panel_state!=1 && panel_state!=2) || !Supported(preview_map))return {};
    if(!selected_destroyed || selected_map!=preview_map)return {};
    return std::string(Name(preview_map))+(preview_map==10?" (No Hazards)":" (Destroyed)");
}
inline void Draw(void* context,float depth) {
    const auto address=reinterpret_cast<uintptr_t>(context);
    if(!address || address!=preview_context.load(std::memory_order_relaxed))return;
    const auto text=Label(address);
    if(text.empty())return;
    using Dimension=int(__attribute__((sysv_abi))*)();
    const float x=JStarsGuest::Cast<Dimension>(base+0x34cf20)()/1280.f;
    const float y=JStarsGuest::Cast<Dimension>(base+0x34cf30)()/720.f;
    const JStarsTraining::NativeLabel label{text,80*x,610*y,.72f*y,0xffffffff};
    JStarsTraining::Live::DrawLabels({&label,1},depth,base);
}
inline void BeforeMapLoad(const void* request) {
    std::lock_guard lock(gate);
    loaded_map=request?Field<int>(request,0):-1;
    // The native Free Battle builder publishes mode 0 before loading. Network
    // battles publish mode 2, even when an online room starts against the CPU.
    bool local=!JStarsNetworkInput::connection_online;
    if(!local && enabled && Supported(loaded_map)) {
        using Get=uintptr_t(__attribute__((sysv_abi))*)();
        const auto config=JStarsGuest::Cast<Get>(base+0x17220)();
        local=JStarsTraining::Live::Readable(config,8) &&
            Field<int>(reinterpret_cast<const void*>(config),4)==0;
    }
    const auto replay=JStarsGalleryReplay::enabled?
        JStarsGalleryReplay::timeline.PlaybackSettings():std::nullopt;
    using Get=uintptr_t(__attribute__((sysv_abi))*)();
    const auto config=JStarsGalleryReplay::enabled?JStarsGuest::Cast<Get>(base+0x17220)():0;
    const bool legacy_replay=!replay && JStarsTraining::Live::Readable(config,8) &&
        Field<int>(reinterpret_cast<const void*>(config),4)==3;
    active=enabled && Supported(loaded_map) &&
        (replay ? replay->map==loaded_map && replay->destroyed :
            !legacy_replay && local && (force_destroyed || (selected_destroyed && selected_map==loaded_map)));
    JStarsGalleryReplay::ObserveStage(loaded_map,active);
    if(!active){selected_destroyed=false;selected_map=-1;}
    kameari_impact_policy.store(false,std::memory_order_release);
    collision_policy_ready.store(false,std::memory_order_relaxed);
    actors.clear();groups.clear();models.clear();preview_context=0;panel_state=0;
    suppressed_spear_phases.store(0,std::memory_order_relaxed);
    suppress_spears.store(active && loaded_map==10,std::memory_order_relaxed);
    const auto load_ns=std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    std::printf("JSTARS_DESTROYED_STAGE load map=%d destroyed=%d steady_ns=%lld\n",
        loaded_map,int(active),static_cast<long long>(load_ns));
    std::fflush(stdout);
    // Preserve the accepted selection for native rematches/restarts. A fresh
    // normal confirmation or different map clears it. The presentation never
    // clears a selection that was accepted earlier by the interactive menu.
}
inline bool SuppressSpearController(const void* object){
    // 1C710 constructs this exact controller from map10_gimmick_spear's
    // parameter/table members. Keep its allocation, reset and teardown native.
    return suppress_spears.load(std::memory_order_relaxed) && object &&
        Field<uintptr_t>(object,0)==base+0x7ae6d0;
}
template<JStarsTraining::EntryHook& Hook>
inline void __attribute__((sysv_abi)) SpearPhase(void* object){
    // Update creates the damaging spear actors, Timer advances the 15/5/10 s
    // cycle, and Draw submits its trap models. Gate all three, rather than
    // merely hiding a mesh or postponing the next activation.
    if(SuppressSpearController(object)){
        const unsigned phase=&Hook==&spear_update_hook?1u:&Hook==&spear_timer_hook?2u:4u;
        if(!(suppressed_spear_phases.load(std::memory_order_relaxed)&phase) &&
           !(suppressed_spear_phases.fetch_or(phase,std::memory_order_relaxed)&phase)){
            std::printf("JSTARS_DESTROYED_STAGE no-hazards map=10 phase=%u\n",phase);
            JStarsLatency::Record("stage_hazard_suppressed",10,phase,0);
        }
        return;
    }
    using Native=void(__attribute__((sysv_abi))*)(void*);
    JStarsGuest::Cast<Native>(Hook.Original())(object);
}
inline const Actor* RegisteredActor(const void* object) {
    const auto found=actors.find(object);
    if(found==actors.end())return nullptr;
    const auto& entry=found->second;
    // Membership comes from this world's native break registry, not a broad
    // class-name match. Reject any reused actor address with another source.
    if(Field<const void*>(object,0x290)!=entry.source || Field<int>(object,0x2b0)!=entry.kind)return nullptr;
    return &entry;
}
using NativeSetter=void(__attribute__((sysv_abi))*)(const void*,int);

template<JStarsTraining::EntryHook& Hook>
inline void __attribute__((sysv_abi)) StartBreakImpact(void* object,int kind) {
    if (kameari_impact_policy.load(std::memory_order_acquire)) {
        std::lock_guard lock(gate);
        const auto* entry = RegisteredActor(object);
        // Road collision stays enabled. It can still report a hit through a
        // linked building that already loaded in the destroyed state.
        if (entry && entry->piece != Piece::Native) return;
    }
    JStarsGuest::Cast<NativeSetter>(Hook.Original())(object,kind);
}

template<class Visit>
inline void ForEachBreakCollisionGroup(const void* object,Visit visit) {
    // Match the native linked list and its 32-entry limit in a single pass.
    const auto* link=Field<const void*>(object,0x2c8);
    for(unsigned index=0;link && index<32;++index,link=Field<const void*>(link,8))
        if(const auto* group=Field<const void*>(link,0x10))visit(group);
}

inline std::string_view BreakActorName(const void* object) {
    // The native constructor copies the authored break-object name here.
    const auto* name=static_cast<const char*>(object)+0x16c;
    const auto* end=static_cast<const char*>(std::memchr(name,0,64));
    return end?std::string_view(name,end):std::string_view{};
}

template<class Visit>
inline void ForEachBreakModel(const void* object,Visit visit) {
    for(size_t offset:{0x290u,0x298u,0x2a0u})
        if(const auto* model=Field<const void*>(object,offset))visit(model);
}

inline bool StadiumFloorOwner(std::string_view name) {
    // The six Before/obj/dummy triplets and the center Fire_obj/After pair
    // form the native ring. Its render and collision phases must stay coupled.
    if(name.starts_with('|'))name.remove_prefix(1);
    if(name=="Fire_obj" || name=="After" || name=="stage_D|Fire_obj" || name=="stage_D|After")
        return true;
    const auto separator=name.find('|');
    if(separator==std::string_view::npos)return false;
    const auto phase=name.substr(separator+1);
    if(phase!="Before" && phase!="obj" && phase!="obj_dammy")return false;
    constexpr std::array<std::string_view,6> sections{
        "stage_A","stage_Aa","stage_B","stage_Bb","stage_C","stage_Cc"};
    return std::ranges::find(sections,name.substr(0,separator))!=sections.end();
}

inline bool KameariTerrainGroup(const void* group) {
    // These six road elevation transitions have building links in the stock
    // map. Their two-name combinations uniquely identify the floor groups.
    if(Field<unsigned>(group,0x100)/2!=2)return false;
    const auto* links=Field<const void*>(group,0xf8);
    if(!links)return false;
    const auto* first=Field<const char*>(links,8);
    const auto* second=Field<const char*>(links,0x20);
    if(!first || !second)return false;
    const std::string_view a(first),b(second);
    constexpr std::array<std::pair<std::string_view,std::string_view>,6> owners{{
        {"bld1_080L_af|h_l","|bld2_ID097L_3|hl_1"},
        {"bld1_080L_af|h_l","|bld5_ID127L_3|hl_1"},
        {"bld1_083L_af|h_l","|bld2_ID093L_1|hl_1"},
        {"|bld3_ID105L_2|hl_1","|bld5_ID120L_0|hl_1"},
        {"|bld2_ID090L_0|hl_1","|bld3_ID100L_0|hl_1"},
        {"bld6_565L_af|h_l","|bld3_ID107L_3|hl_1"},
    }};
    return std::ranges::any_of(owners,[&](const auto& pair){
        return (a==pair.first && b==pair.second) || (a==pair.second && b==pair.first);
    });
}

inline void SetCollision(const void* group,int value,bool default_state) {
    JStarsGuest::Cast<NativeSetter>(base+(default_state?0x23ffe0:0x23fff0))(group,value);
}

inline void SetModelVisibility(const void* model,int visible) {
    JStarsGuest::Cast<NativeSetter>(base+0x213240)(model,!visible);
}

inline bool ApplyBreakVisibility(void* object,int value) {
    if(!collision_policy_ready.load(std::memory_order_acquire))return false;
    std::lock_guard lock(gate);
    const auto* entry=RegisteredActor(object);
    if(!entry)return false;
    const int show=entry->piece==Piece::Native?value:int(entry->piece==Piece::Rubble);
    std::memcpy(static_cast<std::byte*>(object)+0x1b8,&show,sizeof(show));
    ForEachBreakModel(object,[&](const void* model){
        const auto found=models.find(model);
        if(found==models.end() || found->second==Piece::Native){
            if(entry->piece==Piece::Native)SetModelVisibility(model,value);
        }else {
            const int desired=found->second==Piece::Rubble;
            const bool shown=(Field<uint32_t>(model,0x18)&0x20000000u)==0;
            if (shown!=bool(desired)) SetModelVisibility(model,desired);
        }
    });
    return true;
}

inline bool ApplyBreakCollision(const void* object,int value,bool default_state) {
    if(!collision_policy_ready.load(std::memory_order_acquire))return false;
    std::lock_guard lock(gate);
    const auto* entry=RegisteredActor(object);
    if(!entry)return false;
    ForEachBreakCollisionGroup(object,[&](const void* group){
        const auto found=groups.find(group);
        if(found==groups.end() || found->second==Piece::Native) {
            if(entry->piece==Piece::Native)SetCollision(group,value,default_state);
        }else{
            const int desired=found->second==Piece::Rubble;
            if (Field<int>(group,default_state ? 0x68 : 0x6c) != desired)
                SetCollision(group,desired,default_state);
        }
    });
    return true;
}

inline void ApplyWorld(void* world) {
    std::lock_guard lock(gate);
    if(!active || !world)return;
    collision_policy_ready.store(false,std::memory_order_relaxed);
    actors.clear();groups.clear();models.clear();
    std::vector<void*> actor_order;
    std::vector<const void*> group_order,model_order;
    using Count=int(__attribute__((sysv_abi))*)(const void*);
    using At=void*(__attribute__((sysv_abi))*)(const void*,int);
    const auto count=JStarsGuest::Cast<Count>(base+0x216ef0);
    const auto at=JStarsGuest::Cast<At>(base+0x216f00);
    const void* node=Field<const void*>(world,0x91d0);
    for(size_t managers=0;node && managers<256;++managers,node=Field<const void*>(node,8)){
        const auto* holder=Field<const void*>(node,0x10);
        if(!holder || !Field<const void*>(holder,0))continue;
        const int size=count(holder);
        if(size<0 || size>8192)continue;
        for(int i=0;i<size;++i){
            auto* object=at(holder,i);
            if(!object)continue;
            const auto table=Field<uintptr_t>(object,0);
            if(table!=base+0x7ce090 && table!=base+0x7ce130)continue;
            const int kind=Field<int>(object,0x2b0);
            const auto* source=Field<const void*>(object,0x290);
            const auto* data=source?Field<const void*>(source,0x30):nullptr;
            const auto* definition=data?Field<const void*>(data,0x38):nullptr;
            Piece piece=Piece::Native;
            if(kind>=1 && kind<=3 && definition && Field<int>(definition,0)==kind &&
               !(loaded_map==9 && StadiumFloorOwner(BreakActorName(object))))
                piece=kind==2?Piece::Rubble:Piece::Removed;
            if(actors.emplace(object,Actor{source,kind,piece}).second)actor_order.push_back(object);
        }
    }
    for(const auto* object:actor_order){
        const auto piece=actors.at(object).piece;
        ForEachBreakModel(object,[&](const void* model){
            const auto [position,inserted]=models.try_emplace(model,piece);
            if(inserted)model_order.push_back(model);
            else if(piece>position->second)position->second=piece;
        });
        ForEachBreakCollisionGroup(object,[&](const void* group){
            const auto [position,inserted]=groups.try_emplace(group,piece);
            if(inserted){
                group_order.push_back(group);
                if(loaded_map==5 && KameariTerrainGroup(group))position->second=Piece::Native;
            }else if(piece>position->second)position->second=piece;
        });
    }
    // Resolve ownership before editing the live world. Shared rubble wins
    // over removed scenery, and the terrain groups keep their native state.
    size_t rubble_groups=0,native_groups=0;
    for(const auto* group:group_order) {
        const auto policy=groups.at(group);
        if(policy==Piece::Native){++native_groups;continue;}
        const int solid=policy==Piece::Rubble;
        rubble_groups+=solid;
        if(Field<int>(group,0x68)!=solid)SetCollision(group,solid,true);
        SetCollision(group,solid,false);
    }
    for(const auto* model:model_order){
        const auto policy=models.at(model);
        if(policy!=Piece::Native)SetModelVisibility(model,policy==Piece::Rubble);
    }
    int hidden=0,ruins=0;
    for(auto* object:actor_order){
        const auto policy=actors.at(object).piece;
        if(policy==Piece::Native)continue;
        const int show=policy==Piece::Rubble;
        std::memcpy(static_cast<std::byte*>(object)+0x1b8,&show,sizeof(show));
        show?++ruins:++hidden;
    }
    collision_policy_ready.store(!actors.empty(),std::memory_order_release);
    kameari_impact_policy.store(loaded_map == 5 && !actors.empty(),std::memory_order_release);
    std::printf("JSTARS_DESTROYED_STAGE map=%d intact_hidden=%d damaged_shown=%d solid_rubble_groups=%zu native_groups=%zu\n",
        loaded_map,hidden,ruins,rubble_groups,native_groups);
    std::fflush(stdout);
    JStarsLatency::Record("stage_destroyed_apply",loaded_map,hidden,ruins);
}
inline void __attribute__((sysv_abi)) BindWorldBody(void* world) {
    JStarsGuest::Cast<NativeWorldBind>(bind_hook.Original())(world);
    ApplyWorld(world);
}
inline void __attribute__((sysv_abi)) Bind(void* world) {
    if(around_world_bind)around_world_bind(world,&BindWorldBody);
    else BindWorldBody(world);
}
inline void __attribute__((sysv_abi)) Render(void* context,void* batch,float depth) {
    using Native=void(__attribute__((sysv_abi))*)(void*,void*,float);
    JStarsGuest::Cast<Native>(render_hook.Original())(context,batch,depth);Draw(context,depth);
}
inline void Prepare(uintptr_t address,size_t size) {
    if(!enabled)return;
    base=address;JStarsStageTrace::base=address;
    JStarsStageTrace::observe_map_load=&BeforeMapLoad;
    JStarsStageTrace::observe_stage_preview=&Preview;
    JStarsStageTrace::apply_break_visibility=&ApplyBreakVisibility;
    JStarsStageTrace::apply_break_collision=&ApplyBreakCollision;
    const auto add=[&](auto& hook,size_t rva,const char* prefix,uintptr_t callback){
        if(hook.Size())return;
        auto patch=hook.Prepare(base,size,rva,JStarsMods::Hex(prefix),callback);
        patch.owner="replus:destroyed-stages";JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(JStarsStageTrace::map_load,0x295110,"554889e54157415641554154534881ec281c0000",JStarsGuest::Address(&JStarsStageTrace::MapLoad));
    add(JStarsStageTrace::stage_preview,0x1dc330,"554889e54157415641554154534881ec88000000",JStarsGuest::Address(&JStarsStageTrace::StagePreview));
    add(JStarsStageTrace::break_visibility,0x217f40,"554889e54156534189f64889fb4489b3b8010000",JStarsGuest::Address(&JStarsStageTrace::BreakVisibility));
    add(JStarsStageTrace::break_collision_a,0x217ed0,"554889e54157415653504189f64989ff",JStarsGuest::Address(&JStarsStageTrace::BreakCollisionA));
    add(JStarsStageTrace::break_collision_b,0x217e20,"554889e54157415653504189f64989ff",JStarsGuest::Address(&JStarsStageTrace::BreakCollisionB));
    add(intact_impact_hook,0x2180d0,"554889e54157415653504989fe4183be4001000000",
        reinterpret_cast<uintptr_t>(&StartBreakImpact<intact_impact_hook>));
    add(linked_impact_hook,0x218b80,"554889e54157415653504989fe4183be4001000000",
        reinterpret_cast<uintptr_t>(&StartBreakImpact<linked_impact_hook>));
    add(bind_hook,0x235070,"554889e541574156415541545350",JStarsGuest::Address(&Bind));
    add(confirm_hook,0x190a00,"554889e5415741564154534989fe",JStarsGuest::Address(&ConfirmStage));
    add(spear_update_hook,0x1d740,"554889e54156534989fe498b9e88000000",reinterpret_cast<uintptr_t>(&SpearPhase<spear_update_hook>));
    add(spear_timer_hook,0x1d950,"554889e553504889fbbf02000000",reinterpret_cast<uintptr_t>(&SpearPhase<spear_timer_hook>));
    add(spear_draw_hook,0x1da20,"554889e54157415653504889fb488b7b28",reinterpret_cast<uintptr_t>(&SpearPhase<spear_draw_hook>));
    if(JStarsTraining::Live::render_hook.Size())JStarsTraining::Live::observe_ui_draw=&Draw;
    else add(render_hook,0x1fbbc0,"554889e54157415641554154534883ec48",JStarsGuest::Address(&Render));
}
}
