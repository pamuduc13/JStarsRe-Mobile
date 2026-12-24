// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "replus_effort_action.hpp"

namespace JStarsLuffyLanding {
using namespace JStarsEffortAction;

inline constexpr size_t StockSize = 1424;
inline constexpr uint64_t StockFingerprint = 0x957a5e362b35f119ull;
inline constexpr int Luffy = 0;
inline constexpr int Goku = 7;
inline constexpr int GokuAirSquare = 46;
inline constexpr size_t GokuStockSize = 2556;
inline constexpr uint64_t GokuStockFingerprint = 0x227a47fee213c1ebull;
inline constexpr size_t GokuLandingGroup = 8;
inline constexpr size_t GokuFallGroup = 7;
inline constexpr size_t GokuGroupCount = 15;
inline constexpr std::array<size_t, 10> GokuAttackGroups{1, 2, 3, 4, 5, 6, 9, 10, 11, 12};
inline constexpr int AirSquare = 44;
inline constexpr std::array<size_t, 3> AttackGroups{1, 2, 3};
inline constexpr size_t FallGroup = 4;
inline constexpr size_t LandingGroup = 5;
inline const void* (*previous_resource)(void*, const void*){};

inline bool IsStock(std::span<const unsigned char> source) {
    return source.size() >= StockSize &&
           JStarsMotionProbe::SaikiAssetFingerprint(source.data(), StockSize) == StockFingerprint;
}

inline void PrioritizeGround(std::span<Group> groups, std::span<const size_t> attack_groups,
                             std::span<const unsigned char> stock_edges, Edge grounded,
                             std::vector<unsigned char>& edges) {
    for (const size_t index : attack_groups) {
        auto& group = groups[index];
        const auto original = stock_edges.subspan(group.first_edge * sizeof(Edge), group.edge_count * sizeof(Edge));
        group.first_edge = static_cast<uint16_t>(edges.size() / sizeof(Edge));
        ++group.edge_count;
        Append(edges, grounded);
        edges.insert(edges.end(), original.begin(), original.end());
    }
}

inline std::vector<unsigned char> AddLanding(std::span<const unsigned char> source) {
    Tables stock;
    if (!IsStock(source) || !SplitTables(source.first(StockSize), stock)) return {};

    constexpr size_t group_count = 9;
    std::array<Group, group_count> groups;
    if (stock[0].size() != sizeof(groups)) return {};
    std::memcpy(groups.data(), stock[0].data(), stock[0].size());
    const std::span<const unsigned char> stock_edges = stock[1];
    const auto grounded = Field<Edge>(stock_edges.data(), groups[FallGroup].first_edge * sizeof(Edge));
    // Reuse the free-fall branch. Its condition 9 queries the fighter's
    // own physics contact, and its destination is the existing landing clip.
    std::vector<unsigned char> edges(stock_edges.begin(), stock_edges.end());
    edges.reserve(edges.size() + AttackGroups.size() * 2 * sizeof(Edge));
    PrioritizeGround(groups, AttackGroups, stock_edges, grounded, edges);

    std::vector<unsigned char> result;
    result.reserve(StockSize + edges.size() - stock_edges.size());
    Append(result, Signature);
    Append(result, static_cast<uint32_t>(groups.size()));
    for (const auto& group : groups) Append(result, group);
    Append(result, static_cast<uint32_t>(edges.size() / sizeof(Edge)));
    result.insert(result.end(), edges.begin(), edges.end());
    for (size_t index = 2; index < stock.size(); ++index) {
        Append(result, static_cast<uint32_t>(stock[index].size() / Widths[index]));
        result.insert(result.end(), stock[index].begin(), stock[index].end());
    }
    return result;
}

inline std::vector<unsigned char> AddGokuLanding(std::span<const unsigned char> source) {
    Tables stock;
    if (source.size() < GokuStockSize ||
        JStarsMotionProbe::SaikiAssetFingerprint(source.data(), GokuStockSize) != GokuStockFingerprint ||
        !SplitTables(source.first(GokuStockSize), stock)) return {};

    std::array<Group, GokuGroupCount> groups{};
    std::memcpy(groups.data(), stock[0].data(), stock[0].size());
    const auto original_edges = stock[1];
    const auto grounded = Field<Edge>(original_edges.data(), groups[GokuFallGroup].first_edge * sizeof(Edge));
    std::vector<unsigned char> edges(original_edges.begin(), original_edges.end());
    // Use the existing fall-to-land edge for each active attack pose.
    PrioritizeGround(groups, GokuAttackGroups, original_edges, grounded, edges);
    stock[0] = std::span(reinterpret_cast<const unsigned char*>(groups.data()), sizeof(groups));
    stock[1] = edges;
    std::vector<unsigned char> result;
    Append(result, Signature);
    for (size_t index = 0; index < stock.size(); ++index) {
        Append(result, static_cast<uint32_t>(stock[index].size() / Widths[index]));
        result.insert(result.end(), stock[index].begin(), stock[index].end());
    }
    return result;
}

inline const void* ReplaceResource(void* runner, const void* stock) {
    const auto* resource = previous_resource ? previous_resource(runner, stock) : stock;
    if (!resource || resource != stock || reinterpret_cast<uintptr_t>(runner) < 0x7c0 ||
        Field<uint32_t>(stock, 0) != Signature)
        return resource;
    const uint32_t groups = Field<uint32_t>(stock, 4);
    if (groups != 9 && groups != GokuGroupCount) return resource;
    const auto base = JStarsMotionProbe::guest_base;
    const auto* model = reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(runner) - 0x7c0);
    uintptr_t vtable{};
    SIZE_T read{};
    if (!ReadProcessMemory(GetCurrentProcess(), model, &vtable, sizeof(vtable), &read) ||
        read != sizeof(vtable) || vtable != base + 0x7b1340) return resource;
    using Entity = int(__attribute__((sysv_abi)) *)(const void*);
    const int id = JStarsGuest::Cast<Entity>(base + 0x8a3a0)(model);
    if (id < 0 || id >= JStarsMotionProbe::battle_entity_slots) return resource;
    const auto* fighter = JStarsMotionProbe::FindFighterComponent(id);
    if (!fighter) return resource;
    const int character = Field<int>(fighter, 0x3c);
    if (!((character == Luffy && groups == 9) || (character == Goku && groups == GokuGroupCount)))
        return resource;
    const void* owner = nullptr;
    const auto asset = StockAsset(id, character == Goku ? GokuAirSquare : AirSquare, &owner);
    if (owner != runner || asset.data() != stock) return resource;
    if (character == Goku) {
        if (asset.size() < GokuStockSize ||
            JStarsMotionProbe::SaikiAssetFingerprint(asset.data(), GokuStockSize) != GokuStockFingerprint)
            return resource;
        static const auto landing = AddGokuLanding(asset);
        return landing.empty() ? resource : landing.data();
    }
    if (!IsStock(asset)) return resource;
    static const auto landing = AddLanding(asset);
    return landing.empty() ? resource : landing.data();
}

inline void Prepare() {
    if (!JStarsMotionProbe::fast_r2_animations) return;
    previous_resource = JStarsMotionProbe::replace_action_resource;
    JStarsMotionProbe::replace_action_resource = &ReplaceResource;
}
}
