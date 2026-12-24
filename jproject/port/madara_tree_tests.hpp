#include "jstars_guest.hpp"
// SPDX-License-Identifier: GPL-2.0-or-later
// Included in the offline native-image fixture, never by the game runtime.
namespace {
alignas(16) unsigned char tree_transform[0x100]{},tree_owner[0x200]{},tree_owner_node[0x30]{},
    tree_target[0x200]{},tree_target_node[0x30]{},tree_target_physics[0x100]{},tree_target_actor[0xc00]{};
std::array<const void*,12> owner_parts{},target_parts{};
std::vector<unsigned char> tree_move_bank;
int tree_roster_slot{},tree_selected=1,tree_submits{};
float tree_collision_y{};int tree_collision_kind{};std::array<float,20> tree_geometry{};
int GUEST TreeRoster(int slot,int ordinal){return slot==tree_roster_slot && ordinal==0?5:-1;}
int GUEST TreeTarget(int id){Check(id==5,"target comes from nonadjacent Madara owner, never helper ID");return tree_selected;}
const void* GUEST TreeJump(int id,int index){
    Check(id==5 && index==13,"tree speed reads owner's real ordinary jump record");
    return tree_move_bank.data()+16+index*28;
}
int GUEST TreeMatrix(void* out,int id){
    auto m=transforms[1];
    if(id==0){m={};m[0]=m[5]=m[10]=m[15]=1;std::memcpy(m.data()+12,tree_transform+0x90,16);}
    else if(id!=1)return 0;
    std::memcpy(out,m.data(),64);return 1;
}
int GUEST TreeBone(void* out,int id,int bone){
    Check(id==0 && bone==0,"tree's native hitbox follows its own root bone");
    std::memcpy(out,tree_transform+0x90,16);return 1;
}
template<int Kind> void GUEST TreeSubmit(void*,int,int,int,const float* geometry,int,uintptr_t,uintptr_t){
    tree_collision_kind=Kind;tree_geometry={};
    std::copy_n(geometry,Kind==1?20:Kind==2?9:5,tree_geometry.begin());
    tree_collision_y=geometry[1];++tree_submits;
}
void CheckMadaraTree(const std::filesystem::path& directory,const std::vector<unsigned char>& raw){
    auto* image=reinterpret_cast<unsigned char*>(base);
    JStarsMadaraTree::base=base;JStarsMadaraTree::previous_phase=nullptr;JStarsMadaraTree::previous_motion=nullptr;
    Jump(image+0x3b740,uintptr_t(&TreeRoster));Jump(image+0x3dd40,uintptr_t(&TreeTarget));
    Jump(image+0x3f360,uintptr_t(&TreeJump));Jump(image+0x3d0e0,uintptr_t(&TreeMatrix));
    Jump(image+0x3f0e0,uintptr_t(&Bank));Jump(image+0x3dff0,uintptr_t(&TreeBone));
    std::memcpy(image+0x52a6f0,raw.data()+0x52a6f0,16); // Real native transform setter.
    std::memcpy(image+0x65890,raw.data()+0x65890,16); // Real bone/geometry producer.
    Jump(image+0x26f8d0,uintptr_t(&TreeSubmit<0>));Jump(image+0x26f970,uintptr_t(&TreeSubmit<2>));
    Jump(image+0x26fb80,uintptr_t(&TreeSubmit<1>));
    bank=Read(directory/"6-param-1.bin");tree_move_bank=Read(directory/"6-param-6.bin");
    auto helper=Read(directory/"6-sub3-90.oam"),jump=Read(directory/"6-8.oam");
    JStarsEffortAction::Tables jump_tables;Check(JStarsEffortAction::SplitTables(jump,jump_tables),"stock Madara jump parses");
    const auto launch=Field<JStarsEffortAction::Group>(jump_tables[0].data(),2*8);
    Check(Field<int16_t>(jump_tables[5].data(),launch.record*60)==32 &&
        Field<int16_t>(jump_tables[5].data(),launch.record*60+10)==13,"ordinary jump's upward movement is authored record 13");
    const auto bank_before=bank,helper_before=helper;
    for(int slot:{0,1,2,3})for(int hz:{30,60}){
        character_now=6;Registry();tree_roster_slot=slot;tree_selected=1;
        nodes[1]=tree_target_node;nodes[5]=tree_owner_node;components[0]=tree_transform;
        Put(tree_transform,0,base+0x7b1840);Put(tree_transform,0x10,node);
        Put(tree_transform,0x90,std::array<float,4>{-50,0,-50,1});
        Put(fighter,0x2c,slot);Put(fighter,0x30,1);Put(fighter,0x28,slot/2);
        Put(tree_owner_node,8,5);Put(tree_owner_node,0x18,owner_parts.data());Put(tree_owner_node,0x20,uint32_t{25});owner_parts[6]=tree_owner;
        Put(tree_owner,0,base+0x7b1620);Put(tree_owner,0x10,tree_owner_node);Put(tree_owner,0x3c,6);
        Put(tree_owner,0x2c,slot);Put(tree_owner,0x30,0);Put(tree_owner,0x28,slot/2);Put(tree_owner,0xac,100000);
        Put(tree_target_node,8,1);Put(tree_target_node,0x18,target_parts.data());Put(tree_target_node,0x20,uint32_t{25});
        target_parts[6]=tree_target;target_parts[9]=tree_target_physics;
        Put(tree_target,0,base+0x7b1620);Put(tree_target,0x10,tree_target_node);Put(tree_target,0x3c,38);
        Put(tree_target,0x30,0);Put(tree_target,0x2c,slot<2?2:0);Put(tree_target,0x28,1-slot/2);Put(tree_target,0xac,100000);
        Put(tree_target_physics,0,base+0x7b1780);Put(tree_target_physics,0x10,tree_target_node);Put(tree_target_physics,0x80,uint8_t{4});
        Put(tree_target_actor,8,1);Put(tree_target_actor,0xbe4,1.f/hz);Put(refinement_actor,0xbe4,1.f/hz);
        using ParseNative=void(GUEST*)(void*,const void*);
        JStarsGuest::Cast<ParseNative>(base+0x89090)(view,helper.data());
        const auto* poses=Field<const unsigned char*>(view,0x60);
        Check(poses && Field<int16_t>(poses,0)==301,"native helper parser identifies Deep Forest growth");
        JStarsMadaraTree::Reset(nullptr);JStarsMadaraTree::watching_targets=true;
        Put(context,0x50,poses+3*60); // Native hidden waiting pose -1.
        transforms[1][12]=10;transforms[1][13]=4;transforms[1][14]=20;transforms[1][15]=1;
        JStarsMadaraTree::Phase(model+0x7c0,context);
        Check(!JStarsMadaraTree::trees[0].node,"hidden auxiliary waiting does not snapshot input position");
        transforms[1][12]=17;transforms[1][14]=29; // Target moves after input.
        JStarsMadaraTree::Motion(tree_target_actor);
        Put(context,0x50,poses);JStarsMadaraTree::Phase(model+0x7c0,context);
        Check(Field<std::array<float,4>>(tree_transform,0x90)==std::array<float,4>{17,4,29,1},"real setter places growth at current target X/Z and building height");
        Check(JStarsMadaraTree::trees[0].owner==5,"tree ownership uses roster registry, not adjacent actor IDs");
        transforms[1][12]=99;transforms[1][14]=99;
        Put(tree_transform,0x90,std::array<float,4>{-3,0,-3,1});
        JStarsMadaraTree::Motion(refinement_actor);
        Check(Field<std::array<float,4>>(tree_transform,0x90)==std::array<float,4>{17,4,29,1},"native follow motion cannot pull the tree back onto forward path or chase target");
        const auto* hit=Bundle(bank.data(),35);Put(window,0x48,hit);tree_submits=0;
        using Shape=int(GUEST*)(void*,void*);
        Check(JStarsGuest::Cast<Shape>(base+0x64da0)(attack,window)==1 && tree_submits==1 && tree_collision_y==4,
            "native receiving geometry submits the same relocated tree position as its model");
        // Return to the hidden native state, then summon while target jumps
        // above that roof. No changes to stock phase durations or animation.
        Put(context,0x50,poses+3*60);JStarsMadaraTree::Phase(model+0x7c0,context);
        Put(tree_target_physics,0x80,uint8_t{0});transforms[1][13]=14;transforms[1][12]=21;JStarsMadaraTree::histories[1]={};
        Put(context,0x50,poses);JStarsMadaraTree::Phase(model+0x7c0,context);
        Check(JStarsMadaraTree::trees[0].position[1]==4 && std::abs(JStarsMadaraTree::trees[0].ceiling-12.8f)<.00001f,
            "aerial growth starts at remembered roof and stops when native sphere reaches captured height");
        Check(std::abs(JStarsMadaraTree::trees[0].speed-18.2f)<.00001f,"ascent is capped at authored standard jump speed");
        transforms[1][13]=100;transforms[1][12]=100; // No homing after summon.
        for(int n=0;n<hz;++n)JStarsMadaraTree::Motion(refinement_actor);
        Check(Field<float>(tree_transform,0x94)==4 && JStarsMadaraTree::trees[0].extension==0,
            "native tree root, height and collision remain unextended for aerial targets");
        tree_submits=0;JStarsGuest::Cast<Shape>(base+0x64da0)(attack,window);
        Check(tree_collision_kind==0 && tree_geometry[4]==1.2f,"native sphere radius and shape restored");
        Put(context,0x50,poses+3*60);JStarsMadaraTree::Phase(model+0x7c0,context);
        Check(!JStarsMadaraTree::trees[0].node,"native hidden state retires placement for next summon");
        for(int ordinal:{0,2,3}){Put(fighter,0x30,ordinal);Put(context,0x50,poses);JStarsMadaraTree::Phase(model+0x7c0,context);
            Check(!JStarsMadaraTree::trees[0].node,"primary moves, ultimate auxiliary and other helpers remain excluded");}
        Put(fighter,0x30,1);Put(tree_owner,0x2c,slot<2?2:0);JStarsMadaraTree::Phase(model+0x7c0,context);
        Check(!JStarsMadaraTree::trees[0].node,"foreign roster owner cannot move helper");
        Put(tree_owner,0x2c,slot);tree_selected=-1;
        Put(context,0x50,poses+3*60);JStarsMadaraTree::Phase(model+0x7c0,context);
        Put(context,0x50,poses);JStarsMadaraTree::Phase(model+0x7c0,context);
        Check(!JStarsMadaraTree::trees[0].node,"no target at summon leaves native behavior intact");
        tree_selected=1;JStarsMadaraTree::Phase(model+0x7c0,context);
        Check(!JStarsMadaraTree::trees[0].node,"a late lock cannot move an already summoned trap");
        // Fixed time delay, rather than a variable number of render ticks.
        auto& history=JStarsMadaraTree::histories[1];history={};
        for(int n=0;n<=hz;++n){transforms[1][12]=6.f*n/hz;transforms[1][14]=3.f*n/hz;
            JStarsMadaraTree::Remember(history,tree_target_node,transforms[1],1.f/hz);}
        auto aimed=transforms[1];JStarsMadaraTree::LaggedPoint(history,tree_target_node,aimed);
        Check(std::abs(aimed[12]-5.6f)<.00001f && std::abs(aimed[14]-2.8f)<.00001f,
            "running targets receive the same 66.7ms aim lag at 30 and 60 FPS");
        Check(bank==bank_before && helper==helper_before,"authored collision, timing and action graph remain immutable");
    }
    Check(JStarsMadaraTree::Advance(3,10,18.2f,0)==3 && JStarsMadaraTree::Advance(3,10,18.2f,-1)==3,
        "invalid or paused game-time steps never advance growth");
    JStarsMadaraTree::Reset(nullptr);
    Check(!JStarsMadaraTree::watching_targets,"battle teardown clears all placement and ground history");
}
}
