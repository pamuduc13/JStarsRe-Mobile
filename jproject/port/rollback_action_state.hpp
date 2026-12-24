// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_action_asset.hpp"
#include "rollback_snapshot.hpp"
#include "replus_motion_probe.hpp"

namespace JStarsRollback {
// The native command and animation contexts own separate instances of the
// same condition evaluator. Callback registrations are local to the engine.
class ActionConditionCache {
public:
    static constexpr size_t Extent=0x3d0, Size=232;
    ActionConditionCache()=default;
    ActionConditionCache(std::span<uint8_t> engine,uintptr_t base):engine_(engine),base_(base){
        if(engine_.size()!=Extent||Read<uintptr_t>(0)!=base_+0x7aef70)
            throw std::invalid_argument("condition evaluator binding");
        configuration_=Read<uint32_t>(0x2e8);
        std::memcpy(callbacks_.data(),engine_.data()+8,callbacks_.size());
    }
    bool Stable()const noexcept{
        return engine_.size()==Extent&&Read<uintptr_t>(0)==base_+0x7aef70&&
            Read<uint32_t>(0x2e8)==configuration_&&std::memcmp(callbacks_.data(),engine_.data()+8,callbacks_.size())==0;
    }
    void Append(Bytes& out)const{
        const auto count=Read<uint32_t>(0x2ec);
        if(count>16)throw std::runtime_error("invalid native condition cache count");
        Put32(out,configuration_);
        Put32(out,count);
        for(size_t at=0x2f0;at<=0x2f8;at+=4)Put32(out,Read<uint32_t>(at));
        for(size_t n=0;n<48;++n)Put32(out,n<count*3?Read<uint32_t>(0x2fc+n*4):0u);
        for(size_t at=0x3bc;at<=0x3cc;at+=4)Put32(out,Read<uint32_t>(at));
    }
    bool Validate(std::span<const uint8_t> bytes,size_t edge_count)const noexcept{
        if(bytes.size()!=Size||Get32(bytes)!=configuration_)return false;
        const auto count=Get32(bytes.subspan(4));if(count>16)return false;
        const auto current=Get32(bytes.subspan(12));if(current!=UINT32_MAX&&current>=edge_count)return false;
        for(size_t n=0;n<16;++n){
            const auto cell=bytes.subspan(20+n*12,12);
            if(n<count){if(Get32(cell.subspan(4))>=edge_count)return false;}
            else if(Get32(cell)||Get32(cell.subspan(4))||Get32(cell.subspan(8)))return false;
        }
        return true;
    }
    void Apply(std::span<const uint8_t> bytes)noexcept{
        const auto count=Get32(bytes.subspan(4));Write(0x2ec,count);
        for(size_t n=0;n<3;++n)Write(0x2f0+n*4,Get32(bytes.subspan(8+n*4)));
        for(size_t n=0;n<count*3;++n)Write(0x2fc+n*4,Get32(bytes.subspan(20+n*4)));
        for(size_t n=0;n<5;++n)Write(0x3bc+n*4,Get32(bytes.subspan(212+n*4)));
    }
private:
    std::span<uint8_t> engine_;
    uintptr_t base_{};
    uint32_t configuration_{};
    std::array<uint8_t,0x2e0> callbacks_{};
    template<class T>T Read(size_t at)const noexcept{return ActionAsset::Read<T>(engine_,at);}
    void Write(size_t at,uint32_t word)noexcept{std::memcpy(engine_.data()+at,&word,sizeof(word));}
};

// Fixed authored-group condition engine, not an entire action graph/runner.
// Native249c0 allocates the animation node (0x80); its24c50 factory allocates
// the condition engine (0x3d0). Authored resources and node/engine allocation
// generations remain local bindings. No pointer is written into snapshots.
class ActionConditionDomain final:public StateDomain {
    uint32_t id_,actor_{},character_,action_,group_;
    void* engine_;const void* node_;const void* view_;
    uintptr_t base_;std::function<bool()> live_;
    ActionAsset asset_;
    ActionConditionCache cache_;
    uintptr_t group_record_{};uint32_t group_edges_{};
    template<class T>T Read(const void* p,size_t at)const noexcept{return JStarsMotionProbe::Field<T>(p,at);}
    bool Resource()const noexcept{
        return asset_.Matches({static_cast<const uint8_t*>(view_),0xc0})&&
            ActionAsset::Read<uint32_t>(asset_.Record(ActionAsset::Commands,0),0)==action_&&
            Read<uint16_t>(reinterpret_cast<const void*>(group_record_),0)==2&&
            Read<uint16_t>(reinterpret_cast<const void*>(group_record_),6)==group_edges_;
    }
public:
    // The lifetime guard covers node, engine, immutable asset and resource view.
    // Base is independently validated; this class does not certify heap epochs.
    ActionConditionDomain(uint32_t id,void* engine,size_t engine_extent,const void* node,size_t node_extent,
        const void* view,size_t view_extent,std::span<const uint8_t> asset,uint32_t character,uint32_t action,uint32_t group,
        uintptr_t base,std::function<bool()> live):id_(id),character_(character),action_(action),group_(group),
        engine_(engine),node_(node),view_(view),base_(base),live_(std::move(live)){
        if(!id_||!engine_||engine_extent<0x3d0||!node_||node_extent<0x80||!view_||view_extent<0xc0||
           !base_||!live_||!live_())throw std::invalid_argument("authored condition binding");
        // These native object/resource ranges are disjoint. Reject aliases before any
        // read: metadata inside a mutable engine range would otherwise enter
        // the supposedly scalar payload and be overwritten during Apply.
        const std::array<std::pair<uintptr_t,size_t>,4> ranges{{
            {reinterpret_cast<uintptr_t>(engine_),0x3d0},{reinterpret_cast<uintptr_t>(node_),0x80},
            {reinterpret_cast<uintptr_t>(view_),0xc0},{reinterpret_cast<uintptr_t>(asset.data()),asset.size()}}};
        for(size_t n=0;n<ranges.size();++n){const auto [at,size]=ranges[n];
            if(!at||!size||at>std::numeric_limits<uintptr_t>::max()-size||(n<3&&(at&7)))
                throw std::invalid_argument("authored condition allocation range");
        }
        for(size_t a=0;a<ranges.size();++a)for(size_t b=a+1;b<ranges.size();++b)
            if(ranges[a].first<ranges[b].first+ranges[b].second&&ranges[b].first<ranges[a].first+ranges[a].second)
                throw std::invalid_argument("overlapping authored condition allocations");
        if(asset.size()>65536)
            throw std::invalid_argument("authored condition asset");
        asset_=ActionAsset(asset);
        const auto record=asset_.Record(ActionAsset::Groups,group_);
        if(record.empty()||asset_.Count(ActionAsset::Commands)!=1)
            throw std::invalid_argument("authored condition group identity");
        group_record_=reinterpret_cast<uintptr_t>(record.data());
        group_edges_=ActionAsset::Read<uint16_t>(record,6);
        const size_t first=ActionAsset::Read<uint16_t>(record,4), edges=asset_.Count(ActionAsset::Edges);
        if(first>edges||group_edges_>edges-first||!Resource())throw std::invalid_argument("authored condition edge extent");
        const int actor=Read<int>(node_,8);if(actor<0||actor>=24)throw std::invalid_argument("authored condition actor");actor_=uint32_t(actor);
        if(Read<uintptr_t>(engine_,0)!=base_+0x7aef70||Read<uintptr_t>(node_,0)!=base_+0x7aef10||
           Read<uintptr_t>(node_,0x40)!=reinterpret_cast<uintptr_t>(engine_)||Read<uintptr_t>(node_,0x30)!=reinterpret_cast<uintptr_t>(view_)||
           Read<uintptr_t>(node_,0x38)!=group_record_)throw std::invalid_argument("native condition engine ownership");
        cache_=ActionConditionCache({static_cast<uint8_t*>(engine_),ActionConditionCache::Extent},base_);
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 1;}
    size_t Size()const noexcept override{return 16+ActionConditionCache::Size;}
    bool Stable()const noexcept override{
        try{return live_()&&Read<uintptr_t>(engine_,0)==base_+0x7aef70&&Read<uintptr_t>(node_,0)==base_+0x7aef10&&
            Read<uint32_t>(node_,8)==actor_&&Read<uintptr_t>(node_,0x40)==reinterpret_cast<uintptr_t>(engine_)&&
            Read<uintptr_t>(node_,0x30)==reinterpret_cast<uintptr_t>(view_)&&Read<uintptr_t>(node_,0x38)==group_record_&&
            Resource()&&cache_.Stable();
        }catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes bytes;bytes.reserve(Size());AppendCapture(bytes);return bytes;
    }
    void AppendCapture(Bytes& bytes)const override{
        for(auto word:{actor_,character_,action_,group_})Put32(bytes,word);
        cache_.Append(bytes);
    }
    bool Validate(std::span<const uint8_t> b)const noexcept override{
        if(b.size()!=Size())return false;
        const uint32_t expected[]{actor_,character_,action_,group_};
        for(size_t n=0;n<4;++n)if(Get32(b.subspan(n*4))!=expected[n])return false;
        return cache_.Validate(b.subspan(16),group_edges_);
    }
    void Apply(std::span<const uint8_t> b)noexcept override{
        cache_.Apply(b.subspan(16));
    }
};
}
