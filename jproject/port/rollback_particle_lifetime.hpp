// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_particle_ranges.hpp"
#include "rollback_sort_access.hpp"
#include <algorithm>
#include <mutex>
#include <span>
#include <unordered_map>
#include <vector>

namespace JStarsRollbackParticle {

struct OwnerEpisode {
    uintptr_t owner{}, pool{};
    uint32_t capacity{};
    AllocationBinding worker{};
};

struct EmitterEpisode {
    uintptr_t owner{}, emitter{}, descriptor{}, work{};
    uint64_t owner_generation{}, generation{};
    bool operator==(const EmitterEpisode&) const=default;
};

struct ParticleEpisode {
    uintptr_t owner{};
    uint32_t slot{};
    uint64_t owner_generation{}, generation{};
    bool operator==(const ParticleEpisode&) const = default;
};

// Track the row acquired from the native free list separately from its
// containing arrays. Acknowledging a worker job still requires the queue
// lease, because retiring a particle does not prove the job has finished.
class Lifetime {
public:
    static constexpr size_t MaxSlots=4096;
    struct Slot {
        uint64_t generation{};
        uintptr_t emitter{};
    };
private:
    struct Owner {
        OwnerEpisode episode{};
        std::array<Slot,MaxSlots> slots{};
    };
    std::mutex mutex_;
    std::array<Owner,4> owners_{};
    std::unordered_map<uintptr_t,EmitterEpisode> emitters_;
    uint64_t generation_{};
    bool exhausted_{};

    Owner* Find(uintptr_t owner) noexcept {
        if(exhausted_||!owner)return nullptr;
        for(auto& entry:owners_)
            if(entry.episode.owner==owner)return &entry;
        return nullptr;
    }
    static std::optional<unsigned> Index(const OwnerEpisode& owner,uintptr_t row) noexcept {
        constexpr size_t RowBytes=0x100;
        const auto offset=row-owner.pool;
        if(offset%RowBytes||offset/RowBytes>=owner.capacity)return {};
        return static_cast<unsigned>(offset/RowBytes);
    }

public:
    void Retire(uintptr_t owner) {
        std::lock_guard lock(mutex_);
        if(auto* found=Find(owner))found->episode={};
        std::erase_if(emitters_,[owner](const auto& entry){return entry.second.owner==owner;});
    }
    void Publish(uintptr_t owner,uintptr_t pool,uint32_t capacity,std::array<uintptr_t,3> starts) {
        std::lock_guard lock(mutex_);
        if(exhausted_||!owner||!pool||(pool&15)||!capacity||capacity>MaxSlots||
           capacity>(UINTPTR_MAX-pool)/0x100)return;
        if(generation_==UINT64_MAX||Find(owner)){exhausted_=true;return;}
        Owner* available=nullptr;
        for(auto& entry:owners_)
            if(!entry.episode.owner){available=&entry;break;}
        if(!available){exhausted_=true;return;}
        AllocationBinding binding{generation_+1,{}};
        const Range rows{pool,pool+uintptr_t(capacity)*0x100};
        for(size_t n=0;n<starts.size();++n){
            if(!starts[n]||capacity>(UINTPTR_MAX-starts[n])/Strides[n])return;
            binding.arrays[n]={starts[n],starts[n]+uintptr_t(capacity)*Strides[n]};
            if(Intersects(rows,binding.arrays[n]))return;
        }
        if(!Resolve(binding,{binding.generation,starts,capacity}))return;
        ++generation_;
        available->episode={owner,pool,capacity,binding};
        std::fill_n(available->slots.begin(),capacity,Slot{});
    }
    std::optional<OwnerEpisode> OwnerFor(uintptr_t owner) {
        std::lock_guard lock(mutex_);
        if(auto* found=Find(owner))return found->episode;
        return {};
    }
    bool CopySlots(uintptr_t owner,uint64_t generation,std::span<Slot> slots) {
        std::lock_guard lock(mutex_);
        auto* found=Find(owner);
        if(!found||found->episode.worker.generation!=generation||found->episode.capacity!=slots.size())return false;
        std::copy_n(found->slots.begin(),slots.size(),slots.begin());
        return true;
    }
    void ObserveEmitter(uintptr_t owner,uintptr_t address,uintptr_t descriptor,uintptr_t work) {
        std::lock_guard lock(mutex_);
        auto* found=Find(owner);
        if(!found||!address||!descriptor||!work)return;
        auto existing=emitters_.find(address);
        if(existing!=emitters_.end()){
            const auto& value=existing->second;
            if(value.owner_generation==found->episode.worker.generation&&
               value.descriptor==descriptor&&value.work==work)return;
            emitters_.erase(existing);
        }
        if(generation_==UINT64_MAX||emitters_.size()>=MaxSlots){exhausted_=true;return;}
        emitters_.emplace(address,EmitterEpisode{owner,address,descriptor,work,
            found->episode.worker.generation,++generation_});
    }
    void RetireEmitter(uintptr_t address) {
        std::lock_guard lock(mutex_);
        emitters_.erase(address);
    }
    std::optional<std::vector<EmitterEpisode>> Emitters(uintptr_t owner,uint64_t generation) {
        std::lock_guard lock(mutex_);
        auto* found=Find(owner);
        if(!found||found->episode.worker.generation!=generation)return {};
        std::vector<EmitterEpisode> result;
        for(const auto& [address,episode]:emitters_)
            if(episode.owner_generation==generation)result.push_back(episode);
        std::ranges::sort(result,{},&EmitterEpisode::generation);
        return result;
    }
    // Reissue slot generations when rewinding an arena. Any previously
    // borrowed row token remains retired, even if its storage is reused.
    template<class RestoreCombat>
    bool RestoreSlots(uintptr_t owner,uint64_t generation,std::span<const uintptr_t> emitters,
                      RestoreCombat&& restore_combat) {
        if(!JStarsRollback::world_access.HeldExclusivelyByCaller()||
           !JStarsRollback::worker_access.HeldExclusivelyByCaller())return false;
        std::lock_guard lock(mutex_);
        auto* found=Find(owner);
        if(!found||found->episode.worker.generation!=generation||
           emitters.size()!=found->episode.capacity||emitters.size()>UINT64_MAX-generation_)return false;
        for(const auto emitter:emitters){
            if(!emitter)continue;
            const auto entry=emitters_.find(emitter);
            if(entry==emitters_.end()||entry->second.owner_generation!=generation)return false;
        }
        // The companion commits only after the particle preflight can no
        // longer fail. It must not enter the particle lifetime ledger.
        if(!std::forward<RestoreCombat>(restore_combat)())return false;
        for(size_t n=0;n<emitters.size();++n)
            found->slots[n]=emitters[n]?Slot{++generation_,emitters[n]}:Slot{};
        return true;
    }
    void Acquire(uintptr_t owner,uintptr_t row,uintptr_t emitter=0) {
        std::lock_guard lock(mutex_);
        auto* found=Find(owner);
        if(!found||!row)return;
        const auto slot=Index(found->episode,row);
        if(!slot||found->slots[*slot].generation||generation_==UINT64_MAX){exhausted_=true;return;}
        found->slots[*slot]={++generation_,emitter};
    }
    void Release(uintptr_t owner,uintptr_t row) {
        std::lock_guard lock(mutex_);
        auto* found=Find(owner);
        if(!found)return;
        const auto slot=Index(found->episode,row);
        if(!slot||!found->slots[*slot].generation){exhausted_=true;return;}
        found->slots[*slot]={};
    }
    std::optional<ParticleEpisode> ParticleFor(uintptr_t owner,uintptr_t row) {
        std::lock_guard lock(mutex_);
        if(auto* found=Find(owner))
            if(const auto slot=Index(found->episode,row);slot&&found->slots[*slot].generation)
                return ParticleEpisode{owner,*slot,found->episode.worker.generation,found->slots[*slot].generation};
        return {};
    }
    bool Live(const ParticleEpisode& expected) {
        std::lock_guard lock(mutex_);
        auto* found=Find(expected.owner);
        return found&&expected.generation&&expected.owner_generation==found->episode.worker.generation&&
            expected.slot<found->episode.capacity&&found->slots[expected.slot].generation==expected.generation;
    }
};
}
