// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>

namespace JStarsRollback {
// Private replay uses the collision implementation from the pinned title.
// All mutable native storage belongs to one scratch world. It never replaces
// the game's collision singleton, writes the live layers, or invokes a fighter
// callback. The consumer applies queue admission and damage in the replay world.
class MeleeContactWorld {
public:
    struct alignas(16) Capsule {
        std::array<float,4> start,end;
        float radius;
    };
    enum class Layer : unsigned { Receiver=4, Attack=5 };
    struct Volume {
        Capsule capsule;
        Layer layer;
        int actor;
        uint32_t allowed_receivers{}; // Native attack slot +0x30. Zero permits every receiver.
        bool attack_targets_only{};  // Native attack slot +0x34.
    };
    struct Contact {
        uint32_t receiver_slot, attack_slot;
        bool operator==(const Contact&) const = default;
    };
    static constexpr size_t MaxVolumes=16;
    struct Batch {
        std::array<Contact,MaxVolumes*MaxVolumes> contacts{};
        size_t count{};
    };
private:
    template<size_t N> struct alignas(16) Block {std::array<uint8_t,N> bytes{};};
    uintptr_t image_;
    Block<0x60> manager_;
    Block<0x1070> receiver_,attack_;
    std::array<void*,6> layers_{};
    std::array<Block<0x900>,MaxVolumes> bodies_;
    std::array<Block<0x70>,MaxVolumes*MaxVolumes> points_;
    std::array<Block<0x40>,MaxVolumes> slots_;
    using Init=void (__attribute__((sysv_abi)) *)(void*);
    using InitLayer=void (__attribute__((sysv_abi)) *)(void*,int);
    using Allocate=void* (__attribute__((sysv_abi)) *)(void*);
    using Register=void (__attribute__((sysv_abi)) *)(void*,int,int,int,const Capsule*,int,void*,void*);
    template<class Fn> auto At(uintptr_t rva) const {return JStarsGuest::Cast<Fn>(image_+rva);}
    template<class T> static void Set(void* p,size_t offset,T value){
        std::memcpy(static_cast<uint8_t*>(p)+offset,&value,sizeof(value));
    }
    template<class T> static T Get(const void* p,size_t offset){
        T value; std::memcpy(&value,static_cast<const uint8_t*>(p)+offset,sizeof(value));return value;
    }
    void Reset(){
        // Empty native pools still retain layer spatial bounds. Reconstruct
        // those bounds so a previous predicted pose cannot influence a replay.
        At<InitLayer>(0x26f0d0)(&receiver_,4);
        At<InitLayer>(0x26f0d0)(&attack_,5);
        Set(&manager_,0x2c,uint32_t{});
        Set(&manager_,0x3c,uint32_t{});
    }
public:
    // The private loader verifies the title hash before supplying the mapped base.
    explicit MeleeContactWorld(uintptr_t pinned_image):image_(pinned_image){
        layers_[4]=&receiver_;layers_[5]=&attack_;
        Set(&manager_,0,image_+0x7adeb0);
        Set(&manager_,0x10,layers_.data());Set(&manager_,0x18,uint32_t(layers_.size()));
        Set(&manager_,0x20,bodies_.data());Set(&manager_,0x28,uint32_t(bodies_.size()));
        Set(&manager_,0x30,points_.data());Set(&manager_,0x38,uint32_t(points_.size()));
    }
    MeleeContactWorld(const MeleeContactWorld&)=delete;
    MeleeContactWorld& operator=(const MeleeContactWorld&)=delete;

    std::optional<Batch> Query(std::span<const Volume> volumes){
        if(volumes.size()>MaxVolumes)return {};
        for(const auto& v:volumes){
            if(v.actor<0 || v.actor>=24 || (v.layer!=Layer::Receiver && v.layer!=Layer::Attack) ||
               !std::isfinite(v.capsule.radius) || v.capsule.radius<0) return {};
            for(auto x:v.capsule.start)if(!std::isfinite(x))return {};
            for(auto x:v.capsule.end)if(!std::isfinite(x))return {};
        }
        Reset();
        for(size_t i=0;i<volumes.size();++i){
            const auto& v=volumes[i];
            auto* body=At<Allocate>(0x26e020)(&manager_);
            if(body!=&bodies_[i])return {};
            At<Init>(0x3f3d10)(body);
            Set(body,0,image_+0x7d0d70);
            At<Init>(0x26f7e0)(body);
            auto& slot=slots_[i];
            Set(&slot,0,body);Set(&slot,8,v.actor);
            Set(&slot,0x30,v.allowed_receivers);Set(&slot,0x34,uint32_t(v.attack_targets_only));
            const int mask=v.layer==Layer::Receiver ? 1<<5 : 0;
            At<Register>(0x26f970)(body,int(v.layer),mask,mask,&v.capsule,0,nullptr,&slot);
        }
        At<Init>(0x26d790)(&manager_);
        const auto used=Get<uint32_t>(&manager_,0x3c);
        if(used>=points_.size())return {};
        Batch batch;
        for(size_t i=0;i<volumes.size();++i){
            if(volumes[i].layer!=Layer::Receiver)continue;
            auto point=Get<uintptr_t>(&bodies_[i],0x8e0);
            for(unsigned traversed=0;point; ++traversed){
                const auto offset=point-reinterpret_cast<uintptr_t>(points_.data());
                if(traversed>=used || offset%sizeof(points_[0]) || offset/sizeof(points_[0])>=used)return {};
                const auto& p=points_[offset/sizeof(points_[0])];
                if(Get<int>(&p,0x10)==5){
                    const auto target=Get<uintptr_t>(&p,0x60)-reinterpret_cast<uintptr_t>(bodies_.data());
                    if(target%sizeof(bodies_[0]))return {};
                    const auto source=target/sizeof(bodies_[0]);
                    if(source>=volumes.size() || volumes[source].layer!=Layer::Attack ||
                       Get<const void*>(&bodies_[source],0x8c8)!=&slots_[source])return {};
                    const auto& v=volumes[source];
                    if(!v.attack_targets_only && (!v.allowed_receivers || (v.allowed_receivers & (1u<<volumes[i].actor)))){
                        if(batch.count==batch.contacts.size())return {};
                        batch.contacts[batch.count++]={uint32_t(i),uint32_t(source)};
                    }
                }
                point=Get<uintptr_t>(&p,0);
            }
        }
        return batch;
    }
};
}
