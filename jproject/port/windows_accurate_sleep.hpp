// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdio>

namespace JStarsWindowsTiming {
using Nanoseconds=std::chrono::nanoseconds;
inline constexpr DWORD HighResolutionTimer=0x00000002; // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
struct NativeApi {
    using Clock=std::chrono::steady_clock;
    static auto Now(){return Clock::now();}
    static HANDLE Create(DWORD flags){return CreateWaitableTimerExW(nullptr,nullptr,flags,TIMER_ALL_ACCESS);}
    static bool Arm(HANDLE timer,LARGE_INTEGER due){return SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)!=FALSE;}
    static DWORD Wait(HANDLE timer,bool interruptible){return WaitForSingleObjectEx(timer,INFINITE,interruptible);}
    static void Cancel(HANDLE timer){CancelWaitableTimer(timer);}
    static void Close(HANDLE timer){CloseHandle(timer);}
    static void Created(bool high){
        static std::atomic<bool> reported_high{},reported_fallback{};
        if(!(high?reported_high:reported_fallback).exchange(true,std::memory_order_relaxed))
            std::fprintf(stderr,"JSTARS_TIMING Windows waitable sleep=%s reusable=1\n",high?"high-resolution":"normal-fallback");
    }
};

// One auto-reset timer per host thread. Alertable waits can run a guest APC
// that sleeps recursively; that nested invocation gets an independent timer.
template<class Api=NativeApi> class ThreadTimer {
    HANDLE handle{};
    bool active{};
    void Reset(){if(handle){Api::Close(handle);handle=nullptr;}}
    bool Ensure(){
        if(handle)return true;
        handle=Api::Create(HighResolutionTimer);
        if(handle){Api::Created(true);return true;}
        // Older Windows versions can reject the high-resolution creation flag.
        handle=Api::Create(0);
        if(handle)Api::Created(false);
        return handle!=nullptr;
    }
public:
    ThreadTimer()=default;
    ThreadTimer(const ThreadTimer&)=delete;
    ThreadTimer& operator=(const ThreadTimer&)=delete;
    ~ThreadTimer(){Reset();}
    bool SleepFor(Nanoseconds duration,Nanoseconds* remaining,bool interruptible){
        if(duration.count()<=0){if(remaining)*remaining=Nanoseconds::zero();return true;}
        if(active){ThreadTimer nested;return nested.SleepFor(duration,remaining,interruptible);}
        struct Use {bool& active;~Use(){active=false;}} use{active};active=true;
        const auto begin=Api::Now();
        const auto finish=[&](bool complete){
            if(remaining){
                const auto elapsed=std::chrono::duration_cast<Nanoseconds>(Api::Now()-begin);
                *remaining=duration>elapsed?duration-elapsed:Nanoseconds::zero();
            }
            return complete;
        };
        if(!Ensure())return finish(false);
        // Relative due times use negative 100 ns units. Round upward so a
        // positive sub-100ns duration never turns into an absolute deadline.
        const auto ticks=duration.count()/100+(duration.count()%100!=0);
        const LARGE_INTEGER due{.QuadPart=-ticks};
        if(!Api::Arm(handle,due)){Reset();return finish(false);}
        const DWORD result=Api::Wait(handle,interruptible);
        if(result!=WAIT_OBJECT_0)Api::Cancel(handle);
        if(result==WAIT_FAILED)Reset();
        return finish(result==WAIT_OBJECT_0);
    }
};
inline bool Sleep(Nanoseconds duration,Nanoseconds* remaining,bool interruptible){
    thread_local ThreadTimer<> timer;
    return timer.SleepFor(duration,remaining,interruptible);
}
}
