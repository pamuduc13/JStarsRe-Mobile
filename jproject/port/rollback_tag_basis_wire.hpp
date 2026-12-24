// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace JStarsRollback::TagBasisWire {

// Private, exact-build 2v2 rooms only. The title sends twelve bytes. Its
// command, four axes and native flag byte occupy bytes 0..8.
inline bool (*in_scope)() noexcept{};
inline uint32_t (*sample_local)() noexcept{};
inline bool Active() noexcept { return in_scope && in_scope(); }
inline std::atomic<uint32_t> epoch{1},published_epoch{};
inline void Reset() noexcept { epoch.fetch_add(1); }
inline uint32_t Epoch() noexcept { return epoch.load(); }

// Signed fixed point leaves both axis endpoints exactly representable.
// The receiving CPU never needs to calculate an angle. Zero is unassigned.
inline uint32_t Encode(float x,float z) noexcept {
    if(!std::isfinite(x) || !std::isfinite(z))return 0;
    const auto component=[](float value) -> uint32_t {
        const float scaled=std::clamp(value,-1.f,1.f)*1024.f;
        const auto rounded=static_cast<int>(scaled+(scaled<0.f?-.5f:.5f));
        return static_cast<uint32_t>(rounded)&0xfffu;
    };
    return component(x)|(component(z)<<12);
}

inline std::array<float,4> Decode(uint32_t packed) noexcept {
    const auto component=[](uint32_t bits) {
        const int raw=static_cast<int>(bits&0xfffu);
        return raw>=0x800?raw-0x1000:raw;
    };
    const int x=component(packed),z=component(packed>>12);
    if(!packed || std::abs(x)>1024 || std::abs(z)>1024)
        return {0.f,0.f,1.f,0.f};
    return {x*(1.f/1024.f),0.f,z*(1.f/1024.f),0.f};
}

inline void Attach(void* packet) noexcept {
    auto* bytes=static_cast<uint8_t*>(packet);
    published_epoch.store(Epoch(),std::memory_order_release);
    const uint32_t packed=sample_local?sample_local():0;
    bytes[9]=static_cast<uint8_t>(packed);
    bytes[10]=static_cast<uint8_t>(packed>>8);
    bytes[11]=static_cast<uint8_t>(packed>>16);
}

inline uint32_t Detach(void* packet) noexcept {
    auto* bytes=static_cast<uint8_t*>(packet);
    const uint32_t packed=uint32_t(bytes[9])|(uint32_t(bytes[10])<<8)|(uint32_t(bytes[11])<<16);
    std::memset(bytes+9,0,3);
    return packed;
}

using Seats=std::array<uint32_t,4>;
inline std::array<std::atomic<uint64_t>,4> frames{};
inline void Commit(uint32_t generation,const Seats& inputs) noexcept {
    for(size_t i=0;i<inputs.size();++i)
        frames[i].store((uint64_t(generation)<<32)|inputs[i],std::memory_order_release);
}
inline uint32_t ForSeat(unsigned seat) noexcept {
    if(seat>=frames.size())return 0;
    const uint64_t record=frames[seat].load(std::memory_order_acquire);
    return (record>>32)==Epoch()?static_cast<uint32_t>(record):0;
}

}
