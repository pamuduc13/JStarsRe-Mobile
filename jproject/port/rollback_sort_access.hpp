// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <exception>

namespace JStarsRollback {
// Sort producers, consumers and callbacks can nest or run concurrently. The
// driver can only take the exclusive side immediately. While holding it, use
// bounded host-side memory reads and never call a guest routine or wait for a job.
class ActivityGate {
    static constexpr uint32_t Exclusive = uint32_t{1} << 31;
    std::atomic<uint32_t> state_{};
public:
    bool Occupied() const noexcept { return state_.load(std::memory_order_acquire)!=0; }

    class NativeCall {
        ActivityGate& gate_;
    public:
        explicit NativeCall(ActivityGate& gate) noexcept : gate_(gate) {
            auto count = gate_.state_.load(std::memory_order_relaxed);
            for (;;) {
                if (count == Exclusive) {
                    gate_.state_.wait(Exclusive, std::memory_order_relaxed);
                    count = gate_.state_.load(std::memory_order_relaxed);
                } else {
                    if (count == Exclusive - 1) std::terminate();
                    if (gate_.state_.compare_exchange_weak(count, count + 1, std::memory_order_acquire)) return;
                }
            }
        }
        NativeCall(const NativeCall&) = delete;
        ~NativeCall() { gate_.state_.fetch_sub(1, std::memory_order_release); }
    };

    class TryRead {
        friend class ActivityGate;
        inline static thread_local const TryRead* top_{};
        ActivityGate& gate_;
        const TryRead* parent_{};
        bool acquired_;
    public:
        explicit TryRead(ActivityGate& gate) noexcept : gate_(gate) {
            uint32_t empty = 0;
            acquired_ = gate_.state_.compare_exchange_strong(empty, Exclusive, std::memory_order_acquire);
            if(acquired_){
                parent_=top_;
                top_=this;
            }
        }
        TryRead(const TryRead&) = delete;
        explicit operator bool() const noexcept { return acquired_; }
        ~TryRead() {
            if (acquired_) {
                if(top_!=this)std::terminate();
                top_=parent_;
                gate_.state_.store(0, std::memory_order_release);
                gate_.state_.notify_all();
            }
        }
    };
    bool HeldExclusivelyByCaller() const noexcept {
        for(auto* read=TryRead::top_;read;read=read->parent_)
            if(&read->gate_==this)return true;
        return false;
    }
};

// Only the private diagnostic installs these native wrappers. A job waiting
// in the queue between producer and callback still needs scheduler exclusion.
inline ActivityGate sort_access, worker_access, world_access;
}
