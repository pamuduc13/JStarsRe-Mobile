// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_particle_lifetime.hpp"
#include "rollback_snapshot.hpp"
#include <bit>
#include <cmath>
#include <cstring>

namespace JStarsRollbackParticle {
// These are the four persistent state words written by the audited worker.
// The enclosing checkpoint must join its jobs and own the published episode.
// Input rows, generated draw data and allocator membership have other owners.
class WorkerClocks final : public JStarsRollback::StateDomain {
    static constexpr size_t NativeClocks=0x64;
    static constexpr size_t ClockCount=4;
    uint32_t id_;
    Lifetime& lifetime_;
    ParticleEpisode episode_;
    uint8_t* clocks_{};
public:
    WorkerClocks(uint32_t id,Lifetime& lifetime,ParticleEpisode episode):
        id_(id),lifetime_(lifetime),episode_(episode){
        const auto owner=lifetime_.OwnerFor(episode_.owner);
        if(!id_||!owner||!lifetime_.Live(episode_))
            throw std::invalid_argument("particle clock episode");
        clocks_=reinterpret_cast<uint8_t*>(owner->worker.arrays[2].begin+
            episode_.slot*Strides[2]+NativeClocks);
    }
    uint32_t Id() const noexcept override{return id_;}
    uint32_t Version() const noexcept override{return 1;}
    size_t Size() const noexcept override{return ClockCount*sizeof(uint32_t);}
    bool Stable() const noexcept override{return lifetime_.Live(episode_);}
    JStarsRollback::Bytes Capture() const override{
        if(!Stable())throw std::runtime_error("particle clocks retired");
        JStarsRollback::Bytes out;
        out.reserve(Size());
        for(size_t clock=0;clock<ClockCount;++clock){
            uint32_t value;
            std::memcpy(&value,clocks_+clock*4,sizeof(value));
            JStarsRollback::Put32(out,value);
        }
        return out;
    }
    bool Validate(std::span<const uint8_t> bytes) const noexcept override{
        if(bytes.size()!=Size()||!Stable())return false;
        for(size_t clock=0;clock<ClockCount;++clock)
            if(!std::isfinite(std::bit_cast<float>(JStarsRollback::Get32(bytes.subspan(clock*4)))))return false;
        return true;
    }
    void Apply(std::span<const uint8_t> bytes) noexcept override{
        for(size_t clock=0;clock<ClockCount;++clock){
            const auto value=JStarsRollback::Get32(bytes.subspan(clock*4));
            std::memcpy(clocks_+clock*4,&value,sizeof(value));
        }
    }
};
}
