// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_battle_command_cache.hpp"
#include "rollback_frame_commands.hpp"
#include "rollback_hosted_room.hpp"
#include "rollback_live_action_banks.hpp"
#include "rollback_live_action_motion.hpp"
#include "rollback_live_contacts.hpp"
#include "rollback_live_effect_pool.hpp"
#include "rollback_live_grab_registry.hpp"
#include "rollback_live_particle_arena.hpp"
#include "rollback_live_projectiles.hpp"
#include "rollback_live_projectile_flight.hpp"
#include "rollback_live_scheduler.hpp"
#include "rollback_live_stage.hpp"
#include "rollback_match_checkpoint.hpp"
#include "rollback_native_battle_scene.hpp"
#include "rollback_native_frame_executor.hpp"
#include "rollback_ruleset_projectile_writers.hpp"
#include "destroyed_stage.hpp"
#include "training_runtime.hpp"
#include <cstdio>
#include <cstdlib>

namespace JStarsRollback::LiveFrameCapture {
// The private runtime can exercise native leases in a hosted duel without
// installing a speculative input source. Assembly detours are opt-in because
// this path is still validating the ownership of a real battle frame.
inline const bool live_requested=[] {
    const char* value=std::getenv("JSTARS_ROLLBACK_LIVE");
    return value&&value[0]=='1'&&value[1]=='\0';
}();
inline const bool requested=live_requested||[] {
    const char* value=std::getenv("JSTARS_ROLLBACK_FRAME_CAPTURE");
    return value&&value[0]=='1'&&value[1]=='\0';
}();
inline uintptr_t image{};
inline std::atomic<uint64_t> battle_epoch{};
inline thread_local NativeCommands::FrameCommands commands;
using CommandEpoch=NativeCommands::FrameCommands::Epoch;
using Completed=NativeCommands::FrameCommands::Completed;
inline thread_local std::optional<Completed> latest;
inline ActionBankCache action_storage;
inline thread_local MatchActionBanks actions(action_storage,WorldWriters::action_episodes);
inline thread_local CommandEpoch action_epoch{};
inline CommandEpoch Epoch() noexcept{return {JStarsOnline::lobby_room_epoch.load(),battle_epoch.load()};}
inline void ObserveRead(int source,const void* address,NativeCommands::Word word) noexcept {
    commands.Read(source,uintptr_t(address),word);
}
inline void Accept(uint32_t tick,const void* battle) noexcept {
    if(!image||!battle)return;
    if(JStarsOnline::duel_room_confirmed.load()&&JStarsNetworkInput::enabled.load())
        commands.Accept(Epoch(),uintptr_t(battle),tick);
}
inline void Reset(uint64_t generation) noexcept {battle_epoch.store(generation);}

struct DomainBinding {
    std::vector<std::unique_ptr<StateDomain>> world;
    std::optional<NativeBattleScenes> scenes;
    std::optional<NativeSceneDispatch::Context> dispatch;
    std::optional<MatchActionBanks::Models> models;
    std::vector<ProjectileFrameClaim> projectile_claims;
    std::optional<ProjectileEffectFrame> projectile_callbacks;
    std::shared_ptr<const ProjectileRewindFrame> projectile_frame;
    std::optional<LiveVoiceSelectionFrame> voices;
    std::optional<LiveHapticRequestFrame> haptics;
    std::optional<JStarsRollbackParticle::ArenaObservation> particles;
    uintptr_t arena{};
    unsigned motion_bound{};
    uint32_t projectile_rows{};
    bool stage_bound{},projectiles_bound{},contacts_bound{};

    bool Ready()const{return scenes&&models&&!world.empty();}
    const char* MissingWorldBinding()const noexcept{
        if(!scenes)return "battle scenes";
        if(!models)return "fighter actions";
        if(world.empty())return "effect arena or grab registry";
        if(!dispatch)return "battle dispatch context";
        if(!stage_bound)return "stage collision";
        if(motion_bound!=2)return "fighter motion";
        if(!projectiles_bound||!projectile_frame)return "projectile or effect rows";
        if(!contacts_bound)return "pending contacts";
        if(!particles)return "particle arena";
        if(!voices)return "fighter voice selection";
        if(!haptics)return "pending vibration";
        // An additional updating scene needs its own checkpoint binding.
        for(unsigned slot=1;slot<scenes->dispatch.size();++slot)
            if(slot!=scenes->commands_slot&&slot!=scenes->combat_slot&&
               scenes->dispatch[slot].address&&!scenes->dispatch[slot].suspended)return "additional battle scene";
        return nullptr;
    }
    auto Links() {
        return [claims=std::move(projectile_claims),projectiles=projectile_frame](StateRecords records){
            return projectiles?projectiles->ValidateLinks(records):ValidateProjectileFrameLinks(records,32,claims);
        };
    }
};

inline DomainBinding BindDomains(const Completed& frame,unsigned hz,const MatchOwnership::RegistryView& lease,bool live=false){
    DomainBinding result;
    const auto& bound=lease.Get();
    if(!frame.Matches(bound.Sources(),{bound.players[0].cache_seat,bound.players[1].cache_seat}))return result;
    result.scenes=NativeBattleScenes::Bind(image,frame.driver,frame.scene,frame.combat);
    if(!result.scenes)return result;
    result.dispatch=NativeSceneDispatch::Context::Resolve(image,*result.scenes);
    auto models=actions.Bind(lease,image);
    if(!models)return result;
    result.models.emplace(std::move(*models));
    auto effects=BindLiveEffectPool(32,image);
    if(!effects)return result;
    const std::array slots{bound.players[0].binding.roster_slot,bound.players[1].binding.roster_slot};
    auto grabs=LiveGrabs::Bind(34,image,slots);
    if(!grabs)return result;
    const auto effect_state=effects->Capture();
    const auto owned=[epoch=frame.epoch] {return world_access.HeldExclusivelyByCaller()&&Epoch()==epoch;};
    const std::array seats{unsigned(bound.players[0].cache_seat),unsigned(bound.players[1].cache_seat)};
    result.world.push_back(std::make_unique<NativeBattleInput::CommandCacheDomain>(31,
        std::span(reinterpret_cast<uint8_t*>(frame.scene),NativeBattleInput::CacheExtent),seats,owned));
    result.world.push_back(std::move(effects));
    result.world.push_back(std::make_unique<NativeCombatFrame>(33,image,*result.scenes,owned));
    result.world.push_back(std::move(grabs));
    std::unique_ptr<StageActorPoseDomain> stage_poses;
    if(auto stage=LiveStage::Bind(35,image,&stage_poses,38,&result.world)){
        result.world.push_back(std::move(stage));
        if(stage_poses)result.world.push_back(std::move(stage_poses));
        result.stage_bound=true;
    }
    for(unsigned role=0;role<bound.players.size();++role){
        const auto& actor=bound.players[role].binding;
        if(auto motion=LiveActionMotion::Bind(36+role,image,hz,actor.components,actor.owner,actor.actor,role)){
            result.world.push_back(std::move(motion));
            ++result.motion_bound;
        }
    }
    const std::array actors{bound.players[0].binding.actor,bound.players[1].binding.actor};
    if(auto projectiles=BindLiveProjectilePools(64,image,actors)){
        result.projectiles_bound=true;
        result.projectile_rows=uint32_t(projectiles->active.size());
        for(auto& domain:projectiles->domains)
            result.world.push_back(std::move(domain));
        constexpr uint32_t FlightLimit=15;
        const std::array targets{int(actors[0]),int(actors[1])};
        if(live){
            if(auto contacts=LiveContacts::Bind(128,image,lease,projectiles->resident)){
                for(auto& domain:*contacts)result.world.push_back(std::move(domain));
                result.contacts_bound=true;
            }
            if(auto resident=BindProjectileRewind(39,image,*projectiles,targets,effect_state)){
                result.projectile_frame=std::move(resident->local);
                result.world.push_back(std::move(resident->domain));
            }
        }else if(result.projectile_rows<=FlightLimit){
            for(const auto& body:projectiles->active){
                const auto resident=[episode=body.pool]{return WorldWriters::projectile_episodes.Live(episode);};
                auto bound_flight=BindLiveProjectileFlight(129+body.slot,image,body.slot,body.address,targets,resident);
                if(!bound_flight)continue;
                result.projectile_claims.push_back({body.domain_id,bound_flight->Id(),body.slot,bound_flight->EffectIndex()});
                result.world.push_back(std::make_unique<LiveProjectileFlight>(std::move(*bound_flight)));
            }
        }
    }
    if(JStarsRollbackParticle::Fetch(image,0x8214a8,result.arena))
        result.particles=JStarsRollbackParticle::ObserveArena(WorldWriters::particle_episodes,result.arena);
    if(live){
        result.voices=LiveVoiceSelectionFrame::Capture(image,lease);
        result.haptics=LiveHapticRequestFrame::Capture(image,lease);
    }else result.projectile_callbacks=ProjectileEffectFrame::Capture(image);
    return result;
}

inline void ResetActions(CommandEpoch epoch){
    if(action_epoch==epoch)return;
    actions.Reset();
    action_epoch=epoch;
}

class LiveCheckpointBinding {
    using LocalFrame=MatchCombatCheckpoint::LocalFrame;
    using SavedFrame=std::shared_ptr<const LocalFrame>;
    const Completed completed_;
    const Identity identity_;
    const unsigned local_role_;
    const MatchOwnership::Binding participants_;
    const NativeBattleScenes scenes_;
    const NativeSceneDispatch::Context dispatch_;
    NativeBattleInput::CommandCacheDomain cache_;
    NativeFrameExecutor<SavedFrame> executor_;

    LiveCheckpointBinding(const Completed& frame,const Identity& identity,unsigned local_role,
                          const MatchOwnership::RegistryView& lease, const DomainBinding& domains)
        :completed_(frame),identity_(identity),local_role_(local_role),participants_(lease.Get()),
         scenes_(*domains.scenes),dispatch_(*domains.dispatch),
         cache_(31,std::span(reinterpret_cast<uint8_t*>(frame.scene),NativeBattleInput::CacheExtent),
            {unsigned(participants_.players[0].cache_seat),unsigned(participants_.players[1].cache_seat)},
            [epoch=frame.epoch]{return world_access.HeldExclusivelyByCaller()&&Epoch()==epoch;}){}

    static RestoreResult LeaseResult(SchedulerLifetime::Result scheduler,MatchOwnership::State roster,bool ok){
        if(scheduler==SchedulerLifetime::Result::Busy||scheduler==SchedulerLifetime::Result::Pending||
           roster==MatchOwnership::State::Busy)return RestoreResult::Waiting;
        if(scheduler!=SchedulerLifetime::Result::Ready||roster!=MatchOwnership::State::Ready||!ok)
            return RestoreResult::Failed;
        return RestoreResult::Restored;
    }

    struct Access {
        MatchCombatCheckpoint& checkpoint;
        DomainBinding& domains;
        std::optional<LocalFrame> Save(Frame frame){
            return checkpoint.SaveLocalInLease(frame,WorldWriters::particle_episodes,domains.arena,{},domains.projectile_frame,
                                                std::move(domains.voices),std::move(domains.haptics));
        }
        bool Restore(const LocalFrame& snapshot,Frame& restored){
            return checkpoint.LoadLocalInLease(snapshot,WorldWriters::particle_episodes,restored);
        }
    };

    template<class Operation>
    RestoreResult WithBattleLease(Operation&& operation){
        if(!Current(completed_.driver))return RestoreResult::Failed;
        MatchOwnership::State roster=MatchOwnership::State::Unavailable;
        bool ok=false;
        const auto scheduler=JStarsRollbackScheduler::WithIdleQueue(&participants_.scheduler,[&](const auto& queue){
            if(!Current(completed_.driver))return;
            roster=MatchOwnership::WithParticipants(completed_.driver,local_role_,queue,&participants_,[&](const auto& lease){
                ok=std::forward<Operation>(operation)(lease);
            });
        });
        return LeaseResult(scheduler,roster,ok);
    }

    template<class Operation>
    RestoreResult WithCheckpoint(Operation&& operation){
        return WithBattleLease([&](const auto& lease){
            auto domains=BindDomains(completed_,identity_.hz,lease,true);
            if(const auto* reason=domains.MissingWorldBinding()){
                std::fprintf(stderr,"JRE_LIVE_ROLLBACK_BINDING unavailable=%s\n",reason);
                return false;
            }
            if(domains.scenes!=scenes_||domains.dispatch!=dispatch_)return false;
            MatchCombatCheckpoint checkpoint(identity_,1,lease,image,&*domains.models,std::move(domains.world),domains.Links());
            return checkpoint.InLease(lease,[&]{
                Access access{checkpoint,domains};
                return std::forward<Operation>(operation)(access);
            });
        });
    }

public:
    static RestoreResult Bind(const Completed& frame,const Identity& identity,unsigned local_role,
                              std::unique_ptr<LiveCheckpointBinding>& out){
        if(out||!image||frame.epoch!=Epoch()||!identity.Valid())return RestoreResult::Failed;
        MatchOwnership::State roster=MatchOwnership::State::Unavailable;
        const auto scheduler=JStarsRollbackScheduler::WithIdleQueue(nullptr,[&](const auto& queue){
            if(frame.epoch!=Epoch())return;
            ResetActions(frame.epoch);
            roster=MatchOwnership::WithParticipants(frame.driver,local_role,queue,nullptr,[&](const auto& lease){
                auto domains=BindDomains(frame,identity.hz,lease,true);
                if(const auto* reason=domains.MissingWorldBinding()){
                    std::fprintf(stderr,"JRE_LIVE_ROLLBACK_BINDING unavailable=%s\n",reason);
                    return;
                }
                out.reset(new LiveCheckpointBinding(frame,identity,local_role,lease,domains));
            });
        });
        return LeaseResult(scheduler,roster,bool(out));
    }
    bool Current(uintptr_t driver)const noexcept{
        return driver==completed_.driver&&Epoch()==completed_.epoch&&JStarsNetworkInput::enabled.load()&&
               JStarsOnline::duel_room_confirmed.load();
    }
    std::optional<Checkpoint> Capture(Frame frame){
        std::optional<Checkpoint> result;
        const auto status=WithCheckpoint([&](Access& access){result=access.Save(frame);return result.has_value();});
        if(status==RestoreResult::Failed)throw std::runtime_error("live battle checkpoint unavailable");
        return result;
    }
    RestoreResult Restore(const Checkpoint& snapshot,Frame& restored){
        return WithCheckpoint([&](Access& access){return access.Restore(snapshot,restored);});
    }
    StepResult Step(Frame frame,const Inputs& inputs,bool replay,NativeSceneDispatch::NativeDriver driver,
                    const SavedFrame& saved){
        NativeSceneDispatch::ReplayStep step(identity_.hz,{completed_.epoch.battle,1},scenes_,dispatch_,replay);
        std::array<NativeBattleInput::CommandCacheDomain::Command,2> input{
            NativeBattleInput::CommandCacheDomain::Command::FromPad(inputs[0],false),
            NativeBattleInput::CommandCacheDomain::Command::FromPad(inputs[1],false)};
        Access* held{};
        auto with=[&](auto operation){
            return WithCheckpoint([&](Access& access){held=&access;return operation();});
        };
        const auto prepare=[&](auto operation){
            return WithBattleLease([&](const auto&){return operation();});
        };
        return SessionStep(executor_.AdvanceWithRecoveryLease(frame,step,driver,cache_,input,prepare,with,
            [&]{return std::optional(saved);},[&](const SavedFrame& snapshot){
                Frame restored{};
                return held->Restore(*snapshot,restored);
            }));
    }
    bool RecoveryPending()const noexcept{return executor_.RecoveryPending();}
    RestoreResult Settle(){
        Access* held{};
        auto with=[&](auto operation){
            return WithCheckpoint([&](Access& access){held=&access;return operation();});
        };
        return SessionRecovery(executor_.Recover(with,[&](const SavedFrame& snapshot){
            Frame restored{};
            return held->Restore(*snapshot,restored);
        }));
    }
};
inline void Capture(const Completed& frame) {
    // Bounded diagnostic cadence. This never waits on a worker or tries to
    // catch up work skipped during a previous busy return.
    if(frame.tick%30!=0)return;
    auto room=HostedBattleRoom::Current();
    if(!room||!room->Active())return;
    auto identity=room->ProfileIdentity();
    // This marker is local to the capture schema. The real transport uses a
    // fresh match nonce negotiated independently, even for a rematch.
    std::copy_n(identity.content.begin(),identity.session.size(),identity.session.begin());
    identity.session[0]|=1u;
    MatchOwnership::State match=MatchOwnership::State::Unavailable;
    std::optional<uint64_t> fingerprint;
    std::optional<DomainBinding> domains;
    bool local_particles_bound=false,projectile_callbacks_bound=false;
    unsigned callback_count{},flight_count{};
    const auto scheduler=JStarsRollbackScheduler::WithIdleQueue(nullptr,[&](const auto& binding){
        if(frame.epoch!=Epoch())return;
        ResetActions(frame.epoch);
        match=MatchOwnership::WithParticipants(frame.driver,room->LocalSlot(),binding,nullptr,[&](const auto& lease){
            auto& bound=domains.emplace(BindDomains(frame,identity.hz,lease));
            if(!bound.Ready())return;
            flight_count=unsigned(bound.projectile_claims.size());
            projectile_callbacks_bound=bound.projectile_callbacks.has_value();
            if(bound.projectile_callbacks)callback_count=unsigned(bound.projectile_callbacks->Count());
            MatchCombatCheckpoint checkpoint(identity,1,lease,image,&*bound.models,std::move(bound.world),bound.Links());
            checkpoint.InLease(lease,[&]{
                const auto tick=Frame(frame.tick)+1;
                if(bound.particles){
                    auto local=checkpoint.SaveLocalInLease(tick,WorldWriters::particle_episodes,bound.arena,
                                                           std::move(bound.projectile_callbacks));
                    if(local){
                        local_particles_bound=true;
                        fingerprint=Checksum(local->canonical);
                    }
                }
                if(!fingerprint)fingerprint=Checksum(checkpoint.SaveInLease(tick));
                return true;
            });
        });
    });
    if(frame.epoch!=Epoch())return;
    const DomainBinding unavailable;
    const auto& bound=domains?*domains:unavailable;
    std::fprintf(stderr,"JRE_ROLLBACK_FRAME_CAPTURE tick=%u scheduler=%u roster=%u combat=%016llx captured=%u dispatch=%u stage=%u motion=%u particles=%u particle_rows=%u particle_emitters=%u local_particle_checkpoint=%u projectile_pools=%u projectile_rows=%u projectile_flights=%u projectile_callbacks=%u projectile_callback_checkpoint=%u\n",
        frame.tick,unsigned(scheduler),unsigned(match),static_cast<unsigned long long>(fingerprint.value_or(0)),
        unsigned(fingerprint.has_value()),unsigned(bound.dispatch.has_value()),unsigned(bound.stage_bound),bound.motion_bound,unsigned(bound.particles.has_value()),
        bound.particles?bound.particles->active:0,bound.particles?bound.particles->emitters:0,unsigned(local_particles_bound),unsigned(bound.projectiles_bound),bound.projectile_rows,flight_count,
        callback_count,unsigned(projectile_callbacks_bound));
}

inline void Phase(uint32_t rva,void* driver,bool entering) noexcept {
    constexpr std::array phase_sites{0x37250u,0x375d0u,0x376e0u,0x377c0u};
    if(rva!=0x912e0){
        const auto site=std::find(phase_sites.begin(),phase_sites.end(),rva);
        if(site!=phase_sites.end()&&driver){
            uint32_t counter{};
            if(site==phase_sites.begin())
                std::memcpy(&counter,static_cast<const uint8_t*>(driver)+NativeBattleScenes::FrameCounter,4);
            commands.Phase(unsigned(site-phase_sites.begin()+1),uintptr_t(driver),entering,counter);
        }
        return;
    }
    const auto epoch=Epoch();
    if(entering){commands.Enter(epoch,uintptr_t(driver));return;}
    const auto frame=commands.Leave(epoch,uintptr_t(driver));
    if(!frame||!JStarsOnline::duel_room_confirmed.load()||!JStarsNetworkInput::enabled.load())return;
    if(live_requested)latest=frame;
    try{if(!live_requested)Capture(*frame);}
    catch(const std::exception& error){
        std::fprintf(stderr,"JRE_ROLLBACK_FRAME_CAPTURE tick=%u unavailable=%s\n",frame->tick,error.what());
    }catch(...){
        std::fprintf(stderr,"JRE_ROLLBACK_FRAME_CAPTURE tick=%u unavailable\n",frame->tick);
    }
}

inline void Configure(uintptr_t base,size_t size) {
    if(!requested||!JStarsOnlineCompat::enabled||!JStarsGameplay::native_battle||JStarsLatency::enabled.load())return;
    JStarsMods::Require(!JStarsTraining::Live::observe_native_phase&&!NativeCommands::on_read&&
        !JStarsMotionProbe::observe_battle_destroy,"live frame capture shares an occupied title hook");
    JStarsRollbackScheduler::Prepare(base,size);
    MatchOwnership::Prepare(base,size,false);
    using Destroy=JStarsMotionProbe::NativeBattleDestroy;
    JStarsMotionProbe::observe_battle_destroy=[](void* manager,Destroy destroy){
        MatchOwnership::Life::RegistryMutation mutation;
        destroy(manager);
    };
    JStarsTraining::Live::observe_native_phase=&Phase;
    NativeCommands::on_read=&ObserveRead;
    image=base;
}
inline void PrepareWorldWriters(uintptr_t base,size_t size){
    if(image!=base)return;
    JStarsMods::Require(!JStarsMotionProbe::around_action_resource_load&&!JStarsMotionProbe::pin_action_resource,
        "live frame capture shares an occupied action resource hook");
    using Load=JStarsMotionProbe::NativeActionResourceLoad;
    JStarsMotionProbe::around_action_resource_load=[](void* runner,const void* data,Load load){
        ActivityGate::NativeCall writer(world_access);
        load(runner,data);
    };
    JStarsMotionProbe::pin_action_resource=[](const void* runner,const void* data) noexcept {
        return ResidentNativeAction(action_storage,image,runner,data);
    };
    WorldWriters::PrepareRulesetProjectiles(base,size);
    WorldWriters::PrepareProjectileFactory(base,size);
    WorldWriters::PrepareParticles(base,size);
    WorldWriters::PrepareEmitterQueues(base,size);
    WorldWriters::PrepareActionContexts(base,size);
    LiveActionMotion::Prepare(base,size);
    NativeBattlePresentation::Prepare(base,size);
    NativeSceneDispatch::Prepare(base,size);
    WorldWriters::PrepareStageCollision(base,size);
    LiveGrabs::Prepare(base,size);
    if(live_requested)LiveContacts::Prepare(base,size);
    JStarsMods::Require(!JStarsStageTrace::around_map_load&&!JStarsStageTrace::around_break_retire&&
        !JStarsDestroyedStage::around_world_bind,
        "live frame capture shares an occupied stage owner hook");
    JStarsStageTrace::around_map_load=&LiveStage::Load;
    JStarsStageTrace::around_break_retire=&LiveStage::RetireBreakActor;
    if(!JStarsStageTrace::map_load.Size()){
        JStarsStageTrace::base=base;
        auto patch=JStarsStageTrace::map_load.Prepare(base,size,0x295110,
            JStarsMods::Hex("554889e54157415641554154534881ec281c0000"),uintptr_t(&JStarsStageTrace::MapLoad));
        patch.owner="rollback:stage-map-lifetime";
        JStarsMods::plan.patches.push_back(std::move(patch));
    }
    if(!JStarsStageTrace::break_retire.Size()){
        auto patch=JStarsStageTrace::break_retire.Prepare(base,size,0x2160e0,
            JStarsMods::Hex("554889e553504889fb83bb4001000000"),uintptr_t(&JStarsStageTrace::BreakRetire));
        patch.owner="rollback:stage-break-actor-lifetime";
        JStarsMods::plan.patches.push_back(std::move(patch));
    }
    const bool stage_variant=JStarsDestroyedStage::bind_hook.Size()!=0;
    if(stage_variant)JStarsDestroyedStage::around_world_bind=&LiveStage::Publish;
    LiveStage::Prepare(base,size,stage_variant);
}
}
