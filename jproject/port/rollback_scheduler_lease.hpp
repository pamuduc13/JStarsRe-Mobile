// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_sort_access.hpp"
#include <cstddef>
#include <cstring>
#include <limits>
#include <mutex>
#include <utility>

namespace JStarsRollback {
// A lease covers only the title's CPU job manager. The caller supplies the
// native trylock/unlock pair and runs on the battle thread between ticks.
class SchedulerLifetime {
public:
    struct Binding {
        uintptr_t manager{}, pool{};
        uint64_t generation{};
        uint32_t count{};
        bool operator==(const Binding&) const = default;
    };
    struct MutexOps {
        bool (*try_lock)(void*) noexcept;
        void (*unlock)(void*) noexcept;
    };
    enum class Result { Ready, Busy, Pending, Unavailable, Replaced };
    ActivityGate operations;
private:
    std::mutex publications_;
    uintptr_t manager_{};
    uint64_t generation_{};

    template<class T> static T Field(uintptr_t base,size_t offset) noexcept {
        T result;
        std::memcpy(&result,reinterpret_cast<const void*>(base+offset),sizeof(result));
        return result;
    }
public:
    // Guest setter and destructor are the only callers. Synchronize the real
    // global store with our generation, including reuse of the same address.
    void Publish(uintptr_t* native_global,uintptr_t manager) {
        ActivityGate::NativeCall operation(operations);
        std::lock_guard lock(publications_);
        *native_global=manager;
        manager_=manager;
        if(generation_!=std::numeric_limits<uint64_t>::max())++generation_;
    }
    void Retire(uintptr_t manager) {
        ActivityGate::NativeCall operation(operations);
        std::lock_guard lock(publications_);
        if(manager_==manager)manager_=0;
        // The original destructor leaves its singleton pointer in place.
    }
    template<class Operation>
    Result WithIdleQueue(const uintptr_t* native_global,MutexOps mutex,
                         const Binding* expected,Operation&& bounded_operation) {
        ActivityGate::TryRead lease(operations);
        if(!lease)return Result::Busy;
        if(!native_global || !manager_ || *native_global!=manager_ ||
           generation_==std::numeric_limits<uint64_t>::max())return Result::Unavailable;
        auto* field=reinterpret_cast<void*>(manager_+0x28);
        if(!mutex.try_lock(field))return Result::Busy;
        struct Unlock {
            MutexOps ops;
            void* field;
            ~Unlock(){ops.unlock(field);}
        } unlock{mutex,field};
        const Binding current{manager_,Field<uintptr_t>(manager_,0x30),generation_,
                              Field<uint32_t>(manager_,0x38)};
        if(expected && *expected!=current)return Result::Replaced;
        constexpr size_t stride=0x18;
        if(!current.pool || current.pool%alignof(uintptr_t) || !current.count || current.count>1024 ||
           current.pool>UINTPTR_MAX-stride*current.count)return Result::Unavailable;
        for(size_t i=0;i<current.count;++i){
            const auto state=Field<uint32_t>(current.pool,i*stride);
            if(state>2)return Result::Unavailable;
            if(state)return Result::Pending;
        }
        std::forward<Operation>(bounded_operation)(current);
        return Result::Ready;
    }
};
}
