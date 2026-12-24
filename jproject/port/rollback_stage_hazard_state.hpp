// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_snapshot.hpp"
#include <bit>
#include <cmath>
#include <cstring>

namespace JStarsRollback {

// Otokojuku's four persistent children embed their list nodes at +8. The
// controller and motion domains leave presentation handles with their owners.
class StageHazardDomain final : public StateDomain {
public:
    static constexpr size_t ControllerBytes = 0xd8, ChildBytes = 0xc0, Slots = 4;
    using Children = std::array<std::span<uint8_t>, Slots>;
    struct RequestPool {
        std::span<uint8_t> auxiliary, rows;
    };

private:
    static constexpr uintptr_t ControllerType = 0x7ae6d0, ChildType = 0x7ae7a0;
    static constexpr size_t TimerBytes = 16, PayloadBytes = TimerBytes + 1 + Slots;
    static constexpr std::array<size_t, 2> ListHeads{0x70, 0x88};
    static constexpr std::array<size_t, 4> Timers{0xa8, 0xac, 0xb0, 0xb4};
    static constexpr std::array<size_t, 14> Motion{0x80,0x84,0x88,0x8c,0x90,0x20,0x30,0x34,0x38,0x3c,
                                                  0x98,0x9c,0xa0,0xa4};
    static constexpr std::array<size_t, 6> RequestFields{0x14,0x20,0x24,0x28,0x2c,0x34};
    static constexpr size_t RowBytes=0x40, MaxRequests=32, ChildPayload=(Motion.size()+1)*4;
    using Order = std::array<uint8_t, 1 + Slots>;

    uint32_t id_;
    uintptr_t base_, parameters_;
    std::span<uint8_t> controller_;
    Children children_;
    std::function<bool()> lifetime_;
    RequestPool pool_;
    size_t requests_{};

    template <typename T>
    static T Read(const uint8_t* memory, size_t offset) noexcept {
        T word;
        std::memcpy(&word, memory + offset, sizeof(word));
        return word;
    }
    template <typename T>
    static void Write(uint8_t* memory, size_t offset, T word) noexcept {
        std::memcpy(memory + offset, &word, sizeof(word));
    }
    static bool ValidRange(std::span<uint8_t> memory) noexcept {
        const auto start = reinterpret_cast<uintptr_t>(memory.data());
        return start && !(start & 15) && start <= std::numeric_limits<uintptr_t>::max() - memory.size();
    }
    static bool Overlap(std::span<uint8_t> a, std::span<uint8_t> b) noexcept {
        const auto x = reinterpret_cast<uintptr_t>(a.data()), y = reinterpret_cast<uintptr_t>(b.data());
        return x < y + b.size() && y < x + a.size();
    }
    uintptr_t Node(size_t slot) const noexcept {
        return reinterpret_cast<uintptr_t>(children_[slot].data() + 8);
    }
    uint8_t* Request(size_t index) const noexcept { return pool_.rows.data()+index*RowBytes; }
    size_t RequestIndex(uintptr_t address) const noexcept {
        const auto first=uintptr_t(pool_.rows.data());
        if(address<first||address-first>=pool_.rows.size()||(address-first)%RowBytes)return requests_;
        return (address-first)/RowBytes;
    }
    static bool Finite(uint32_t bits) noexcept { return std::isfinite(std::bit_cast<float>(bits)); }
    bool MotionStable(const Order& order) const noexcept {
        if(Read<const void*>(controller_.data(),0xa0)!=pool_.auxiliary.data()||
           Read<const void*>(pool_.auxiliary.data(),8)!=pool_.rows.data())return false;
        std::array<uintptr_t,MaxRequests> backlinks{};
        for(size_t i=1;i<order.size();++i){
            const auto* child=children_[order[i]].data();
            const auto phase=Read<uint32_t>(child,0x80);
            const auto request=Read<uintptr_t>(child,0xa8);
            const auto index=RequestIndex(request);
            if(Read<uintptr_t>(child,0x18)||Read<int32_t>(child,0xb0)!=-1||phase>3||
               (request&&index==requests_))return false;
            if(phase){
                if(i<=order[0]||index==requests_||backlinks[index])return false;
                backlinks[index]=uintptr_t(child);
            }
        }
        for(size_t index=0;index<requests_;++index)
            if(Read<uintptr_t>(Request(index),0x38)!=backlinks[index])return false;
        return true;
    }
    std::optional<Order> Lists() const noexcept {
        Order order{};
        size_t cursor = 1;
        unsigned seen = 0;
        for (const auto head : ListHeads) {
            auto link = Read<uintptr_t>(controller_.data(), head);
            const auto count = Read<uint32_t>(controller_.data(), head + 16);
            if (count > order.size() - cursor) return std::nullopt;
            uintptr_t last = 0;
            for (size_t item = 0; item < count; ++item) {
                size_t slot = 0;
                while (slot < Slots && link != Node(slot)) ++slot;
                if (slot == Slots || (seen & (1u << slot))) return std::nullopt;
                seen |= 1u << slot;
                order[cursor++] = static_cast<uint8_t>(slot);
                last = link;
                link = Read<uintptr_t>(children_[slot].data(), 8);
            }
            if (link || Read<uintptr_t>(controller_.data(), head + 8) != last) return std::nullopt;
            if (head == ListHeads.front()) order.front() = static_cast<uint8_t>(count);
        }
        return cursor == order.size() ? std::optional<Order>(order) : std::nullopt;
    }

public:
    // The owning fixture keeps the controller, its parameter resource, and
    // all four child allocation episodes pinned at the snapshot boundary.
    StageHazardDomain(uint32_t id, uintptr_t base, std::span<uint8_t> controller,
                      Children children, std::function<bool()> lifetime, RequestPool pool={})
        : id_(id), base_(base), controller_(controller), children_(children), lifetime_(std::move(lifetime)),pool_(pool) {
        if (!id_ || !base_ || base_ > std::numeric_limits<uintptr_t>::max() - ChildType ||
            controller_.size() < ControllerBytes || !lifetime_ || !lifetime_()) {
            throw std::invalid_argument("stage hazard binding");
        }
        if(!pool_.auxiliary.empty()||!pool_.rows.empty()){
            requests_=pool_.rows.size()/RowBytes;
            if(pool_.auxiliary.size()<16||!requests_||requests_>MaxRequests||pool_.rows.size()%RowBytes||
               !ValidRange(pool_.auxiliary)||!ValidRange(pool_.rows)||Overlap(pool_.auxiliary,pool_.rows))
                throw std::invalid_argument("stage hazard request extent");
            for(const auto& range:{pool_.auxiliary,pool_.rows}){
                if(Overlap(range,controller_))throw std::invalid_argument("stage hazard request alias");
                for(const auto& child:children_)
                    if(Overlap(range,child))throw std::invalid_argument("stage hazard request alias");
            }
        }
        controller_ = controller_.first(ControllerBytes);
        if (!ValidRange(controller_)) throw std::invalid_argument("stage hazard controller range");
        for (size_t slot = 0; slot < Slots; ++slot) {
            auto& child = children_[slot];
            if (child.size() < ChildBytes) throw std::invalid_argument("stage hazard child extent");
            child = child.first(ChildBytes);
            if (!ValidRange(child) || Overlap(child, controller_))
                throw std::invalid_argument("stage hazard child range");
            for (size_t earlier = 0; earlier < slot; ++earlier) {
                if (Overlap(child, children_[earlier])) throw std::invalid_argument("stage hazard child alias");
            }
        }
        parameters_ = Read<uintptr_t>(controller_.data(), 0x38);
        if (!parameters_ || !Stable()) throw std::invalid_argument("stage hazard topology");
    }

    uint32_t Id() const noexcept override { return id_; }
    uint32_t Version() const noexcept override { return requests_ ? 2 : 1; }
    size_t Size() const noexcept override { return PayloadBytes+(requests_ ? Slots*ChildPayload+requests_*RequestFields.size()*4 : 0); }

    bool Stable() const noexcept override {
        try {
            if (!lifetime_()) return false;
            const auto* controller = controller_.data();
            if (Read<uintptr_t>(controller, 0) != base_ + ControllerType ||
                Read<uintptr_t>(controller, 0x38) != parameters_ || Read<uintptr_t>(controller, 0x28)) return false;
            for (size_t at = 0xb8; at < ControllerBytes; at += 4)
                if (Read<int32_t>(controller, at) != -1) return false;
            for (size_t slot = 0; slot < Slots; ++slot) {
                const auto* child = children_[slot].data();
                if (Read<const uint8_t*>(controller, 0x50 + slot * 8) != child ||
                    Read<const uint8_t*>(child, 0x10) != child ||
                    Read<uintptr_t>(child, 0) != base_ + ChildType ||
                    (!requests_ && Read<uint32_t>(child, 0x80) != 0)) return false;
            }
            const auto order=Lists();
            return order && (!requests_||MotionStable(*order));
        } catch (...) {
            return false;
        }
    }

    Bytes Capture() const override {
        Bytes bytes;
        bytes.reserve(Size());
        AppendCapture(bytes);
        return bytes;
    }

    void AppendCapture(Bytes& bytes) const override {
        const auto order = Lists();
        if (!order) throw std::runtime_error("stage hazard pool changed during capture");
        for (const auto at : Timers) Put32(bytes, Read<uint32_t>(controller_.data(), at));
        if(requests_){
            for(const auto& child:children_){
                for(const auto at:Motion)Put32(bytes,Read<uint32_t>(child.data(),at));
                Put32(bytes,static_cast<uint32_t>(RequestIndex(Read<uintptr_t>(child.data(),0xa8))));
            }
            for(size_t index=0;index<requests_;++index)
                for(const auto at:RequestFields)Put32(bytes,Read<uint32_t>(Request(index),at));
        }
        bytes.insert(bytes.end(), order->begin(), order->end());
    }

    bool Validate(std::span<const uint8_t> bytes) const noexcept override {
        if (bytes.size() != Size() || Get32(bytes) > 2 ||
            Get32(bytes.subspan(4)) > 5) return false;
        const auto free=bytes[bytes.size()-Slots-1];
        if(free>Slots)return false;
        unsigned seen = 0;
        for (const auto slot : bytes.last(Slots)) {
            if (slot >= Slots || (seen & (1u << slot))) return false;
            seen |= 1u << slot;
        }
        if(requests_){
            uint32_t owners=0;
            const auto slots=bytes.last(Slots);
            for(size_t item=0;item<Slots;++item){
                const auto child=bytes.subspan(TimerBytes+slots[item]*ChildPayload,ChildPayload);
                const auto phase=Get32(child);
                const auto request=Get32(child.last(4));
                if(phase>3||request>requests_)return false;
                for(size_t n=3;n<Motion.size();++n)
                    if(!Finite(Get32(child.subspan(n*4))))return false;
                if(phase){
                    if(item<free||request==requests_||(owners&(uint32_t{1}<<request)))return false;
                    owners|=uint32_t{1}<<request;
                }
            }
            const auto words=bytes.subspan(TimerBytes+Slots*ChildPayload,requests_*RequestFields.size()*4);
            for(size_t at=0;at<words.size();at+=4)
                if(!Finite(Get32(words.subspan(at))))return false;
        }
        return true;
    }

    void Apply(std::span<const uint8_t> bytes) noexcept override {
        auto* controller = controller_.data();
        for (size_t i = 0; i < Timers.size(); ++i) Write(controller, Timers[i], Get32(bytes.subspan(i * 4)));
        if(requests_){
            auto fields=bytes.subspan(TimerBytes+Slots*ChildPayload);
            for(size_t index=0;index<requests_;++index){
                auto* request=Request(index);
                for(const auto at:RequestFields){Write(request,at,Get32(fields));fields=fields.subspan(4);}
                Write(request,0x38,uintptr_t{});
            }
            auto payload=bytes.subspan(TimerBytes);
            for(auto& child:children_){
                const auto active=Get32(payload)!=0;
                for(const auto at:Motion){Write(child.data(),at,Get32(payload));payload=payload.subspan(4);}
                const auto index=Get32(payload);payload=payload.subspan(4);
                auto* request=index<requests_?Request(index):nullptr;
                Write(child.data(),0xa8,request);
                if(active)Write(request,0x38,child.data());
            }
        }
        const size_t free = bytes[bytes.size()-Slots-1];
        const auto slots = bytes.last(Slots);
        for (size_t list = 0; list < ListHeads.size(); ++list) {
            const size_t begin = list == 0 ? 0 : free, end = list == 0 ? free : Slots;
            const auto head = ListHeads[list];
            Write(controller, head, begin < end ? Node(slots[begin]) : uintptr_t{0});
            Write(controller, head + 8, begin < end ? Node(slots[end - 1]) : uintptr_t{0});
            Write(controller, head + 16, static_cast<uint32_t>(end - begin));
            for (size_t item = begin; item < end; ++item) {
                const auto next = item + 1 < end ? Node(slots[item + 1]) : uintptr_t{0};
                Write(children_[slots[item]].data(), 8, next);
            }
        }
    }
};

} // namespace JStarsRollback
