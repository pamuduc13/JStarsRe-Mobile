// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_command_hooks.hpp"
#include "rollback_fighter_lifecycle_hooks.hpp"
#include "rollback_scheduler_lease.hpp"

namespace JStarsRollback::MatchOwnership {
namespace Life = JStarsRollbackFighterLifecycleHooks;
namespace Health = JStarsRollbackHealthHooks::Detail;
inline Life::RegistryActivity registry;
inline void* destroy_original{};
inline void* drain_original{};
inline uintptr_t image{};
struct Participant {
    FighterLifetimeWitnesses::Fighter lifetime{};
    Health::Binding binding{};
    uintptr_t controller{}, transform{};
    int source{}, cache_seat{};
    bool operator==(const Participant&) const = default;
};
struct Binding {
    SchedulerLifetime::Binding scheduler{};
    uint64_t revision{};
    uintptr_t driver{}, config{};
    std::array<Participant, 2> players{};
    bool operator==(const Binding&) const = default;
    NativeCommands::Sources Sources() const { return {players[0].source, players[1].source}; }
};
enum class State { Ready, Unavailable, Busy, Changed };
class RegistryView {
    const Binding& binding_;
    explicit RegistryView(const Binding& binding) : binding_(binding) {}
    template<class Operation> friend State WithParticipants(uintptr_t,unsigned,const SchedulerLifetime::Binding&,
                                                            const Binding*,Operation&&);
public:
    RegistryView(const RegistryView&)=delete;
    RegistryView& operator=(const RegistryView&)=delete;
    const Binding& Get() const {return binding_;}
};
// The caller already holds the queue lease on the owner thread. The nested
// registry lease never waits and covers the complete bounded callback.
template<class Operation>
State WithParticipants(uintptr_t driver, unsigned local_role, const SchedulerLifetime::Binding& scheduler,
                       const Binding* expected, Operation&& operation) {
    if (!driver || local_role > 1 || Life::registry_activity != &registry) return State::Unavailable;
    ActivityGate::TryRead lease(registry.gate);
    if (!lease) return State::Busy;
    const auto revision = registry.revision.load();
    if (Life::Detail::episodes_lost || revision == UINT64_MAX) return State::Unavailable;
    if (expected && (expected->revision != revision || expected->driver != driver ||
                     expected->scheduler != scheduler)) return State::Changed;
    Binding result{scheduler, revision, driver};
    int mode{}, local_roster{};
    if (!Health::Fetch(image, 0x7e4fe8, result.config) || !Health::Fetch(result.config, 4, mode) ||
        mode != 2 || !Health::Fetch(result.config, 0x48158, local_roster) ||
        local_roster < 0 || local_roster >= 4) return State::Unavailable;
    for (const auto& episode : Life::Detail::episodes) {
        if (!episode.fighter) continue;
        const auto& fighter = *episode.fighter;
        if (!Life::Detail::witnesses.Live(fighter)) return State::Changed;
        Health::Sample sample;
        if (Health::Capture(image, fighter.address, sample) != JStarsRollbackHealthHooks::Failure::None)
            return State::Unavailable;
        const auto& b = sample.binding;
        if (b.entity_registry != episode.registry || b.owner != fighter.owner.address ||
            b.actor != fighter.owner.actor) return State::Changed;
        uintptr_t controller{}, transform{}, outer{}, inner{}, owner{}, self{};
        int route{}, inner_route{}, actor{}, source{}, cache_seat{}, tape_slot{};
        std::array<uintptr_t,2> components{};
        if (!Health::Fetch(b.components, 0, components)) return State::Unavailable;
        transform=components[0];controller=components[1];
        std::array<uintptr_t,5> transform_identity{};
        if (!Health::Fetch(transform, 0, transform_identity) ||
            transform_identity[0]!=image+0x7b1840 || transform_identity[2]!=b.owner ||
            transform_identity[4]!=transform || (transform&15) ||
            !Health::Fetch(controller, 0, outer) || !Health::Fetch(controller, 0x2c, route) || route!=2 ||
            outer != image + 0x7b1e20 || !Health::Fetch(controller, 0x200, inner) || inner != image + 0x7b2fb0 ||
            !Health::Fetch(controller, 0x10, owner) || owner != b.owner ||
            !Health::Fetch(controller, 0x20, self) || self != controller ||
            !Health::Fetch(controller, 0x20c, actor) || unsigned(actor) != b.actor ||
            !Health::Fetch(controller, 0x214, inner_route) || inner_route != route ||
            !Health::Fetch(controller, 0x218, tape_slot) || tape_slot >= 0 ||
            !Health::Fetch(controller, 0x210, source) || source < 0 || source > 3 ||
            !Health::Fetch(result.config, 0xd0 + 0x94 * unsigned(source), cache_seat) ||
            cache_seat < 0 || cache_seat > 3) return State::Unavailable;
        auto& player = result.players[b.roster_slot == unsigned(local_roster) ? local_role : 1 - local_role];
        if (player.controller) return State::Unavailable;
        player = {fighter, b, controller, transform, source, cache_seat};
    }
    const auto& a = result.players[0];
    const auto& b = result.players[1];
    if (!a.controller || !b.controller || a.source == b.source || a.cache_seat == b.cache_seat ||
        a.binding.clock != b.binding.clock || a.binding.scene != b.binding.scene ||
        a.binding.teams != b.binding.teams || a.binding.team == b.binding.team ||
        a.transform==b.transform || a.binding.roster_slot==b.binding.roster_slot) return State::Unavailable;
    std::array<uintptr_t,6> roster{};
    if (!Health::Fetch(a.binding.teams,0x20,roster)) return State::Unavailable;
    for (size_t slot=0;slot<roster.size();++slot) {
        const auto pinned=slot==a.binding.roster_slot?a.binding.roster_record:
            slot==b.binding.roster_slot?b.binding.roster_record:0;
        if (roster[slot]!=pinned) return State::Unavailable;
    }
    if (expected && result != *expected) return State::Changed;
    const RegistryView view(result);
    std::forward<Operation>(operation)(view);
    return State::Ready;
}
inline uintptr_t __attribute__((sysv_abi)) DestroyRegistry(void* manager) {
    Life::RegistryMutation mutation;
    using Destroy = uintptr_t (__attribute__((sysv_abi)) *)(void*);
    return JStarsGuest::Cast<Destroy>(destroy_original)(manager);
}
inline void __attribute__((sysv_abi)) DrainComponents(void* manager) {
    Life::RegistryMutation mutation;
    using Drain = void (__attribute__((sysv_abi)) *)(void*);
    JStarsGuest::Cast<Drain>(drain_original)(manager);
}
inline void PrepareRegistryWriters(uintptr_t base,size_t size,bool install_drain=true) {
    namespace Asm = JStarsRollbackWorkerHooks::Detail;
    JStarsMods::Require(!image && !Life::registry_activity,"private registry lifecycle already owned");
    std::pair<JStarsMods::Patch,Asm::Bridge> drain;
    if(install_drain)drain=Asm::PrepareSubmit(base,size,0x8a9d0,"554889e5415741564155415453504989ff",17,
        uintptr_t(&DrainComponents),"rollback:entity-registry-drain");
    auto before = JStarsMods::Hex("554889e54156534989fe488d05af8c7200");
    Asm::RequireCode(base, size, 0x8a800, before);
    std::vector<uint8_t> code(before.begin(), before.begin() + 10);
    code.insert(code.end(), {0x48, 0xb8});
    const uintptr_t vtable = base + 0x7b34c0;
    const auto begin = code.size();
    code.resize(begin + sizeof(vtable) + Asm::JumpSize);
    std::memcpy(code.data() + begin, &vtable, sizeof(vtable));
    Asm::WriteJump(code.data() + begin + sizeof(vtable), base + 0x8a800 + before.size());
    auto bridge = Asm::SealCode(code);
    std::vector<uint8_t> after(before.size(), 0x90);
    Asm::WriteJump(after.data(), uintptr_t(&DestroyRegistry));
    auto& plan=JStarsMods::plan.patches;
    plan.reserve(plan.size()+2);
    plan.push_back({"rollback:entity-registry-retire",0x8a800,std::move(before),std::move(after)});
    if(drain.second)plan.push_back(std::move(drain.first));
    image = base;
    destroy_original = bridge.release();
    drain_original=drain.second.release();
    Life::registry_activity = &registry;
}
inline void Prepare(uintptr_t base,size_t size,bool install_drain=true) {
    JStarsMods::Require(!Life::observe,"private registry observer already owned");
    PrepareRegistryWriters(base,size,install_drain);
    // The normal lifecycle hook labels and validates episodes before calling
    // the sink. The private backend needs the ledger only, without I/O.
    Life::observe = [](const Life::Observation&) noexcept {};
}
}
