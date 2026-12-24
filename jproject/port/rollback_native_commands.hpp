// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_session.hpp"
#include <atomic>
#include <bit>
#include <cstring>
#include <mutex>

namespace JStarsRollback::NativeCommands {
using Sources = std::array<int, 2>;
struct Word {
    uint32_t buttons;
    uint8_t lx, ly, rx, ry;
    Pad ToPad() const noexcept { return {buttons, lx, ly, rx, ry}; }
    static Word From(const Pad& p) noexcept { return {p.buttons, p.lx, p.ly, p.rx, p.ry}; }
};
static_assert(sizeof(Word) == 8);

struct Packet {
    Word word;
    uint32_t flags;
    static Packet From(const Pad& pad)noexcept{return {Word::From(pad),pad.native_flags};}
    Pad ToPad()const noexcept{
        auto pad=word.ToPad();
        pad.native_flags=flags;
        return pad;
    }
};
static_assert(sizeof(Packet)==12);

// Source is the native synchronized participant carried through a tag.
// Controller number, actor ID, displayed side and packet cache index can differ.
class TickInputs {
    inline static thread_local TickInputs* current_{};
    TickInputs* previous_;
    Sources sources_;
    Inputs inputs_;
    unsigned observed_{};
    bool valid_;
public:
    TickInputs(Sources sources, const Inputs& inputs) noexcept
        : previous_(current_), sources_(sources), inputs_(inputs),
          valid_(!previous_ && sources[0] >= 0 && sources[0] < 4 &&
                 sources[1] >= 0 && sources[1] < 4 && sources[0] != sources[1]) {
        if (previous_) previous_->valid_ = false;
        current_ = this;
    }
    ~TickInputs() { current_ = previous_; }
    TickInputs(const TickInputs&) = delete;
    TickInputs& operator=(const TickInputs&) = delete;
    bool Valid() const noexcept { return valid_; }
    unsigned Observed() const noexcept { return observed_; }
    static bool Bound() noexcept { return current_ != nullptr; }
    static Word Read(int source, const void* native) noexcept {
        if (auto* tick = current_; tick && tick->valid_) {
            for (unsigned slot = 0; slot < 2; ++slot) {
                if (tick->sources_[slot] == source) {
                    tick->observed_ |= 1u << slot;
                    return Word::From(tick->inputs_[slot]);
                }
            }
            tick->valid_ = false;
        }
        Word original;
        std::memcpy(&original, native, sizeof(original));
        return original;
    }
};

// Keep short presses across presentation pauses. A retransmission of the
// same native command frame never contributes a second battle tick. Epoch
// tickets are taken before native mapping so an old callback cannot write to
// the next battle even if the title recycles its network manager.
class LocalInputQueue {
    static constexpr size_t Capacity = 128;
    std::atomic<uint64_t> epoch_{};
    uint64_t last_epoch_{};
    std::mutex mutex_;
    std::array<Pad, Capacity> pads_{};
    std::optional<uint32_t> last_frame_;
    size_t first_{}, count_{};
    bool overflow_{};
public:
    uint64_t Begin() {
        std::lock_guard guard(mutex_);
        if (epoch_ || last_epoch_ == UINT64_MAX) return 0;
        count_ = first_ = 0;
        overflow_ = false;
        last_frame_.reset();
        epoch_ = ++last_epoch_;
        return last_epoch_;
    }
    uint64_t Ticket() const noexcept { return epoch_.load(std::memory_order_acquire); }
    void End(uint64_t epoch) {
        std::lock_guard guard(mutex_);
        if (epoch == epoch_) epoch_ = 0;
    }
    void Publish(uint64_t epoch, uint32_t frame, Packet packet) {
        if (!epoch) return;
        std::lock_guard guard(mutex_);
        if (epoch != epoch_ || overflow_) return;
        if (last_frame_) {
            const uint32_t delta = frame - *last_frame_;
            if (!delta || delta > INT32_MAX) return;
        }
        if (count_ == Capacity) { overflow_ = true; return; }
        last_frame_ = frame;
        pads_[(first_ + count_) % Capacity] = packet.ToPad();
        ++count_;
    }
    std::optional<Pad> Peek(uint64_t epoch) {
        std::lock_guard guard(mutex_);
        if (!epoch || epoch != epoch_ || !count_ || overflow_) return {};
        return pads_[first_];
    }
    bool Consume(uint64_t epoch) {
        std::lock_guard guard(mutex_);
        if (!epoch || epoch != epoch_ || !count_ || overflow_) return false;
        first_ = (first_ + 1) % Capacity;
        --count_;
        return true;
    }
    bool Failed(uint64_t epoch) {
        std::lock_guard guard(mutex_);
        return !epoch || epoch != epoch_ || overflow_;
    }
};

// Accepted native submissions count independently of simulation ticks.
// Hold their original ordinal until the battle driver admits that packet.
class LiveLocalInput {
public:
    struct Entry {
        uint32_t frame;
        Pad pad;
        bool operator==(const Entry&) const = default;
    };

private:
    static constexpr size_t Capacity=128;
    std::mutex mutex_;
    std::atomic<uint64_t> epoch_{};
    uint64_t last_epoch_{};
    std::array<Entry,Capacity> entries_{};
    std::optional<Entry> last_;
    size_t first_{},count_{};
    bool failed_{};

    bool Ready(uint64_t epoch) const noexcept {return epoch&&epoch==epoch_&&!failed_;}
    void Pop() noexcept {
        first_=(first_+1)%Capacity;
        --count_;
    }

public:
    uint64_t Reset() noexcept {
        std::lock_guard guard(mutex_);
        first_=count_=0;
        last_.reset();
        failed_=false;
        epoch_=last_epoch_==UINT64_MAX?0:++last_epoch_;
        return epoch_;
    }
    uint64_t Ticket() const noexcept {return epoch_.load(std::memory_order_acquire);}
    void End(uint64_t epoch) noexcept {
        std::lock_guard guard(mutex_);
        if(epoch==epoch_)epoch_=0;
    }
    void Publish(uint64_t epoch,uint32_t frame,Packet packet) noexcept {
        if(!epoch)return;
        std::lock_guard guard(mutex_);
        if(!Ready(epoch))return;
        const Entry next{frame,packet.ToPad()};
        if(last_&&last_->frame==frame){
            failed_=*last_!=next;
            return;
        }
        if((last_&&last_->frame+uint32_t{1}!=frame)||count_==Capacity){
            failed_=true;
            return;
        }
        entries_[(first_+count_)%Capacity]=next;
        last_=next;
        ++count_;
    }
    std::optional<Entry> Peek(uint64_t epoch) noexcept {
        std::lock_guard guard(mutex_);
        if(!Ready(epoch)||!count_)return {};
        return entries_[first_];
    }
    std::optional<Entry> Peek(uint64_t epoch,uint32_t expected) noexcept {
        const auto input=Peek(epoch);
        return input&&input->frame==expected?input:std::nullopt;
    }
    size_t DiscardBefore(uint64_t epoch,uint32_t expected) noexcept {
        std::lock_guard guard(mutex_);
        if(!Ready(epoch))return 0;
        size_t discarded{};
        while(count_){
            const auto delta=expected-entries_[first_].frame;
            if(!delta||delta>INT32_MAX)break;
            Pop();
            ++discarded;
        }
        return discarded;
    }
    bool Consume(uint64_t epoch,uint32_t expected) noexcept {
        std::lock_guard guard(mutex_);
        if(!Ready(epoch)||!count_||entries_[first_].frame!=expected)return false;
        Pop();
        return true;
    }
    bool Failed(uint64_t epoch) noexcept {
        std::lock_guard guard(mutex_);
        return !Ready(epoch);
    }
};
}
