// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "training_hooks.hpp"

namespace JStarsAuxiliary {
using Damage = int (__attribute__((sysv_abi)) *)(void*, int, int);
// Shared with Training: one native damage detour, with auxiliary actors routed
// before Training's primary-fighter health presets and KO/stock processing.
inline bool damage_routed{};
inline bool (*damage)(void*, int, int, Damage, int&){};
}
