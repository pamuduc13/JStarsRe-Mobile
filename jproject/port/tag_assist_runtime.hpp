// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include <deque>
#include "training_runtime.hpp"
#include "replus_effort_strike.hpp"
#include "tag_assist_bindings.hpp"

namespace JStarsTagAssist {
using JStarsMotionProbe::Field;
using JStarsTag::AssistSkill;
using JStarsTag::AssistProgress;
using JStarsEffortAction::Tables;
inline const void* (*previous_resource)(void*,const void*){};
inline bool (*previous_branch)(void*,const void*){};
inline void (*previous_phase)(void*,const void*){};
inline constexpr int AcePillarOpening=45;
inline constexpr int AcePillarFinisher=46;
inline constexpr unsigned AcePillarStartup=4;
struct Graph {
    std::vector<unsigned char> bytes;
    std::vector<size_t> exits;
    std::vector<uint8_t> retirement;
};
inline std::deque<Graph> graphs;
inline std::mutex graph_mutex;
struct Run {
    const void* fighter{};
    const void* model{};
    const void* stock{};
    const Graph* graph{};
    AssistSkill skill{};
    bool pending{}, loaded{}, finished{};
    void* actor{};
    std::array<uintptr_t,2> original_handler{},normal_handler{};
    bool handler_installed{},stopping{},ace_pillar{};
    const void* early_pillar_record{};
    bool pillar_finisher_started{};
};
inline std::array<Run,JStarsMotionProbe::battle_entity_slots> runs{};
inline std::array<std::mutex,runs.size()> run_mutexes;
inline std::array<std::atomic<bool>,runs.size()> run_active{};

inline const Binding* FindBinding(int character,int asset) {
    const auto it=std::find_if(std::begin(Bindings),std::end(Bindings),[&](const Binding& b){
        return b.character==character && b.asset==asset;
    });
    return it==std::end(Bindings)?nullptr:it;
}

inline Graph Remap(std::span<const unsigned char> stock,const Binding& binding) {
    if(stock.size()<binding.size || !binding.size || binding.size>65536 ||
       JStarsMotionProbe::SaikiAssetFingerprint(stock.data(),binding.size)!=binding.fingerprint)return {};
    stock=stock.first(binding.size);
    Tables tables;
    if(!JStarsEffortAction::SplitTables(stock,tables) || tables[4].size()!=8 ||
       Field<int>(tables[4].data(),0)!=108+binding.asset)return {};
    Graph result;
    result.bytes.assign(stock.begin(),stock.end());
    const size_t poses=tables[5].data()-stock.data();
    for(size_t offset=0;offset<tables[5].size();offset+=60) {
        const auto auxiliary=Field<int16_t>(tables[5].data(),offset+2);
        if(auxiliary<0)continue;
        if(static_cast<size_t>(auxiliary)>=binding.animations.size() ||
           binding.animations[auxiliary]<0 || binding.animations[auxiliary]>=367)return {};
        const std::array<int16_t,2> clip{binding.animations[auxiliary],-1};
        std::memcpy(result.bytes.data()+poses+offset,clip.data(),sizeof(clip));
    }
    // The external return is too late: support scripts enter their fade/jump-
    // away poses first. Recognize only an attack-free retirement suffix, then
    // finish BEFORE any incoming edge can publish that pose's effects. The
    // graph fingerprint above limits this to the audited shipped Assist data.
    // Do not strip effects globally or edit the shared L2 Assist resources.
    using JStarsEffortAction::Group;
    using JStarsEffortAction::Edge;
    const size_t groups=tables[0].size()/sizeof(Group);
    if(!groups || groups>256)return {};
    std::array<bool,256> candidate{},retiring{};
    retiring[0]=true;
    for(size_t id=1;id<groups;++id) {
        const auto group=Field<Group>(tables[0].data(),id*sizeof(Group));
        if(group.first_edge+group.edge_count>tables[1].size()/sizeof(Edge))return {};
        if(group.kind!=2)continue;
        if(group.record>=tables[5].size()/60)return {};
        const auto* pose=tables[5].data()+group.record*60;
        const auto first_hit=Field<uint16_t>(pose,40),hits=Field<uint16_t>(pose,42);
        const auto first_op=Field<uint16_t>(pose,48),ops=Field<uint16_t>(pose,50);
        if(first_hit+hits>tables[6].size()/12 || first_op+ops>tables[8].size()/32)return {};
        bool damaging=false,fade=false;
        for(size_t i=first_hit;i<first_hit+hits;++i)
            damaging|=Field<int16_t>(tables[6].data(),i*12)>=0 ||
                      Field<int16_t>(tables[6].data(),i*12+2)>=0;
        for(size_t i=first_op;i<first_op+ops;++i)
            fade|=Field<uint32_t>(tables[8].data(),i*32+28)==1;
        const auto clip=Field<int16_t>(result.bytes.data(),poses+group.record*60);
        const auto auxiliary=Field<int16_t>(pose,2);
        const bool no_pose=clip<0 && auxiliary<0;
        candidate[id]=!damaging && (no_pose || clip==31 || clip==32 || fade);
    }
    // Grow backwards from the return. An entry/attack-loop branch that can
    // reach another strike never qualifies, even if it shares a fade record.
    for(size_t pass=0;pass<groups;++pass) {
        bool changed=false;
        for(size_t id=1;id<groups;++id) {
            if(retiring[id] || !candidate[id])continue;
            const auto group=Field<Group>(tables[0].data(),id*sizeof(Group));
            bool tail=group.edge_count!=0;
            for(size_t i=group.first_edge;i<group.first_edge+group.edge_count;++i) {
                const auto edge=Field<Edge>(tables[1].data(),i*sizeof(Edge));
                tail&=edge.group<groups && retiring[edge.group] && edge.selector==0 &&
                    edge.link==(edge.group?JStarsEffortAction::LocalEdge:0);
            }
            if(tail){retiring[id]=true;changed=true;}
        }
        if(!changed)break;
    }
    for(size_t id=1;id<groups;++id)if(retiring[id])result.retirement.push_back(static_cast<uint8_t>(id));
    const size_t edges=tables[1].data()-stock.data();
    for(size_t offset=0;offset<tables[1].size();offset+=8) {
        const auto edge=Field<JStarsEffortAction::Edge>(tables[1].data(),offset);
        // Keep external returns as a fallback for skills whose final pose is
        // still an actual attack. All retirement-entry edges end in native
        // idle, which loops naturally while the primary finishes recovering.
        if(edge.group==0 || (edge.group<groups && retiring[edge.group] &&
           edge.selector==0 && edge.link==JStarsEffortAction::LocalEdge))
            result.exits.push_back(edges+offset);
    }
    if(result.exits.empty())return {};
    return result;
}

inline bool Valid(int id,const Run& run) {
    return static_cast<unsigned>(id)<runs.size() && run.fighter && run.model &&
        JStarsMotionProbe::FindFighterComponent(id)==run.fighter &&
        JStarsMotionProbe::LandingComponent(id,3,0x7b1340)==run.model;
}
inline bool Loaded(const Run& run) {
    return run.graph && run.model &&
        Field<const void*>(run.model,0x7e0)==run.graph->bytes.data()+8;
}
inline void __attribute__((sysv_abi,aligned(16))) AssistActorState(void* actor,int event);
inline void RestoreHandler(Run& run) {
    if(!run.handler_installed || !run.actor)return;
    auto* slot=static_cast<unsigned char*>(run.actor)+0x1f8+run.skill.action*16;
    const auto current=Field<std::array<uintptr_t,2>>(slot,0);
    if(current==std::array<uintptr_t,2>{JStarsGuest::Address(&AssistActorState),0})
        std::memcpy(slot,run.original_handler.data(),sizeof(run.original_handler));
    run.handler_installed=false;
}
inline void __attribute__((sysv_abi,aligned(16))) AssistActorState(void* actor,int event) {
    const auto id=static_cast<unsigned>(Field<int>(actor,8));
    if(id>=runs.size())return;
    auto& run=runs[id];
    std::array<uintptr_t,2> handler;
    {
        std::scoped_lock lock(run_mutexes[id]);
        if(run.actor!=actor || !run.handler_installed)return;
        handler=run.normal_handler;
    }
    // Native playable actors leave support-state slots as no-ops. Borrow
    // this fighter's normal attack state for motion/physics/action events;
    // the action ID, graph, damage and effects remain the Assist's own.
    auto target=handler[0];
    auto* self=static_cast<unsigned char*>(actor)+handler[1];
    if(target&1)target=Field<uintptr_t>(Field<const void*>(self,0),target-1);
    using State=void(__attribute__((sysv_abi))*)(void*,int);
    JStarsGuest::Cast<State>(target)(self,event);
    std::scoped_lock lock(run_mutexes[id]);
    if(run.actor==actor && run.stopping && Field<int>(actor,0xb4)!=run.skill.action)RestoreHandler(run);
}
inline bool PrepareSkill(int id,AssistSkill skill) {
    if(static_cast<unsigned>(id)>=runs.size() || skill.action!=108+skill.asset)return false;
    using Character=int(__attribute__((sysv_abi))*)(int);
    const auto base=JStarsMotionProbe::guest_base;
    const auto* fighter=JStarsMotionProbe::FindFighterComponent(id);
    if(!fighter || Field<int>(fighter,0xac)<=0)return false;
    const auto* binding=FindBinding(JStarsGuest::Cast<Character>(base+0x3cd40)(id),skill.asset);
    if(!binding || !JStarsMotionProbe::NativeActionRow(id,skill.action) ||
       !JStarsMotionProbe::NativeActionRow(id,0))return false;
    const auto source=JStarsEffortAction::StockAsset(id,skill.action);
    auto graph=Remap(source,*binding);
    if(graph.bytes.empty())return false;
    const auto* model=JStarsMotionProbe::LandingComponent(id,3,0x7b1340);
    if(!model)return false;
    const auto* controller=JStarsMotionProbe::LandingComponent(id,4,0x7b13c0);
    auto* actor=controller?Field<void*>(controller,0x28):nullptr;
    if(!actor || Field<int>(actor,8)!=id)return false;
    const size_t offset=0x1f8+skill.action*16;
    if(!JStarsTraining::Live::Writable(reinterpret_cast<uintptr_t>(actor)+offset,16))return false;
    std::scoped_lock run_lock(run_mutexes[id]);
    if(Valid(id,runs[id]))RestoreHandler(runs[id]);
    const auto original=Field<std::array<uintptr_t,2>>(actor,offset);
    const auto normal=Field<std::array<uintptr_t,2>>(actor,0x1f8+23*16);
    if(!original[0] || !normal[0])return false;
    std::scoped_lock graph_lock(graph_mutex);
    const auto existing=std::find_if(graphs.begin(),graphs.end(),[&](const Graph& g){return g.bytes==graph.bytes;});
    const Graph* resident;
    if(existing==graphs.end()) { graphs.push_back(std::move(graph));resident=&graphs.back(); }
    else resident=&*existing;
    runs[id]={fighter,model,source.data(),resident,skill};
    runs[id].actor=actor;runs[id].original_handler=original;runs[id].normal_handler=normal;
    runs[id].ace_pillar=binding->character==1 && skill.asset==2;
    run_active[id].store(true,std::memory_order_release);
    return true;
}
inline bool Start(int id,AssistSkill skill) {
    if(static_cast<unsigned>(id)>=runs.size())return false;
    const auto* row=JStarsMotionProbe::NativeActionRow(id,skill.action);
    if(!row)return false;
    const std::array<uintptr_t,2> state{JStarsGuest::Address(&AssistActorState),0};
    if(state[0]&1)return false;
    {
        std::scoped_lock lock(run_mutexes[id]);
        auto& run=runs[id];
        if(!Valid(id,run) || run.skill!=skill || !run.graph)return false;
        std::memcpy(static_cast<unsigned char*>(run.actor)+0x1f8+skill.action*16,state.data(),sizeof(state));
        run.handler_installed=true;
        run.pending=true;
    }
    JStarsMotionProbe::DispatchActorAction(id,0,row);
    return true;
}
inline const void* ReplaceResource(void* runner,const void* stock) {
    const void* source=previous_resource?previous_resource(runner,stock):stock;
    if(source!=stock || !stock)return source;
    const auto* context=Field<const void*>(runner,0xd0);
    if(!context || Field<uintptr_t>(context,0)!=JStarsMotionProbe::guest_base+0x7aef10)return stock;
    const auto id=static_cast<unsigned>(Field<int>(context,8));
    if(id>=runs.size() || !run_active[id].load(std::memory_order_acquire))return stock;
    std::scoped_lock lock(run_mutexes[id]);
    auto& run=runs[id];
    if((!run.pending && !run.stopping) || static_cast<const unsigned char*>(run.model)+0x7c0!=runner ||
       run.stock!=stock || !Valid(id,run))return stock;
    if(run.stopping) {
        // A queued request can outlive cancellation while the actor is benched.
        // Never let that request select an unloaded auxiliary animation bank.
        const auto neutral=JStarsEffortAction::StockAsset(id,0);
        return neutral.empty()?run.graph->bytes.data():neutral.data();
    }
    run.pending=false;run.loaded=true;
    JStarsLatency::Record("tag_assist_action_loaded",id,run.skill.asset,run.skill.action);
    return run.graph->bytes.data();
}
inline AssistProgress Progress(int id) {
    if(static_cast<unsigned>(id)>=runs.size())return AssistProgress::Failed;
    std::scoped_lock lock(run_mutexes[id]);
    if(!Valid(id,runs[id]))return AssistProgress::Failed;
    const auto& run=runs[id];
    if(run.stopping)return AssistProgress::Failed;
    if(run.finished)return AssistProgress::Finished;
    if(run.pending)return AssistProgress::Starting;
    return run.loaded && Loaded(run) && Field<int>(run.model,0x594)==run.skill.action
        ?AssistProgress::Playing:AssistProgress::Failed;
}
inline void* FindPillarWindow(const void* attack,const void* record){
    const auto* node=Field<const void*>(attack,0x30);
    for(unsigned i=0;node && i<128;++i){
        auto* window=Field<void*>(node,0x10);
        if(window && Field<const void*>(window,0x48)==record)return window;
        node=Field<const void*>(node,8);
    }
    return nullptr;
}

inline void Advance(int id,unsigned ticks){
    if(ticks<AcePillarStartup || static_cast<unsigned>(id)>=runs.size() ||
       !run_active[id].load(std::memory_order_acquire))return;
    std::scoped_lock lock(run_mutexes[id]);
    auto& run=runs[id];
    if(!run.ace_pillar || run.early_pillar_record || run.finished || run.stopping ||
       !Valid(id,run) || !Loaded(run) || Field<int>(run.actor,0xb4)!=run.skill.action)return;
    const auto base=JStarsMotionProbe::guest_base;
    using Bank=const void*(__attribute__((sysv_abi))*)(int);
    const auto* record=JStarsEffortStrike::Bundle(
        JStarsGuest::Cast<Bank>(base+0x3f0e0)(id),AcePillarOpening);
    if(!record || Field<int16_t>(record,2)!=0 || Field<int8_t>(record,4)!=4)return;
    auto* attack=const_cast<void*>(JStarsMotionProbe::LandingComponent(id,11,0x7b1aa0));
    // Retry if the ready fighter or its native windows were published after
    // tick four. Require room for the entire eight-hit sequence.
    if(!attack || Field<int>(attack,0x58)<8)return;
    if(JStarsEffortStrike::HasWindow(attack,record)){
        run.early_pillar_record=record;
        return;
    }
    // The opening starts with a zero-delay hit. The rest of the bundle keeps
    // its authored four-frame spacing. The hands-down finisher is separate.
    using Start=void(__attribute__((sysv_abi))*)(void*,int);
    JStarsGuest::Cast<Start>(JStarsMotionProbe::attack_record_hook.Original())(attack,AcePillarOpening);
    if(FindPillarWindow(attack,record)){
        run.early_pillar_record=record;
        std::printf("JSTARS_COMBAT ace-pillar-opening actor=%d tick=%u\n",id,ticks);
        JStarsLatency::Record("tag_ace_pillar_started",id,ticks,AcePillarOpening);
    }
}

inline bool SkipLatePillar(void* attack,int bundle){
    if(bundle!=AcePillarOpening && bundle!=AcePillarFinisher)return false;
    using Entity=int(__attribute__((sysv_abi))*)(const void*);
    const auto id=static_cast<unsigned>(JStarsGuest::Cast<Entity>(
        JStarsMotionProbe::guest_base+0x8a3a0)(attack));
    if(id>=runs.size() || !run_active[id].load(std::memory_order_acquire))return false;
    std::scoped_lock lock(run_mutexes[id]);
    const auto& run=runs[id];
    // A queued model event can arrive during cancellation before the actor
    // leaves the Assist. It still belongs to the already-started attack.
    return run.ace_pillar && Valid(id,run) && Loaded(run) &&
        Field<int>(run.actor,0xb4)==run.skill.action &&
        (bundle==AcePillarOpening?run.early_pillar_record!=nullptr:run.pillar_finisher_started);
}

inline void AfterPhase(void* runner,const void* context){
    if(previous_phase)previous_phase(runner,context);
    const auto id=static_cast<unsigned>(Field<int>(context,8));
    if(id>=runs.size() || !run_active[id].load(std::memory_order_acquire))return;
    const auto* refs=Field<const void*>(context,0x58);
    if(!refs || Field<int16_t>(refs,0)!=AcePillarFinisher)return;
    std::scoped_lock lock(run_mutexes[id]);
    auto& run=runs[id];
    if(!run.ace_pillar || run.pillar_finisher_started || run.stopping || run.finished ||
       static_cast<const unsigned char*>(run.model)+0x7c0!=runner || !Valid(id,run) || !Loaded(run))return;
    const auto base=JStarsMotionProbe::guest_base;
    using Bank=const void*(__attribute__((sysv_abi))*)(int);
    const auto* record=JStarsEffortStrike::Bundle(JStarsGuest::Cast<Bank>(base+0x3f0e0)(id),AcePillarFinisher);
    auto* attack=const_cast<void*>(JStarsMotionProbe::LandingComponent(id,11,0x7b1aa0));
    if(!record || !attack)return;
    if(!JStarsEffortStrike::HasWindow(attack,record)){
        // A borrowed support runner can miss its phase-entry attack event.
        // Restore the authored finisher only at the pose that requests it.
        using Start=void(__attribute__((sysv_abi))*)(void*,int);
        JStarsGuest::Cast<Start>(JStarsMotionProbe::attack_record_hook.Original())(attack,AcePillarFinisher);
    }
    run.pillar_finisher_started=JStarsEffortStrike::HasWindow(attack,record);
    if(run.pillar_finisher_started)std::printf("JSTARS_COMBAT ace-pillar-finisher actor=%u\n",id);
}

inline void Stop(int id) {
    if(static_cast<unsigned>(id)>=runs.size())return;
    bool idle{};
    {
        std::scoped_lock lock(run_mutexes[id]);
        auto& run=runs[id];
        if(!Valid(id,run)){run={};run_active[id]=false;return;}
        idle=!run.finished && (run.pending || Loaded(run));
        if(idle && run.early_pillar_record && Field<int>(run.actor,0xb4)==run.skill.action){
            auto* attack=const_cast<void*>(JStarsMotionProbe::LandingComponent(id,11,0x7b1aa0));
            if(attack && JStarsEffortStrike::HasWindow(attack,
                static_cast<const unsigned char*>(run.early_pillar_record))){
                using Retire=void(__attribute__((sysv_abi))*)(void*,int);
                // Native phase cleanup on the reserve that is being cancelled.
                JStarsGuest::Cast<Retire>(JStarsMotionProbe::guest_base+0x653b0)(attack,4);
            }
        }
        run.stopping=true;run.pending=false;
        if(Field<int>(run.actor,0xb4)!=run.skill.action)RestoreHandler(run);
    }
    if(idle){
        if(const auto* row=JStarsMotionProbe::NativeActionRow(id,0))
            JStarsMotionProbe::DispatchActorAction(id,0,row);
        std::scoped_lock lock(run_mutexes[id]);
        auto& run=runs[id];
        if(run.stopping && Valid(id,run) && Field<int>(run.actor,0xb4)!=run.skill.action)RestoreHandler(run);
    }
}
inline bool CompleteBranch(void* runner,const void* edge) {
    if(previous_branch && previous_branch(runner,edge))return true;
    const auto* context=edge?Field<const void*>(runner,0xd0):nullptr;
    if(!context || Field<uintptr_t>(context,0)!=JStarsMotionProbe::guest_base+0x7aef10)return false;
    const auto id=static_cast<unsigned>(Field<int>(context,8));
    if(id>=runs.size() || !run_active[id].load(std::memory_order_acquire))return false;
    AssistSkill skill;
    {
        std::scoped_lock lock(run_mutexes[id]);
        auto& run=runs[id];
        if(!run.loaded || run.finished || run.stopping || !Loaded(run) ||
           static_cast<const unsigned char*>(run.model)+0x7c0!=runner)return false;
        const auto start=reinterpret_cast<uintptr_t>(run.graph->bytes.data());
        const auto value=reinterpret_cast<uintptr_t>(edge);
        if(value<start || std::find(run.graph->exits.begin(),run.graph->exits.end(),value-start)==run.graph->exits.end())return false;
        if(!Valid(id,run))return false;
        run.finished=true;skill=run.skill;
    }
    if(const auto* row=JStarsMotionProbe::NativeActionRow(id,0))
        JStarsMotionProbe::DispatchActorAction(id,0,row);
    JStarsLatency::Record("tag_assist_skill_finished",id,skill.asset,skill.action);
    return true;
}
inline void Reset() {
    for(size_t id=0;id<runs.size();++id){
        std::scoped_lock lock(run_mutexes[id]);
        if(Valid(id,runs[id]))RestoreHandler(runs[id]);
        runs[id]={};run_active[id]=false;
    }
}
inline void Prepare(uintptr_t base,size_t size) {
    if(!JStarsMotionProbe::fast_r2_animations || !JStarsTag::preview_enabled)return;
    // Share the single native branch hook with EC, including when EC is off.
    JStarsEffortAction::Prepare(base,size);
    previous_branch=JStarsEffortAction::additional_branch;
    JStarsEffortAction::additional_branch=&CompleteBranch;
    previous_resource=JStarsMotionProbe::replace_action_resource;
    JStarsMotionProbe::replace_action_resource=&ReplaceResource;
    using namespace JStarsTraining::Live;
    prepare_tag_assist=&PrepareSkill;start_tag_assist=&Start;
    query_tag_assist=&Progress;advance_tag_assist=&Advance;
    stop_tag_assist=&Stop;reset_tag_assists=&Reset;
    JStarsMotionProbe::skip_attack_bundle=&SkipLatePillar;
    previous_phase=JStarsMotionProbe::after_action_phase;
    JStarsMotionProbe::after_action_phase=&AfterPhase;
}
}
