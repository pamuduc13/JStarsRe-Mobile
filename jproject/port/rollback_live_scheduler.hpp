// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_scheduler_hooks.hpp"
#include "online_compatibility.hpp"
#include "gameplay_route.hpp"
#include "core/libraries/kernel/threads.h"

namespace JStarsRollbackScheduler {
template<class Operation> SchedulerLifetime::Result WithIdleQueue(
    const SchedulerLifetime::Binding* expected,Operation&& bounded_operation){
    using namespace Libraries::Kernel;
    if(!g_curthread)return SchedulerLifetime::Result::Unavailable;
    const SchedulerLifetime::MutexOps native{
        [](void* address) noexcept {
            auto* mutex=static_cast<PthreadMutexT*>(address);
            // The manager's constructor initialized this named mutex before
            // publishing the singleton. Never lazily initialize a stale field.
            return reinterpret_cast<uintptr_t>(*mutex)>1 && posix_pthread_mutex_trylock(mutex)==0;
        },
        [](void* address) noexcept {
            if(posix_pthread_mutex_unlock(static_cast<PthreadMutexT*>(address))!=0)std::terminate();
        },
    };
    return WithObservedWritersIdle(native,expected,std::forward<Operation>(bounded_operation));
}
}
