// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "rollback_health_hooks.hpp"

namespace JStarsRollbackHealthTimedHooks {
namespace Detail {
inline constexpr size_t EntryRva = 0x5c430;
inline constexpr size_t StoreRva = 0x5c4a8;
inline constexpr size_t EndRva = 0x5c4ed;
inline constexpr size_t RecoveryDeltaOffset = 0x110;
inline constexpr auto EntryPrefix = "554889e54156534889fb488b03be04000000";
inline constexpr auto TimedPath =
    "898bac0000005b415e5dc34c8db3f00000004c89f7e82e692900"
    "4c89f7e87669290085c074e08b83ac00000031c9038310010000"
    "78ca8b8bb000000039c10f4ec189c1ebbb";

inline JStarsTraining::EntryHook timer_hook;
inline uintptr_t module_base{};

using PeriodicHealth = void (__attribute__((sysv_abi)) *)(void*);

inline void TrackTimedRecovery(void* fighter,PeriodicHealth original) {
    using namespace JStarsRollbackHealthHooks;
    using JStarsRollbackHealthHooks::Detail::Capture;
    using JStarsRollbackHealthHooks::Detail::Fetch;
    using JStarsRollbackHealthHooks::Detail::Sample;

    const auto observer = observe;
    if (!observer) return original(fighter);

    const auto address = reinterpret_cast<uintptr_t>(fighter);
    int32_t delta{};
    Sample before{}, after{};
    if (!Fetch(address, RecoveryDeltaOffset, delta) || delta <= 0 ||
        Capture(module_base, address, before) != Failure::None ||
        before.health[1] >= before.health[2]) return original(fighter);

    original(fighter);
    uint32_t current_hp{};
    if (!Fetch(address, 0xac, current_hp) || current_hp <= before.health[1]) return;

    Step step{};
    step.source = Source::Recovery;
    int32_t after_delta{};
    const auto uncapped_hp = uint64_t(before.health[1]) + uint32_t(delta);
    if (Capture(module_base, address, after) != Failure::None || before.binding != after.binding)
        step.failure = Failure::BindingChanged;
    else if (!Fetch(address, RecoveryDeltaOffset, after_delta) || after_delta != delta ||
             before.health[0] != after.health[0] || before.health[2] != after.health[2] ||
             before.health[3] != after.health[3] || before.health[2] > before.health[3] ||
             uncapped_hp > INT32_MAX || current_hp != after.health[1] ||
             after.health[1] != std::min<uint64_t>(uncapped_hp, before.health[2]))
        step.failure = Failure::HealthContract;
    else {
        step.actor = before.binding.actor;
        step.team = before.binding.team;
        step.before = before.health;
        step.after = after.health;
        step.recovery_delta = delta;
    }
    Report(observer,address,step);
}

inline void __attribute__((sysv_abi)) ObserveTimedRecovery(void* fighter) {
    TrackTimedRecovery(fighter,JStarsGuest::Cast<PeriodicHealth>(timer_hook.Original()));
}
} // namespace Detail

inline void Prepare(uintptr_t base, size_t size) {
    if (!JStarsRollbackHealthHooks::observe) return;
    using namespace Detail;
    using JStarsRollbackHealthHooks::Detail::Fetch;
    using JStarsMods::Require;
    Require(base && size >= JStarsRollbackHealthHooks::Detail::MatchManagerRva + sizeof(uintptr_t) &&
            size <= UINTPTR_MAX - base, "invalid native timed health image");
    for (const auto& patch : JStarsMods::plan.patches) {
        const bool overlap = patch.rva < EndRva &&
            (patch.rva >= EntryRva || patch.before.size() > EntryRva - patch.rva);
        Require(!overlap, "native timed health routine already has a patch");
    }
    const auto expected = JStarsMods::Hex(TimedPath);
    std::array<unsigned char, EndRva - StoreRva> actual{};
    Require(Fetch(base, StoreRva, actual) &&
            std::equal(actual.begin(), actual.end(), expected.begin(), expected.end()),
            "native timed health path mismatch");
    auto patch = timer_hook.Prepare(base, size, EntryRva, JStarsMods::Hex(EntryPrefix),
                                    JStarsGuest::Address(&ObserveTimedRecovery));
    patch.owner = "diagnostic:native-fighter-timed-recovery";
    module_base = base;
    JStarsMods::plan.patches.push_back(std::move(patch));
}
} // namespace JStarsRollbackHealthTimedHooks
