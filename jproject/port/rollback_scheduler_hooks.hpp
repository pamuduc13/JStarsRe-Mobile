// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_scheduler_lease.hpp"
#include "rollback_worker_hooks.hpp"

namespace JStarsRollbackScheduler {
namespace assembly=JStarsRollbackWorkerHooks::Detail;
using JStarsRollback::ActivityGate;
using JStarsRollback::SchedulerLifetime;
inline SchedulerLifetime lifetime;
inline uintptr_t* native_global{};
inline void* enqueue_original{};
inline void* destroy_original{};

// Covers the scheduler and the currently observed sort, worker and world
// callbacks. Callers also need a completed driver boundary and object leases.
template<class Operation>
SchedulerLifetime::Result WithObservedWritersIdle(SchedulerLifetime::MutexOps mutex,
        const SchedulerLifetime::Binding* expected,Operation&& operation){
    ActivityGate::TryRead sort(JStarsRollback::sort_access);
    if(!sort)return SchedulerLifetime::Result::Busy;
    ActivityGate::TryRead workers(JStarsRollback::worker_access);
    if(!workers)return SchedulerLifetime::Result::Busy;
    ActivityGate::TryRead world(JStarsRollback::world_access);
    if(!world)return SchedulerLifetime::Result::Busy;
    return lifetime.WithIdleQueue(native_global,mutex,expected,std::forward<Operation>(operation));
}

inline uintptr_t* __attribute__((sysv_abi)) Publish(void* manager){
    lifetime.Publish(native_global,reinterpret_cast<uintptr_t>(manager));
    return native_global;
}
inline uintptr_t __attribute__((sysv_abi)) Destroy(void* manager){
    ActivityGate::NativeCall retiring(lifetime.operations);
    lifetime.Retire(reinterpret_cast<uintptr_t>(manager));
    using Function=uintptr_t(__attribute__((sysv_abi)) *)(void*);
    return JStarsGuest::Cast<Function>(destroy_original)(manager);
}
inline uint64_t __attribute__((sysv_abi)) Enqueue(void* manager,void* job,int wait){
    ActivityGate::NativeCall submitting(lifetime.operations);
    using Function=uint64_t(__attribute__((sysv_abi)) *)(void*,void*,int);
    return JStarsGuest::Cast<Function>(enqueue_original)(manager,job,wait);
}
struct Descriptor { uint32_t state,padding; void* job; uint32_t serial,tail; };
static_assert(sizeof(Descriptor)==0x18 && offsetof(Descriptor,job)==8);
inline void __attribute__((sysv_abi)) Execute(Descriptor* descriptor){
    ActivityGate::NativeCall running(lifetime.operations);
    descriptor->state=2;
    using Job=void(__attribute__((sysv_abi)) *)(void*);
    Job* table;
    std::memcpy(&table,descriptor->job,sizeof(table));
    table[0](descriptor->job);
    descriptor->state=0;
}

inline void Prepare(uintptr_t base,size_t size){
    using JStarsMods::Hex;
    using JStarsMods::Patch;
    using JStarsMods::Require;
    Require(!native_global && size>=0x81f398+sizeof(uintptr_t),"invalid rollback scheduler module");
    auto [enqueue,trampoline]=assembly::PrepareSubmit(base,size,0x34d3e0,
        "554889e54157415641554154534883ec18",17,JStarsGuest::Address(&Enqueue),
        "rollback:scheduler-enqueue");
    auto entry=[&](size_t rva,const char* name,const char* hex){
        auto bytes=Hex(hex);
        assembly::RequireCode(base,size,rva,bytes);
        return Patch{name,rva,bytes,std::vector<unsigned char>(bytes.size(),0x90)};
    };
    auto setter=entry(0x371500,"rollback:scheduler-publish","488d0591de4a00488938c30f1f440000");
    assembly::WriteJump(setter.after.data(),JStarsGuest::Address(&Publish));
    auto destructor=entry(0x34e1b0,"rollback:scheduler-retire","554889e553504889fb488d0580984800");
    assembly::WriteJump(destructor.after.data(),JStarsGuest::Address(&Destroy));
    // Relocate the original RIP-relative vtable address in the destructor.
    std::vector<unsigned char> body(destructor.before.begin(),destructor.before.begin()+9);
    body.push_back(0x48);body.push_back(0xb8);
    const uintptr_t vtable=base+0x7d7a40;
    const auto position=body.size();
    body.resize(position+sizeof(vtable)+assembly::JumpSize);
    std::memcpy(body.data()+position,&vtable,sizeof(vtable));
    assembly::WriteJump(body.data()+position+sizeof(vtable),base+destructor.rva+destructor.before.size());
    auto destroy_bridge=assembly::SealCode(body);
    auto worker=entry(0x34db38,"rollback:scheduler-job","c70302000000488b7b08488b07ff10c70300000000");
    // Native RSP is already aligned for this call, and RBX owns the descriptor.
    const auto call=Hex("4889dfff1502000000eb08");
    std::copy(call.begin(),call.end(),worker.after.begin());
    const auto target=JStarsGuest::Address(&Execute);
    std::memcpy(worker.after.data()+call.size(),&target,sizeof(target));
    auto& plan=JStarsMods::plan.patches;
    plan.reserve(plan.size()+4);
    plan.push_back(std::move(enqueue));plan.push_back(std::move(setter));
    plan.push_back(std::move(destructor));plan.push_back(std::move(worker));
    native_global=reinterpret_cast<uintptr_t*>(base+0x81f398);
    enqueue_original=trampoline.release();
    destroy_original=destroy_bridge.release();
}
}
