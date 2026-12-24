// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "rollback_input_output.hpp"
#include "rollback_worker_hooks.hpp"

namespace JStarsRollback::HapticHooks {
namespace Assembly = JStarsRollbackWorkerHooks::Detail;
using Output = void (__attribute__((sysv_abi)) *)(void*);
using Active = int (__attribute__((sysv_abi)) *)();
inline Output original{};
inline Active battle_active{};

// Use only on the simulation owner thread, after loading the checkpoint and
// beginning its haptic journal frame. A partial frame must abort rollback.
class Tick {
    inline static thread_local Tick* current_{};
    Tick* previous_;
    Frame frame_;
    HapticJournal& journal_;
    const HapticJournal::Query& query_;
    unsigned processed_{};
    bool valid_;

public:
    Tick(Frame frame,HapticJournal& journal,const HapticJournal::Query& query) noexcept
        : previous_(current_),frame_(frame),journal_(journal),query_(query),valid_(!previous_) {
        if(previous_)previous_->valid_=false;
        current_=this;
    }
    ~Tick(){current_=previous_;}
    Tick(Frame,HapticJournal&,HapticJournal::Query&&)=delete;
    Tick(const Tick&)=delete;
    Tick& operator=(const Tick&)=delete;
    bool Complete() const noexcept {return valid_ && processed_==3;}

    static bool Route(void* input) noexcept {
        auto* scope=current_;
        if(!scope)return false;
        if(!scope->valid_)return true;
        try {
            const auto player=scope->journal_.Slot(input);
            if(!player || (scope->processed_ & (1u<<*player)) ||
               !scope->journal_.Process(scope->frame_,*player,battle_active()!=0,scope->query_)){
                scope->valid_=false;
                return true;
            }
            scope->processed_|=1u<<*player;
        }catch(...){scope->valid_=false;}
        return true;
    }
};

inline void __attribute__((sysv_abi)) Process(void* input) {
    if(!Tick::Route(input))original(input);
}

inline void Prepare(uintptr_t base,size_t size,Output callback=&Process) {
    JStarsMods::Require(!original,"private haptic hook already initialized");
    constexpr size_t entry=0x85190;
    auto before=JStarsMods::Hex("554889e54156534889fb8b7b08e89e7efbff");
    Assembly::RequireCode(base,size,entry,before);
    Assembly::RequireCode(base,size,0x6bf09,JStarsMods::Hex("e882920100"));
    std::vector<uint8_t> bridge(before.begin(),before.begin()+13);
    // Relocate the original device lookup across the indirect bridge call.
    const auto call=JStarsMods::Hex("ff1502000000eb08");
    bridge.insert(bridge.end(),call.begin(),call.end());
    const auto saved=bridge.size(), resume=saved+sizeof(uintptr_t);
    bridge.resize(resume+Assembly::JumpSize);
    const uintptr_t lookup=base+0x3d040;
    std::memcpy(bridge.data()+saved,&lookup,sizeof(lookup));
    Assembly::WriteJump(bridge.data()+resume,base+entry+before.size());
    auto code=Assembly::SealCode(bridge);
    std::vector<uint8_t> after(before.size(),0x90);
    Assembly::WriteJump(after.data(),uintptr_t(callback));
    JStarsMods::plan.patches.push_back({"rollback:confirmed-haptic-output",entry,std::move(before),std::move(after)});
    battle_active=JStarsGuest::Cast<Active>(base+0x3c5e0);
    original=JStarsGuest::Cast<Output>(code.release());
}
}
