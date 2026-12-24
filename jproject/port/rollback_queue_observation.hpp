// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_clock_hooks.hpp"

namespace JStarsRollbackQueue {
inline constexpr size_t ManagerGlobal=0x81f398, MaxSlots=1024;
enum class Status : uint8_t { NotSampled, Unavailable, Unsupported, Changed, Observed };
struct Sample {
    Status status{};
    uint32_t slots{},queued{},running{};
};
struct Binding {
    uintptr_t manager{},pool{};
    uint32_t serial{},count{};
    bool operator==(const Binding&) const = default;
};
inline bool Resolve(uintptr_t base, Binding& binding) noexcept {
    using JStarsRollbackClockHooks::Detail::Fetch;
    return Fetch(base,ManagerGlobal,binding.manager) && binding.manager &&
           Fetch(binding.manager,0x20,binding.serial) && Fetch(binding.manager,0x30,binding.pool) &&
           Fetch(binding.manager,0x38,binding.count);
}

// A bounded observation of scheduler state, never an admission lock. Workers
// may complete between descriptor reads, even when the enqueue serial matches.
inline Sample Observe(uintptr_t base) noexcept {
    Binding before{},after{};
    if (!Resolve(base,before)) return {Status::Unavailable};
    if (!before.pool || before.pool%8 || !before.count || before.count>MaxSlots)
        return {Status::Unsupported};
    struct Descriptor { uint32_t state,padding; uint64_t job; uint32_t serial,tail; };
    static_assert(sizeof(Descriptor)==0x18);
    std::array<Descriptor,128> chunk;
    Sample result{Status::Observed,before.count};
    for (size_t slot=0;slot<before.count;slot+=chunk.size()) {
        const auto length=std::min<size_t>(chunk.size(),before.count-slot);
        if (!JStarsRollbackClockHooks::Detail::FetchBytes(before.pool,slot*sizeof(Descriptor),
                chunk.data(),length*sizeof(Descriptor))) return {Status::Unavailable};
        for (const auto& item:std::span(chunk).first(length)) {
            if (item.state>2) return {Status::Unsupported};
            result.queued+=item.state==1;
            result.running+=item.state==2;
        }
    }
    if (!Resolve(base,after) || after!=before) return {Status::Changed};
    return result;
}
}
