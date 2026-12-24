// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_worker_hooks.hpp"

namespace JStarsRollbackArena {
enum class Operation : uint8_t { Construct, Retire, Traverse, Reset, Rotate };
struct Bank {
    uintptr_t arena{}, start{}, cursor{};
    uint32_t bytes{}, index{}, rotations{};
};
using Observer=void (*)(Operation,uintptr_t,bool) noexcept;
inline Observer observe{};

// Called only inside a render-owner method and only for admitted observations.
// Construction and retirement never dereference the arena. The constructor's
// caller wires the arena after the constructor returns.
inline Bank ReadBank(uintptr_t base,uintptr_t owner) noexcept {
    using JStarsRollbackClockHooks::Detail::Fetch;
    struct Owner {uintptr_t type,context,objects,output;};
    struct Fields {
        uintptr_t type,banks[5],cursor,aligned_cursor;
        uint32_t index,bytes,last_used,max_used,rotations;
    };
    static_assert(offsetof(Fields,index)==0x40 && offsetof(Fields,rotations)==0x50);
    Owner binding{};
    Fields bank{};
    if (!Fetch(owner,0,binding) || binding.type!=base+0x7d7560 ||
        !Fetch(binding.output,0,bank) || bank.type!=base+0x7d97d0 || bank.index>=5)
        return {};
    const auto start=bank.banks[bank.index];
    if (!start || !bank.bytes || bank.bytes>UINTPTR_MAX-start ||
        bank.cursor<start || bank.cursor>start+bank.bytes) return {};
    return {binding.output,start,bank.cursor,bank.bytes,bank.index,bank.rotations};
}

namespace Detail {
using namespace JStarsRollbackWorkerHooks::Detail;
inline std::array<void*,5> originals{};
template<Operation op,class... Args>
uintptr_t __attribute__((sysv_abi)) Around(void* owner,Args... args) {
    JStarsRollback::ActivityGate::NativeCall active(JStarsRollback::sort_access);
    using Function=uintptr_t (__attribute__((sysv_abi)) *)(void*,Args...);
    const auto sink=observe;
    if (sink) sink(op,uintptr_t(owner),true);
    const auto result=JStarsGuest::Cast<Function>(originals[size_t(op)])(owner,args...);
    if (sink) sink(op,uintptr_t(owner),false);
    return result;
}
struct Entry {
    size_t rva;
    const char* bytes;
    uintptr_t observer;
    bool relocates_vtable;
};
}

inline void Prepare(uintptr_t base,size_t size) {
    using namespace Detail;
    if (!observe) return;
    const std::array<Entry,5> entries{{
        {0x33efb0,"554889e54157415653504989fe488d058c854900",uintptr_t(&Around<Operation::Construct,void*>),true},
        {0x33f120,"554889e54156534989fe488d051f844900",uintptr_t(&Around<Operation::Retire>),true},
        {0x33f190,"554889e541574156415541545350",uintptr_t(&Around<Operation::Traverse,int,void*>),false},
        {0x33f740,"554889e548c747700000000048c7476800000000",uintptr_t(&Around<Operation::Reset>),false},
        {0x33f7e0,"554889e553504889fb48c7437000000000",uintptr_t(&Around<Operation::Rotate>),false}
    }};
    std::array<Bridge,5> bridges;
    std::array<JStarsMods::Patch,5> patches;
    for (size_t i=0;i<entries.size();++i) {
        const auto& entry=entries[i];
        auto before=JStarsMods::Hex(entry.bytes);
        RequireCode(base,size,entry.rva,before);
        JStarsMods::Require(!originals[i],"repeated sorter owner observation");
        auto code=before;
        if (entry.relocates_vtable) {
            // Both pinned prefixes end in lea rax,[rip+disp32].
            int32_t displacement{};
            std::memcpy(&displacement,code.data()+code.size()-4,4);
            const uintptr_t vtable=base+entry.rva+code.size()+displacement;
            JStarsMods::Require(vtable==base+0x7d7550,"sort owner vtable changed");
            code.resize(code.size()-7);
            code.push_back(0x48);
            code.push_back(0xb8);
            const auto immediate=code.size();
            code.resize(immediate+sizeof(vtable));
            std::memcpy(code.data()+immediate,&vtable,sizeof(vtable));
        }
        const auto resume=code.size();
        code.resize(resume+JumpSize);
        WriteJump(code.data()+resume,base+entry.rva+before.size());
        bridges[i]=SealCode(code);
        std::vector<uint8_t> after(before.size(),0x90);
        WriteJump(after.data(),entry.observer);
        patches[i]={"diagnostic:sort-arena-owner",entry.rva,std::move(before),std::move(after)};
    }
    auto& plan=JStarsMods::plan.patches;
    plan.reserve(plan.size()+entries.size());
    for (size_t i=0;i<entries.size();++i) {
        originals[i]=bridges[i].release();
        plan.push_back(std::move(patches[i]));
    }
}
}
