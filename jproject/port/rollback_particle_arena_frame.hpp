// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_live_particle_arena.hpp"

namespace JStarsRollbackParticle {

// Machine-local frame data for one resident primary arena. Arena and
// emitter allocations must outlive the rewind. Individual particle rows
// may be born, retired and reused inside that window.
class ParticleArenaFrame final : public JStarsRollback::LocalSnapshot {
    using Arena=PrimaryParticleArena;
    using Bytes=JStarsRollback::Bytes;
    static constexpr auto Fields=std::to_array<size_t>({
        0x18,0x1c,0xc0,0xc4,0x140,0x144,0x148,0x14c,0x174,0x1e8,0x208,0x20c
    });
    struct EmitterFrame {
        EmitterEpisode identity;
        std::array<uint32_t,Fields.size()> fields{};
        uint32_t flags{};
    };

    Arena arena_;
    std::vector<EmitterFrame> emitters_;
    std::vector<uintptr_t> owners_;
    std::array<Bytes,3> worker_;
    std::array<uint32_t,4> random_{};

    template<class T> static void Write(uintptr_t address,size_t offset,const T& value) noexcept{
        std::memcpy(reinterpret_cast<void*>(address+offset),&value,sizeof(T));
    }

    static bool Writable(uintptr_t begin,size_t length) noexcept{
        if(!begin||length>UINTPTR_MAX-begin)return false;
        const auto end=begin+length;
        while(begin<end){
            MEMORY_BASIC_INFORMATION page{};
            if(!VirtualQuery(reinterpret_cast<const void*>(begin),&page,sizeof(page))||
               page.State!=MEM_COMMIT||(page.Protect&PAGE_GUARD))return false;
            const auto mode=page.Protect&0xff;
            if(mode!=PAGE_READWRITE&&mode!=PAGE_WRITECOPY&&
               mode!=PAGE_EXECUTE_READWRITE&&mode!=PAGE_EXECUTE_WRITECOPY)return false;
            const auto start=uintptr_t(page.BaseAddress);
            if(start>begin||page.RegionSize>UINTPTR_MAX-start||start+page.RegionSize<=begin)return false;
            begin=start+page.RegionSize;
        }
        return true;
    }

    static bool CurrentEmitter(const EmitterEpisode& emitter,const Arena& arena) noexcept{
        uintptr_t descriptor{},work{};
        // The primary queue is the only attached particle kind in this
        // checkpoint. The two neighboring native queues have other layouts.
        std::array<uintptr_t,6> secondary{};
        if(!Fetch(emitter.emitter,0x20,descriptor)||descriptor!=emitter.descriptor||
           !Fetch(emitter.emitter,0x190,work)||work!=emitter.work||
           !Fetch(emitter.emitter,0x1b8,secondary)||secondary[0]||secondary[1]||uint32_t(secondary[2])||
           secondary[3]||secondary[4]||uint32_t(secondary[5]))return false;
        const auto chain=std::ranges::find(arena.chains,emitter.emitter,&Arena::Chain::emitter);
        if(chain!=arena.chains.end())return true;
        Arena::Queue queue{};
        return Fetch(emitter.emitter,0x1a0,queue)&&!queue.head&&!queue.tail&&!queue.count;
    }

    static bool LinksBelong(const Arena& arena,std::span<const EmitterEpisode> emitters) noexcept{
        for(size_t slot=0;slot<arena.ownership.size();++slot){
            const auto row=arena.owner.pool+Arena::RowSize*slot;
            const auto self=arena.Word(slot,0x10), nested=arena.Word(slot,0xf8);
            if((self&&self!=row)||(nested&&nested!=row)||arena.Word(slot,0xe8)||arena.Word(slot,0xf0))
                return false;
            const auto emitter=arena.ownership[slot].emitter;
            const auto descriptor=arena.Word(slot,0x28),transform=arena.Word(slot,0x30);
            if(!emitter){
                if(descriptor||transform)return false;
                continue;
            }
            const auto found=std::ranges::find(emitters,emitter,&EmitterEpisode::emitter);
            if(found==emitters.end()||descriptor!=found->descriptor||transform!=emitter+0xf0)return false;
        }
        return true;
    }

    void RestoreChain(uintptr_t header,size_t offset,std::span<const uint32_t> slots) const noexcept{
        const auto row=[&](uint32_t slot){return arena_.owner.pool+slot*Arena::RowSize;};
        Write(header,offset,slots.empty()?uintptr_t{}:row(slots.front()));
        Write(header,offset+8,slots.empty()?uintptr_t{}:row(slots.back()));
        Write(header,offset+0x10,static_cast<uint32_t>(slots.size()));
        for(size_t i=0;i<slots.size();++i){
            const auto address=row(slots[i]);
            Write(address,0,i?row(slots[i-1]):uintptr_t{});
            Write(address,8,i+1<slots.size()?row(slots[i+1]):uintptr_t{});
        }
    }

public:
    size_t StorageBytes()const noexcept override{
        size_t bytes=sizeof(*this)+arena_.rows.capacity()+
            arena_.ownership.capacity()*sizeof(Lifetime::Slot)+arena_.chains.capacity()*sizeof(Arena::Chain)+
            emitters_.capacity()*sizeof(EmitterFrame)+owners_.capacity()*sizeof(uintptr_t);
        for(const auto& chain:arena_.chains)bytes+=chain.slots.capacity()*sizeof(uint32_t);
        for(const auto& slice:worker_)bytes+=slice.capacity();
        return bytes;
    }

    static std::optional<ParticleArenaFrame> Capture(Lifetime& lifetime,uintptr_t owner){
        auto arena=ReadPrimaryParticleArena(lifetime,owner);
        if(!arena)return {};
        const auto emitters=lifetime.Emitters(owner,arena->owner.worker.generation);
        if(!emitters||!LinksBelong(*arena,*emitters))return {};

        ParticleArenaFrame result;
        result.arena_=std::move(*arena);
        if(!Fetch(owner,0x100,result.random_))return {};
        result.owners_.reserve(result.arena_.ownership.size());
        for(const auto& slot:result.arena_.ownership)result.owners_.push_back(slot.emitter);
        for(const auto& emitter:*emitters){
            if(!CurrentEmitter(emitter,result.arena_))return {};
            auto& entry=result.emitters_.emplace_back(EmitterFrame{emitter});
            for(size_t n=0;n<Fields.size();++n)
                if(!Fetch(emitter.emitter,Fields[n],entry.fields[n]))return {};
            if(!Fetch(emitter.work,0x50,entry.flags))return {};
        }
        for(size_t n=0;n<Strides.size();++n){
            const auto& array=result.arena_.owner.worker.arrays[n];
            auto& bytes=result.worker_[n];
            bytes.resize(array.end-array.begin);
            if(!FetchBytes(array.begin,0,bytes.data(),bytes.size()))return {};
        }
        return result;
    }

    template<class RestoreCombat>
    bool RestoreTogether(Lifetime& lifetime,RestoreCombat&& restore_combat) const {
        const auto& owner=arena_.owner;
        const auto current=ReadPrimaryParticleArena(lifetime,owner.owner);
        if(!current||current->owner.worker.generation!=owner.worker.generation||
           !Writable(owner.owner,0x110)||!Writable(owner.pool,arena_.rows.size()))return false;
        const auto emitters=lifetime.Emitters(owner.owner,owner.worker.generation);
        if(!emitters||emitters->size()!=emitters_.size()||!LinksBelong(*current,*emitters))return false;
        for(size_t n=0;n<emitters_.size();++n){
            const auto& emitter=emitters->at(n);
            if(emitter!=emitters_[n].identity||!CurrentEmitter(emitter,*current)||
               !Writable(emitter.emitter,0x210)||!Writable(emitter.work,0x54))return false;
        }
        for(size_t n=0;n<Strides.size();++n)
            if(!Writable(owner.worker.arrays[n].begin,worker_[n].size()))return false;
        if(!lifetime.RestoreSlots(owner.owner,owner.worker.generation,owners_,
                                  std::forward<RestoreCombat>(restore_combat)))return false;

        Write(owner.owner,0x100,random_);
        for(const auto& emitter:emitters_){
            for(size_t n=0;n<Fields.size();++n)Write(emitter.identity.emitter,Fields[n],emitter.fields[n]);
            Write(emitter.identity.work,0x50,emitter.flags);
            RestoreChain(emitter.identity.emitter,0x1a0,{});
        }
        for(size_t slot=0;slot<arena_.ownership.size();++slot){
            const auto row=owner.pool+slot*Arena::RowSize;
            // Restore scalar row data and the two checked local references.
            // The three published per-row worker pointers never move.
            const auto offset=slot*Arena::RowSize;
            std::memcpy(reinterpret_cast<void*>(row+0x10),arena_.rows.data()+offset+0x10,0xc0);
            Write(row,0xf8,arena_.Word(slot,0xf8));
        }
        for(const auto& chain:arena_.chains)
            RestoreChain(chain.emitter?chain.emitter:owner.owner,chain.emitter?0x1a0:0xa0,chain.slots);
        for(size_t n=0;n<Strides.size();++n)
            std::memcpy(reinterpret_cast<void*>(owner.worker.arrays[n].begin),worker_[n].data(),worker_[n].size());
        return true;
    }

    bool Restore(Lifetime& lifetime) const {
        return RestoreTogether(lifetime,[]{return true;});
    }
};
}
