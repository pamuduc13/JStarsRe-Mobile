// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_action_bank_cache.hpp"
#include "rollback_match_checkpoint.hpp"

namespace JStarsRollback {
inline const void* ResidentNativeAction(ActionBankCache& cache,uintptr_t image,const void* runner,
                                        const void* data) noexcept {
    using MatchOwnership::Health::Fetch;
    uintptr_t table{};
    if(!data||!Fetch(uintptr_t(runner),0,table)||(table!=image+0x7aeea0&&table!=image+0x7aedd0))
        return data;
    try{
        const auto* bytes=static_cast<const uint8_t*>(data);
        if(!cache.Find(bytes).empty())return data;
        MEMORY_BASIC_INFORMATION region{};
        if(!VirtualQuery(bytes,&region,sizeof(region))||region.State!=MEM_COMMIT||
           (region.Protect&(PAGE_NOACCESS|PAGE_GUARD)))return data;
        const auto offset=uintptr_t(bytes)-uintptr_t(region.BaseAddress);
        if(offset>=region.RegionSize)return data;
        return cache.Pin({bytes,std::min(region.RegionSize-offset,ActionBankCache::MaxExtent)});
    }catch(...){
        return data;
    }
}

// The native loader is the source of authored memory. The checkpoint only
// accepts copies whose full encoded extent was successfully parsed there.
class MatchActionBanks {
    using Resource = ActionTransitionDomain::Resource;
    using NativeBinding = ActionTransitionDomain::Binding;
    static constexpr size_t MaxEntries=256;
    struct History {
        ActionContextEpisode episode{};
        std::vector<Resource> known, other;
    };
    ActionBankCache& cache_;
    ActionContextEpisodes& contexts_;
    std::array<History,4> history_{};

    static std::span<uint8_t> BytesAt(uintptr_t address,size_t extent) noexcept {
        return {reinterpret_cast<uint8_t*>(address),extent};
    }
    std::optional<NativeBinding> Current(uintptr_t runner,bool animation,History& history) {
        using MatchOwnership::Health::Fetch;
        const auto episode=contexts_.Find(runner);
        if(!episode)return {};
        uintptr_t context{};
        const uint8_t* address{};
        uint32_t entry{};
        if(!Fetch(runner,0xd0,context)||context!=episode->context||!Fetch(runner,0x18,address)||
           !Fetch(runner,0xd8,entry))return {};
        const auto bank=cache_.Find(address);
        if(bank.empty())return {};
        const auto group=ActionAsset(bank).Record(ActionAsset::Groups,entry);
        if(group.empty()||ActionAsset::Read<uint16_t>(group,0)!=(animation?2:1))return {};

        if(history.episode!=*episode){
            history.episode=*episode;
            history.known.clear();
        }
        const auto same=[&](const Resource& prior){return prior.authored.data()==address&&prior.entry==entry;};
        if(std::none_of(history.known.begin(),history.known.end(),same)){
            if(history.known.size()==MaxEntries)return {};
            history.known.push_back({bank,entry});
        }
        history.other.clear();
        for(const auto& resource:history.known)
            if(!same(resource))history.other.push_back(resource);
        return NativeBinding{BytesAt(runner,0xf0),BytesAt(episode->context,animation?0x80:0x58),
            BytesAt(episode->engine,ActionConditionCache::Extent),bank,entry,history.other};
    }
public:
    using Models=std::array<MatchCombatCheckpoint::ModelActionBinding,2>;
    MatchActionBanks(ActionBankCache& cache,ActionContextEpisodes& contexts):cache_(cache),contexts_(contexts){}

    // The caller owns the published model registry and world writers until
    // the returned bindings have been consumed by MatchCombatCheckpoint.
    std::optional<Models> Bind(const MatchOwnership::RegistryView& lease,uintptr_t image) {
        using MatchOwnership::Health::Fetch;
        std::array<uintptr_t,2> models{};
        std::array<NativeBinding,4> runners{};
        for(size_t slot=0;slot<models.size();++slot){
            const auto& player=lease.Get().players[slot];
            auto& model=models[slot];
            uintptr_t table{},owner{};
            if(!Fetch(player.binding.components,3*sizeof(uintptr_t),model)||!model||model>UINTPTR_MAX-0x8b0||
               !Fetch(model,0,table)||table!=image+0x7b1340||!Fetch(model,0x10,owner)||owner!=player.binding.owner)
                return {};
            for(unsigned kind=0;kind<2;++kind){
                const bool animation=kind==0;
                const size_t index=slot*2+kind;
                const auto runner=Current(model+(animation?0x7c0:0x6d0),animation,history_[index]);
                if(!runner)return {};
                runners[index]=*runner;
            }
        }
        // The loader's cache owns these four resources for the runtime. Each
        // distinct native context and callback table is verified separately.
        const auto resident=[] {return true;};
        return Models{{
            {models[0],runners[0],runners[1],contexts_,resident},
            {models[1],runners[2],runners[3],contexts_,resident}
        }};
    }
    void Reset() noexcept {
        for(auto& history:history_){
            history.episode={};
            history.known.clear();
            history.other.clear();
        }
    }
};
}
