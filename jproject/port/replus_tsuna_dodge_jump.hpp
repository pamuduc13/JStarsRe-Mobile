// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "replus_effort_action.hpp"

namespace JStarsTsunaDodgeJump {
using JStarsMotionProbe::Field;
using JStarsEffortAction::Edge;

inline constexpr int DodgeGroup = 6;
inline constexpr int DoubleJumpGroup = 3;
inline constexpr int DashAttackGroup = 8;
inline constexpr int AirSquareGroup = 25;
inline constexpr int DashAttackLink = 9;
inline constexpr int NeutralJumpLink = 10;
inline constexpr int DirectedJumpLink = 11;
inline constexpr int AirSquareLink = 12;

inline bool Directed(const float* stick) {
    return stick && std::isfinite(stick[0]) && std::isfinite(stick[1]) &&
        stick[0] * stick[0] + stick[1] * stick[1] >= std::numeric_limits<float>::epsilon();
}

inline const Edge* CancelEdge(int id, const void* animation_node, int link) {
    static constexpr std::array<Edge, 4> exits{{
        {0, DashAttackLink, DashAttackLink, 0, 0},
        {0, NeutralJumpLink, NeutralJumpLink, 0, 0},
        {0, DirectedJumpLink, DirectedJumpLink, 0, 0},
        {0, AirSquareLink, AirSquareLink, 0, 0},
    }};
    static constexpr std::array<uint8_t, 4> destinations{
        DashAttackGroup, DoubleJumpGroup, DoubleJumpGroup, AirSquareGroup,
    };
    if (link < DashAttackLink || link > AirSquareLink) return nullptr;
    const auto base = JStarsMotionProbe::guest_base;
    const auto* model = static_cast<const unsigned char*>(
        JStarsMotionProbe::LandingComponent(id, 3, 0x7b1340));
    if (!model || Field<int>(model, 0x594) != 16) return nullptr;
    const auto* animation = model + 0x7c0;
    if (Field<uintptr_t>(animation, 0) != base + 0x7aeea0 ||
        Field<const void*>(animation, 0xd0) != animation_node) return nullptr;
    const auto* runner = model + 0x6d0;
    const auto* node = Field<const void*>(runner, 0xd0);
    if (Field<uintptr_t>(runner, 0) != base + 0x7aedd0 ||
        Field<int>(runner, 0xe0) != DodgeGroup || !node ||
        Field<uintptr_t>(node, 0) != base + 0x7aee40 || Field<int>(node, 8) != id ||
        Field<const void*>(node, 0x30) != runner + 0x10) return nullptr;

    // Resolve the destination without rebinding the command runner. The
    // native animation exit forwards its ordinal while the dodge owns it.
    using Select = const Edge* (__attribute__((sysv_abi)) *)(const void*, int);
    const auto* destination = JStarsGuest::Cast<Select>(base + 0x89fe0)(node, link);
    const auto index = link - DashAttackLink;
    if (!destination || destination->group != destinations[index] ||
        destination->selector != (link == DirectedJumpLink ? 1 : 0) ||
        destination->link != JStarsEffortAction::LocalEdge) return nullptr;
    return &exits[index];
}
}
