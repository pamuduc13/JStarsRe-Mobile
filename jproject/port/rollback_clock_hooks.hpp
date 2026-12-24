// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "rollback_match_clock_state.hpp"
#include "training_hooks.hpp"

namespace JStarsRollbackClockHooks {

enum class Failure : uint8_t {
    None,
    WrongClock,
    InactiveClock,
    UnreadableBinding,
    NotCurrentComponent,
    ChangedBinding,
    ChangedFlags,
};

struct Step {
    JStarsRollback::MatchClockDomain::Payload before{}, after{};
    uint32_t flags{};
    Failure failure{Failure::None};
};

inline void (*observe)(const Step&) noexcept{};

namespace Detail {

inline constexpr size_t ClockTickRva = 0xb1100;
inline constexpr size_t ClockVtableRva = 0x7b99f0;
inline constexpr size_t MatchManagerRva = 0x7e6f40;
inline constexpr size_t MatchResultRva = 0x7e5d88;
inline constexpr uint32_t ClockGateBits = JStarsRollback::MatchSceneGateDomain::Mask;
inline JStarsTraining::EntryHook tick_hook;
inline uintptr_t game_base{};

// The clock callback is synchronous with its caller. Checked copies also
// handle a changing or unavailable binding without dereferencing it directly.
// They do not prove allocator generations or inter-thread quiescence.
inline bool FetchBytes(uintptr_t address, size_t offset, void* destination, size_t bytes) noexcept {
    if (!address || offset > UINTPTR_MAX - address) return false;
    address += offset;
    if (!bytes || bytes > UINTPTR_MAX - address) return false;
    const auto end = address + bytes;
    for (auto cursor = address; cursor < end;) {
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(reinterpret_cast<const void*>(cursor), &region, sizeof(region)) ||
            region.State != MEM_COMMIT || (region.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
        const auto begin = reinterpret_cast<uintptr_t>(region.BaseAddress);
        if (begin > cursor || region.RegionSize > UINTPTR_MAX - begin ||
            begin + region.RegionSize <= cursor) return false;
        cursor = begin + region.RegionSize;
    }
    SIZE_T read{};
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
        destination, bytes, &read) && read == bytes;
}

template<class T>
bool Fetch(uintptr_t address, size_t offset, T& value) noexcept {
    return FetchBytes(address,offset,&value,sizeof(value));
}

struct Binding {
    uintptr_t manager{}, components{}, control{}, result{}, flags{}, notifications{};
    bool operator==(const Binding&) const = default;
};

struct Sample {
    Binding binding;
    JStarsRollback::MatchClockDomain::Payload clock;
    uint32_t flags{};
};

inline Failure Capture(uintptr_t base, uintptr_t owner, Sample& sample) noexcept {
    using Clock = JStarsRollback::MatchClockDomain;
    std::array<uint8_t, Clock::ClockExtent> clock{};
    if (!Fetch(owner, 0, clock)) return Failure::UnreadableBinding;
    uintptr_t vtable{};
    uint32_t component_id{}, active{};
    std::memcpy(&vtable, clock.data(), sizeof(vtable));
    std::memcpy(&component_id, clock.data() + 8, sizeof(component_id));
    std::memcpy(&active, clock.data() + 0x10, sizeof(active));
    if (vtable != base + ClockVtableRva || component_id != 15) return Failure::WrongClock;
    if (!active) return Failure::InactiveClock;

    auto& b = sample.binding;
    // Native d3ab0 looks up slot 15 of the same table selected by d3970.
    // A scene-specific table override takes priority over the primary scene.
    if (!Fetch(base, MatchManagerRva, b.manager) || !Fetch(b.manager, 8, b.components))
        return Failure::UnreadableBinding;
    if (!b.components) {
        uintptr_t primary{};
        if (!Fetch(b.manager, 0, primary) || !Fetch(primary, 0x88, b.components))
            return Failure::UnreadableBinding;
    }
    uintptr_t scene_clock{};
    if (!Fetch(b.components, 0x80, scene_clock)) return Failure::UnreadableBinding;
    if (scene_clock != owner) return Failure::NotCurrentComponent;

    std::array<uintptr_t, 2> links{};
    std::array<uint32_t, 2> result{};
    uint32_t notifications{};
    if (!Fetch(b.components, 8, b.control) || !Fetch(b.control, 0x18, links) ||
        !Fetch(links[0], 0, b.flags) || !Fetch(links[1], 0, b.notifications) ||
        !Fetch(base, MatchResultRva, b.result) || !Fetch(b.result, 0, result) ||
        !Fetch(b.flags, 0, sample.flags) || !Fetch(b.notifications, 0, notifications))
        return Failure::UnreadableBinding;
    sample.clock = Clock::Encode(clock, result[0], result[1], notifications);
    return Failure::None;
}

using Tick = void (__attribute__((sysv_abi)) *)(void*);
inline void __attribute__((sysv_abi)) ObserveTick(void* object) {
    const auto observer = observe;
    const auto original = JStarsGuest::Cast<Tick>(tick_hook.Original());
    if (!observer) {
        original(object);
        return;
    }

    Step step;
    Sample before;
    const auto owner = reinterpret_cast<uintptr_t>(object);
    step.failure = Capture(game_base, owner, before);
    original(object);
    if (step.failure == Failure::None) {
        Sample after;
        if (Capture(game_base, owner, after) != Failure::None || before.binding != after.binding)
            step.failure = Failure::ChangedBinding;
        else if ((before.flags ^ after.flags) & ClockGateBits)
            step.failure = Failure::ChangedFlags;
        else {
            step.before = before.clock;
            step.after = after.clock;
            step.flags = before.flags;
        }
    }
    observer(step);
}

} // namespace Detail

inline void Prepare(uintptr_t base, size_t size) {
    if (!observe) return;
    using namespace Detail;
    JStarsMods::Require(size >= MatchManagerRva + sizeof(uintptr_t), "native clock globals outside image");
    const auto prefix = JStarsMods::Hex("554889e54156534889fbe88157f6ff");
    auto patch = tick_hook.Prepare(base, size, ClockTickRva, prefix, uintptr_t(&ObserveTick));
    patch.owner = "diagnostic:native-clock-step";
    game_base = base;
    JStarsMods::plan.patches.push_back(std::move(patch));
}

} // namespace JStarsRollbackClockHooks
