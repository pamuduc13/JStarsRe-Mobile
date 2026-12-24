// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <stop_token>

namespace JStarsVideoPacing {
inline std::atomic<bool> primary_fifo{false};
inline void SetPrimaryFifo(bool fifo) {
    primary_fifo.store(fifo, std::memory_order_release);
}
inline bool LateSlotAllowed(int rate,int flip_rate,bool open,bool opening_movie,bool delivered) {
    return rate==60&&flip_rate==0&&open&&!opening_movie&&!delivered;
}

// Acquiring a FIFO image can block for an entire display refresh. During
// active 60 Hz play, give the guest's next fresh frame that refresh instead
// of spending it on an overlay redraw. A genuinely idle guest still gets
// periodic redraws so that host-side controls remain responsive.
struct FifoRedrawBudget {
    static constexpr unsigned IdleTicks = 6;
    unsigned empty_ticks{};

    bool Allow(bool prioritize_fresh) const {
        return !prioritize_fresh || empty_ticks >= IdleTicks;
    }
    void Redrawn() { empty_ticks = 0; }
    void Observe(bool prioritize_fresh, bool fresh) {
        if (!prioritize_fresh || fresh) empty_ticks = 0;
        else if (empty_ticks < IdleTicks) ++empty_ticks;
    }
};

// Queue ownership remains in VideoOutDriver. This signal only wakes its
// existing presentation thread; it never reads or presents a guest buffer.
class RequestSignal {
    std::mutex mutex;
    std::condition_variable_any changed;
    uint64_t generation{};
public:
    using Clock=std::chrono::steady_clock;
    void Notify() {
        {std::lock_guard lock(mutex);++generation;}
        changed.notify_all();
    }
    uint64_t Generation() {std::lock_guard lock(mutex);return generation;}
    bool WaitUntil(Clock::time_point deadline,uint64_t seen,std::stop_token stop) {
        std::unique_lock lock(mutex);
        return changed.wait_until(lock,stop,deadline,[&]{return generation!=seen;});
    }
    template<class Receive,class Eligible>
    auto ReceiveUntil(Clock::time_point deadline,std::stop_token stop,Receive&& receive,Eligible&& eligible) {
        using Request=decltype(receive());
        while(!stop.stop_requested()&&eligible()&&Clock::now()<deadline){
            // Take the generation BEFORE checking the queue. A producer that
            // enqueues between receive() and the wait cannot lose its wakeup.
            const auto seen=Generation();
            if(auto request=receive())return request;
            if(!WaitUntil(deadline,seen,stop))break;
        }
        return Request{};
    }
};
inline RequestSignal requests_ready;
}
