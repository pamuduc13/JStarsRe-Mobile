// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_effort_action.hpp"

namespace JStarsEffortStrike {
using JStarsMotionProbe::Field;
inline constexpr size_t RecordSize = 0x9c, BundleSize = 10 * RecordSize;
struct Replacement {
    const void* source{};
    std::array<unsigned char, RecordSize> bytes{};
};
// Native windows retain the record pointer until their action is retired.
// Immutable storage must therefore outlive an individual parry or fighter slot.
inline thread_local std::deque<Replacement> replacements;

inline const unsigned char* Bundle(const void* bank, int index) {
    if (!bank || index < 0 || Field<uint32_t>(bank, 0) > 24576 ||
        static_cast<unsigned>(index) >= Field<uint32_t>(bank, 0) / 10) return nullptr;
    return static_cast<const unsigned char*>(bank) + 16 + index * BundleSize;
}
inline const unsigned char* SquareRecord(const void* bank, int index) {
    const auto* bundle = Bundle(bank, index);
    if (bundle) for (size_t offset = 0; offset < BundleSize; offset += RecordSize)
        if (Field<int16_t>(bundle + offset, 0) != 0 && Field<int8_t>(bundle + offset, 4) != 0)
            return bundle + offset;
    return nullptr;
}

inline std::array<unsigned char, RecordSize> OrdinaryRecord(const void* strike, const void* square,
                                                           bool stationary_naruto = false) {
    std::array<unsigned char, RecordSize> result;
    std::memcpy(result.data(), square, result.size());
    // 654E0/65780 consume the donor delay/lifetime; 64DA0/65890 consume
    // shape, bones and local dimensions through +23. Everything after that
    // is normal Square damage/defense/reaction data, without a captured victim.
    std::memcpy(result.data(), strike, 0x24);
    if (stationary_naruto && Field<int8_t>(strike, 5) == 1 &&
        Field<int16_t>(strike, 6) == 2 && Field<int16_t>(strike, 8) == 2) {
        // His throw box is authored behind the teleported actor. With the
        // teleport removed, keep that native box's dimensions/timing in front.
        const float forward = std::abs(Field<float>(strike, 0x14));
        std::memcpy(result.data() + 0x14, &forward, sizeof(forward));
    }
    return result;
}

inline const void* AttackRecord(void* component, const void* record) {
    using Entity = int (__attribute__((sysv_abi)) *)(const void*);
    using Bank = const void* (__attribute__((sysv_abi)) *)(int);
    const auto base = JStarsMotionProbe::guest_base;
    const int id = JStarsGuest::Cast<Entity>(base + 0x8a3a0)(component);
    if (!JStarsEffortAction::OwnsRetaliation(id) ||
        !JStarsEffortAction::slots[id].graph->ordinary_strike) return record;
    const auto* square = SquareRecord(JStarsGuest::Cast<Bank>(base + 0x3f0e0)(id),
                                JStarsEffortAction::SquareAttack(id));
    if (!square) return record;
    const auto& slot = JStarsEffortAction::slots[id];
    const auto bytes = OrdinaryRecord(record, square, slot.stationary && slot.move.animation == 351);
    const auto found = std::find_if(replacements.begin(), replacements.end(), [&](const Replacement& r) {
        return r.source == record && r.bytes == bytes;
    });
    if (found != replacements.end()) return found->bytes.data();
    replacements.push_back({record, bytes});
    JStarsLatency::Record("effort_counter_strike_bound", id, Field<int16_t>(record, 2),
                          Field<int16_t>(record, 6));
    return replacements.back().bytes.data();
}

inline const void* OriginalRecord(const void* record) {
    const auto found = std::find_if(replacements.begin(), replacements.end(), [&](const Replacement& r) {
        return r.bytes.data() == record;
    });
    return found == replacements.end() ? record : found->source;
}
inline bool HasWindow(const void* component, const unsigned char* bundle) {
    const auto start = reinterpret_cast<uintptr_t>(bundle);
    auto* node = Field<const void*>(component, 0x30);
    for (unsigned count = 0; node && count < 128; ++count) {
        const auto* window = Field<const void*>(node, 0x10);
        const auto address = reinterpret_cast<uintptr_t>(window ?
            OriginalRecord(Field<const void*>(window, 0x48)) : nullptr);
        if (address >= start && address - start < BundleSize && (address - start) % RecordSize == 0)
            return true;
        node = Field<const void*>(node, 8);
    }
    return false;
}

struct Phase {
    const void* fighter{};
    const void* record{};
    const void* resource{};
    float elapsed{};
    bool checked{};
};
inline thread_local std::array<Phase, JStarsMotionProbe::battle_entity_slots> phases;

inline void HoldPosition(void* actor) {
    const int id = Field<int>(actor, 8);
    if (!JStarsEffortAction::OwnsRetaliation(id)) return;
    const auto& slot = JStarsEffortAction::slots[id];
    if (!slot.stationary || Field<int>(actor, 0xb4) != JStarsEffortAction::RuntimeAction(slot.move)) return;
    using Transform = void* (__attribute__((sysv_abi)) *)(int);
    using Set = void (__attribute__((sysv_abi)) *)(void*, const float*);
    const auto base = JStarsMotionProbe::guest_base;
    auto* transform = JStarsGuest::Cast<Transform>(base + 0x3b710)(id);
    if (!transform) return;
    JStarsGuest::Cast<Set>(base + 0x52a6f0)(transform, slot.origin.data());
    if (slot.hold_facing)
        JStarsGuest::Cast<Set>(base + 0x625e0)(transform, slot.facing.data());
    const std::array<float, 4> stopped{};
    std::memcpy(static_cast<unsigned char*>(actor) + 0xa90, stopped.data(), sizeof(stopped));
}

inline void AfterPhase(void* runner, const void* context) {
    using Bank = const void* (__attribute__((sysv_abi)) *)(int);
    using Start = void (__attribute__((sysv_abi)) *)(void*, int);
    const int id = Field<int>(context, 8);
    if (static_cast<unsigned>(id) >= phases.size()) return;
    JStarsEffortAction::RetireHandler(id);
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    const auto* resource = Field<const void*>(context, 0x30);
    const auto* metadata = resource ? Field<const void*>(resource, 0x50) : nullptr;
    const auto* record = Field<const void*>(context, 0x50);
    const bool owned = JStarsEffortAction::OwnsRetaliation(id);
    const bool koro = fighter && metadata && record && Field<int>(fighter, 0x3c) == 32 &&
        Field<int>(metadata, 0) == 131 && Field<int16_t>(record, 0) == 313;
    if ((!owned && !koro) || !fighter || Field<int>(fighter, 0xac) <= 0 || !record) {
        phases[id] = {}; return;
    }
    auto& phase = phases[id];
    using Elapsed = float (__attribute__((sysv_abi)) *)(const void*);
    const float elapsed = JStarsGuest::Cast<Elapsed>(JStarsMotionProbe::guest_base + 0x2f2c50)(
        static_cast<const unsigned char*>(context) + 0x10);
    if (phase.fighter != fighter || phase.record != record || phase.resource != resource ||
        elapsed < phase.elapsed) phase = {fighter, record, resource};
    phase.elapsed = elapsed;
    if (phase.checked) return;
    phase.checked = true;
    const auto* refs = Field<const void*>(context, 0x58);
    const int bundle_index = refs ? Field<int16_t>(refs, 0) : -1;
    if (bundle_index < 0 || (koro && bundle_index != 25)) return;
    const auto* bank = JStarsGuest::Cast<Bank>(JStarsMotionProbe::guest_base + 0x3f0e0)(id);
    const auto* bundle = Bundle(bank, bundle_index);
    auto* attack = const_cast<void*>(JStarsMotionProbe::LandingComponent(id, 11, 0x7b1aa0));
    if (!bundle || !attack || HasWindow(attack, bundle)) return;
    // Borrowed grab/counter handlers can omit the normal attack-entry event.
    // Restore the graph's existing record through the native allocator ONCE,
    // never synthesize a contact, damage, a victim, or a new repeat hitbox.
    JStarsGuest::Cast<Start>(JStarsMotionProbe::guest_base + 0x654e0)(attack, bundle_index);
    // A recovered entry is relative to the current phase, not a fresh startup
    // at the recovery tick. Keep contact at the donor's authored phase time.
    if (std::isfinite(elapsed) && elapsed > 0.f) {
        using SetTime = void (__attribute__((sysv_abi)) *)(void*, float);
        auto* node = Field<void*>(attack, 0x30);
        for (unsigned count = 0; node && count < 128; ++count) {
            auto* window = Field<void*>(node, 0x10);
            const auto* hit = window ? Field<const void*>(window, 0x48) : nullptr;
            const auto address = reinterpret_cast<uintptr_t>(OriginalRecord(hit));
            const auto first = reinterpret_cast<uintptr_t>(bundle);
            if (address >= first && address - first < BundleSize && (address - first) % RecordSize == 0)
                JStarsGuest::Cast<SetTime>(JStarsMotionProbe::guest_base + 0x2f2dd0)(
                    window, std::max(0.f, Field<int16_t>(hit, 2) / 30.f - elapsed));
            node = Field<void*>(node, 8);
        }
    }
    JStarsLatency::Record(koro ? "koro_grab_window_restored" : "effort_counter_window_restored",
                          id, Field<int16_t>(record, 0), bundle_index);
}

struct GrabCatch {
    const void* fighter{};
    const void* pose{};
    const void* resource{};
    float elapsed{}, active_at{};
    bool active{};
};
inline thread_local std::array<GrabCatch, JStarsMotionProbe::battle_entity_slots> catches;

inline bool DeferKoroGrabMiss(void* runner, const void* edge) {
    if (!JStarsMotionProbe::fast_r2_animations || !runner || !edge) return false;
    const auto* context = Field<const void*>(runner, 0xd0);
    const auto base = JStarsMotionProbe::guest_base;
    if (!context || Field<uintptr_t>(context, 0) != base + 0x7aef10) return false;
    const int id = Field<int>(context, 8);
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    const auto* model = JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340);
    const auto* resource = Field<const void*>(context, 0x30);
    const auto* metadata = resource ? Field<const void*>(resource, 0x50) : nullptr;
    const auto* pose = Field<const void*>(context, 0x50);
    if (!fighter || Field<int>(fighter, 0x3c) != 32 || Field<int>(fighter, 0xac) <= 0 ||
        !model || static_cast<const unsigned char*>(model) + 0x7c0 != runner ||
        Field<int>(model, 0x594) != 131 || !metadata || Field<int>(metadata, 0) != 131 ||
        !pose || Field<int16_t>(pose, 0) != 313) return false;
    // Defer only the catch -> miss recovery edge. Successful capture, sidestep
    // entry, interruptions and every other grab branch retain native priority.
    const unsigned group = Field<uint8_t>(edge, 0);
    const auto* groups = Field<const unsigned char*>(resource, 0x10);
    const auto* records = Field<const unsigned char*>(resource, 0x60);
    if (Field<uint8_t>(edge, 1) || Field<uint16_t>(edge, 2) != 0xffff || !group ||
        !groups || !records || group >= Field<uint32_t>(resource, 0x18) / 2) return false;
    const auto* destination = groups + group * 8;
    const unsigned index = Field<uint16_t>(destination, 2);
    if (Field<uint16_t>(destination, 0) != 2 ||
        index >= Field<uint32_t>(resource, 0x68) / 2 ||
        Field<int16_t>(records + index * 60, 0) != 314) return false;
    using Bank = const void* (__attribute__((sysv_abi)) *)(int);
    const auto* bank = JStarsGuest::Cast<Bank>(base + 0x3f0e0)(id);
    const auto* bundle = Bundle(bank, 25);
    if (!bundle) return false;
    const auto* attack = JStarsMotionProbe::LandingComponent(id, 11, 0x7b1aa0);
    if (!attack) return false;
    bool found = false, active = true;
    const auto first = reinterpret_cast<uintptr_t>(bundle);
    const auto* node = Field<const void*>(attack, 0x30);
    for (unsigned count = 0; node && count < 128; ++count) {
        const auto* window = Field<const void*>(node, 0x10);
        const auto address = reinterpret_cast<uintptr_t>(window ?
            OriginalRecord(Field<const void*>(window, 0x48)) : nullptr);
        if (address >= first && address - first < BundleSize && (address - first) % RecordSize == 0) {
            found = true;
            active &= Field<int>(window, 0x44) != 0;
        }
        node = Field<const void*>(node, 8);
    }
    if (!found) return false;
    float delay = 0.f;
    for (unsigned i = 0; i < 10; ++i) {
        const auto* hit = bundle + i * RecordSize;
        if (Field<int16_t>(hit, 0) > 0 && Field<int8_t>(hit, 4) != 0)
            delay = std::max(delay, Field<int16_t>(hit, 2) / 30.f);
    }
    using Elapsed = float (__attribute__((sysv_abi)) *)(const void*);
    const float elapsed = JStarsGuest::Cast<Elapsed>(base + 0x2f2c50)(
        static_cast<const unsigned char*>(context) + 0x10);
    if (!std::isfinite(elapsed) || elapsed < 0.f || delay <= 0.f ||
        static_cast<unsigned>(id) >= catches.size()) return false;
    auto& state = catches[id];
    if (state.fighter != fighter || state.pose != pose || state.resource != resource ||
        elapsed < state.elapsed) state = {fighter, pose, resource};
    state.elapsed = elapsed;
    if (active && !state.active) { state.active = true; state.active_at = elapsed; }
    // The trace ends catch 313 at .766 seconds, just before the native
    // 23-frame window can activate. The action-entry sample can put the pose
    // clock ahead of the collision clock, so observe the actual window's
    // activation, then retain two live collision updates. Do not re-time or
    // re-create it. A bounded fallback still releases a malformed window.
    const bool wait = elapsed < delay + .25f &&
        (!state.active || elapsed - state.active_at <
            2.f / (JStarsRate::mode == 60 ? 60.f : 30.f));
    if (wait) JStarsLatency::Record("koro_grab_miss_deferred", id,
        std::bit_cast<uint32_t>(elapsed), std::bit_cast<uint32_t>(delay));
    return wait;
}

inline bool DeferKoroGrabBranch(const void* context, const void* edge) {
    const auto base = JStarsMotionProbe::guest_base;
    if (!context || !edge || Field<uintptr_t>(context, 0) != base + 0x7aef10) return false;
    const auto* resource = Field<const void*>(context, 0x30);
    const auto* metadata = resource ? Field<const void*>(resource, 0x50) : nullptr;
    if (!metadata || Field<int>(metadata, 0) != 131) return false;
    auto* model = const_cast<unsigned char*>(static_cast<const unsigned char*>(
        JStarsMotionProbe::LandingComponent(Field<int>(context, 8), 3, 0x7b1340)));
    return model && Field<const void*>(model, 0x890) == context &&
        DeferKoroGrabMiss(model + 0x7c0, edge);
}

inline bool Aim(int id, int target, bool behind) {
    using Transform = void* (__attribute__((sysv_abi)) *)(int);
    using Forward = void (__attribute__((sysv_abi)) *)(const void*, float*);
    using Set = void (__attribute__((sysv_abi)) *)(void*, const float*);
    const auto base = JStarsMotionProbe::guest_base;
    auto* own = JStarsGuest::Cast<Transform>(base + 0x3b710)(id);
    const auto* other = JStarsGuest::Cast<Transform>(base + 0x3b710)(target);
    alignas(16) JStarsMotionProbe::CloneTransform from{}, to{};
    if (!own || !other || !JStarsMotionProbe::ReadCloneTransform(id, from) ||
        !JStarsMotionProbe::ReadCloneTransform(target, to)) return false;
    alignas(16) std::array<float, 4> direction{};
    if (behind) {
        JStarsGuest::Cast<Forward>(base + 0x62360)(other, direction.data());
        const float length = std::hypot(direction[0], direction[2]);
        if (!(length > .01f) || !std::isfinite(length)) return false;
        direction[0] /= length; direction[1] = 0; direction[2] /= length; direction[3] = 0;
        // Target forward, not its right axis or the defender's prior heading.
        alignas(16) const std::array position{to[12] - direction[0] * 1.5f, to[13],
                                             to[14] - direction[2] * 1.5f, 1.f};
        JStarsGuest::Cast<Set>(base + 0x52a6f0)(own, position.data());
        // Native phase entry and body separation run after this dispatch.
        // Retain the resolved rear position through those later updates,
        // rather than letting the copied throw put Aizen beside the victim.
        if (static_cast<unsigned>(id) < JStarsEffortAction::slots.size()) {
            auto& slot = JStarsEffortAction::slots[id];
            if (slot.fighter == JStarsMotionProbe::FindFighterComponent(id) &&
                slot.move.action == 131 && slot.move.animation == 329) {
                slot.stationary = true;
                slot.origin = position;
                slot.hold_facing = true;
                slot.facing = direction;
            }
        }
    } else {
        direction = {to[12] - from[12], 0, to[14] - from[14], 0};
        const float length = std::hypot(direction[0], direction[2]);
        if (!(length > .01f) || !std::isfinite(length)) return false;
        direction[0] /= length; direction[2] /= length;
    }
    JStarsGuest::Cast<Set>(base + 0x625e0)(own, direction.data());
    JStarsLatency::Record(behind ? "effort_counter_rear_position" : "effort_counter_face_target",
                          id, target, 0);
    return true;
}
}
