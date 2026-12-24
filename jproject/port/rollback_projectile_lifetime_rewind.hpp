// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_live_projectiles.hpp"
#include "rollback_live_projectile_flight.hpp"

namespace JStarsRollback {

// Pair each native projectile slot with the effect rows it can restore.
// Canonical flight bytes use slot numbers, with the native pointers held
// separately inside this machine-local history entry.
class ProjectileRewindFrame final : public LocalSnapshot {
    using Slot=LiveProjectilePools::ActiveBody;
    using RestoreBinding=ProjectileEffectEpisodes::RestoreBinding;
    using Flight=ProjectileFlightDomain;
    static constexpr size_t RowCount=EffectPoolPartition::MaxRows;
    static constexpr size_t FlightBytes=312;
    static constexpr size_t RowBytes=4+FlightBytes;
    static constexpr auto BodyWords=std::to_array<size_t>({
        0x10,0x14,0x2c,0x90,0xa0,0xa4,0xa8,0xac,0xb8,0xbc,0xc0,0xc4,
        0xd0,0xd4,0xd8,0xdc,0x144,0x250});
    static constexpr auto EffectWords=std::to_array<size_t>({
        0x28,0x40,0x44,0x48,0x4c,0x50,0x54,0x58,0x5c,0x60,0x64,0x68,0x6c,0x70,0x74,0x78,0x7c,
        0xa0,0xa4,0xf0,0xf4,0xf8,0xfc,0x100,0x110,0x114,0x118,0x11c});
    static constexpr auto EffectAssets=std::to_array<size_t>({8,0xe0,0xe8});
    static constexpr size_t ChildCount=5;
    static constexpr size_t RepeatOffset=0x150;
    static constexpr size_t AudioSelector=0x2cb, AudioEnd=0x38b, AudioStride=0x18;

    struct Asset {
        uintptr_t address{};
        uint32_t witness{};
    };
    struct Row {
        uint32_t slot{},index{};
        std::array<uint32_t,BodyWords.size()> body{};
        std::array<uint32_t,EffectWords.size()> effect{};
        std::array<Asset,EffectAssets.size()> assets{};
        std::array<uintptr_t,ChildCount> child{};
        std::array<uint32_t,ChildCount*2> child_state{};
        std::array<uint8_t,80> repeat{};
    };

    uint32_t id_{},partition_{};
    uintptr_t image_{},catalog_{};
    ProjectileEffectFrame callbacks_;
    std::vector<Slot> slots_;
    std::vector<Row> rows_;
    std::vector<int> roster_;
    Bytes canonical_;

    template<class T> static T Read(uintptr_t ptr,size_t offset)noexcept{
        T value;
        std::memcpy(&value,reinterpret_cast<const void*>(ptr+offset),sizeof(value));
        return value;
    }
    template<class T> static void Write(uintptr_t ptr,size_t offset,T value)noexcept{
        std::memcpy(reinterpret_cast<void*>(ptr+offset),&value,sizeof(value));
    }
    static auto At(std::span<const uint8_t> bytes,size_t n)noexcept{return bytes.subspan(n*RowBytes,RowBytes);}
    static uintptr_t Catalog(uintptr_t image)noexcept{
        using JStarsRollbackClockHooks::Detail::Fetch;
        uintptr_t root{},catalog{};
        return Fetch(image,0x7f2008,root)&&Fetch(root,8,catalog)?catalog:0;
    }
    static bool Witness(uintptr_t address,uint32_t& witness)noexcept{
        using JStarsRollbackClockHooks::Detail::Fetch;
        return address?Fetch(address,0,witness):true;
    }
    static bool SimpleEffect(uintptr_t effect)noexcept{
        if(Read<uintptr_t>(effect,0xa8)||Read<uintptr_t>(effect,0xb0)||Read<uint32_t>(effect,0xb8)||
           Read<uint32_t>(effect,0x2c)||
           Read<uint32_t>(effect,0x30)||Read<uint32_t>(effect,0x34))return false;
        // 248c80 initializes a dormant audio entry in this form. A selector
        // alone cannot prove the state: 249410 can dispatch an already queued
        // sound, and 2491a0 stops outstanding voices independently.
        for(size_t at=AudioSelector;at<AudioEnd;at+=AudioStride)
            if(Read<uintptr_t>(effect,at-0x13)||Read<int32_t>(effect,at-0xb)!=-1||
               Read<uint32_t>(effect,at-7)||Read<uint16_t>(effect,at-3)||
               Read<uint8_t>(effect,at-1)||Read<uint8_t>(effect,at)!=0xff)return false;
        return true;
    }
    static void RestoreDormantAudio(uintptr_t effect)noexcept{
        for(size_t at=AudioSelector;at<AudioEnd;at+=AudioStride){
            Write(effect,at-0x13,uintptr_t{});
            Write(effect,at-0xb,int32_t{-1});
            Write(effect,at-7,uint32_t{});
            Write(effect,at-3,uint16_t{});
            Write(effect,at-1,uint8_t{});
            Write(effect,at,uint8_t{0xff});
        }
    }
    const Slot* Find(uint32_t logical)const noexcept{
        const auto it=std::lower_bound(slots_.begin(),slots_.end(),logical,
            [](const Slot& slot,uint32_t key){return slot.slot<key;});
        return it!=slots_.end()&&it->slot==logical?&*it:nullptr;
    }
    ProjectileRewindFrame(uint32_t id,uint32_t partition,uintptr_t image,ProjectileEffectFrame callbacks,
                          std::vector<Slot> slots,std::span<const int> roster)
        :id_(id),partition_(partition),image_(image),catalog_(Catalog(image)),callbacks_(std::move(callbacks)),
         slots_(std::move(slots)),roster_(roster.begin(),roster.end()),canonical_(RowCount*RowBytes){}
    bool OwnsRows()const noexcept{
        if(!world_access.HeldExclusivelyByCaller()||PublishedBattleEffectPool(image_)!=callbacks_.Pool()||
           !catalog_||Catalog(image_)!=catalog_)return false;
        uintptr_t owner{};
        for(const auto& slot:slots_){
            if(owner!=slot.pool.owner){
                if(!WorldWriters::projectile_episodes.Live(slot.pool))return false;
                owner=slot.pool.owner;
            }
            const auto row=slot.slot%ProjectilePoolDomain::MaxSlots;
            if(Read<uintptr_t>(slot.pool.table,row*sizeof(uintptr_t))!=slot.address||
               Read<uintptr_t>(slot.address,0)!=image_+0x7b2d10)return false;
        }
        return true;
    }

public:
    // This domain's bytes stay fixed when a native row is occupied or reused.
    // Apply is performed by the local transaction after linking every row.
    class Domain final : public StateDomain {
        std::shared_ptr<const ProjectileRewindFrame> frame_;
    public:
        explicit Domain(std::shared_ptr<const ProjectileRewindFrame> frame):frame_(std::move(frame)){}
        uint32_t Id()const noexcept override{return frame_->id_;}
        uint32_t Version()const noexcept override{return 1;}
        size_t Size()const noexcept override{return frame_->canonical_.size();}
        bool Stable()const noexcept override{return frame_->OwnsRows();}
        Bytes Capture()const override{return frame_->canonical_;}
        void AppendCapture(Bytes& out)const override{
            out.insert(out.end(),frame_->canonical_.begin(),frame_->canonical_.end());
        }
        bool Validate(std::span<const uint8_t> bytes)const noexcept override{
            if(bytes.size()!=Size())return false;
            for(size_t index=0;index<RowCount;++index){
                const auto row=At(bytes,index);
                const auto slot=Get32(row);
                if(slot?(!frame_->Find(slot-1)||Get32(row.subspan(4))!=slot-1||
                         Get32(row.last(4))!=index):
                         std::ranges::any_of(row,[](uint8_t value){return value!=0;}))return false;
            }
            return true;
        }
        void Apply(std::span<const uint8_t>)noexcept override{}
    };

    size_t StorageBytes()const noexcept override{
        return sizeof(*this)-sizeof(callbacks_)+callbacks_.StorageBytes()+
            slots_.capacity()*sizeof(Slot)+rows_.capacity()*sizeof(Row)+
            roster_.capacity()*sizeof(int)+canonical_.capacity();
    }

    bool ValidateLinks(StateRecords records)const noexcept{
        const auto state=records.Find(id_);
        const auto effects=records.Find(partition_);
        if(state.size()!=canonical_.size()||effects.size()<8)return false;
        const auto capacity=Get32(effects),active=Get32(effects.subspan(4));
        if(capacity>RowCount||active>capacity||effects.size()<8+active)return false;
        std::bitset<RowCount> active_effects;
        for(const auto index:effects.subspan(8,active)){
            if(index>=capacity||active_effects[index])return false;
            active_effects.set(index);
        }
        std::bitset<64*ProjectilePoolDomain::MaxSlots> active_projectiles;
        for(size_t index=0;index<RowCount;++index){
            const auto occupant=Get32(At(state,index));
            if(bool(occupant)!=active_effects[index])return false;
            if(!occupant)continue;
            const auto slot=Find(occupant-1);
            if(!slot||slot->slot>=active_projectiles.size()||active_projectiles[slot->slot])return false;
            active_projectiles.set(slot->slot);
            const auto pool=records.Find(slot->domain_id);
            if(pool.size()<12)return false;
            const auto count=Get32(pool.subspan(8));
            if(count>ProjectilePoolDomain::MaxSlots||pool.size()<12+count)return false;
            const auto active_slots=pool.subspan(12,count);
            if(std::ranges::find(active_slots,slot->slot%ProjectilePoolDomain::MaxSlots)==active_slots.end())return false;
        }
        size_t total_active{};
        uint32_t previous{};
        for(const auto& slot:slots_){
            if(previous==slot.domain_id)continue;
            previous=slot.domain_id;
            const auto pool=records.Find(previous);
            if(pool.size()<12)return false;
            total_active+=Get32(pool.subspan(8));
        }
        return total_active==active;
    }

    static std::shared_ptr<const ProjectileRewindFrame> Capture(uint32_t id,uint32_t partition,uintptr_t image,
            const LiveProjectilePools& pools,std::span<const int> roster,std::span<const uint8_t> effect_partition){
        if(!id||!partition||roster.empty()||effect_partition.size()<8)return {};
        const auto rows=Get32(effect_partition);
        const auto active=Get32(effect_partition.subspan(4));
        if(rows>RowCount||active>rows||effect_partition.size()<8+rows||active!=pools.active.size())return {};
        auto callbacks=ProjectileEffectFrame::Capture(image);
        if(!callbacks||callbacks->Count()!=active)return {};
        auto frame=std::shared_ptr<ProjectileRewindFrame>(
            new ProjectileRewindFrame(id,partition,image,std::move(*callbacks),pools.resident,roster));
        if(!frame->OwnsRows())return {};
        std::bitset<RowCount> seen;
        for(const auto index:effect_partition.subspan(8,active)){
            if(index>=rows||seen[index])return {};
            seen.set(index);
        }
        const auto bindings=frame->callbacks_.Bindings();
        frame->rows_.reserve(bindings.size());
        for(const auto& callback:bindings){
            const auto index=uint32_t((callback.effect-frame->callbacks_.Pool())/Flight::EffectBytes);
            if(!seen[index]||!SimpleEffect(callback.effect))return {};
            const auto slot=std::ranges::find(pools.active,callback.projectile,&Slot::address);
            if(slot==pools.active.end()||!frame->Find(slot->slot))return {};
            const auto live=[episode=slot->pool]{
                return WorldWriters::projectile_episodes.Live(episode);
            };
            const auto flight=BindLiveProjectileFlight(id,image,slot->slot,slot->address,roster,live);
            if(!flight||flight->Size()!=FlightBytes)return {};
            const auto bytes=flight->Capture();
            if(!flight->Validate(bytes))return {};
            auto encoded=frame->canonical_.begin()+index*RowBytes;
            for(unsigned n=0;n<4;++n)encoded[n]=uint8_t((slot->slot+1)>>(24-8*n));
            std::copy(bytes.begin(),bytes.end(),encoded+4);

            Row row{slot->slot,index};
            for(size_t n=0;n<BodyWords.size();++n)row.body[n]=Read<uint32_t>(slot->address,BodyWords[n]);
            for(size_t n=0;n<EffectWords.size();++n)row.effect[n]=Read<uint32_t>(callback.effect,EffectWords[n]);
            for(size_t n=0;n<EffectAssets.size();++n){
                auto& asset=row.assets[n];
                asset.address=Read<uintptr_t>(callback.effect,EffectAssets[n]);
                if(!Witness(asset.address,asset.witness))return {};
            }
            for(size_t n=0;n<ChildCount;++n){
                const size_t at=0x40+n*16;
                row.child[n]=Read<uintptr_t>(slot->address,at);
                // This route restores only projectiles with no authored child
                // spawns. A pending child owns a separate resource lifetime.
                if(row.child[n])return {};
                row.child_state[n*2]=Read<uint32_t>(slot->address,at+8);
                row.child_state[n*2+1]=Read<uint32_t>(slot->address,at+12);
            }
            const auto repeat=std::span<const uint8_t>(bytes).subspan(FlightBytes-4-row.repeat.size(),row.repeat.size());
            std::ranges::copy(repeat,row.repeat.begin());
            frame->rows_.push_back(std::move(row));
        }
        return frame;
    }

    template<class Apply>
    bool Restore(uintptr_t image,StateRecords records,Apply&& apply)const{
        if(image!=image_||!OwnsRows()||!std::ranges::equal(records.Find(id_),canonical_)||!ValidateLinks(records))return false;
        const auto bindings=callbacks_.Bindings();
        std::vector<ProjectileRepeatDomain> repeat;
        repeat.reserve(rows_.size());
        using JStarsRollbackClockHooks::Detail::Fetch;
        for(size_t i=0;i<rows_.size();++i){
            const auto& row=rows_[i];
            const auto& binding=bindings[i];
            std::array<uint8_t,Flight::DefinitionBytes> definition{};
            if(!Fetch(binding.definition,0,definition)||Checksum(definition)!=binding.definition_key)return false;
            for(const auto& asset:row.assets){
                uint32_t current{};
                if(!Witness(asset.address,current)||current!=asset.witness)return false;
            }
            auto body=std::span(reinterpret_cast<uint8_t*>(binding.projectile),Flight::BodyBytes);
            repeat.emplace_back(id_,row.slot,image,body.subspan(RepeatOffset,ProjectileRepeatDomain::Extent),
                []{return true;},roster_);
            if(!repeat.back().Validate(row.repeat))return false;
        }
        // Discarding a speculative row also requires knowing that it owns no
        // external renderer allocation or active emitter.
        auto current=ProjectileEffectFrame::Capture(image);
        if(!current)return false;
        for(const auto& row:current->Bindings())
            if(!SimpleEffect(row.effect)||std::ranges::find(slots_,row.projectile,&Slot::address)==slots_.end())return false;

        return callbacks_.Restore(image,bindings,[&]() noexcept{
            if(!std::forward<Apply>(apply)())return false;
            for(const auto& current_row:current->Bindings()){
                if(std::ranges::find(bindings,current_row.projectile,&RestoreBinding::projectile)==bindings.end()){
                    Write(current_row.projectile,0x14,int32_t{-1});
                    Write(current_row.projectile,0x38,uintptr_t{});
                }
                if(std::ranges::find(bindings,current_row.effect,&RestoreBinding::effect)!=bindings.end())continue;
                for(const auto at:EffectAssets)Write(current_row.effect,at,uintptr_t{});
                Write(current_row.effect,0x128,uintptr_t{});
                Write(current_row.effect,0x130,uintptr_t{});
            }
            for(size_t i=0;i<rows_.size();++i){
                const auto& row=rows_[i];
                const auto& binding=bindings[i];
                Write(binding.projectile,0x38,binding.definition);
                for(size_t n=0;n<BodyWords.size();++n)Write(binding.projectile,BodyWords[n],row.body[n]);
                for(size_t n=0;n<ChildCount;++n){
                    Write(binding.projectile,0x40+n*16,uintptr_t{});
                    Write(binding.projectile,0x48+n*16,row.child_state[n*2]);
                    Write(binding.projectile,0x4c+n*16,row.child_state[n*2+1]);
                }
                repeat[i].Apply(row.repeat);
                for(size_t n=0;n<EffectWords.size();++n)Write(binding.effect,EffectWords[n],row.effect[n]);
                for(size_t n=0;n<EffectAssets.size();++n)Write(binding.effect,EffectAssets[n],row.assets[n].address);
                Write(binding.effect,0x128,image+0x7e970);
                Write(binding.effect,0x130,binding.projectile);
                RestoreDormantAudio(binding.effect);
            }
            return true;
        });
    }
};

struct BoundProjectileRewind {
    std::unique_ptr<StateDomain> domain;
    std::shared_ptr<const ProjectileRewindFrame> local;
};

inline std::optional<BoundProjectileRewind> BindProjectileRewind(uint32_t id,uintptr_t image,
        const LiveProjectilePools& pools,std::span<const int> targets,std::span<const uint8_t> effect_partition,
        uint32_t partition_id=32){
    auto local=ProjectileRewindFrame::Capture(id,partition_id,image,pools,targets,effect_partition);
    if(!local)return {};
    return BoundProjectileRewind{std::make_unique<ProjectileRewindFrame::Domain>(local),std::move(local)};
}
}
