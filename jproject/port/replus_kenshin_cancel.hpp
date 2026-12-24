// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include <mutex>
#include "replus_effort_counter.hpp"

namespace JStarsKenshinCancel {
using JStarsMotionProbe::Field;
inline uintptr_t base{};
inline JStarsTraining::EntryHook hit_events_hook;
inline void (*previous_motion)(void*){};
inline void (*observe_resolved_hit)(const void*){};

struct HitConfirm {
    const void* model{};
    bool connected{};
    void Observe(const void* current, int action, int clip) {
        // Kogarashi -> Tsumuji -> Arashi is one native action (88).
        // Only Tsumuji's impact/recovery may retain this confirmation.
        if (model != current || action != 88 || (clip != 305 && clip != 306))
            *this = {current, false};
    }
};
inline thread_local std::array<HitConfirm, JStarsMotionProbe::battle_entity_slots> confirms{};
struct OnlineConfirm {
    std::mutex mutex;
    HitConfirm value;
};
inline std::array<OnlineConfirm, JStarsMotionProbe::battle_entity_slots> online_confirms{};
template<class Function> inline auto WithConfirm(unsigned id, Function function) {
    if (JStarsGalleryReplayInput::SimulatedOnline()) {
        auto& slot = online_confirms[id];
        std::scoped_lock lock(slot.mutex);
        return function(slot.value);
    }
    return function(confirms[id]);
}
inline void ClearConfirm(unsigned id) {
    WithConfirm(id, [](HitConfirm& confirm) { confirm = {}; });
}
inline void ResetOnlineConfirmations() {
    // Registered at battle construction, before native jobs start. This also
    // covers rematches that reuse the same model and entity addresses.
    for (auto& slot : online_confirms) {
        std::scoped_lock lock(slot.mutex);
        slot.value = {};
    }
}

inline bool GroundNormal(int action, int clip) {
    // Heavy-5 is T,T,Square; further Squares enter Air Square (44).
    // Exclude the entire airborne action, including its windup/landing.
    return action >= 23 && action <= 42 && action != 39 && clip >= 82 && clip <= 141;
}
inline bool SecondCircle(int action, int clip) {
    return action == 88 && (clip == 305 || clip == 306);
}
inline bool HitstunContact(const void* hit) {
    const int reaction = Field<int>(hit, 0x10);
    return Field<int>(hit, 0x0c) == 0 && Field<int>(hit, 0x14) == 1 &&
        Field<int>(hit, 0x18) == 3 && Field<int>(hit, 0x64) > 0 &&
        Field<int>(hit, 0x7c) == 0 &&
        ((reaction >= 47 && reaction <= 59) || (reaction >= 61 && reaction <= 79) ||
         reaction == 130 || reaction == 132 || reaction == 133);
}
inline bool SecondCircleMetadata(const void* bank, const void* metadata) {
    if (!bank || !metadata) return false;
    // Native 0x654e0 resolves attack group 26 as ten 0x9c-byte records.
    // Clip 302 uses group 25; clip 305 uses group 26. Matching the actual
    // hitbox metadata prevents a lingering first hit from arming this cancel.
    const int count = Field<int>(bank, 0);
    if (count < 270 || count > 40960) return false;
    const auto first = reinterpret_cast<uintptr_t>(bank) + 16 + 26 * 0x618;
    const auto value = reinterpret_cast<uintptr_t>(metadata);
    return value >= first && value - first < 0x618 && (value - first) % 0x9c == 0;
}

inline void ConfirmHit(const void* hit) {
    if (!HitstunContact(hit) || Field<int>(hit, 0x84) != 88) return;
    const auto id = static_cast<unsigned>(Field<int>(hit, 0));
    if (id >= confirms.size()) return;
    using Lookup = int (__attribute__((sysv_abi)) *)(int);
    using Bank = const void* (__attribute__((sysv_abi)) *)(int);
    if (JStarsGuest::Cast<Lookup>(base + 0x3cd40)(id) != 22) return;
    const auto* model = JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340);
    if (!model) return;
    const int action = Field<int>(model, 0x594);
    const auto* context = Field<const void*>(model, 0x890);
    if (!context || Field<uintptr_t>(context, 0) != base + 0x7aef10 ||
        Field<int>(context, 8) != static_cast<int>(id)) return;
    const auto* record = Field<const void*>(context, 0x50);
    const int clip = record ? Field<int16_t>(record, 0) : -1;
    const bool connected = SecondCircle(action, clip) &&
        SecondCircleMetadata(JStarsGuest::Cast<Bank>(base + 0x3f0e0)(id),
                             Field<const void*>(hit, 0xa0));
    WithConfirm(id, [&](HitConfirm& confirm) {
        confirm.Observe(model, action, clip);
        if (!connected) return;
        if (!confirm.connected)
            JStarsLatency::Record("kenshin_second_circle_hitstun", id, action, clip);
        confirm.connected = true;
    });
}

inline void __attribute__((sysv_abi)) PublishHitEvents(void* collision) {
    using Publish = void (__attribute__((sysv_abi)) *)(void*);
    JStarsGuest::Cast<Publish>(hit_events_hook.Original())(collision);
    if (!JStarsMotionProbe::fast_r2_animations ||
        Field<uintptr_t>(collision, 0) != base + 0x7b1590) return;
    // This stage follows counter interception, primary-hit selection, damage
    // resolution and forced-reaction conversion. Rejected/guard/armor and
    // damage-only rows do not grant a hitstun confirmation.
    const int count = Field<int>(collision, 0x270);
    if (count < 1 || count > 8) return;
    for (int i = 0; i < count; ++i) {
        const auto* hit = static_cast<const unsigned char*>(collision) + 0x280 + i * 0xd0;
        ConfirmHit(hit);
        if (observe_resolved_hit) observe_resolved_hit(hit);
    }
}

inline const void* SpecialEdge(const void* resource, int destination,
                               int branch_action = 0, int variant = 0) {
    using Row = const void* (__attribute__((sysv_abi)) *)(const void*, int);
    const auto* groups = Field<const unsigned char*>(resource, 0x10);
    const auto* branches = Field<const unsigned char*>(resource, 0x20);
    const auto group_count = Field<uint32_t>(resource, 0x18) / 2;
    const auto branch_count = Field<uint32_t>(resource, 0x28) / 2;
    if (!groups || !branches || group_count < 2 || group_count > 255 ||
        !branch_count || branch_count > 4096) return nullptr;
    const auto lookup = JStarsGuest::Cast<Row>(base + 0x89340);
    for (unsigned group = 1; group < group_count; ++group) {
        const auto* entry = groups + group * 8;
        if (Field<uint16_t>(entry, 0) != 1) continue;
        const auto* source = lookup(resource, group);
        if (!source || Field<int>(source, 0) != branch_action) continue;
        const auto first = Field<uint16_t>(entry, 4);
        const auto count = Field<uint16_t>(entry, 6);
        if (first + count > branch_count) return nullptr;
        for (unsigned i = 0; i < count; ++i) {
            const auto* edge = branches + (first + i) * 8;
            const auto target = Field<uint8_t>(edge, 0);
            if (target >= group_count || Field<uint8_t>(edge, 1) != variant ||
                Field<uint16_t>(edge, 2) != 0xffff || Field<uint16_t>(edge, 6)) continue;
            const auto* row = lookup(resource, target);
            if (row && Field<int>(row, 0) == destination) return edge;
        }
        return nullptr;
    }
    return nullptr;
}

inline bool StartSpecial(void* model, int id, int source, int destination,
                         const char* event = "kenshin_special_cancel",
                         int branch_action = 0, int variant = 0) {
    using Row = const void* (__attribute__((sysv_abi)) *)(const void*, int);
    using Transition = void (__attribute__((sysv_abi)) *)(void*, const void*);
    auto* runner = static_cast<unsigned char*>(model) + 0x6d0;
    const auto* context = Field<const void*>(runner, 0xd0);
    const auto* resource = runner + 0x10;
    if (Field<uintptr_t>(runner, 0) != base + 0x7aedd0 || !context ||
        Field<uintptr_t>(context, 0) != base + 0x7aee40 || Field<int>(context, 8) != id ||
        Field<const void*>(context, 0x30) != resource) return false;
    const auto* active = JStarsGuest::Cast<Row>(base + 0x89340)(resource,
        Field<int>(runner, 0xe0));
    if (!active || Field<int>(active, 0) != source) return false;
    const auto* edge = SpecialEdge(resource, destination, branch_action, variant);
    if (!edge) return false;
    // Advance the actual command runner, as a normal native cancel does.
    // Its action entry, follow-up graph and stamina costs remain native.
    JStarsGuest::Cast<Transition>(base + 0x89ac0)(runner, edge);
    JStarsLatency::Record(event, id, source, destination);
    return true;
}

inline void Tick(void* actor) {
    if (previous_motion) previous_motion(actor);
    if (!JStarsMotionProbe::fast_r2_animations) return;
    const auto id = static_cast<unsigned>(Field<int>(actor, 8));
    if (id >= confirms.size()) return;
    using Character = int (__attribute__((sysv_abi)) *)(int);
    if (JStarsGuest::Cast<Character>(base + 0x3cd40)(id) != 22) {
        if (JStarsGalleryReplayInput::SimulatedOnline()) ClearConfirm(id);
        return;
    }
    auto* model = const_cast<void*>(JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340));
    if (!model) { ClearConfirm(id); return; }
    const auto* context = Field<const void*>(model, 0x890);
    if (!context || Field<uintptr_t>(context, 0) != base + 0x7aef10 ||
        Field<int>(context, 8) != static_cast<int>(id)) { ClearConfirm(id); return; }
    const auto* record = Field<const void*>(context, 0x50);
    const int clip = record ? Field<int16_t>(record, 0) : -1;
    const int action = Field<int>(model, 0x594);
    // The controller's active action object differs from the entity node
    // owned by the model. Match action IDs, not those unrelated pointers.
    if (Field<int>(actor, 0xb4) != action) { ClearConfirm(id); return; }
    const bool connected = WithConfirm(id, [&](HitConfirm& confirm) {
        confirm.Observe(model, action, clip);
        return confirm.connected;
    });
    const bool normal = GroundNormal(action, clip);
    if (!normal && !(SecondCircle(action, clip) && connected)) return;
    const float step = Field<float>(actor, 0xbe4);
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    if (!(step > 0.f && std::isfinite(step)) || !fighter || Field<int>(fighter, 0xac) <= 0 ||
        Field<int>(fighter, 0xb8) <= 0 || JStarsMotionProbe::StaminaBroken(id) ||
        (JStarsEffortCounter::enabled && JStarsEffortCounter::InParryExchange(id))) return;
    if (normal) {
        const auto* physics = JStarsMotionProbe::LandingComponent(id, 9, 0x7b1780);
        using Grounded = int (__attribute__((sysv_abi)) *)(const void*, int);
        if (!physics || JStarsGuest::Cast<Grounded>(base + 0x608d0)(physics, 2) != 1) return;
    }
    const auto* input = JStarsMotionProbe::LocalBattleInput(id);
    if (!input) return;
    using Command = int (__attribute__((sysv_abi)) *)(const void*, int);
    const auto command = Field<Command>(Field<const void*>(input, 0), 0x60);
    // These are the native translated commands used by Kenshin's stand
    // graph, not physical pad bit indices. Both controllers and remaps work.
    struct Route { int command, action; };
    constexpr Route routes[]{{16,91}, {19,90}, {18,89}, {17,88}};
    for (const auto& route : routes) {
        if (!normal && route.command != 18) continue;
        if (command(input, route.command) && StartSpecial(model, id, action, route.action)) {
            ClearConfirm(id);
            return;
        }
    }
}

inline void Prepare(uintptr_t address, size_t size) {
    if (!JStarsMotionProbe::fast_r2_animations) return;
    JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&ResetOnlineConfirmations),
                       "Kenshin online confirmation reset registration failed");
    base = address;
    previous_motion = JStarsMotionProbe::after_motion;
    JStarsMotionProbe::after_motion = &Tick;
    auto patch = hit_events_hook.Prepare(address, size, 0x57fe0,
        JStarsMods::Hex("554889e5415741564154534989fe"),
        JStarsGuest::Address(&PublishHitEvents));
    patch.owner = "replus:kenshin-special-cancel-hitstun-confirm";
    JStarsMods::plan.patches.push_back(std::move(patch));
}
}
