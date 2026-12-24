// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "frame_rate.hpp"
#include "rollback_snapshot.hpp"
#include <cstring>

namespace JStarsRollback {

// The original battle driver and clock read these bits from the same scene
// word. The rest of that word belongs to other scene and presentation users.
class MatchSceneGateDomain final : public StateDomain {
    uint32_t id_;
    uint8_t* flags_;
    std::function<bool()> lifetime_;

    uint32_t Read()const noexcept{
        uint32_t word;
        std::memcpy(&word,flags_,sizeof(word));
        return word;
    }
public:
    static constexpr uint32_t Mask=0x35;
    MatchSceneGateDomain(uint32_t id,std::span<uint8_t> flags,std::function<bool()> lifetime):
        id_(id),flags_(flags.data()),lifetime_(std::move(lifetime)){
        if(!id_||!flags_||flags.size()<4||uintptr_t(flags_)>UINTPTR_MAX-4||!Stable())
            throw std::invalid_argument("battle scene gate binding");
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 1;}
    size_t Size()const noexcept override{return 4;}
    bool Stable()const noexcept override{
        try{return lifetime_&&lifetime_();}catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes payload;payload.reserve(Size());AppendCapture(payload);return payload;
    }
    void AppendCapture(Bytes& payload)const override{Put32(payload,Read()&Mask);}
    bool Validate(std::span<const uint8_t> payload)const noexcept override{
        return payload.size()==Size()&&(Get32(payload)&~Mask)==0;
    }
    void Apply(std::span<const uint8_t> payload)noexcept override{
        const auto updated=(Read()&~Mask)|Get32(payload);
        std::memcpy(flags_,&updated,sizeof(updated));
    }
};

// Native component 15 time budget, elapsed/remaining values, and the two
// result words and two event bits published by its timeout path. Bind only
// after proving that the current scene owns all three allocations. Other
// scene flags, rule state, and presentation callbacks are outside this domain.
class MatchClockDomain final : public StateDomain {
public:
    static constexpr size_t ClockExtent = 0x68;
    using Payload = std::array<uint8_t, 84>;

private:
    static constexpr uintptr_t ClockVtable = 0x7b99f0;
    static constexpr size_t TimerTicks = 0x60;
    static constexpr uint32_t TimeoutNotifications = (1u << 1) | (1u << 2);
    static constexpr std::array<size_t, 16> ClockWords = {
        0x18, 0x1c, 0x20, 0x24, 0x28, 0x2c,
        0x30, 0x34, 0x38, 0x3c, 0x40,
        0x48, 0x4c, 0x50, 0x54, 0x58,
    };
    uint32_t id_;
    unsigned hz_;
    uintptr_t base_;
    std::span<uint8_t> clock_, result_, notifications_;
    std::function<bool()> lifetime_;

    static bool ValidRange(std::span<uint8_t> bytes) noexcept {
        const auto start = reinterpret_cast<uintptr_t>(bytes.data());
        return start != 0 && start <= std::numeric_limits<uintptr_t>::max() - bytes.size();
    }

    static bool Overlap(std::span<uint8_t> a, std::span<uint8_t> b) noexcept {
        const auto x = reinterpret_cast<uintptr_t>(a.data());
        const auto y = reinterpret_cast<uintptr_t>(b.data());
        return x < y + b.size() && y < x + a.size();
    }

    template<class T>
    static T Read(std::span<const uint8_t> bytes, size_t offset) noexcept {
        T value;
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        return value;
    }

    template<class T>
    static void Write(std::span<uint8_t> bytes, size_t offset, T value) noexcept {
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
    }

public:
    MatchClockDomain(uint32_t id, unsigned hz, uintptr_t base, std::span<uint8_t> clock,
                     std::span<uint8_t> result, std::span<uint8_t> notifications,
                     std::function<bool()> lifetime)
        : id_(id), hz_(hz), base_(base), lifetime_(std::move(lifetime)) {
        if (!id_ || !base_ || base_ > std::numeric_limits<uintptr_t>::max() - ClockVtable ||
            (hz_ != 30 && hz_ != 60) || clock.size() < ClockExtent ||
            result.size() < 8 || notifications.size() < 4 || !lifetime_) {
            throw std::invalid_argument("match clock binding");
        }
        clock_ = clock.first(ClockExtent);
        result_ = result.first(8);
        notifications_ = notifications.first(4);
        if (!ValidRange(clock_) || !ValidRange(result_) || !ValidRange(notifications_) ||
            Overlap(clock_, result_) || Overlap(clock_, notifications_) ||
            Overlap(result_, notifications_) || !Stable()) {
            throw std::invalid_argument("match clock ownership");
        }
    }

    uint32_t Id() const noexcept override { return id_; }
    uint32_t Version() const noexcept override { return 1; }
    size_t Size() const noexcept override { return Payload{}.size(); }

    bool Stable() const noexcept override {
        try {
            return lifetime_() && JStarsRate::mode == static_cast<int>(hz_) &&
                Read<uintptr_t>(clock_, 0) == base_ + ClockVtable &&
                Read<uint32_t>(clock_, 8) == 15;
        } catch (...) {
            return false;
        }
    }

    // Shared allocation-free codec. The read-only observer supplies local
    // copies while the existing domain supplies its validated fixture binding.
    static Payload Encode(std::span<const uint8_t, ClockExtent> clock, uint32_t result,
                          uint32_t team_result, uint32_t notifications) noexcept {
        static_assert(Payload{}.size() == ClockWords.size() * 4 + 8 + 12);
        Payload bytes{};
        size_t next = 0;
        auto put = [&](uint64_t value, unsigned width) {
            for (unsigned byte = width; byte > 0; --byte)
                bytes[next++] = uint8_t(value >> ((byte - 1) * 8));
        };
        for (const auto offset : ClockWords) put(Read<uint32_t>(clock, offset), 4);
        put(Read<uint64_t>(clock, TimerTicks), 8);
        put(result, 4);
        put(team_result, 4);
        put(notifications & TimeoutNotifications, 4);
        return bytes;
    }

    Bytes Capture() const override {
        Bytes bytes;
        bytes.reserve(Size());
        AppendCapture(bytes);
        return bytes;
    }

    void AppendCapture(Bytes& bytes) const override {
        const auto payload = Encode(std::span<const uint8_t, ClockExtent>{clock_.data(), ClockExtent},
            Read<uint32_t>(result_, 0), Read<uint32_t>(result_, 4), Read<uint32_t>(notifications_, 0));
        bytes.insert(bytes.end(),payload.begin(),payload.end());
    }

    bool Validate(std::span<const uint8_t> bytes) const noexcept override {
        constexpr size_t UnlimitedWord = 5 * 4;
        return bytes.size() == Size() && Get32(bytes.subspan(UnlimitedWord)) <= 1 &&
            (Get32(bytes.last(4)) & ~TimeoutNotifications) == 0;
    }

    void Apply(std::span<const uint8_t> bytes) noexcept override {
        for (const auto offset : ClockWords) {
            Write(clock_, offset, Get32(bytes));
            bytes = bytes.subspan(4);
        }
        Write(clock_, TimerTicks, Get64(bytes));
        Write(result_, 0, Get32(bytes.subspan(8)));
        Write(result_, 4, Get32(bytes.subspan(12)));
        const auto other_notifications = Read<uint32_t>(notifications_, 0) & ~TimeoutNotifications;
        Write(notifications_, 0, other_notifications | Get32(bytes.subspan(16)));
    }
};

} // namespace JStarsRollback
