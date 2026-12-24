// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

namespace JStarsTag {
constexpr bool OwnsCpuFollowView(bool local_roster_seat, bool follow_active, int view_camera, int follow_id) {
    return follow_id>0 && (local_roster_seat || (follow_active && view_camera==follow_id));
}

// Native BindCamera resets active state. The follow camera also supplies
// movement orientation, so its ownership must be restored on every peer.
// Viewport selection is deliberately performed by the caller, locally.
template<class SetActive, class SetManual>
bool ApplyNetworkFollowHandoff(uintptr_t active, uintptr_t reserve,
                               SetActive set_active, SetManual set_manual) {
    if (!active || active == reserve) return false;
    if (reserve) set_active(reserve, 0);
    set_active(active, 1);
    set_manual(active, 1);
    return true;
}
}
