// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "rollback_fighter_lifecycle_hooks.hpp"
#include "rollback_sort_arena_observer.hpp"
#include "rollback_worker_copy_trace.hpp"
#include "rollback_queue_observation.hpp"
#include "rollback_clock_trace.hpp"
#include "rollback_health_trace.hpp"
#include "rollback_contact_observer.hpp"
#include "rollback_contact_arbitration.hpp"
#include "rollback_fighter_update_observer.hpp"
#include <chrono>

namespace JStarsRollbackBattleScope {
using Lifecycle=JStarsRollbackFighterLifecycleHooks::Observation;
using Particle=JStarsRollbackParticle::WorkerObservation;
using Ui=JStarsRollbackWorkerHooks::UiObservation;
using Sort=JStarsRollbackWorkerHooks::SortObservation;
using SortSubmission=JStarsRollbackWorkerHooks::SortSubmission;
namespace Health=JStarsRollbackHealthHooks::Detail;
namespace SortTrace=JStarsRollbackTraceRuntime::Detail;
inline constexpr size_t SortWorkerSampleBudget=32768,SortSubmissionSampleBudget=32768;
inline SortTrace::PairedBudget sort_worker_budget,sort_submission_budget;
inline SortTrace::WorkerCapture sort_capture{};
inline constinit thread_local SortTrace::CallStack sort_worker_stack{},sort_submission_stack{};
using ArenaOp=JStarsRollbackArena::Operation;
inline constexpr size_t ArenaCallBudget=32768,ArenaLifetimeBudget=2048;
inline SortTrace::PairedBudget arena_call_budget,arena_lifetime_budget;
inline constinit thread_local SortTrace::CallStack arena_stack{};
struct ArenaEvent {
    ArenaOp operation{};
    bool entering{};
    JStarsRollbackArena::Bank bank{};
};

enum class Kind : uint8_t {
    DriverEnter, DriverLeave, Lifecycle, FighterState, ParticleBegin, ParticleComplete,
    UiBegin, UiComplete, SortBegin, SortComplete, SortSubmitBegin, SortSubmitReturn, ArenaCall, RejectedSample,
    ClockCall, HealthCall, FlagWrite, InputFinalized, FighterMessageFlags, ContactProducer, ContactArbitration
};

struct ActionState {
    uintptr_t model{},context{},view{},record{};
    uint32_t action_id{},selector_mode{},runner_slot{};
    std::array<uint32_t,2> clock_words{};
    uint8_t runner_flags{};
    bool pending{};
    bool operator==(const ActionState&) const = default;
};

struct CommandState {
    uintptr_t controller{};
    uint32_t route{}, current{}, previous{}, pressed{}, released{};
    std::array<uint32_t,4> axes{};
    bool operator==(const CommandState&) const = default;
};
struct FighterState {
    uintptr_t fighter{},owner{},registry{},transform{};
    uint32_t actor{},team{},character{};
    std::array<uint32_t,4> health{},rng{},position{};
    std::array<uint32_t,3> stamina{};
    ActionState action{};
    CommandState commands{};
};

enum class ReadStatus : uint8_t { Empty, Busy, Unreadable, Changed, DuplicateActor, Matched, WorkerBusy };
struct BoundaryRead {
    ReadStatus status{};
    uint8_t fighters{};
    uint64_t checksum{};
    uint64_t read_ns{};
    bool busy_at_driver_return{};
    bool worker_busy_at_driver_return{};
    JStarsRollbackQueue::Sample queue_before{},queue_during{};
};

struct Format {
    inline static constexpr auto Schema="jstars.rollback.battle-scope.v11";
    inline static constexpr auto FilePrefix=L"rollback-battle-scope-";
    inline static constexpr std::array RejectionNames{"fighter_binding","unpublished"};
    struct Step {
        Kind kind{};
        uintptr_t object{};
        union {
            Lifecycle lifecycle{};
            FighterState fighter;
            Particle particle;
            Ui ui;
            Sort sort;
            SortSubmission sort_submission;
            ArenaEvent arena_event;
            size_t stream_step;
            JStarsRollbackFighterUpdates::FlagWrite flag;
            JStarsRollbackFighterUpdates::FinalInput input;
            JStarsRollbackFighterUpdates::MessageFlags message_flags;
            JStarsRollbackContacts::Production production;
            JStarsRollbackArbitration::Slot arbitration;
        };
        uint64_t lifecycle_rejections{},lifecycle_episode_losses{};
        BoundaryRead sort_read{};
    };
    static bool Accepted(const Step& step) noexcept {return step.kind!=Kind::RejectedSample;}
    static size_t RejectionIndex(const Step&) noexcept {return 0;}

    static void AddSummary(nlohmann::json& summary) {
        const auto budget=[](size_t limit,const SortTrace::PairedBudget& value){
            return nlohmann::json{{"sample_budget",limit},{"omitted_endpoints",value.omitted.load(std::memory_order_relaxed)},
                {"tracking_failures",value.tracking_failures.load(std::memory_order_relaxed)}};
        };
        summary["sort_budget"]={{"worker",budget(SortWorkerSampleBudget,sort_worker_budget)},
                                {"submission",budget(SortSubmissionSampleBudget,sort_submission_budget)}};
        summary["arena_budget"]={{"call",budget(ArenaCallBudget,arena_call_budget)},
                                  {"lifetime",budget(ArenaLifetimeBudget,arena_lifetime_budget)}};
    }

    static nlohmann::json EncodeSortPayload(const JStarsRollbackWorkerHooks::SortPayload& payload) {
        return {{"destination",payload.destination},{"mode",payload.mode},{"count",payload.count},
                {"head",payload.head},{"tail",payload.tail}};
    }

    static nlohmann::json Encode(const Step& step) {
        using nlohmann::json;
        switch(step.kind){
            case Kind::ContactArbitration: {
                const auto& s=step.arbitration;
                return {{"kind","contact_arbitration"},{"context",s.context},{"owner",s.owner},{"actor",s.actor},
                    {"phase",s.phase},{"defender",s.defender},{"count",s.count},{"index",s.index},
                    {"decision",s.decision},{"grab_map",s.phase==2?json(s.grab_map):json(nullptr)},
                    {"inputs",s.inputs},{"result",s.result},{"valid",s.valid}};
            }
            case Kind::ContactProducer: {
                const auto& p=step.production;
                auto returns=json::array();
                for(unsigned i=0;i<p.caller.count;++i) returns.push_back(p.caller.returns[i]);
                return {{"kind","contact_producer"},{"family",p.family},{"result",p.result},
                    {"caller_returns",std::move(returns)},
                    {"binding",p.bound?json{p.context,p.owner,p.actor,p.attacker,p.slot}:json(nullptr)},
                    {"attack",p.has_operands?json{{"action",p.action},{"hp",p.authored_hp},{"stamina",p.authored_stamina},
                        {"bank_scale",p.bank_scale},{"recoverable_scale",p.recoverable_scale},
                        {"modifiers",p.has_modifiers?json{p.allies,p.reduced}:json(nullptr)}}:json(nullptr)},
                    {"output",p.has_output?json(p.output):json(nullptr)}};
            }
            case Kind::FlagWrite: {
                const auto& f=step.flag;
                return {{"kind","flag_write"},{"fighter",f.fighter},{"owner",f.owner},{"actor",f.actor},
                    {"team",f.team},{"bit",f.bit},{"before",f.before},{"after",f.after},{"caller_return_rva",f.caller}};
            }
            case Kind::FighterMessageFlags: {
                const auto& m=step.message_flags;
                return {{"kind","fighter_message_flags"},{"fighter",m.fighter},{"owner",m.owner},{"actor",m.actor},
                    {"team",m.team},{"message",m.message},{"before",m.before},{"after",m.after},
                    {"setter_xor",m.setter_xor},{"nested",m.nested},
                    {"operands",m.has_operands?json(m.operands):json(nullptr)},
                    {"stamina",(m.message==21 || m.message==24)?json{{"before",m.stamina_before},{"after",m.stamina_after},
                        {"spend_field_after",m.spend_field},{"recovery_field_after",m.recovery_field}}:json(nullptr)}};
            }
            case Kind::InputFinalized: {
                const auto& i=step.input;
                return {{"kind","input_finalized"},{"controller",i.controller},{"actor",i.actor},
                    {"history_hash",i.history_hash},{"history_anchor",i.anchor?json(JStarsRollbackFighterUpdates::histories.at(i.anchor-1)):json(nullptr)},
                    {"commands",{{"route",i.route},{"current",i.current},{"previous",i.previous},
                                 {"pressed",i.pressed},{"released",i.released},{"axes",i.axes}}}};
            }
            case Kind::ClockCall:
            case Kind::HealthCall:
                return {{"kind",step.kind==Kind::ClockCall?"clock_call":"health_call"},
                        {"stream_step",step.stream_step}};
            case Kind::ArenaCall: {
                constexpr std::array names{"construct","retire","traverse","reset","rotate"};
                const auto& event=step.arena_event;
                const auto& bank=event.bank;
                return {{"kind",event.entering?"arena_enter":"arena_leave"},{"object",step.object},
                    {"operation",names.at(size_t(event.operation))},
                    {"bank",bank.arena?json{{"arena",bank.arena},{"start",bank.start},{"cursor",bank.cursor},
                        {"bytes",bank.bytes},{"index",bank.index},{"rotations",bank.rotations}}:json(nullptr)}};
            }
            case Kind::DriverEnter:
                return {{"kind","driver_enter"},{"object",step.object}};
            case Kind::DriverLeave: {
                constexpr std::array names{"empty","busy","unreadable","changed","duplicate_actor","matched","worker_busy"};
                const auto queue=[](JStarsRollbackQueue::Sample sample) {
                    constexpr std::array states{"not_sampled","unavailable","unsupported","changed","observed"};
                    return json{{"status",states.at(size_t(sample.status))},{"slots",sample.slots},
                                {"queued",sample.queued},{"running",sample.running}};
                };
                return {{"kind","driver_leave"},{"object",step.object},
                    {"queue_before",queue(step.sort_read.queue_before)},{"queue_during",queue(step.sort_read.queue_during)},
                    {"lifecycle_rejections",step.lifecycle_rejections},
                    {"lifecycle_episode_losses",step.lifecycle_episode_losses},
                    {"sort_read",{{"status",names.at(size_t(step.sort_read.status))},
                        {"fighters",step.sort_read.fighters},{"checksum",step.sort_read.checksum},
                        {"read_ns",step.sort_read.read_ns},{"busy_at_driver_return",step.sort_read.busy_at_driver_return},
                        {"worker_busy_at_driver_return",step.sort_read.worker_busy_at_driver_return}}}};
            }
            case Kind::Lifecycle: {
                constexpr std::array kinds{"owner_published","fighter_published","fighter_retiring","owner_retiring"};
                const auto& event=step.lifecycle;
                return {{"kind",kinds.at(size_t(event.kind))},{"actor",event.actor},
                    {"registry",event.registry},{"owner",event.owner},{"fighter",event.fighter},
                    {"owner_episode",event.owner_episode},{"fighter_episode",event.fighter_episode},
                    {"caller_return_rva",event.caller_return_rva}};
            }
            case Kind::FighterState: {
                const auto& state=step.fighter;
                const auto& action=state.action;
                const auto& input=state.commands;
                return {{"kind","fighter_state"},{"fighter",state.fighter},{"owner",state.owner},
                    {"registry",state.registry},{"actor",state.actor},{"team",state.team},
                    {"character",state.character},{"transform",state.transform},{"health",state.health},
                    {"stamina",state.stamina},{"rng",state.rng},{"position",state.position},
                    {"controller",input.controller?input.controller+0x200:0},
                    {"commands",input.controller?json{{"route",input.route},{"current",input.current},
                        {"previous",input.previous},{"pressed",input.pressed},{"released",input.released},{"axes",input.axes}}:json(nullptr)},
                    {"action",action.context?json{{"model",action.model},{"context",action.context},
                        {"view",action.view},{"record",action.record},{"action_id",action.action_id},
                        {"selector_mode",action.selector_mode},{"clock_words",action.clock_words},
                        {"runner_slot",action.runner_slot},{"runner_flags",action.runner_flags},
                        {"pending",action.pending}}:json(nullptr)}};
            }
            case Kind::ParticleBegin:
            case Kind::ParticleComplete: {
                constexpr std::array shapes{"missing_job","empty","invalid","ranges"};
                const auto& job=step.particle;
                const auto& footprint=job.footprint;
                const auto range=[](auto span){return std::array{span.begin,span.end};};
                return {{"kind",step.kind==Kind::ParticleBegin?"particle_begin":"particle_complete"},
                    {"descriptor",job.descriptor},{"job",job.job},{"manager",job.manager},
                    {"serial",job.serial},{"slot",job.descriptor_index==UINT32_MAX?json(nullptr):json(job.descriptor_index)},
                    {"shape",shapes.at(size_t(footprint.shape))},{"slots",footprint.slots},{"starts",footprint.starts},
                    {"inputs",range(footprint.inputs)},
                    {"writable",std::array{range(footprint.writable[0]),range(footprint.writable[1])}}};
            }
            case Kind::UiBegin:
            case Kind::UiComplete: {
                const auto& job=step.ui;
                return {{"kind",step.kind==Kind::UiBegin?"ui_begin":"ui_complete"},
                    {"descriptor",job.descriptor},{"job",job.job},{"manager",job.manager},
                    {"serial",job.serial},{"slot",job.descriptor_index==UINT32_MAX?json(nullptr):json(job.descriptor_index)},
                    {"item",job.item},{"callback_rva",job.callback_rva}};
            }
            case Kind::SortBegin:
            case Kind::SortComplete: {
                const auto& job=step.sort;
                auto row=EncodeSortPayload(job.payload);
                row.update({{"kind",step.kind==Kind::SortBegin?"sort_begin":"sort_complete"},
                    {"descriptor",job.descriptor},{"job",job.job},{"manager",job.manager},{"serial",job.serial},
                    {"slot",job.descriptor_index==UINT32_MAX?json(nullptr):json(job.descriptor_index)},
                    {"range",job.range}});
                return row;
            }
            case Kind::SortSubmitBegin:
            case Kind::SortSubmitReturn: {
                const auto& submission=step.sort_submission;
                auto row=EncodeSortPayload(submission.payload);
                row.update({{"kind",step.kind==Kind::SortSubmitBegin?"sort_submit_begin":"sort_submit_return"},
                    {"job",submission.job},{"token",submission.token},{"caller_return_rva",submission.caller_rva}});
                return row;
            }
            case Kind::RejectedSample: break;
        }
        throw std::logic_error("unexpected rollback battle scope observation");
    }
};
using Recorder=JStarsRollbackStepCapture::Recorder<Format,327680,true>;
static_assert(SortWorkerSampleBudget%2==0 && SortSubmissionSampleBudget%2==0 &&
              SortWorkerSampleBudget+SortSubmissionSampleBudget+ArenaCallBudget+ArenaLifetimeBudget<Recorder::Capacity);
inline auto& armed=sort_capture.armed;
inline uintptr_t image_base{};
inline bool needs_driver_hook{};

inline void RecordClock(const JStarsRollbackClockHooks::Step& step) noexcept {
    const auto index=JStarsRollbackClockTrace::Recorder::RecordIndexed(step);
    Recorder::Record({.kind=Kind::ClockCall,.stream_step=index});
}
inline void RecordHealth(const JStarsRollbackHealthHooks::Step& step) noexcept {
    const auto index=JStarsRollbackHealthTrace::Recorder::RecordIndexed(step);
    Recorder::Record({.kind=Kind::HealthCall,.stream_step=index});
}

namespace Detail {
using Health::Fetch;
inline constexpr uintptr_t TransformVtableRva=0x7b1840;
inline constexpr size_t PositionOffset=0x90;
inline constexpr size_t ModelSlot=3;
inline constexpr uintptr_t ModelVtableRva=0x7b1340;
inline constexpr uintptr_t ActionContextVtableRva=0x7aef10;
inline constexpr uintptr_t AnimationRunnerVtableRva=0x7aeea0;
inline constexpr size_t ActionRunnerOffset=0x7c0;
inline constexpr size_t ActionContextOffset=ActionRunnerOffset+0xd0;
inline constexpr uint32_t DriverRva=0x912e0;
inline JStarsTraining::EntryHook driver_hook;

struct ActionContextFields {
    uintptr_t vtable{};
    uint32_t actor{},mode{};
    uint64_t timer_vtable{};
    std::array<uint32_t,2> clock_words{};
    std::array<uint64_t,2> state{};
    uintptr_t view{};
    std::array<uint64_t,2> selection{};
    uintptr_t pending{},record{};
};
static_assert(offsetof(ActionContextFields,clock_words)==0x18 &&
              offsetof(ActionContextFields,view)==0x30 &&
              offsetof(ActionContextFields,pending)==0x48 &&
              offsetof(ActionContextFields,record)==0x50);

inline bool ReadTransform(uintptr_t base,uintptr_t components,FighterState& state) noexcept {
    uintptr_t vtable{};
    return Fetch(components,0,state.transform) &&
        Fetch(state.transform,0,vtable) && vtable==base+TransformVtableRva &&
        Fetch(state.transform,PositionOffset,state.position);
}

inline ActionState ReadAction(uintptr_t base,const Health::Binding& binding) noexcept {
    // Only the ordinary model's animation runner is covered. Asset addresses
    // are opaque identities and are never dereferenced here.
    ActionState action{};
    ActionContextFields context{};
    uintptr_t vtable{},owner{};
    if(!Fetch(binding.components,sizeof(uintptr_t)*ModelSlot,action.model) ||
       !Fetch(action.model,0,vtable) || vtable!=base+ModelVtableRva ||
       !Fetch(action.model,0x10,owner) || owner!=binding.owner ||
       !Fetch(action.model,ActionRunnerOffset,vtable) || vtable!=base+AnimationRunnerVtableRva ||
       !Fetch(action.model,ActionContextOffset,action.context) ||
       !Fetch(action.context,0,context) || context.vtable!=base+ActionContextVtableRva ||
       context.actor!=binding.actor)return {};
    if(!Fetch(action.model,0x594,action.action_id) ||
       !Fetch(action.model,ActionRunnerOffset+8,action.runner_flags) ||
       !Fetch(action.model,ActionRunnerOffset+0xe0,action.runner_slot))return {};
    action.selector_mode=context.mode;
    action.clock_words=context.clock_words;
    action.view=context.view;
    action.record=context.record;
    action.pending=context.pending!=0;
    return action;
}

inline CommandState ReadCommands(uintptr_t base,const Health::Binding& binding) noexcept {
    // Native controller component slot 1, with its embedded command history.
    // Device indices are local and never become simulated network inputs.
    uintptr_t controller{};
    std::array<uint8_t,0x4f8> memory;
    if (!Fetch(binding.components,sizeof(uintptr_t),controller) || !Fetch(controller,0,memory)) return {};
    const auto get=[&]<class T>(size_t offset,T& value){std::memcpy(&value,memory.data()+offset,sizeof(T));};
    uintptr_t outer{},inner{},owner{};
    uint32_t actor{},route{},inner_route{};
    get(0,outer); get(0x200,inner); get(0x10,owner); get(0x20c,actor); get(0x2c,route); get(0x214,inner_route);
    if (outer!=base+0x7b1e20 || inner!=base+0x7b2fb0 || owner!=binding.owner ||
        actor!=binding.actor || route!=inner_route || route<1 || route>4) return {};
    CommandState command{controller,route};
    get(0x21c,command.current); get(0x220,command.previous); get(0x224,command.pressed);
    get(0x228,command.released); get(0x4e8,command.axes);
    return command;
}

inline bool ReadState(uintptr_t base,uintptr_t fighter,uintptr_t record,FighterState& state) noexcept {
    const auto valid=[](auto failure){return failure==JStarsRollbackHealthHooks::Failure::None;};
    using JStarsRollbackFighterLifecycleHooks::Detail::RegisteredFighter;
    Health::Sample before{},after{};
    if(!valid(Health::Capture(base,fighter,before)) || before.binding.roster_record!=record)return false;
    const auto& binding=before.binding;
    const auto action=ReadAction(base,binding);
    const auto commands=ReadCommands(base,binding);
    FighterState next{};
    bool linked{};
    if(!RegisteredFighter(binding.entity_registry,fighter,linked) || !linked ||
       !Fetch(fighter,0xb8,next.stamina) || !Fetch(fighter,0x2a8,next.rng) ||
       !ReadTransform(base,binding.components,next) || !valid(Health::Capture(base,fighter,after)) ||
       after.binding!=binding || after.health!=before.health)return false;
    FighterState repeat{};
    if(!ReadTransform(base,binding.components,repeat) || repeat.transform!=next.transform ||
       repeat.position!=next.position || !Fetch(fighter,0xb8,repeat.stamina) || repeat.stamina!=next.stamina ||
       !Fetch(fighter,0x2a8,repeat.rng) || repeat.rng!=next.rng ||
       !RegisteredFighter(binding.entity_registry,fighter,linked) || !linked)return false;
    if(action.context && ReadAction(base,binding)==action)next.action=action;
    if(commands.controller && ReadCommands(base,binding)==commands)next.commands=commands;
    next.fighter=fighter;
    next.owner=binding.owner;
    next.registry=binding.entity_registry;
    next.actor=binding.actor;
    next.team=binding.team;
    next.character=binding.character;
    next.health=before.health;
    state=next;
    return true;
}

inline ReadStatus CompareFighter(const FighterState& state) noexcept {
    Health::FighterIdentity identity{};
    uintptr_t components{}, fighter{}, transform{};
    uint32_t flags{};
    std::array<uint32_t,6> meters{}; // Current, recoverable and max HP, then three stamina words.
    std::array<uint32_t,4> rng{}, position{};
    if (!Fetch(state.fighter,0,identity) || !Fetch(state.owner,0x18,components) ||
        !Fetch(components,Health::FighterSlot*sizeof(uintptr_t),fighter) ||
        !Fetch(components,0,transform) || !Fetch(transform,PositionOffset,position) ||
        !Fetch(state.fighter,0x80,flags) || !Fetch(state.fighter,0xac,meters) ||
        !Fetch(state.fighter,0x2a8,rng)) return ReadStatus::Unreadable;
    if (identity.self!=state.fighter || identity.owner!=state.owner || identity.team!=state.team ||
        identity.character!=state.character || fighter!=state.fighter || transform!=state.transform || flags!=state.health.front() ||
        !std::equal(meters.begin(),meters.begin()+3,state.health.begin()+1) ||
        !std::equal(meters.begin()+3,meters.end(),state.stamina.begin()) ||
        rng!=state.rng || position!=state.position) return ReadStatus::Changed;
    return ReadStatus::Matched;
}

inline constexpr size_t RosterSlots=6;
inline BoundaryRead CheckBoundaryRead(std::span<FighterState> selected) noexcept {
    if (selected.empty()) return {};
    if (selected.size()>RosterSlots) std::terminate(); // Internal roster iteration is bounded to six.
    const auto count=static_cast<uint8_t>(selected.size());
    std::sort(selected.begin(),selected.end(),[](const auto& a,const auto& b){return a.actor<b.actor;});
    for (size_t i=1;i<selected.size();++i)
        if (selected[i-1].actor==selected[i].actor) return {ReadStatus::DuplicateActor,count};
    uint64_t read_ns{};
    JStarsRollbackQueue::Sample queue{};
    {
        JStarsRollback::ActivityGate::TryRead scope(JStarsRollback::sort_access);
        if (!scope) return {ReadStatus::Busy,count};
        JStarsRollback::ActivityGate::TryRead workers(JStarsRollback::worker_access);
        if (!workers) return {ReadStatus::WorkerBusy,count};
        const auto start=std::chrono::steady_clock::now();
        auto status=ReadStatus::Matched;
        for (const auto& state:selected) {
            status=CompareFighter(state);
            if (status!=ReadStatus::Matched) break;
        }
        read_ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
        if (status!=ReadStatus::Matched) return {status,count,0,read_ns};
        queue=JStarsRollbackQueue::Observe(image_base);
    }
    // This diagnostic checksum covers fixed gameplay words in actor order.
    // It is independent of native addresses, arena layout and roster traversal order.
    std::array<uint8_t,RosterSlots*18*sizeof(uint32_t)> bytes{};
    size_t used{};
    const auto append=[&](const auto& words) {
        for (uint32_t word:words)
            for (int shift=24;shift>=0;shift-=8) bytes[used++]=uint8_t(word>>shift);
    };
    for (const auto& state:selected) {
        append(std::array{state.actor,state.team,state.character});
        append(state.health); append(state.stamina); append(state.rng); append(state.position);
    }
    return {.status=ReadStatus::Matched,.fighters=count,.checksum=JStarsRollback::Checksum(std::span(bytes).first(used)),
            .read_ns=read_ns,.queue_during=queue};
}

inline BoundaryRead SampleFighters(uintptr_t base) noexcept {
    Health::Binding scene{};
    if(!base || !Health::ResolveScene(base,scene))return {};
    std::array<FighterState,RosterSlots> samples{};
    size_t count{};
    // The native team table has at most six roster records. Each sample still
    // has to resolve back through the current scene, registry and team slots.
    for(size_t slot=0;slot<samples.size();++slot){
        uintptr_t record{},owner{},components{},fighter{};
        uint32_t capacity{};
        if(!Fetch(scene.teams,0x20+sizeof(uintptr_t)*slot,record) || !Fetch(record,8,owner) ||
           !Fetch(owner,0x20,capacity) || (capacity>>1)<=Health::FighterSlot ||
           !Fetch(owner,0x18,components) || !Fetch(components,sizeof(uintptr_t)*Health::FighterSlot,fighter) ||
           !fighter)continue;
        auto& result=samples[count];
        if(ReadState(base,fighter,record,result)){
            Recorder::Record({.kind=Kind::FighterState,.fighter=result});
            ++count;
        }
        else Recorder::Record({.kind=Kind::RejectedSample});
    }
    return CheckBoundaryRead(std::span(samples).first(count));
}
}

inline void Phase(uint32_t rva,void* object,bool entering) noexcept {
    // Sample before roster lookup. Instrumentation can otherwise consume the
    // entire interval in which a native render call overlaps the driver return.
    const bool busy_at_return=rva==Detail::DriverRva && !entering && JStarsRollback::sort_access.Occupied();
    const bool worker_busy=rva==Detail::DriverRva && !entering && JStarsRollback::worker_access.Occupied();
    const auto queue=rva==Detail::DriverRva && !entering?
        JStarsRollbackQueue::Observe(image_base):JStarsRollbackQueue::Sample{};
    JStarsRollbackWorkerCopyTrace::Phase(rva,object,entering);
    if(rva!=Detail::DriverRva)return;
    const auto address=reinterpret_cast<uintptr_t>(object);
    if(entering){
        Recorder::Record({.kind=Kind::DriverEnter,.object=address});
        armed.store(true,std::memory_order_release);
    }else{
        auto read=Detail::SampleFighters(image_base);
        read.busy_at_driver_return=busy_at_return;
        read.worker_busy_at_driver_return=worker_busy;
        read.queue_before=queue;
        Recorder::Record({.kind=Kind::DriverLeave,.object=address,
            .lifecycle_rejections=JStarsRollbackFighterLifecycleHooks::binding_rejections.load(std::memory_order_relaxed),
            .lifecycle_episode_losses=JStarsRollbackFighterLifecycleHooks::episode_tracking_losses.load(std::memory_order_relaxed),
            .sort_read=read});
    }
}

inline void ObserveLifecycle(const Lifecycle& lifecycle) noexcept {
    Recorder::Record({.kind=Kind::Lifecycle,.lifecycle=lifecycle});
}

inline void ObserveParticle(const Particle& particle,bool entering) noexcept {
    if(armed.load(std::memory_order_acquire))
        Recorder::Record({.kind=entering?Kind::ParticleBegin:Kind::ParticleComplete,.particle=particle});
}

inline void ObserveUi(const Ui& ui,bool entering) noexcept {
    if(armed.load(std::memory_order_acquire))
        Recorder::Record({.kind=entering?Kind::UiBegin:Kind::UiComplete,.ui=ui});
}

inline void ObserveSort(const Sort& sort,bool entering) noexcept {
    // Spend the pair on entry. This prevents normal sort quota exhaustion from
    // consuming space for state rows or dropping half of an admitted interval.
    if(SortTrace::TrackCall(sort_worker_budget,SortWorkerSampleBudget,sort_worker_stack,
                           sort.descriptor,sort.serial,entering,&sort_capture))
        Recorder::Record({.kind=entering?Kind::SortBegin:Kind::SortComplete,.sort=sort});
}

inline void ObserveSortSubmission(const SortSubmission& sort,bool entering) noexcept {
    if(SortTrace::TrackCall(sort_submission_budget,SortSubmissionSampleBudget,sort_submission_stack,
                           sort.job,sort.caller_rva,entering,&sort_capture))
        Recorder::Record({.kind=entering?Kind::SortSubmitBegin:Kind::SortSubmitReturn,.sort_submission=sort});
}

inline void ObserveArena(ArenaOp operation,uintptr_t owner,bool entering) noexcept {
    const bool lifetime=operation==ArenaOp::Construct || operation==ArenaOp::Retire;
    if (!SortTrace::TrackCall(lifetime?arena_lifetime_budget:arena_call_budget,
            lifetime?ArenaLifetimeBudget:ArenaCallBudget,arena_stack,owner,uint32_t(operation),
            entering,lifetime?nullptr:&sort_capture)) return;
    const auto bank=lifetime?JStarsRollbackArena::Bank{}:JStarsRollbackArena::ReadBank(image_base,owner);
    Recorder::Record({.kind=Kind::ArenaCall,.object=owner,.arena_event={operation,entering,bank}});
}

inline void __attribute__((sysv_abi)) ObserveDriver(void* object) {
    using Driver=void (__attribute__((sysv_abi)) *)(void*);
    struct Leave {
        void* object;
        ~Leave(){Phase(Detail::DriverRva,object,false);}
    };
    Phase(Detail::DriverRva,object,true);
    const Leave leave{object};
    JStarsGuest::Cast<Driver>(Detail::driver_hook.Original())(object);
}

inline void PrepareFighterUpdates(uintptr_t base,size_t size) {
    namespace updates=JStarsRollbackFighterUpdates;
    updates::on_flag=[](const updates::FlagWrite& flag) noexcept { Recorder::Record({.kind=Kind::FlagWrite,.flag=flag}); };
    updates::on_input=[](const updates::FinalInput& input) noexcept { Recorder::Record({.kind=Kind::InputFinalized,.input=input}); };
    updates::on_message=[](const updates::MessageFlags& message) noexcept {
        Recorder::Record({.kind=Kind::FighterMessageFlags,.message_flags=message});
    };
    updates::armed=&armed;
    updates::Prepare(base,size);
}

inline void Prepare(uintptr_t base,size_t size) {
    if(JStarsRollbackFighterLifecycleHooks::observe!=&ObserveLifecycle)return;
    JStarsMods::Require(size>=JStarsRollbackQueue::ManagerGlobal+sizeof(uintptr_t),"scheduler global outside image");
    image_base=base;
    JStarsRollbackArena::Prepare(base,size);
    JStarsRollbackContacts::Prepare(base,size);
    JStarsRollbackContacts::on_production=[](const JStarsRollbackContacts::Production& p) noexcept {
        if (armed.load(std::memory_order_acquire))
            Recorder::Record({.kind=Kind::ContactProducer,.production=p});
    };
    JStarsRollbackContacts::PrepareProducers(base,size);
    JStarsRollbackArbitration::publish=[](const JStarsRollbackArbitration::Slot& s) noexcept {
        if (armed.load(std::memory_order_acquire))
            Recorder::Record({.kind=Kind::ContactArbitration,.arbitration=s});
    };
    JStarsRollbackArbitration::Prepare(base,size);
    PrepareFighterUpdates(base,size);
    if(!needs_driver_hook)return;
    auto patch=Detail::driver_hook.Prepare(base,size,Detail::DriverRva,
        JStarsMods::Hex("554889e54157415653504989ffe89e240400"),
        JStarsGuest::Address(&ObserveDriver));
    patch.owner="diagnostic:battle-scope-driver";
    JStarsMods::plan.patches.push_back(std::move(patch));
}
}
