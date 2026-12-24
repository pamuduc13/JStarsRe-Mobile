// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_clock_hooks.hpp"
#include "rollback_stage_collision_state.hpp"
#include <unordered_map>
#include <unordered_set>

namespace JStarsRollback {

// 217fb0 publishes three actor matrices to resident models. 332c70 marks
// their parent chain dirty. Phase transitions and actor allocation are separate.
class StageActorPoseDomain final : public StateDomain {
    using Matrix=std::array<uint32_t,16>;
    static constexpr uint32_t Dirty=0x30,UsesMatrix=0x1000;
    static constexpr uint32_t Missing=UINT32_MAX;
    static constexpr size_t MaxActors=1024,MaxModels=8192;
    struct Actor {
        uintptr_t address;
        std::array<uintptr_t,3> models;
    };
    struct Model {
        uintptr_t address{},parent{},matrix{};
        uint32_t capability{};
        bool direct{},save_matrix{};
    };
    uint32_t id_,map_;
    uintptr_t image_;
    std::function<bool()> live_;
    std::vector<Actor> actors_;
    std::vector<Model> models_;
    uint64_t topology_;
    size_t matrices_{};

    static bool SameActor(uintptr_t image,const Actor& actor) noexcept{
        using JStarsRollbackClockHooks::Detail::Fetch;
        uintptr_t type{};
        uint32_t phase{};
        std::array<uintptr_t,3> models{};
        return Fetch(actor.address,0,type)&&type==image+0x7ce090&&
            Fetch(actor.address,0x140,phase)&&phase==2&&
            Fetch(actor.address,0x290,models)&&models==actor.models;
    }
    static void SaveMatrix(Bytes& bytes,uintptr_t address){
        using JStarsRollbackClockHooks::Detail::Fetch;
        Matrix matrix{};
        if(!Fetch(address,0,matrix))throw std::runtime_error("stage actor matrix unavailable");
        for(const auto word:matrix)Put32(bytes,word);
    }
    static void Write(uintptr_t address,uint32_t value) noexcept{
        std::memcpy(reinterpret_cast<void*>(address),&value,4);
    }

public:
    StageActorPoseDomain(uint32_t id,uint32_t map,uintptr_t image,std::span<const uintptr_t> actors,
                         const StageCollisionDomain& collision,std::function<bool()> live)
        :id_(id),map_(map),image_(image),live_(std::move(live)){
        using JStarsRollbackClockHooks::Detail::Fetch;
        if(!id_||!image_||actors.empty()||actors.size()>MaxActors||!live_||!live_())
            throw std::invalid_argument("stage actor pose binding");
        std::unordered_map<uintptr_t,uint32_t> indices;
        const auto add=[&](uintptr_t address){
            if(!address)return Missing;
            if(const auto found=indices.find(address);found!=indices.end())return found->second;
            if(models_.size()==MaxModels)throw std::invalid_argument("stage actor pose model limit");
            const auto slot=static_cast<uint32_t>(models_.size());
            indices.emplace(address,slot);
            models_.push_back({address});
            return slot;
        };
        Bytes topology;
        Put32(topology,static_cast<uint32_t>(actors.size()));
        std::unordered_set<uintptr_t> actor_addresses,matrices;
        for(const auto address:actors){
            Actor actor{address,{}};
            if(!actor_addresses.insert(address).second||!Fetch(address,0x290,actor.models)||!SameActor(image_,actor))
                throw std::invalid_argument("stage actor pose owner");
            actors_.push_back(actor);
            for(const auto model:actor.models)Put32(topology,add(model));
        }
        const auto direct_models=models_.size();
        for(size_t index=0;index<models_.size();++index){
            auto& model=models_[index];
            uint32_t flags{};
            if(!Fetch(model.address,0x18,flags)||!Fetch(model.address,0x60,model.parent))
                throw std::invalid_argument("stage model linkage");
            if(index<direct_models){
                model.direct=true;
                model.capability=flags&UsesMatrix;
                if(model.capability){
                    if(!Fetch(model.address,0,model.matrix)||!model.matrix||(model.matrix&15)||
                       !matrices.insert(model.matrix).second)
                        throw std::invalid_argument("stage model matrix ownership");
                    model.save_matrix=!collision.OwnsTransform(model.matrix);
                    matrices_+=model.save_matrix;
                }
            }
            Put32(topology,model.capability);
            Put32(topology,model.save_matrix);
            const auto parent=model.parent;
            Put32(topology,add(parent));
        }
        for(auto model:models_){
            size_t depth=0;
            for(;model.parent;model=models_[indices.at(model.parent)])
                if(++depth>models_.size())throw std::invalid_argument("stage model parent cycle");
        }
        topology_=Checksum(topology);
        if(!Stable())throw std::invalid_argument("stage actor pose lifetime");
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 1;}
    size_t Size()const noexcept override{return 12+actors_.size()*(4+3*sizeof(Matrix))+models_.size()*4+matrices_*sizeof(Matrix);}
    bool Stable()const noexcept override{
        using JStarsRollbackClockHooks::Detail::Fetch;
        try{
            if(!live_())return false;
            for(const auto& actor:actors_)
                if(!SameActor(image_,actor)||!StageCollisionDomain::Writable(actor.address+0x10,0xc4))return false;
            for(const auto& model:models_){
                uintptr_t parent{},matrix{};
                uint32_t flags{};
                if(!Fetch(model.address,0x60,parent)||parent!=model.parent||
                   !Fetch(model.address,0x18,flags)||!StageCollisionDomain::Writable(model.address+0x18,4))return false;
                if(model.direct&&(flags&UsesMatrix)!=model.capability)return false;
                if(model.matrix&&(!Fetch(model.address,0,matrix)||matrix!=model.matrix||
                   (model.save_matrix&&!StageCollisionDomain::Writable(matrix,sizeof(Matrix)))))return false;
            }
            return true;
        }catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes result;
        result.reserve(Size());
        AppendCapture(result);
        return result;
    }
    void AppendCapture(Bytes& bytes)const override{
        using JStarsRollbackClockHooks::Detail::Fetch;
        Put32(bytes,map_);
        Put64(bytes,topology_);
        for(const auto& actor:actors_){
            uint32_t pending{};
            if(!Fetch(actor.address,0xd0,pending))throw std::runtime_error("stage actor pose pending state");
            Put32(bytes,pending);
            for(size_t n=0;n<3;++n)SaveMatrix(bytes,actor.address+0x10+n*sizeof(Matrix));
        }
        for(const auto& model:models_){
            uint32_t flags{};
            if(!Fetch(model.address,0x18,flags))throw std::runtime_error("stage model dirty state");
            Put32(bytes,flags&Dirty);
            if(model.save_matrix)SaveMatrix(bytes,model.matrix);
        }
    }
    bool Validate(std::span<const uint8_t> bytes)const noexcept override{
        if(bytes.size()!=Size()||Get32(bytes)!=map_||Get64(bytes.subspan(4))!=topology_)return false;
        size_t offset=12;
        const auto word=[&](){const auto value=Get32(bytes.subspan(offset));offset+=4;return value;};
        const auto finite=[&](size_t count){
            for(size_t n=0;n<count;++n)if((word()&0x7f800000)==0x7f800000)return false;
            return true;
        };
        for(size_t n=0;n<actors_.size();++n)
            if(word()>1||!finite(48))return false;
        for(const auto& model:models_)if((word()&~Dirty)||(model.save_matrix&&!finite(16)))return false;
        return true;
    }
    void Apply(std::span<const uint8_t> bytes)noexcept override{
        size_t offset=12;
        const auto word=[&](){const auto value=Get32(bytes.subspan(offset));offset+=4;return value;};
        for(const auto& actor:actors_){
            Write(actor.address+0xd0,word());
            for(size_t n=0;n<48;++n)Write(actor.address+0x10+n*4,word());
        }
        for(const auto& model:models_){
            uint32_t flags{};
            std::memcpy(&flags,reinterpret_cast<const void*>(model.address+0x18),4);
            Write(model.address+0x18,(flags&~Dirty)|word());
            if(model.save_matrix)for(size_t n=0;n<16;++n)Write(model.matrix+n*4,word());
        }
    }
};
}
