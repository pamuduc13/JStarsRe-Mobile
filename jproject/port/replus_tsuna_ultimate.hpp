// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "replus_effort_action.hpp"
#include "replus_tsuna_dash_uppercut.hpp"
#include "replus_tsuna_dodge_jump.hpp"

namespace JStarsTsunaUltimate {
using JStarsEffortAction::Append;
using JStarsEffortAction::Condition;
using JStarsEffortAction::Edge;
using JStarsEffortAction::Field;
using JStarsEffortAction::Group;
using JStarsEffortAction::Tables;
using JStarsEffortAction::Widths;

enum class Kind { Commands, Jump, DoubleJump, Ultimate };
struct Asset {
    Kind kind;
    size_t size;
    uint32_t groups;
    uint64_t fingerprint;
};
inline constexpr Asset Commands{Kind::Commands, 1696, 34, 0x9a72c0fb1f4c97baull};
inline constexpr Asset Jump{Kind::Jump, 4148, 14, 0x8e12418faaf90d44ull};
inline constexpr Asset DoubleJump{Kind::DoubleJump, 2656, 9, 0x1ed08c208564a497ull};
inline constexpr Asset Ultimate{Kind::Ultimate, 2260, 14, 0xa3f4d37a3f02e9a4ull};

inline constexpr uint8_t JumpGroup = 2;
inline constexpr uint8_t DoubleJumpGroup = 3;
inline constexpr uint8_t UltimateGroup = 31;
inline constexpr uint8_t JumpUltimateLink = 10;
inline constexpr uint8_t DoubleJumpUltimateLink = 8;
inline constexpr uint8_t UltimateFallLink = 2;
inline constexpr uint8_t DoubleJumpFallEntry = 2;
inline constexpr uint32_t InputPressed = 4;
inline constexpr uint32_t GroundContact = 9;
inline constexpr uint32_t UltimateReady = 21;
inline constexpr float UltimateInput = 11.f;
inline constexpr std::array<float, 4> Airborne{0.f, -1.f, 0.f, -1.f};
inline const void* (*previous_resource)(void*, const void*){};

inline bool AirborneClip(Kind kind, int clip) {
    if (kind == Kind::Jump) return clip == 32 || clip == 33 || clip == 62 || clip == 63;
    return clip == 36 || clip == 37 || clip == 64 || clip == 65;
}

inline std::vector<unsigned char> Build(const unsigned char* stock, const Asset& asset) {
    Tables tables;
    if (!JStarsEffortAction::SplitTables({stock, asset.size}, tables)) return {};
    std::vector<Group> groups;
    std::vector<Edge> edges;
    std::vector<unsigned char> conditions(tables[2].begin(), tables[2].end());
    std::vector<unsigned char> arguments(tables[3].begin(), tables[3].end());
    const auto condition_count = [&] { return static_cast<uint16_t>(conditions.size() / sizeof(Condition)); };
    const auto argument_count = [&] { return static_cast<uint16_t>(arguments.size() / sizeof(float)); };

    const auto ready = condition_count();
    if (asset.kind == Kind::Jump || asset.kind == Kind::DoubleJump) {
        Append(conditions, Condition{InputPressed, argument_count(), 1});
        Append(arguments, UltimateInput);
        Append(conditions, Condition{UltimateReady, 0, 0});
        Append(conditions, Condition{GroundContact, argument_count(), 4});
        Append(arguments, Airborne);
    }
    const auto airborne_argument = argument_count();
    if (asset.kind == Kind::Ultimate) Append(arguments, Airborne);

    for (size_t index = 0; index < asset.groups; ++index) {
        auto group = Field<Group>(tables[0].data(), index * sizeof(Group));
        const auto first_edge = group.first_edge;
        const auto old_count = group.edge_count;
        group.first_edge = static_cast<uint16_t>(edges.size());
        if (asset.kind == Kind::Ultimate && (index == 6 || index == 13)) {
            // Resume normal free fall if the stock recovery reaches its exit
            // before contact. Keep every grounded and follow-up route intact.
            const auto exit = Field<Edge>(tables[1].data(), first_edge * sizeof(Edge));
            if (old_count != 1 || exit.link != 1 || exit.condition_count != 1) return {};
            edges.push_back({0, UltimateFallLink, UltimateFallLink, condition_count(), 2});
            Append(conditions, Field<Condition>(tables[2].data(), exit.first_condition * sizeof(Condition)));
            Append(conditions, Condition{GroundContact, airborne_argument, 4});
        }
        if ((asset.kind == Kind::Jump || asset.kind == Kind::DoubleJump) && group.kind == 2) {
            const auto clip = Field<int16_t>(tables[5].data(), group.record * Widths[5]);
            if (AirborneClip(asset.kind, clip)) {
                const auto link = asset.kind == Kind::Jump ? JumpUltimateLink : DoubleJumpUltimateLink;
                // The idle graph uses the same R3 edge and readiness checks.
                // Ground contact and normal landing still arbitrate here.
                edges.push_back({0, link, link, ready, 3});
            }
        }
        for (size_t edge = 0; edge < old_count; ++edge)
            edges.push_back(Field<Edge>(tables[1].data(), (first_edge + edge) * sizeof(Edge)));
        if (asset.kind == Kind::DoubleJump && index == 0) {
            if (old_count != DoubleJumpFallEntry) return {};
            // Group 2 is descent. Neither launch pose plays on recovery.
            edges.push_back({2, 0, JStarsEffortAction::LocalEdge, 0, 0});
        }
        if (asset.kind == Kind::Commands) {
            if (index == JumpGroup || index == DoubleJumpGroup) {
                if (old_count != (index == JumpGroup ? JumpUltimateLink : DoubleJumpUltimateLink)) return {};
                edges.push_back({UltimateGroup, 0, JStarsEffortAction::LocalEdge, 0, 0});
            } else if (index == JStarsTsunaDodgeJump::DodgeGroup) {
                using namespace JStarsTsunaDodgeJump;
                if (old_count != NeutralJumpLink) return {};
                edges.push_back({JStarsTsunaDodgeJump::DoubleJumpGroup, 0, JStarsEffortAction::LocalEdge, 0, 0});
                edges.push_back({JStarsTsunaDodgeJump::DoubleJumpGroup, 1, JStarsEffortAction::LocalEdge, 0, 0});
                edges.push_back({AirSquareGroup, 0, JStarsEffortAction::LocalEdge, 0, 0});
            } else if (index == UltimateGroup) {
                if (old_count != UltimateFallLink) return {};
                // Recover through the spent-jump command state.
                edges.push_back({DoubleJumpGroup, DoubleJumpFallEntry, JStarsEffortAction::LocalEdge, 0, 0});
            }
            for (const auto& route : JStarsTsunaDashUppercut::Routes) {
                if (index != route.group) continue;
                if (edges.size() - group.first_edge != route.transition.selector) return {};
                edges.push_back({JStarsTsunaDashUppercut::UppercutCommandGroup, route.entry,
                                 JStarsEffortAction::LocalEdge, 0, 0});
            }
        }
        group.edge_count = static_cast<uint16_t>(edges.size() - group.first_edge);
        groups.push_back(group);
    }

    tables[0] = {reinterpret_cast<const unsigned char*>(groups.data()), groups.size() * sizeof(Group)};
    tables[1] = {reinterpret_cast<const unsigned char*>(edges.data()), edges.size() * sizeof(Edge)};
    tables[2] = conditions;
    tables[3] = arguments;
    std::vector<unsigned char> result;
    Append(result, JStarsEffortAction::Signature);
    for (size_t i = 0; i < tables.size(); ++i) {
        Append(result, static_cast<uint32_t>(tables[i].size() / Widths[i]));
        result.insert(result.end(), tables[i].begin(), tables[i].end());
    }
    result.resize((result.size() + 3) & ~size_t{3});
    return result;
}

template<const Asset& asset>
inline const void* Replace(const unsigned char* bytes) {
    if (Field<uint32_t>(bytes, 4) != asset.groups) return bytes;
    MEMORY_BASIC_INFORMATION region{};
    if (!VirtualQuery(bytes, &region, sizeof(region)) || region.State != MEM_COMMIT ||
        (region.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) return bytes;
    const auto offset = reinterpret_cast<uintptr_t>(bytes) - reinterpret_cast<uintptr_t>(region.BaseAddress);
    if (offset > region.RegionSize || asset.size > region.RegionSize - offset ||
        JStarsMotionProbe::SaikiAssetFingerprint(bytes, asset.size) != asset.fingerprint) return bytes;
    static const auto graph = Build(bytes, asset);
    return graph.empty() ? bytes : graph.data();
}

inline const void* ReplaceResource(void* runner, const void* stock) {
    const void* prior = previous_resource ? previous_resource(runner, stock) : stock;
    if (!prior || prior != stock || Field<uint32_t>(prior, 0) != JStarsEffortAction::Signature) return prior;
    const auto* bytes = static_cast<const unsigned char*>(stock);
    switch (Field<uint32_t>(bytes, 4)) {
    case 34: return Replace<Commands>(bytes);
    case 9: return Replace<DoubleJump>(bytes);
    case 14:
        if (const auto* jump = Replace<Jump>(bytes); jump != bytes) return jump;
        return Replace<Ultimate>(bytes);
    default: return JStarsTsunaDashUppercut::Replace(runner, bytes);
    }
}

inline void Prepare() {
    if (JStarsMotionProbe::replace_action_resource == &ReplaceResource) return;
    previous_resource = JStarsMotionProbe::replace_action_resource;
    JStarsMotionProbe::replace_action_resource = &ReplaceResource;
}
}
