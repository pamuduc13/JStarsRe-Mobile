// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include <initializer_list>

#include "replus_effort_action.hpp"

namespace JStarsTsunaDashUppercut {
using JStarsEffortAction::Append;
using JStarsEffortAction::Condition;
using JStarsEffortAction::Edge;
using JStarsEffortAction::Field;
using JStarsEffortAction::Group;
using JStarsEffortAction::LocalEdge;
using JStarsEffortAction::Signature;
using JStarsEffortAction::SplitTables;
using JStarsEffortAction::StockAsset;
using JStarsEffortAction::Tables;
using JStarsEffortAction::Widths;

inline constexpr int Action = 42;
inline constexpr int Character = 36;
inline constexpr int StartupClip = 335, StrikeClip = 336, RecoveryClip = 337;
inline constexpr uint8_t UppercutCommandGroup = 16;
inline constexpr uint8_t GroundEntry = 1, AirEntry = 2;
inline constexpr uint32_t Triangle = 1u << 5, Guard = 1u << 8, Dash = 1u << 9;
// Hit 1 lasts 8 + 32 + 30 source frames. Fit the three phases into 42 frames at 60 Hz.
inline constexpr float PlaybackSpeed = 70.f / 42.f;
inline constexpr size_t AttackSize = 728, DonorSize = 4784, LandingSize = 968;
inline constexpr uint64_t AttackHash = 0xd4cae6e330114bd4ull;
inline constexpr uint64_t DonorHash = 0x02d2c8038d03606cull;
inline constexpr uint64_t LandingHash = 0x5e82089aade394c6ull;

struct Route {
    int action, group;
    uint8_t entry;
    Edge transition;
};
inline constexpr std::array Routes{
    Route{0, 1, GroundEntry, {0, 17, 17, 0, 0}},
    Route{10, 4, GroundEntry, {0, 15, 15, 0, 0}},
    Route{11, 12, GroundEntry, {0, 10, 10, 0, 0}},
    Route{11, 12, AirEntry, {0, 11, 11, 0, 0}},
    Route{8, 2, AirEntry, {0, 11, 11, 0, 0}},
    Route{9, 3, AirEntry, {0, 9, 9, 0, 0}},
};

inline bool Chord(uint32_t held, uint32_t pressed) {
    return (held & (Dash | Guard)) == Dash && (pressed & Triangle);
}

inline std::vector<unsigned char> Pack(const Tables& tables) {
    std::vector<unsigned char> result;
    Append(result, Signature);
    for (size_t i = 0; i < tables.size(); ++i) {
        Append(result, static_cast<uint32_t>(tables[i].size() / Widths[i]));
        result.insert(result.end(), tables[i].begin(), tables[i].end());
    }
    return result;
}

inline std::vector<unsigned char> BuildAttack(std::span<const unsigned char> stock,
                                              std::span<const unsigned char> donor,
                                              std::span<const unsigned char> landing) {
    Tables carrier, uppercut, air_square;
    if (!SplitTables(stock, carrier) || !SplitTables(donor, uppercut) ||
        !SplitTables(landing, air_square)) return {};
    std::array<std::vector<unsigned char>, Widths.size()> tables;
    for (size_t i = 0; i < tables.size(); ++i)
        tables[i].assign(carrier[i].begin(), carrier[i].end());
    auto& groups = tables[0];
    auto& edges = tables[1];
    auto& conditions = tables[2];
    auto& arguments = tables[3];
    const auto entry_edge = static_cast<uint16_t>(edges.size() / sizeof(Edge));
    const auto ground = static_cast<uint8_t>(groups.size() / sizeof(Group));
    const uint8_t air = ground + 3, fall = air + 3, land = fall + 1, ground_land = land + 1;
    const auto finished = static_cast<uint16_t>(conditions.size() / sizeof(Condition));
    const uint16_t grounded = finished + 1, finish_grounded = grounded + 1;
    const auto ground_arg = static_cast<uint16_t>(arguments.size() / sizeof(float));
    const auto entry = Field<Group>(groups.data(), 0);
    const auto start = Field<Edge>(edges.data(), entry.first_edge * sizeof(Edge));
    const Group entries{1, entry.record, entry_edge, 3};
    std::memcpy(groups.data(), &entries, sizeof(entries));
    Append(edges, start);
    Append(edges, Edge{ground, 0, LocalEdge, 0, 0});
    Append(edges, Edge{air, 0, LocalEdge, 0, 0});
    Append(conditions, Condition{1, 0, 0});
    Append(conditions, Condition{9, ground_arg, 4});
    Append(conditions, Condition{1, 0, 0});
    Append(conditions, Condition{9, ground_arg, 4});
    Append(arguments, std::array<float, 4>{1.f, -1.f, 0.f, -1.f});

    const auto add_pose = [&](const Tables& source, size_t record, bool strike_pose, bool airborne,
                              std::initializer_list<Edge> next_edges, bool quick_landing = false) {
        auto pose = source[5].subspan(record * Widths[5], Widths[5]);
        const size_t destination = tables[5].size();
        tables[5].insert(tables[5].end(), pose.begin(), pose.end());
        auto* copy = tables[5].data() + destination;
        if (strike_pose) {
            constexpr int16_t stationary = -1;
            std::memcpy(copy + 10, &stationary, sizeof(stationary));
            std::memcpy(copy + 20, &PlaybackSpeed, sizeof(PlaybackSpeed));
            if (airborne) {
                const float gravity = Field<float>(air_square[5].data(), 3 * Widths[5] + 0x18);
                std::memcpy(copy + 0x18, &gravity, sizeof(gravity));
            }
        }
        if (quick_landing) {
            const float rate = Field<float>(pose.data(), 20) * 2.f;
            std::memcpy(copy + 20, &rate, sizeof(rate));
        }
        for (size_t i = 6; i < tables.size(); ++i) {
            const auto offset = 40 + (i - 6) * 4;
            const auto first = Field<uint16_t>(pose.data(), offset);
            const auto count = Field<uint16_t>(pose.data(), offset + 2);
            if (!count) continue;
            const auto next = static_cast<uint16_t>(tables[i].size() / Widths[i]);
            auto chunk = source[i].subspan(first * Widths[i], count * Widths[i]);
            tables[i].insert(tables[i].end(), chunk.begin(), chunk.end());
            std::memcpy(copy + offset, &next, sizeof(next));
        }
        Append(groups, Group{2, uint16_t(destination / Widths[5]),
                             uint16_t(edges.size() / sizeof(Edge)), uint16_t(next_edges.size())});
        for (const auto& edge : next_edges) Append(edges, edge);
    };
    // Up + Circle advances from its dash into X-Burst hit 1. The later
    // hit-2 and hit-3 poses are separate attacks and have no edges here.
    const auto advance = [&](uint8_t group) { return Edge{group, 0, LocalEdge, finished, 1}; };
    add_pose(uppercut, 2, true, false, {advance(ground + 1)});
    add_pose(uppercut, 7, true, false, {advance(ground + 2)});
    add_pose(uppercut, 8, true, false, {advance(ground_land)});
    add_pose(uppercut, 2, true, true, {advance(air + 1)});
    add_pose(uppercut, 7, true, true, {advance(air + 2)});
    add_pose(uppercut, 8, true, true, {{land, 0, LocalEdge, finish_grounded, 2}, advance(fall)});
    // The air attack follows Tsuna's native aerial normal to fall and land.
    add_pose(air_square, 3, false, true, {{land, 0, LocalEdge, grounded, 1}});
    add_pose(air_square, 4, false, false, {{0, 0, 0, finished, 1}});
    add_pose(air_square, 4, false, false, {{0, 0, 0, finished, 1}}, true);
    for (size_t i = 0; i < tables.size(); ++i) carrier[i] = tables[i];
    return Pack(carrier);
}

inline bool Verified(const unsigned char* stock, size_t size, uint64_t hash) {
    MEMORY_BASIC_INFORMATION memory{};
    if (!VirtualQuery(stock, &memory, sizeof(memory)) || memory.State != MEM_COMMIT ||
        (memory.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    const auto offset = reinterpret_cast<uintptr_t>(stock) - reinterpret_cast<uintptr_t>(memory.BaseAddress);
    return offset <= memory.RegionSize && size <= memory.RegionSize - offset &&
        JStarsMotionProbe::SaikiAssetFingerprint(stock, size) == hash;
}

inline const void* Replacement(int id, const void* runner, const unsigned char* stock) {
    const void* observed = nullptr;
    const auto donor = StockAsset(id, 89, &observed);
    const auto landing = StockAsset(id, 46);
    if (observed != runner || donor.size() < DonorSize || landing.size() < LandingSize ||
        JStarsMotionProbe::SaikiAssetFingerprint(donor.data(), DonorSize) != DonorHash ||
        JStarsMotionProbe::SaikiAssetFingerprint(landing.data(), LandingSize) != LandingHash) return nullptr;
    static const auto attack = BuildAttack({stock, AttackSize}, donor.first(DonorSize),
                                          landing.first(LandingSize));
    return attack.empty() ? nullptr : attack.data();
}

inline const void* Replace(void* runner, const unsigned char* stock) {
    if (Field<uint32_t>(stock, 4) != 4 || !runner || !Verified(stock, AttackSize, AttackHash)) return stock;
    const auto* model = static_cast<const unsigned char*>(runner) - 0x7c0;
    if (Field<uintptr_t>(model, 0) != JStarsMotionProbe::guest_base + 0x7b1340) return stock;
    const auto* owner = Field<const void*>(model, 0x10);
    if (owner)
        if (const auto* replacement = Replacement(Field<int>(owner, 8), runner, stock)) return replacement;
    return stock;
}

inline const Route* MatchRoute(int action, int group, int pose, bool airborne) {
    // These are active movement poses. Landing, hitstun and an attack's
    // recovery cannot be interrupted with this chord.
    const bool valid = (action == 0 && (pose == 0 || pose == 40 || pose == 43)) ||
        (action == 10 && (pose == 38 || pose == 39)) ||
        (action == 11 && (pose == 37 || (pose >= 41 && pose <= 45))) ||
        (action == 8 && (pose == 32 || pose == 33 || pose == 62 || pose == 63)) ||
        (action == 9 && (pose == 36 || pose == 37 || pose == 64 || pose == 65));
    if (!valid) return nullptr;
    for (const auto& route : Routes)
        if (route.action == action && route.group == group &&
            route.entry == (airborne ? AirEntry : GroundEntry)) return &route;
    return nullptr;
}

inline const Edge* Select(const void* context) {
    const auto base = JStarsMotionProbe::guest_base;
    if (Field<uintptr_t>(context, 0) != base + 0x7aef10) return nullptr;
    const int id = Field<int>(context, 8);
    if (static_cast<unsigned>(id) >= JStarsMotionProbe::battle_entity_slots) return nullptr;
    const auto* input = JStarsMotionProbe::LocalBattleInput(id);
    if (!input || !Chord(Field<uint32_t>(input, 0x21c), Field<uint32_t>(input, 0x224))) return nullptr;
    using Query = int (__attribute__((sysv_abi)) *)(int);
    if (JStarsGuest::Cast<Query>(base + 0x3cd40)(id) != Character || JStarsMotionProbe::StaminaBroken(id))
        return nullptr;
    const auto* model = static_cast<const unsigned char*>(JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340));
    const auto* pose = Field<const void*>(context, 0x50);
    const auto* physics = JStarsMotionProbe::LandingComponent(id, 9, 0x7b1780);
    if (!model || !pose || !physics || Field<const void*>(model, 0x890) != context) return nullptr;
    using Grounded = int (__attribute__((sysv_abi)) *)(const void*, int);
    const bool airborne = !JStarsGuest::Cast<Grounded>(base + 0x608d0)(physics, 2);
    const auto* command_runner = model + 0x6d0;
    const auto* route = MatchRoute(Field<int>(model, 0x594), Field<int>(command_runner, 0xe0),
                                  Field<int16_t>(pose, 0), airborne);
    if (!route) return nullptr;
    const auto* command = Field<const void*>(command_runner, 0xd0);
    if (!command || Field<uintptr_t>(command, 0) != base + 0x7aee40 || Field<int>(command, 8) != id ||
        Field<const void*>(command, 0x30) != command_runner + 0x10) return nullptr;
    using SelectEdge = const Edge* (__attribute__((sysv_abi)) *)(const void*, int);
    const auto* next = JStarsGuest::Cast<SelectEdge>(base + 0x89fe0)(command, route->transition.selector);
    if (!next || next->group != UppercutCommandGroup || next->selector != route->entry ||
        next->link != LocalEdge) return nullptr;
    const auto* runner = model + 0x7c0;
    const auto stock = StockAsset(id, Action);
    if (stock.size() < AttackSize ||
        JStarsMotionProbe::SaikiAssetFingerprint(stock.data(), AttackSize) != AttackHash ||
        !Replacement(id, runner, stock.data())) return nullptr;
    JStarsLatency::Record("tsuna_dash_triangle", id, route->action, route->entry);
    return &route->transition;
}

inline bool Pose(int action, int clip) {
    return action == Action && clip >= StartupClip && clip <= RecoveryClip;
}
}
