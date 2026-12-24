// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_health_hooks.hpp"
#include "rollback_world_writers.hpp"

namespace JStarsRollback {
inline uintptr_t PublishedBattleEffectPool(uintptr_t image) noexcept {
    using JStarsRollbackHealthHooks::Detail::Fetch;
    uintptr_t manager{}, pool{};
    return Fetch(image,0x7f2008,manager)&&Fetch(manager,0,pool)?pool:0;
}

// Machine-local callback associations for a resident arena. Reusing a row
// changes its spawn episode but does not invalidate its historical binding.
// Recreating the arena invalidates every checkpoint from its old allocation.
class ProjectileEffectFrame final : public LocalSnapshot {
    using Binding=ProjectileEffectEpisodes::RestoreBinding;
    EffectPoolLifetime::Episode arena_;
    std::vector<Binding> bindings_;

    ProjectileEffectFrame(EffectPoolLifetime::Episode arena,std::vector<Binding> bindings)
        :arena_(arena),bindings_(std::move(bindings)){}

public:
    size_t StorageBytes()const noexcept override{return sizeof(*this)+bindings_.capacity()*sizeof(Binding);}
    size_t Count()const noexcept{return bindings_.size();}
    uintptr_t Pool()const noexcept{return arena_.pool;}
    auto Bindings()const noexcept{return std::span<const Binding>(bindings_);}
    static std::optional<ProjectileEffectFrame> Capture(uintptr_t image){
        if(!world_access.HeldExclusivelyByCaller())return {};
        const auto pool=PublishedBattleEffectPool(image);
        const auto arena=WorldWriters::effect_pools.Find(pool);
        if(!arena)return {};
        auto bindings=WorldWriters::effect_episodes.CapturePool(pool);
        if(!bindings)return {};
        using JStarsRollbackClockHooks::Detail::Fetch;
        for(const auto& row:*bindings){
            const auto offset=row.effect-pool;
            if(offset%EffectPoolPartition::RowBytes||offset/EffectPoolPartition::RowBytes>=EffectPoolPartition::MaxRows)
                return {};
            const auto index=int(offset/EffectPoolPartition::RowBytes);
            uintptr_t callback{},owner{},definition{};
            int body_index{},row_index{};
            uint32_t active{};
            std::array<uint8_t,ProjectileFlightDomain::DefinitionBytes> authored{};
            if(!Fetch(row.effect,0x128,callback)||callback!=image+0x7e970||
               !Fetch(row.effect,0x130,owner)||owner!=row.projectile||
               !Fetch(row.effect,0xd8,row_index)||row_index!=index||
               !Fetch(row.effect,0x388,active)||active!=1||
               !Fetch(row.projectile,0x14,body_index)||body_index!=index||
               !Fetch(row.projectile,0x38,definition)||definition!=row.definition||
               !Fetch(definition,0,authored)||Checksum(authored)!=row.definition_key)return {};
        }
        return ProjectileEffectFrame(*arena,std::move(*bindings));
    }
    // The staged canonical records must resolve to these exact local
    // bindings using independently pinned projectile and definition storage.
    // The callback is the already-validated world-state commit.
    template<class Apply>
    bool Restore(uintptr_t image,std::span<const Binding> staged,Apply&& apply)const{
        if(!world_access.HeldExclusivelyByCaller()||PublishedBattleEffectPool(image)!=arena_.pool||
           WorldWriters::effect_pools.Find(arena_.pool)!=arena_||!std::ranges::equal(staged,bindings_))return false;
        return WorldWriters::effect_episodes.RestorePool(arena_.pool,bindings_,std::forward<Apply>(apply));
    }
};

inline std::unique_ptr<EffectPoolPartition> BindLiveEffectPool(uint32_t id,uintptr_t image) {
    using WorldWriters::effect_pools;
    if(!world_access.HeldExclusivelyByCaller())return {};
    const auto pool=PublishedBattleEffectPool(image);
    const auto episode=effect_pools.Find(pool);
    if(!episode)return {};
    const auto same=[image,episode=*episode]{
        return world_access.HeldExclusivelyByCaller()&&
               effect_pools.Find(episode.pool)==episode&&PublishedBattleEffectPool(image)==episode.pool;
    };
    return std::make_unique<EffectPoolPartition>(id,image,
        std::span(reinterpret_cast<uint8_t*>(pool),EffectPoolPartition::OwnerBytes),
        EffectPoolPartition::MaxRows,same);
}
}
