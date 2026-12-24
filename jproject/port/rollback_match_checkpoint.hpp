// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_action_lifetime.hpp"
#include "rollback_action_transition_state.hpp"
#include "rollback_match_ownership.hpp"
#include "rollback_live_effect_pool.hpp"
#include "rollback_live_voice_selection.hpp"
#include "rollback_live_haptic_state.hpp"
#include "rollback_projectile_lifetime_rewind.hpp"
#include "rollback_particle_arena_frame.hpp"
#include "rollback_fighter_state.hpp"
#include "rollback_human_state.hpp"
#include "rollback_clock_hooks.hpp"
#include "rollback_transform_state.hpp"

namespace JStarsRollback {
// A match-local binding. Each operation reacquires both the native scheduler
// and the fighter-registry lease. The driver must independently provide a
// completed battle boundary and all remaining simulation domains.
class MatchCombatCheckpoint {
    using Binding = MatchOwnership::Binding;
    bool inside_{};
    Binding bound_;
    unsigned hz_;
    StateSchema schema_;
public:
    struct ModelActionBinding {
        uintptr_t model;
        ActionTransitionDomain::Binding animation, command;
        ActionContextEpisodes& contexts;
        std::function<bool()> assets_alive;
    };
    MatchCombatCheckpoint(const Identity& identity,uint64_t topology,const MatchOwnership::RegistryView& lease,
                          uintptr_t image,const std::array<ModelActionBinding,2>* action_bindings=nullptr,
                          std::vector<std::unique_ptr<StateDomain>> world={},
                          std::function<bool(StateRecords)> links={})
        : bound_(lease.Get()), hz_(identity.hz), schema_(identity,topology,[this]{return inside_;}),image_(image) {
        const auto& binding=bound_;
        auto bytes=[](uintptr_t address, size_t extent) { return std::span(reinterpret_cast<uint8_t*>(address),extent); };
        auto live=[this] {return inside_;};
        const auto time=binding.players[0].binding.clock;
        JStarsRollbackClockHooks::Detail::Sample clock;
        if(JStarsRollbackClockHooks::Detail::Capture(image,time,clock)!=JStarsRollbackClockHooks::Failure::None)
            throw std::invalid_argument("match checkpoint clock binding");
        clock_=clock.binding;
        const auto overlaps_flags=[&](uintptr_t address,size_t size){
            const auto a=clock_.flags;
            return a<=address ? address-a<4 : a-address<size;
        };
        if(overlaps_flags(time,MatchClockDomain::ClockExtent)||overlaps_flags(clock_.result,8)||
           overlaps_flags(clock_.notifications,4))
            throw std::invalid_argument("overlapping match scene gate and clock allocation");
        inside_=true;
        schema_.Add(std::make_unique<MatchClockDomain>(1,hz_,image,bytes(time,MatchClockDomain::ClockExtent),
            bytes(clock_.result,8),bytes(clock_.notifications,4),live));
        schema_.Add(std::make_unique<MatchSceneGateDomain>(2,bytes(clock_.flags,4),live));
        for(unsigned slot=0;slot<2;++slot) {
            const auto& player=binding.players[slot];
            const unsigned first=4+slot*4;
            auto resources=std::make_unique<FighterResourceDomain>(first,
                reinterpret_cast<void*>(player.lifetime.address),0x2c0,hz_,image,live,int(slot));
            auto random=std::make_unique<FighterRandomDomain>(first+1,*resources);
            auto commands=std::make_unique<HumanControllerDomain>(first+2,
                reinterpret_cast<void*>(player.controller),0x598,hz_,image,live,int(slot));
            auto transform=std::make_unique<FighterTransformDomain>(first+3,slot,image,player.binding.owner,
                bytes(player.transform,FighterTransformDomain::Extent),live);
            schema_.Add(std::move(resources));
            schema_.Add(std::move(random));
            schema_.Add(std::move(commands));
            schema_.Add(std::move(transform));
            if(action_bindings){
                const auto& action=action_bindings->at(slot);
                const auto model=action.model;
                if(!model||model>UINTPTR_MAX-0x8b0||uintptr_t(action.animation.runner.data())!=model+0x7c0||
                   uintptr_t(action.command.runner.data())!=model+0x6d0)
                    throw std::invalid_argument("match action model binding");
                const auto pin=[&](const auto& runner){
                    const auto episode=action.contexts.Find(uintptr_t(runner.runner.data()));
                    if(!episode||episode->context!=uintptr_t(runner.context.data())||
                       episode->engine!=uintptr_t(runner.engine.data()))
                        throw std::invalid_argument("match action context ownership");
                    return *episode;
                };
                const auto animation=pin(action.animation),command=pin(action.command);
                auto action_live=[this,image,assets=action.assets_alive,ledger=&action.contexts,animation,command,
                                  model,owner=player.binding.owner,components=player.binding.components]{
                    // The held registry protects the model publication. The
                    // action and resource leases protect its linked allocations.
                    if(!inside_||!assets||!assets()||!ledger->Live(animation)||!ledger->Live(command))return false;
                    uintptr_t current{},vtable{},native_owner{};
                    using JStarsRollbackClockHooks::Detail::Fetch;
                    return Fetch(components,3*sizeof(uintptr_t),current)&&current==model&&
                        Fetch(model,0,vtable)&&vtable==image+0x7b1340&&
                        Fetch(model,0x10,native_owner)&&native_owner==owner;
                };
                schema_.Add(std::make_unique<ActionTransitionDomain>(16+slot,player.binding.actor,image,
                    action.animation,action.command,std::move(action_live),int(slot)));
            }
        }
        for(auto& domain:world)schema_.Add(std::move(domain));
        if(links)schema_.CheckLinks(std::move(links));
        schema_.Seal();
        inside_=false;
    }
    MatchCombatCheckpoint(const MatchCombatCheckpoint&)=delete;
    MatchCombatCheckpoint& operator=(const MatchCombatCheckpoint&)=delete;
    const Binding& Bound()const{return bound_;}
    template<class Operation>
    bool InLease(const MatchOwnership::RegistryView& lease,Operation&& operation) {
        if(inside_ || lease.Get()!=bound_)return false;
        JStarsRollbackClockHooks::Detail::Sample time;
        if(JStarsRollbackClockHooks::Detail::Capture(image_,bound_.players[0].binding.clock,time)!=
           JStarsRollbackClockHooks::Failure::None || time.binding!=clock_)return false;
        struct End { bool& active; ~End(){active=false;} } end{inside_};
        inside_=true;
        return std::forward<Operation>(operation)();
    }
    using LocalFrame=Checkpoint;
    using ResolveProjectileCallbacks=std::function<std::optional<std::vector<ProjectileEffectEpisodes::RestoreBinding>>(StateRecords)>;
    std::optional<LocalFrame> SaveLocalInLease(Frame frame,JStarsRollbackParticle::Lifetime& lifetime,
                                               uintptr_t arena,std::optional<ProjectileEffectFrame> callbacks={},
                                               std::shared_ptr<const ProjectileRewindFrame> projectiles={},
                                               std::optional<LiveVoiceSelectionFrame> voices={},
                                               std::optional<LiveHapticRequestFrame> haptics={}) const {
        if(!inside_)return {};
        auto particles=JStarsRollbackParticle::ParticleArenaFrame::Capture(lifetime,arena);
        if(!particles)return {};
        return LocalFrame{SaveInLease(frame),
            std::make_shared<LocalState>(std::move(*particles),std::move(callbacks),std::move(projectiles),
                                         std::move(voices),std::move(haptics))};
    }
    bool LoadLocalInLease(const LocalFrame& snapshot,JStarsRollbackParticle::Lifetime& lifetime,Frame& frame,
                          const ResolveProjectileCallbacks& resolve_callbacks={}) {
        const auto* local=dynamic_cast<const LocalState*>(snapshot.local.get());
        if(!inside_||!local||(local->callbacks&&!resolve_callbacks))return false;
        const auto restore_world=[&]{
            return local->particles.RestoreTogether(lifetime,[&]{
                if(local->projectiles)
                    return schema_.RestoreWith(snapshot.canonical,frame,[&](StateRecords records,auto apply){
                        return local->projectiles->Restore(image_,records,apply);
                    });
                if(!local->callbacks)return LoadInLease(snapshot.canonical,frame);
                return schema_.RestoreWith(snapshot.canonical,frame,[&](StateRecords records,auto apply){
                    const auto callbacks=resolve_callbacks(records);
                    return callbacks&&local->callbacks->Restore(image_,*callbacks,apply);
                });
            });
        };
        const auto restore_voices=[&]{
            return local->voices?local->voices->RestoreTogether(restore_world):restore_world();
        };
        return local->haptics?local->haptics->RestoreTogether(restore_voices):restore_voices();
    }
    Bytes SaveInLease(Frame frame) const {return schema_.Capture(frame);}
    bool LoadInLease(std::span<const uint8_t> data,Frame& frame) {return schema_.Restore(data,frame);}
private:
    struct LocalState final : LocalSnapshot {
        JStarsRollbackParticle::ParticleArenaFrame particles;
        std::optional<ProjectileEffectFrame> callbacks;
        std::shared_ptr<const ProjectileRewindFrame> projectiles;
        std::optional<LiveVoiceSelectionFrame> voices;
        std::optional<LiveHapticRequestFrame> haptics;
        LocalState(JStarsRollbackParticle::ParticleArenaFrame frame,std::optional<ProjectileEffectFrame> effects,
                   std::shared_ptr<const ProjectileRewindFrame> projectile_frame,std::optional<LiveVoiceSelectionFrame> voice_frame,
                   std::optional<LiveHapticRequestFrame> haptic_frame)
            :particles(std::move(frame)),callbacks(std::move(effects)),projectiles(std::move(projectile_frame)),
             voices(std::move(voice_frame)),haptics(std::move(haptic_frame)){}
        size_t StorageBytes()const noexcept override{
            return sizeof(*this)+particles.StorageBytes()-sizeof(particles)+
                   (callbacks?callbacks->StorageBytes()-sizeof(ProjectileEffectFrame):0)+
                   (projectiles?projectiles->StorageBytes():0);
        }
    };
    JStarsRollbackClockHooks::Detail::Binding clock_{};
    uintptr_t image_{};
};
}
