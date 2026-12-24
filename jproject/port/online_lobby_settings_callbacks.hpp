// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace JStarsOnlineLobbySettings {
using Input=void (__attribute__((sysv_abi)) *)(void*);
inline void (*around_input)(void*,Input){};
inline void (*after_labels)(void*){};
}
