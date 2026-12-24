// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "rollback_tag_basis_wire.hpp"
#include "rollback_health_hooks.hpp"
#include "rollback_worker_hooks.hpp"
#include <cmath>

namespace JStarsRollback::TagSteering {
inline constexpr size_t CodeSize = 64;

namespace Detail {
namespace Asm = JStarsRollbackWorkerHooks::Detail;
namespace Health = JStarsRollbackHealthHooks::Detail;
using Lookup = uintptr_t (__attribute__((sysv_abi)) *)(int);
using Read = void (__attribute__((sysv_abi)) *)(uintptr_t,float*);
inline uintptr_t image{};
inline Lookup controller{}, viewport{}, follow{};
inline Read read_native{};
// These opaque tokens are passed only between a paired lookup and direction
// read at the verified fighter movement sites. The fifth token supplies the
// same prefill direction for an unbound synchronized seat on both PCs.
inline std::array<uint8_t,5> seats{};

inline int SynchronizedSeat(int actor) noexcept {
    if (!TagBasisWire::Active() || unsigned(actor)>=24) return -1;
    const uintptr_t input=controller(actor);
    if (!input) return -1;
    auto field=[&]<class T>(size_t offset) {
        T v; std::memcpy(&v,reinterpret_cast<const void*>(input+offset),sizeof(v)); return v;
    };
    if (field.template operator()<uintptr_t>(0)!=image+0x7b1e20 ||
        field.template operator()<int>(0x20c)!=actor || field.template operator()<int>(0x214)!=2) return -1;
    const unsigned source=field.template operator()<unsigned>(0x210);
    uintptr_t config{};
    unsigned seat{};
    if (source<4 && Health::Fetch(image,0x7e4fe8,config) &&
        Health::Fetch(config,0xd0+0x94*source,seat) && seat<4) return int(seat);
    return 4;
}

inline uintptr_t Resolve(int actor,Lookup native) {
    const int seat=SynchronizedSeat(actor);
    return seat<0 ? native(actor) : reinterpret_cast<uintptr_t>(&seats[seat]);
}
inline uintptr_t __attribute__((sysv_abi)) View(int actor){ return Resolve(actor,viewport); }
inline uintptr_t __attribute__((sysv_abi)) Follow(int actor){ return Resolve(actor,follow); }
inline void __attribute__((sysv_abi)) Direction(uintptr_t camera,float* out) {
    const auto index=camera-reinterpret_cast<uintptr_t>(seats.data());
    if(index>=seats.size()){ read_native(camera,out); return; }
    const auto vector=TagBasisWire::Decode(index<4 ? TagBasisWire::ForSeat(unsigned(index)) : 0);
    std::memcpy(out,vector.data(),sizeof(vector));
}

// The publisher can run during scene construction/retirement. Copy the
// roster and camera lookup fields while checking every guest read. Native
// camera objects and their component handles never escape this attempt.
inline uint32_t SampleLocal() noexcept {
    uintptr_t config{},record{},owner{},components{},camera_component{};
    int roster{},actor{},handle{};
    Health::Binding scene{};
    if (!Health::Fetch(image,0x7e4fe8,config) || !Health::Fetch(config,0x48158,roster) ||
        unsigned(roster)>=4 || !Health::ResolveScene(image,scene) ||
        !Health::Fetch(scene.teams,0x20+sizeof(uintptr_t)*unsigned(roster),record) ||
        !Health::Fetch(record,8,owner) || !Health::Fetch(owner,8,actor) || unsigned(actor)>=24 ||
        !Health::Fetch(owner,0x18,components) || !Health::Fetch(components,5*sizeof(uintptr_t),camera_component) ||
        !Health::Fetch(camera_component,0x34,handle) || handle<=0) return 0;
    uintptr_t system{},manager{},map{},keys{},values{};
    uint32_t count{};
    if(!Health::Fetch(image,0x7e6fe8,system) || !Health::Fetch(system,0x20,manager) ||
       !Health::Fetch(manager,8,map) || !Health::Fetch(map,0,keys) || !Health::Fetch(map,0x10,values) ||
       !Health::Fetch(map,0x20,count) || count>4096) return 0;
    // Native 2682b0 looks up the follow handle in this sorted camera map.
    uint32_t lo=0,hi=count;
    while(lo<hi) {
        const auto mid=lo+(hi-lo)/2;
        uint32_t key{};
        if (!Health::Fetch(keys,sizeof(key)*mid,key)) return 0;
        if(key<uint32_t(handle)){lo=mid+1;continue;}
        if(key>uint32_t(handle)){hi=mid;continue;}
        uintptr_t camera{},vt{};
        int bound_actor{};
        std::array<float,8> pose{};
        if (!Health::Fetch(values,sizeof(uintptr_t)*mid,camera) || !Health::Fetch(camera,0,vt) ||
            vt!=image+0x7b11b0 || !Health::Fetch(camera,0xf4,bound_actor) || bound_actor!=actor ||
            !Health::Fetch(camera,0x90,pose)) return 0;
        const float x=pose[4]-pose[0], z=pose[6]-pose[2];
        const float length=std::hypot(x,z);
        return std::isfinite(length) && length>0 ? TagBasisWire::Encode(x/length,z/length) : 0;
    }
    return 0;
}

inline std::vector<uint8_t> Call(uintptr_t from,uintptr_t to) {
    const auto difference=int64_t(to)-int64_t(from+5);
    JStarsMods::Require(difference>=INT32_MIN && difference<=INT32_MAX,"tag steering thunk is out of reach");
    std::vector<uint8_t> code{0xe8,0,0,0,0};
    const auto rel=static_cast<int32_t>(difference);
    std::memcpy(code.data()+1,&rel,sizeof(rel));
    return code;
}
}

inline void Prepare(uintptr_t base,size_t size,void* storage) {
    using namespace Detail;
    JStarsMods::Require(!image && storage,"duplicate tag steering setup");
    auto* code=static_cast<uint8_t*>(storage);
    auto thunk=[&](size_t offset,uintptr_t fn) {
        Asm::WriteJump(code+offset,fn); return reinterpret_cast<uintptr_t>(code+offset);
    };
    const auto view=thunk(0,uintptr_t(&View));
    const auto world=thunk(16,uintptr_t(&Follow));
    const auto read=thunk(32,uintptr_t(&Direction));
    JStarsMods::Require(FlushInstructionCache(GetCurrentProcess(),code,CodeSize),"tag steering thunk publication");
    auto replace=[&](size_t site,std::vector<uint8_t> before,uintptr_t target) {
        Asm::RequireCode(base,size,site,before);
        auto after=Call(base+site,target);
        after.resize(before.size(),0x90);
        JStarsMods::plan.patches.push_back({"rollback:tag-human-steering",site,std::move(before),std::move(after)});
    };
    auto call=[&](size_t site,size_t original,uintptr_t fn){replace(site,Call(base+site,base+original),fn);};
    // Ground, jump and aerial-fall movement. The first two open-code the
    // same world follow lookup as 3fb60. The last two ordinarily use the
    // actor's displayed viewport, which differs across peers after a tag.
    replace(0x2c90a,JStarsMods::Hex("e821f200004885c07422488b08be020000004889c7ff5130"),world);
    replace(0x2e855,JStarsMods::Hex("e8d6d200004885c0741f488b08be020000004889c7ff5130"),world);
    call(0x2c931,0x266cb0,read);
    call(0x2e879,0x266cb0,read);
    call(0x327b9,0x3fb20,view);
    call(0x327e1,0x266cb0,read);
    call(0x32d7c,0x3fb20,view);
    call(0x32da6,0x266cb0,read);
    // The authored action dispatcher can also aim from an actor's camera,
    // as can the stick-relative target direction controller.
    call(0x3ab3d,0x3fb20,view);
    call(0x3ab64,0x266cb0,read);
    call(0x3affa,0x3fb60,world);
    call(0x3b00a,0x266cb0,read);
    // The action-row selector combines this heading with stick yaw before
    // committing a directional action. A missing remote viewport also used
    // to bypass that directional check entirely.
    replace(0x514e8,JStarsMods::Hex("e843a6feff4885c00f84ae010000488b084889c7ff5128"),view);
    call(0x51512,0x266cb0,read);
    call(0x770f3,0x3fb60,world);
    call(0x770ff,0x266cb0,read);
    image=base;
    viewport=JStarsGuest::Cast<Lookup>(base+0x3fb20);
    follow=JStarsGuest::Cast<Lookup>(base+0x3fb60);
    controller=JStarsGuest::Cast<Lookup>(base+0x3b7d0);
    read_native=JStarsGuest::Cast<Read>(base+0x266cb0);
    TagBasisWire::sample_local=&SampleLocal;
}
}
