// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_snapshot.hpp"
#include <bit>
#include <cmath>
#include <cstring>

namespace JStarsRollback {

// The embedded three-entry timed target list at projectile +0x150.
// Its owner must witness the projectile allocation and its logical identity.
// Projectile creation, destruction, motion and authored assets are separate.
class ProjectileRepeatDomain final : public StateDomain {
    static constexpr size_t Count = 3;
    static constexpr size_t NodeStart = 0x40, NodeStride = 0x18;
    static constexpr size_t RecordStart = 0x88, RecordStride = 0x28;
    static constexpr size_t RecordBytes = 24, HeaderBytes = 8;
    static constexpr std::array<size_t, 6> Fields{0, 0x10, 0x14, 0x18, 0x1c, 0x20};
    using Order = std::array<uint8_t, Count>;

    uint32_t id_, projectile_;
    uintptr_t image_;
    std::span<uint8_t> list_;
    std::function<bool()> live_;
    std::array<uint32_t,24> targets_{};
    size_t target_count_{};

    template<class T> T Read(size_t at) const noexcept {
        T value;
        std::memcpy(&value, list_.data() + at, sizeof(value));
        return value;
    }
    template<class T> void Write(size_t at, T value) noexcept {
        std::memcpy(list_.data() + at, &value, sizeof(value));
    }
    static size_t Node(size_t slot) noexcept { return NodeStart + slot * NodeStride; }
    static size_t Record(size_t slot) noexcept { return RecordStart + slot * RecordStride; }
    uintptr_t Address(size_t at) const noexcept { return uintptr_t(list_.data()) + at; }

    bool ReadChain(size_t first, size_t length, std::span<uint8_t> order, unsigned& seen) const noexcept {
        auto address = Read<uintptr_t>(first);
        uintptr_t previous{};
        for (size_t i = 0; i < length; ++i) {
            const auto offset = address - Address(NodeStart);
            if (offset >= Count * NodeStride || offset % NodeStride) return false;
            const auto slot = offset / NodeStride;
            if (seen & (1u << slot) || Read<uintptr_t>(Node(slot)) != previous) return false;
            seen |= 1u << slot;
            order[i] = uint8_t(slot);
            previous = address;
            address = Read<uintptr_t>(Node(slot) + 8);
        }
        return !address && Read<uintptr_t>(first + 8) == previous;
    }

    bool Inspect(Order& order, uint32_t& active) const noexcept {
        if (Read<uintptr_t>(0) != image_ + 0x7b0cb0 || Read<uintptr_t>(8) != image_ + 0x7b0cd0)
            return false;
        for (size_t slot = 0; slot < Count; ++slot) {
            if (Read<uintptr_t>(Node(slot) + 0x10) != Address(Record(slot)) ||
                Read<uintptr_t>(Record(slot) + 8) != image_ + 0x7d4740) return false;
        }
        active = Read<uint32_t>(0x20);
        if (active > Count || Read<uint32_t>(0x38) != Count - active) return false;
        unsigned seen{};
        return ReadChain(0x10, active, std::span(order).first(active), seen) &&
               ReadChain(0x28, Count - active, std::span(order).subspan(active), seen);
    }

    void ApplyChain(size_t first, std::span<const uint8_t> order) noexcept {
        Write(first, order.empty() ? uintptr_t{} : Address(Node(order.front())));
        Write(first + 8, order.empty() ? uintptr_t{} : Address(Node(order.back())));
        Write(first + 0x10, uint32_t(order.size()));
        for (size_t i = 0; i < order.size(); ++i) {
            Write(Node(order[i]), i ? Address(Node(order[i - 1])) : uintptr_t{});
            Write(Node(order[i]) + 8, i + 1 < order.size() ? Address(Node(order[i + 1])) : uintptr_t{});
        }
    }

public:
    static constexpr size_t Extent = 0x100;
    ProjectileRepeatDomain(uint32_t id, uint32_t projectile, uintptr_t image, std::span<uint8_t> list,
                           std::function<bool()> live,std::span<const int> targets={})
        : id_(id), projectile_(projectile), image_(image), list_(list), live_(std::move(live)) {
        if (!id_ || !image_ || image_ > UINTPTR_MAX - 0x7d4740 || !list_.data() ||
            uintptr_t(list_.data()) > UINTPTR_MAX - list_.size() || list_.size() != Extent || targets.size()>targets_.size() || !Stable())
            throw std::invalid_argument("projectile target-list binding");
        uint32_t seen{};
        for(const auto actor:targets){
            if(actor<0||actor>=24||(seen&(1u<<actor)))throw std::invalid_argument("projectile repeat roster");
            seen|=1u<<actor;
            targets_[target_count_++]=uint32_t(actor);
        }
    }
    uint32_t Id() const noexcept override { return id_; }
    uint32_t Version() const noexcept override { return target_count_?2:1; }
    size_t Size() const noexcept override { return HeaderBytes + Count * RecordBytes; }
    bool Stable() const noexcept override {
        try {
            Order order{};
            uint32_t active{};
            return live_ && live_() && Inspect(order, active);
        } catch (...) { return false; }
    }
    Bytes Capture() const override {
        Bytes out;
        out.reserve(Size());
        AppendCapture(out);
        return out;
    }
    void AppendCapture(Bytes& out) const override {
        Order order{};
        uint32_t active{};
        if (!Inspect(order, active)) throw std::runtime_error("projectile target-list partition changed");
        Put32(out, projectile_);
        out.push_back(uint8_t(active));
        out.insert(out.end(), order.begin(), order.end());
        for (size_t i = 0; i < Count; ++i) {
            for (size_t field : Fields){
                auto value=i<active?Read<uint32_t>(Record(order[i])+field):0;
                if(i<active&&!field&&target_count_){
                    const auto end=targets_.begin()+target_count_;
                    const auto found=std::find(targets_.begin(),end,value);
                    if(found==end)throw std::runtime_error("projectile repeat target outside roster");
                    value=uint32_t(found-targets_.begin()+1);
                }
                Put32(out,value);
            }
        }
    }
    bool Validate(std::span<const uint8_t> payload) const noexcept override {
        if (payload.size() != Size() || Get32(payload) != projectile_ || payload[4] > Count) return false;
        const size_t active = payload[4];
        unsigned seen{};
        std::array<uint32_t, Count> targets{};
        for (size_t i = 0; i < Count; ++i) {
            const auto slot = payload[5 + i];
            if (slot >= Count || seen & (1u << slot)) return false;
            seen |= 1u << slot;
            const auto record = payload.subspan(HeaderBytes + i * RecordBytes, RecordBytes);
            if (i >= active) {
                if (std::any_of(record.begin(), record.end(), [](uint8_t byte) { return byte != 0; })) return false;
                continue;
            }
            const uint32_t target = Get32(record);
            if (target > INT32_MAX || (target_count_&&(!target||target>target_count_)) || Get32(record.subspan(4)) > 2 ||
                std::find(targets.begin(), targets.begin() + i, target) != targets.begin() + i) return false;
            targets[i] = target;
            for (size_t at = 8; at < RecordBytes; at += 4)
                if (!std::isfinite(std::bit_cast<float>(Get32(record.subspan(at))))) return false;
        }
        return true;
    }
    void Apply(std::span<const uint8_t> payload) noexcept override {
        const auto order = payload.subspan(5, Count);
        const size_t active = payload[4];
        ApplyChain(0x10, order.first(active));
        ApplyChain(0x28, order.subspan(active));
        for (size_t i = 0; i < active; ++i) {
            const auto record = payload.subspan(HeaderBytes + i * RecordBytes, RecordBytes);
            for (size_t field = 0; field < Fields.size(); ++field){
                auto value=Get32(record.subspan(field*4));
                if(!field&&target_count_)value=targets_[value-1];
                Write(Record(order[i])+Fields[field],value);
            }
        }
    }
};

}
