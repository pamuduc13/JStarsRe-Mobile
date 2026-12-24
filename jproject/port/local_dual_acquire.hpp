// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <limits>
namespace JStarsDualView {
enum class AcquireFenceState { Waiting, Ready, Failed };
// An acquired WSI image cannot be abandoned merely because its signal is not
// ready yet. Retain its slot/index until the fence proves acquisition complete.
struct PendingAcquisition {
    static constexpr uint32_t None=std::numeric_limits<uint32_t>::max();
    uint32_t slot{None},image{};
    AcquireFenceState state{AcquireFenceState::Waiting};
    bool Exists() const {return slot!=None;}
    void Retain(uint32_t selected_slot,uint32_t selected_image){
        slot=selected_slot;image=selected_image;state=AcquireFenceState::Waiting;
    }
    template<class Poll> AcquireFenceState Check(Poll&& poll){
        if(Exists() && state==AcquireFenceState::Waiting)state=poll(slot);
        return state;
    }
    void Clear(){*this={};}
};
// A prefetched image is only a buffer reservation, not another game frame.
// Retain a missed fresh frame until it can be drawn, but do not re-present an
// unchanged host/UI redraw solely because a prefetched buffer is now ready.
struct SecondaryFrameDemand {
    bool pending{};
    void Request(bool needed){pending|=needed;}
    void Submitted(){pending=false;}
};
}
