// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_clock_hooks.hpp"
#include "rollback_stage_collision_state.hpp"
#include <unordered_map>
#include <unordered_set>

namespace JStarsRollback {
// Group order comes from the stage's object registry. Native addresses are
// only used for discovery. Group, link and member order determine wire IDs.
inline std::unique_ptr<StageCollisionDomain> BindNativeStageGraph(uint32_t id,uint32_t stage,uintptr_t image,
        std::span<const uintptr_t> group_order,std::function<bool()> live){
    using Domain=StageCollisionDomain;
    using JStarsRollbackClockHooks::Detail::Fetch;
    using JStarsRollbackClockHooks::Detail::FetchBytes;
    if(!id||!image||image>UINTPTR_MAX-0x7cdd40||group_order.empty()||
       group_order.size()>Domain::MaxGroups||!live||!live())return {};

    const auto bytes=[](uintptr_t address,size_t length){return std::span(reinterpret_cast<uint8_t*>(address),length);};
    std::vector<Domain::Group> groups;
    std::vector<Domain::Proxy> proxies;
    std::vector<Domain::Primitive> primitives;
    std::vector<uintptr_t> pending;
    std::unordered_map<uintptr_t,uint32_t> proxy_indices,primitive_indices;
    std::unordered_set<uintptr_t> unique_groups,unique_links;
    const auto add_proxy=[&](uintptr_t address)->std::optional<uint32_t>{
        if(!address||(address&15))return {};
        if(const auto found=proxy_indices.find(address);found!=proxy_indices.end())return found->second;
        if(pending.size()==Domain::MaxProxies)return {};
        const auto index=static_cast<uint32_t>(pending.size());
        proxy_indices.emplace(address,index);
        pending.push_back(address);
        return index;
    };
    groups.reserve(group_order.size());
    for(const auto group:group_order){
        uintptr_t table{},node{};
        if(!unique_groups.insert(group).second||!Fetch(group,0,table)||table!=image+0x7cdd40||!Fetch(group,0xb0,node))
            return {};
        auto& binding=groups.emplace_back(Domain::Group{bytes(group,Domain::GroupBytes),{}});
        while(node){
            if(unique_links.size()==Domain::MaxLinks||!unique_links.insert(node).second)return {};
            std::array<uintptr_t,2> entry{};
            if(!Fetch(node,0,entry))return {};
            const auto index=add_proxy(entry[1]);
            if(!index)return {};
            binding.links.push_back({bytes(node,Domain::LinkBytes),*index});
            node=entry[0];
        }
    }
    size_t total_members{};
    for(size_t index=0;index<pending.size();++index){
        const auto object=pending[index];
        struct Header {uintptr_t parent,transform;uint32_t count;};
        Header properties{};
        if(!Fetch(object,0x30,properties)||properties.count>Domain::MaxMembers-total_members)return {};
        total_members+=properties.count;
        const auto extent=Domain::ProxyHeader+properties.count*Domain::MemberBytes;
        const auto parent=properties.parent?add_proxy(properties.parent):std::optional(Domain::NoParent);
        if(!parent||extent>UINTPTR_MAX-object)return {};
        std::span<uint8_t> transform;
        std::array<uint8_t,Domain::TransformBytes> memory;
        if(properties.transform){
            if(!Fetch(properties.transform,0,memory))return {};
            transform=bytes(properties.transform,memory.size());
        }
        auto& binding=proxies.emplace_back(Domain::Proxy{bytes(object,extent),*parent,{},transform});
        binding.members.reserve(properties.count);
        for(size_t member=0;member<properties.count;++member){
            const size_t at=Domain::ProxyHeader+member*Domain::MemberBytes;
            struct Member {uint32_t kind,reserved;uintptr_t address;};
            Member entry{};
            if(!Fetch(object,at,entry)||!entry.address)return {};
            if(!entry.kind){
                const auto child=add_proxy(entry.address);
                if(!child)return {};
                binding.members.push_back({0,*child});
                continue;
            }
            const auto length=Domain::PrimitiveBytes(entry.kind);
            std::array<uint8_t,0x50> sample;
            if(!length||!FetchBytes(entry.address,0,sample.data(),length))return {};
            const auto [found,inserted]=primitive_indices.try_emplace(entry.address,static_cast<uint32_t>(primitives.size()));
            if(inserted)primitives.push_back({entry.kind,bytes(entry.address,length)});
            else if(primitives[found->second].kind!=entry.kind)return {};
            binding.members.push_back({entry.kind,found->second});
        }
    }
    if(proxies.empty()||!live())return {};
    try{
        return std::make_unique<Domain>(id,stage,image,std::move(groups),std::move(proxies),std::move(primitives),std::move(live));
    }catch(const std::invalid_argument&){return {};}
    catch(const std::runtime_error&){return {};}
}
}
