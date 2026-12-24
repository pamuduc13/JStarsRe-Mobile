// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "character_charge.hpp"
#include "replus_effort_strike.hpp"

namespace JStarsMadaraTree {
using JStarsMotionProbe::Field;
inline uintptr_t base{};
inline constexpr bool VerticalStretch=false; // Restored native height/collision at user request.
inline constexpr float AimLag=4.f/60.f; // Four Re:+ 60 Hz frames, also 66.7 ms at 30 Hz.
inline constexpr size_t Count=JStarsMotionProbe::battle_entity_slots;
struct Ground {const void* node{};float y{};bool known{};};
struct Attempt {const void* node{};const void* context{};int pose=-1;bool tried{};};
struct Observation {const void* node{};int clip=-1;};
struct Sample {double time{};float x{},z{};};
struct History {const void* node{};double time{};std::array<Sample,12> samples{};size_t count{},next{};};
struct Visual {
    std::atomic<const void*> transform{};std::atomic<float> scale{1.f};
    std::atomic<float> x{},y{},z{};
};
struct Tree {
    const void* node{};const void* owner_node{};const void* context{};
    int owner=-1,target=-1;
    alignas(16) std::array<float,4> position{};
    float ceiling{},speed{},extension{},visual_height=4.5f;
    bool stopped{};
};
inline thread_local std::array<Ground,Count> grounds{};
inline thread_local std::array<History,Count> histories{};
inline std::array<Visual,Count> visuals{};
inline thread_local bool computing_collision{};
inline JStarsTraining::EntryHook world_matrix_hook,collision_shape_hook;
inline thread_local std::array<Tree,Count> trees{};
inline thread_local std::array<Attempt,Count> attempts{};
inline thread_local std::array<Observation,Count> observations{};
inline thread_local bool watching_targets{};
inline void (*previous_phase)(void*,const void*){};
inline void (*previous_motion)(void*){};
inline void (*previous_destroy)(void*){};

inline const void* Actor(int id){
    const auto* controller=JStarsMotionProbe::LandingComponent(id,4,0x7b13c0);
    return controller?Field<const void*>(controller,0x28):nullptr;
}
inline bool Primary(const void* fighter){
    return fighter && Field<int>(fighter,0x3c)==6 && Field<int>(fighter,0x30)==0 &&
        unsigned(Field<int>(fighter,0x2c))<4 && Field<int>(fighter,0xac)>0;
}
inline bool Grounded(int id){
    const auto* physics=JStarsMotionProbe::LandingComponent(id,9,0x7b1780);
    // 608d0(physics,2) reads this contact bit. Never infer ground from animation.
    return physics && (Field<uint8_t>(physics,0x80)&4)!=0;
}
inline int Owner(int id){
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
    if(!fighter || Field<int>(fighter,0x3c)!=6 || Field<int>(fighter,0x30)!=1 ||
       unsigned(Field<int>(fighter,0x2c))>=4)return -1;
    using Lookup=int(__attribute__((sysv_abi))*)(int,int);
    const int owner=JStarsGuest::Cast<Lookup>(base+0x3b740)(Field<int>(fighter,0x2c),0);
    if(unsigned(owner)>=Count || owner==id)return -1;
    const auto* primary=JStarsMotionProbe::FindFighterComponent(owner);
    return Primary(primary) && Field<int>(primary,0x2c)==Field<int>(fighter,0x2c) ? owner:-1;
}
inline int Pose(const void* context){
    if(!context || Field<uintptr_t>(context,0)!=base+0x7aef10)return -1;
    const auto* resource=Field<const void*>(context,0x30);
    const auto* row=resource?Field<const void*>(resource,0x50):nullptr;
    const auto* pose=Field<const void*>(context,0x50);
    // The first auxiliary's native 006_1 action 90 has 6 groups and 5 poses.
    // Primary Reflection, primary casting and the ultimate's ordinal 2 fail.
    if(!row || Field<int>(row,0)!=90 || Field<int>(row,4)!=33 || !pose ||
       Field<uint32_t>(resource,0x18)!=12 || Field<uint32_t>(resource,0x68)!=10)return -1;
    return Field<int16_t>(pose,0);
}
inline bool ActivePose(int pose){return pose>=301 && pose<=303;}
inline void Place(int id,const Tree& tree){
    auto* transform=const_cast<void*>(JStarsMotionProbe::LandingComponent(id,0,0x7b1840));
    if(!transform)return;
    using Set=void(__attribute__((sysv_abi))*)(void*,const float*);
    JStarsGuest::Cast<Set>(base+0x52a6f0)(transform,tree.position.data());
    visuals[id].x.store(tree.position[0],std::memory_order_relaxed);
    visuals[id].y.store(tree.position[1],std::memory_order_relaxed);
    visuals[id].z.store(tree.position[2],std::memory_order_relaxed);
    visuals[id].scale.store(1.f+tree.extension/tree.visual_height,std::memory_order_relaxed);
    visuals[id].transform.store(transform,std::memory_order_release);
}
inline float JumpSpeed(int owner){
    using Lookup=const void*(__attribute__((sysv_abi))*)(int,int);
    // Stock Madara action 8's launch (pose 32) uses movement 13, mode 4
    // (straight up), speed +0c = 18.2 units/sec. Read the resident native row.
    const auto* jump=JStarsGuest::Cast<Lookup>(base+0x3f360)(owner,13);
    if(!jump || Field<int>(jump,4)!=4)return 0;
    const float speed=Field<float>(jump,0xc);
    return std::isfinite(speed) && speed>0 && speed<=18.20001f?speed:0;
}
inline float Reach(int id){
    using Lookup=const void*(__attribute__((sysv_abi))*)(int);
    const auto* bank=JStarsGuest::Cast<Lookup>(base+0x3f0e0)(id);
    const auto* hit=JStarsEffortStrike::Bundle(bank,35);
    // Growth/loop use this unscaled root sphere. Native collision is retained;
    // stop ascending when its upper surface meets the captured target height.
    if(!hit || Field<int16_t>(hit,0)!=1 || Field<int8_t>(hit,5)!=0 ||
       Field<int16_t>(hit,6)!=0 || Field<int16_t>(hit,8)!=0 ||
       Field<float>(hit,0x10)!=0.f)return 0;
    const float radius=Field<float>(hit,0x18);
    return std::isfinite(radius) && radius>0 && radius<10?radius:0;
}
inline float VisualHeight(int id){
    using Lookup=const void*(__attribute__((sysv_abi))*)(int);
    const auto* hit=JStarsEffortStrike::Bundle(JStarsGuest::Cast<Lookup>(base+0x3f0e0)(id),42);
    // Native outro box describes the fully grown trap's 4.5-unit extent.
    const float height=hit && Field<int8_t>(hit,5)==1?Field<float>(hit,0x1c):0.f;
    return std::isfinite(height) && height>0 && height<20?height:4.5f;
}
inline void Remember(History& history,const void* node,const JStarsMotionProbe::CloneTransform& matrix,float dt){
    if(history.node!=node)history={node};
    if(!std::isfinite(dt) || dt<=0 || dt>.1f)return;
    history.time+=dt;
    history.samples[history.next]={history.time,matrix[12],matrix[14]};
    history.next=(history.next+1)%history.samples.size();
    history.count=std::min(history.count+1,history.samples.size());
}
inline void LaggedPoint(const History& history,const void* node,JStarsMotionProbe::CloneTransform& point){
    if(history.node!=node || !history.count)return;
    const double wanted=history.time-AimLag;
    const size_t oldest=(history.next+history.samples.size()-history.count)%history.samples.size();
    Sample before=history.samples[oldest],after=before;
    for(size_t n=1;n<history.count;++n){
        after=history.samples[(oldest+n)%history.samples.size()];
        if(after.time>=wanted)break;
        before=after;
    }
    const float f=after.time>before.time?float(std::clamp((wanted-before.time)/(after.time-before.time),0.,1.)):0.f;
    point[12]=before.x+(after.x-before.x)*f;point[14]=before.z+(after.z-before.z)*f;
}
inline void Retire(int id){trees[id]={};visuals[id].transform.store(nullptr,std::memory_order_release);}
inline bool Capture(int id,const void* context,int owner){
    using Target=int(__attribute__((sysv_abi))*)(int);
    const int target=JStarsGuest::Cast<Target>(base+0x3dd40)(owner);
    if(unsigned(target)>=Count || target==id || target==owner)return false;
    const auto* victim=JStarsMotionProbe::FindFighterComponent(target);
    const auto* primary=JStarsMotionProbe::FindFighterComponent(owner);
    if(!victim || Field<int>(victim,0xac)<=0 || Field<int>(victim,0x28)==Field<int>(primary,0x28))return false;
    alignas(16) JStarsMotionProbe::CloneTransform point{},native{};
    if(!JStarsMotionProbe::ReadCloneTransform(target,point) || !JStarsMotionProbe::ReadCloneTransform(id,native))return false;
    const auto* node=Field<const void*>(JStarsMotionProbe::FindFighterComponent(id),0x10);
    const auto* victim_node=Field<const void*>(victim,0x10);
    float floor=point[13];
    if(!Grounded(target)){
        const auto& ground=grounds[target];
        // Retain a roof's height when its occupant jumps. If a match starts
        // with an airborne target, use the native tree's initial ground plane.
        floor=std::min(point[13],ground.known && ground.node==victim_node?ground.y:native[13]);
    }
    // Only horizontal aim is delayed; the aerial stop plane is the target's
    // actual height at summoning. No post-spawn homing is introduced.
    LaggedPoint(histories[target],victim_node,point);
    auto& tree=trees[id];
    tree={node,Field<const void*>(primary,0x10),context,owner,target,
          {point[12],floor,point[14],1.f},std::max(floor,point[13]-Reach(id)),JumpSpeed(owner),0.f,VisualHeight(id),false};
    Place(id,tree);
    JStarsLatency::Record("madara_tree_capture",id,owner,target);
    JStarsLatency::Record("madara_tree_capture_xz",id,std::bit_cast<uint32_t>(point[12]),std::bit_cast<uint32_t>(point[14]));
    std::fprintf(stderr,"JSTARS_MADARA_TREE capture tree=%d owner=%d target=%d xyz=%.4f,%.4f,%.4f floor=%.4f ceiling=%.4f speed=%.4f\n",id,owner,target,point[12],point[13],point[14],floor,tree.ceiling,tree.speed);
    return true;
}
inline void Phase(void* runner,const void* context){
    if(previous_phase)previous_phase(runner,context);
    const int id=Field<int>(context,8);
    if(unsigned(id)>=Count)return;
    const auto* current=JStarsMotionProbe::FindFighterComponent(id);
    if(Primary(current))watching_targets=true;
    const auto* record=Field<const void*>(context,0x50);
    const int clip=record?Field<int16_t>(record,0):-1;
    const auto* current_node=current?Field<const void*>(current,0x10):nullptr;
    auto& observed=observations[id];
    if(current && Field<int>(current,0x3c)==6 && Field<int>(current,0x30)==1 && clip==301 &&
       (observed.node!=current_node || observed.clip!=clip)){
        const auto* resource=Field<const void*>(context,0x30);
        const auto* row=resource?Field<const void*>(resource,0x50):nullptr;
        std::fprintf(stderr,"JSTARS_MADARA_TREE growth tree=%d roster=%d owner=%d action=%d subtype=%d groups=%u poses=%u\n",
            id,Field<int>(current,0x2c),Owner(id),row?Field<int>(row,0):-1,row?Field<int>(row,4):-1,
            resource?Field<uint32_t>(resource,0x18)/2:0,resource?Field<uint32_t>(resource,0x68)/2:0);
    }
    observed={current_node,clip};
    if(!current || Field<int>(current,0x3c)!=6){Retire(id);attempts[id]={};return;}
    auto& tree=trees[id];
    auto& attempt=attempts[id];
    const int owner=Owner(id),pose=owner>=0?Pose(context):-1;
    if(!ActivePose(pose)){Retire(id);attempt={};return;}
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
    const auto* primary=JStarsMotionProbe::FindFighterComponent(owner);
    const auto* node=Field<const void*>(fighter,0x10);
    if(attempt.node!=node || attempt.context!=context || (pose==301 && attempt.pose==303)){
        attempt={node,context,pose,false};Retire(id);
    }
    if(tree.node!=Field<const void*>(fighter,0x10) || tree.owner_node!=Field<const void*>(primary,0x10) ||
       tree.context!=context || tree.owner!=owner)Retire(id);
    // Native auxiliary action 90 already runs in a hidden -1 pose between
    // casts. Capture only entry into actual growth, never Up+Circle input.
    if(!attempt.tried && pose==301){attempt.tried=true;Capture(id,context,owner);}
    attempt.pose=pose;
    if(tree.node)Place(id,tree);
}
inline float Advance(float y,float ceiling,float speed,float dt){
    if(!std::isfinite(dt) || dt<=0 || dt>.1f || !std::isfinite(speed) || speed<=0)return y;
    return std::min(ceiling,y+speed*dt);
}
inline void Motion(void* actor){
    if(previous_motion)previous_motion(actor);
    const int id=Field<int>(actor,8);
    if(unsigned(id)>=Count)return;
    if(!watching_targets && !trees[id].node)return;
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
    const auto* node=fighter?Field<const void*>(fighter,0x10):nullptr;
    auto& ground=grounds[id];
    if(ground.node!=node)ground={node,0,false};
    if(watching_targets && fighter && Field<int>(fighter,0x30)==0 && unsigned(Field<int>(fighter,0x2c))<4){
        alignas(16) JStarsMotionProbe::CloneTransform matrix{};
        if(JStarsMotionProbe::ReadCloneTransform(id,matrix)){
            Remember(histories[id],node,matrix,Field<float>(actor,0xbe4));
            if(Grounded(id))ground={node,matrix[13],true};
        }
    }
    auto& tree=trees[id];
    if(!tree.node)return;
    const auto* model=JStarsMotionProbe::LandingComponent(id,3,0x7b1340);
    const auto* context=model?Field<const void*>(model,0x890):nullptr;
    const int owner=Owner(id),pose=Pose(context);
    if(node!=tree.node || Actor(id)!=actor || owner!=tree.owner || !ActivePose(pose) ||
       context!=tree.context || Field<const void*>(JStarsMotionProbe::FindFighterComponent(owner),0x10)!=tree.owner_node){Retire(id);attempts[id]={};return;}
    if(VerticalStretch && pose!=303 && !tree.stopped){
        tree.extension=Advance(tree.extension,std::max(0.f,tree.ceiling-tree.position[1]),tree.speed,Field<float>(actor,0xbe4));
        tree.stopped=tree.extension>=tree.ceiling-tree.position[1];
        if(tree.stopped)JStarsLatency::Record("madara_tree_height_reached",id,tree.target,std::bit_cast<uint32_t>(tree.position[1]+tree.extension));
    }
    // Native motion/owner-follow can run after phase entry. Reapply only this
    // tree's captured position before its model and collision are submitted.
    Place(id,tree);
}
inline void Reset(void* manager){
    trees={};attempts={};grounds={};histories={};observations={};watching_targets=false;
    for(auto& visual:visuals)visual.transform.store(nullptr,std::memory_order_release);
    if(previous_destroy)previous_destroy(manager);
}
inline void __attribute__((sysv_abi)) WorldMatrix(void* transform,float* matrix){
    using Get=void(__attribute__((sysv_abi))*)(void*,float*);
    JStarsGuest::Cast<Get>(world_matrix_hook.Original())(transform,matrix);
    const auto* node=Field<const void*>(transform,0x10);
    const int id=node?Field<int>(node,8):-1;
    if(unsigned(id)>=Count || visuals[id].transform.load(std::memory_order_acquire)!=transform)return;
    matrix[12]=visuals[id].x.load(std::memory_order_relaxed);
    matrix[13]=visuals[id].y.load(std::memory_order_relaxed);
    matrix[14]=visuals[id].z.load(std::memory_order_relaxed);
    if(computing_collision)return;
    const float scale=visuals[id].scale.load(std::memory_order_relaxed);
    // Scale world Y only about the unchanged ground/roof origin. Rendering
    // queries can run on another thread; publish only this verified transform.
    for(int offset:{1,5,9})matrix[offset]*=scale;
}
inline int __attribute__((sysv_abi)) CollisionShape(void* component,void* window){
    using Shape=int(__attribute__((sysv_abi))*)(void*,void*);
    const auto original=JStarsGuest::Cast<Shape>(collision_shape_hook.Original());
    const auto* node=Field<const void*>(component,0x10);
    const int id=node?Field<int>(node,8):-1;
    if(unsigned(id)>=Count)return original(component,window);
    const auto& tree=trees[id];
    if(tree.node!=node || tree.extension<=0)return original(component,window);
    const auto* record=Field<const unsigned char*>(window,0x48);
    using Bank=const void*(__attribute__((sysv_abi))*)(int);
    const auto* bank=JStarsGuest::Cast<Bank>(base+0x3f0e0)(id);
    const bool growth=record==JStarsEffortStrike::Bundle(bank,35);
    const bool outro=record==JStarsEffortStrike::Bundle(bank,42);
    if(!record || (!growth && !outro))return original(component,window);
    alignas(16) std::array<unsigned char,JStarsEffortStrike::RecordSize> copy{};
    std::memcpy(copy.data(),record,copy.size());
    alignas(16) std::array<float,4> a{},b{};
    const bool previous=computing_collision;computing_collision=true;
    struct Restore {
        void* window;const void* record;bool previous;
        std::array<unsigned char,32> endpoints;
        ~Restore(){
            std::memcpy(static_cast<unsigned char*>(window)+0x48,&record,sizeof(record));
            std::memcpy(static_cast<unsigned char*>(window)+0x180,endpoints.data(),endpoints.size());
            computing_collision=previous;
        }
    } restore{window,record,previous};
    std::memcpy(restore.endpoints.data(),static_cast<unsigned char*>(window)+0x180,32);
    if(growth){
        using Geometry=void(__attribute__((sysv_abi))*)(void*,float*,float*,const void*);
        JStarsGuest::Cast<Geometry>(base+0x65890)(component,a.data(),b.data(),record);
        b=a;b[1]+=tree.extension;
        // Native kind 0 with distinct endpoint indices submits a capsule.
        // Cached world endpoints avoid touching skeletons or shared hit data.
        // Its radius stays 1.2: only the vertical segment grows from the root.
        const int16_t second=Field<int16_t>(record,6)+1;
        std::memcpy(copy.data()+8,&second,sizeof(second));
        copy[0x9a]|=2;
        std::memcpy(static_cast<unsigned char*>(window)+0x180,a.data(),16);
        std::memcpy(static_cast<unsigned char*>(window)+0x190,b.data(),16);
    }else{
        // Retain the native outro box's width/depth and lower edge. Query an
        // unscaled orientation so a nonuniform matrix cannot widen its axes.
        const float y=Field<float>(record,0x10)+tree.extension*.5f;
        const float height=Field<float>(record,0x1c)+tree.extension;
        std::memcpy(copy.data()+0x10,&y,4);std::memcpy(copy.data()+0x1c,&height,4);
    }
    const void* temporary=copy.data();
    std::memcpy(static_cast<unsigned char*>(window)+0x48,&temporary,sizeof(temporary));
    return original(component,window);
}
inline void Prepare(uintptr_t address,size_t size){
    if(!JStarsMotionProbe::fast_r2_animations)return;
    base=address;
    previous_phase=JStarsMotionProbe::after_action_phase;JStarsMotionProbe::after_action_phase=&Phase;
    previous_motion=JStarsMotionProbe::after_motion;JStarsMotionProbe::after_motion=&Motion;
    previous_destroy=JStarsMotionProbe::before_battle_destroy;JStarsMotionProbe::before_battle_destroy=&Reset;
    JStarsMotionProbe::battle_lifecycle_hooks=true;
    auto add=[&](auto& hook,size_t rva,const char* prefix,uintptr_t callback){
        auto patch=hook.Prepare(address,size,rva,JStarsMods::Hex(prefix),callback);
        patch.owner="replus:madara-grounded-tree-stretch";JStarsMods::plan.patches.push_back(std::move(patch));
    };
    if(VerticalStretch)add(world_matrix_hook,0x624f0,"554889e54156534889f34989fe498d96c0000000",JStarsGuest::Address(&WorldMatrix));
    if(VerticalStretch)add(collision_shape_hook,0x64da0,"554889e54157415641554154534881ecf8000000",JStarsGuest::Address(&CollisionShape));
}
}
