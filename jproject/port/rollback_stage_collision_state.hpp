// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_snapshot.hpp"
#include <cstring>
#include <windows.h>

namespace JStarsRollback {

// The stage owner pins these allocations while observing native collision
// changes. Resident proxy transforms and their broadphase caches rewind
// together. Authored primitive dimensions stay in the topology identity.
class StageCollisionDomain final : public StateDomain {
public:
    static constexpr size_t GroupBytes=0xb8, ProxyHeader=0x50, MemberBytes=0x18, LinkBytes=0x10;
    static constexpr size_t BoundsBytes=32, TransformBytes=0x40;
    static constexpr size_t MaxGroups=1024, MaxProxies=4096, MaxLinks=8192, MaxMembers=16384;
    static constexpr uint32_t NoParent=UINT32_MAX;
    struct Link {std::span<const uint8_t> node;uint32_t proxy;};
    struct Group {std::span<uint8_t> memory;std::vector<Link> links;};
    struct Member {uint32_t kind,index;};
    struct Proxy {
        std::span<uint8_t> memory;
        uint32_t parent;
        std::vector<Member> members;
        std::span<uint8_t> transform;
        bool moving{};
        uint64_t static_transform{};
    };
    struct Primitive {uint32_t kind;std::span<const uint8_t> memory;};
    static constexpr size_t PrimitiveBytes(uint32_t kind) noexcept {
        constexpr std::array<size_t,8> extent{0,0x14,0x24,0x20,0x30,0x50,0x20,0x20};
        return kind<extent.size()?extent[kind]:0;
    }
private:
    static constexpr size_t ProxyPayload=1+BoundsBytes;
    uint32_t id_,stage_;
    uintptr_t image_;
    std::vector<Group> groups_;
    std::vector<Proxy> proxies_;
    std::vector<Primitive> primitives_;
    std::function<bool()> live_;
    uint64_t topology_{};
    size_t moving_transforms_{};

    enum class TransformAccess { Unavailable, ReadOnly, Writable };

    static TransformAccess Access(std::span<const uint8_t> transform) noexcept{
        const auto start=uintptr_t(transform.data());
        if(!start||transform.empty()||transform.size()>UINTPTR_MAX-start)
            return TransformAccess::Unavailable;
        bool writable=true;
        for(auto cursor=start;cursor<start+transform.size();){
            MEMORY_BASIC_INFORMATION page{};
            if(!VirtualQuery(reinterpret_cast<const void*>(cursor),&page,sizeof(page))||
               page.State!=MEM_COMMIT||(page.Protect&PAGE_GUARD))return TransformAccess::Unavailable;
            const auto mode=page.Protect&0xff;
            const bool writes=mode==PAGE_READWRITE||mode==PAGE_WRITECOPY||
                mode==PAGE_EXECUTE_READWRITE||mode==PAGE_EXECUTE_WRITECOPY;
            if(!writes&&mode!=PAGE_READONLY&&mode!=PAGE_EXECUTE_READ)return TransformAccess::Unavailable;
            writable=writable&&writes;
            const auto base=uintptr_t(page.BaseAddress);
            if(base>cursor||page.RegionSize>UINTPTR_MAX-base||base+page.RegionSize<=cursor)
                return TransformAccess::Unavailable;
            cursor=base+page.RegionSize;
        }
        return writable?TransformAccess::Writable:TransformAccess::ReadOnly;
    }

    template<class T> static T Read(std::span<const uint8_t> bytes,size_t at) noexcept {
        T result;
        std::memcpy(&result,bytes.data()+at,sizeof(result));
        return result;
    }
    static void Write(std::span<uint8_t> bytes,size_t at,uint32_t value) noexcept {
        std::memcpy(bytes.data()+at,&value,sizeof(value));
    }
    static bool Finite(uint32_t bits) noexcept { return (bits&0x7f800000)!=0x7f800000; }
    static void EncodeGeometry(Bytes& bytes,std::span<const uint8_t> memory){
        for(size_t at=0;at<memory.size();at+=4){
            const auto bits=Read<uint32_t>(memory,at);
            if(!Finite(bits))throw std::runtime_error("invalid native stage geometry");
            Put32(bytes,bits);
        }
    }
    bool Matches() const noexcept {
        for(const auto& group:groups_){
            if(Read<uintptr_t>(group.memory,0)!=image_+0x7cdd40||
               Read<const void*>(group.memory,0xb0)!=(group.links.empty()?nullptr:group.links.front().node.data()))
                return false;
            for(size_t i=0;i<group.links.size();++i){
                const auto& entry=group.links[i];
                const auto* next=i+1<group.links.size()?group.links[i+1].node.data():nullptr;
                if(Read<const void*>(entry.node,0)!=next||
                   Read<const void*>(entry.node,8)!=proxies_[entry.proxy].memory.data())return false;
            }
        }
        for(const auto& proxy:proxies_){
            const auto* parent=proxy.parent==NoParent?nullptr:proxies_[proxy.parent].memory.data();
            if(Read<const void*>(proxy.memory,0x30)!=parent||
               Read<const void*>(proxy.memory,0x38)!=(proxy.transform.empty()?nullptr:proxy.transform.data())||
               Read<uint32_t>(proxy.memory,0x40)!=proxy.members.size())return false;
            if(!proxy.transform.empty()){
                const auto access=Access(proxy.transform);
                if(access==TransformAccess::Unavailable||(proxy.moving&&access!=TransformAccess::Writable)||
                   (!proxy.moving&&Checksum(proxy.transform)!=proxy.static_transform))return false;
            }
            for(size_t n=0;n<proxy.members.size();++n){
                const auto [kind,index]=proxy.members[n];
                const auto* child=kind==0?proxies_[index].memory.data():primitives_[index].memory.data();
                const size_t at=ProxyHeader+n*MemberBytes;
                if(Read<uint32_t>(proxy.memory,at)!=kind||Read<const void*>(proxy.memory,at+8)!=child)return false;
            }
        }
        return true;
    }
    struct Range {uintptr_t start,end;};
    static Range CheckedRange(std::span<const uint8_t> bytes,size_t size,size_t alignment=8){
        const auto start=uintptr_t(bytes.data());
        if(!start||(start&(alignment-1))||bytes.size()!=size||size>UINTPTR_MAX-start)
            throw std::invalid_argument("native stage collision allocation extent");
        return {start,start+size};
    }

public:
    bool OwnsTransform(uintptr_t address)const noexcept{
        return std::ranges::any_of(proxies_,[address](const auto& proxy){
            return proxy.moving&&uintptr_t(proxy.transform.data())==address;
        });
    }

    static bool Writable(uintptr_t address,size_t size) noexcept{
        return Access({reinterpret_cast<const uint8_t*>(address),size})==TransformAccess::Writable;
    }

    StageCollisionDomain(uint32_t id,uint32_t stage,uintptr_t image,std::vector<Group> groups,
                         std::vector<Proxy> proxies,std::vector<Primitive> primitives,
                         std::function<bool()> live)
        :id_(id),stage_(stage),image_(image),groups_(std::move(groups)),proxies_(std::move(proxies)),
         primitives_(std::move(primitives)),live_(std::move(live)){
        if(!id_||!image_||image_>UINTPTR_MAX-0x7cdd40||groups_.empty()||groups_.size()>MaxGroups||
           proxies_.empty()||proxies_.size()>MaxProxies||primitives_.size()>MaxMembers||!live_||!live_())
            throw std::invalid_argument("native stage collision binding");
        std::vector<Range> ranges;
        Bytes topology;
        Put32(topology,static_cast<uint32_t>(groups_.size()));
        Put32(topology,static_cast<uint32_t>(proxies_.size()));
        Put32(topology,static_cast<uint32_t>(primitives_.size()));
        for(const auto& primitive:primitives_){
            const auto extent=PrimitiveBytes(primitive.kind);
            if(!extent)throw std::invalid_argument("unsupported native stage collision primitive");
            ranges.push_back(CheckedRange(primitive.memory,extent,16));
            Put32(topology,primitive.kind);
            EncodeGeometry(topology,primitive.memory);
        }
        size_t link_count=0;
        for(const auto& group:groups_){
            if(group.links.size()>MaxLinks-link_count)throw std::invalid_argument("native stage collision link count");
            link_count+=group.links.size();
            ranges.push_back(CheckedRange(group.memory,GroupBytes));
            Put32(topology,static_cast<uint32_t>(group.links.size()));
            for(const auto& link:group.links){
                if(link.proxy>=proxies_.size())throw std::invalid_argument("native stage collision proxy index");
                ranges.push_back(CheckedRange(link.node,LinkBytes));
                Put32(topology,link.proxy);
            }
        }
        std::vector<uint8_t> children(proxies_.size());
        size_t member_count=0;
        for(size_t n=0;n<proxies_.size();++n){
            auto& proxy=proxies_[n];
            if(proxy.members.size()>MaxMembers-member_count||
               (proxy.parent!=NoParent&&proxy.parent>=proxies_.size()))
                throw std::invalid_argument("native stage collision proxy topology");
            member_count+=proxy.members.size();
            ranges.push_back(CheckedRange(proxy.memory,ProxyHeader+proxy.members.size()*MemberBytes,16));
            Put32(topology,proxy.parent);
            Put32(topology,static_cast<uint32_t>(proxy.transform.size()));
            if(!proxy.transform.empty()){
                ranges.push_back(CheckedRange(proxy.transform,TransformBytes,16));
                const auto access=Access(proxy.transform);
                if(access==TransformAccess::Unavailable)throw std::invalid_argument("stage transform access");
                proxy.moving=access==TransformAccess::Writable;
                Put32(topology,proxy.moving?1u:0u);
                if(proxy.moving)++moving_transforms_;
                else{
                    proxy.static_transform=Checksum(proxy.transform);
                    EncodeGeometry(topology,proxy.transform);
                }
            }
            Put32(topology,static_cast<uint32_t>(proxy.members.size()));
            for(const auto [kind,index]:proxy.members){
                if(kind==0){
                    if(index>=proxies_.size()||proxies_[index].parent!=n||children[index]++)
                        throw std::invalid_argument("native stage collision child index");
                }else if(index>=primitives_.size()||primitives_[index].kind!=kind){
                    throw std::invalid_argument("unsupported native stage collision primitive");
                }
                Put32(topology,kind);
                Put32(topology,index);
            }
        }
        std::sort(ranges.begin(),ranges.end(),[](const auto& a,const auto& b){return a.start<b.start;});
        for(size_t i=1;i<ranges.size();++i)
            if(ranges[i-1].end>ranges[i].start)throw std::invalid_argument("native stage collision allocation alias");
        // Traverse the declared links without following guest pointers.
        std::vector<uint8_t> paths(proxies_.size());
        for(size_t i=0;i<proxies_.size();++i){
            if((proxies_[i].parent!=NoParent)!=bool(children[i]))
                throw std::invalid_argument("unlinked native stage collision child");
            auto at=static_cast<uint32_t>(i);
            while(at!=NoParent&&paths[at]!=2){
                if(paths[at]==1)throw std::invalid_argument("native stage collision parent cycle");
                paths[at]=1;
                at=proxies_[at].parent;
            }
            for(at=static_cast<uint32_t>(i);at!=NoParent&&paths[at]==1;at=proxies_[at].parent)paths[at]=2;
        }
        topology_=Checksum(topology);
        if(!Stable())throw std::invalid_argument("native stage collision ownership changed");
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 4;}
    size_t Size()const noexcept override{return 12+groups_.size()+proxies_.size()*ProxyPayload+moving_transforms_*TransformBytes;}
    bool Stable()const noexcept override{
        try{return live_()&&Matches();}catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes bytes;
        bytes.reserve(Size());
        AppendCapture(bytes);
        return bytes;
    }
    void AppendCapture(Bytes& bytes)const override{
        Put32(bytes,stage_);
        Put64(bytes,topology_);
        for(const auto& group:groups_){
            const auto authored=Read<uint32_t>(group.memory,0x68),current=Read<uint32_t>(group.memory,0x6c);
            if(authored>1||current>1)throw std::runtime_error("unknown native stage collision group state");
            bytes.push_back(static_cast<uint8_t>(authored|(current<<1)));
        }
        for(const auto& proxy:proxies_){
            const auto enabled=Read<uint32_t>(proxy.memory,0x20);
            const auto empty=Read<uint32_t>(proxy.memory,0x24);
            const auto dirty=Read<uint32_t>(proxy.memory,0x28);
            if(enabled>1||empty>1||dirty>1)
                throw std::runtime_error("invalid native stage proxy cache");
            bytes.push_back(static_cast<uint8_t>(enabled|(empty<<1)|(dirty<<2)));
            EncodeGeometry(bytes,proxy.memory.first(BoundsBytes));
        }
        for(const auto& proxy:proxies_)if(proxy.moving)EncodeGeometry(bytes,proxy.transform);
    }
    bool Validate(std::span<const uint8_t> payload)const noexcept override{
        if(payload.size()!=Size()||Get32(payload)!=stage_||Get64(payload.subspan(4))!=topology_)return false;
        const auto groups=payload.subspan(12,groups_.size());
        if(std::any_of(groups.begin(),groups.end(),[](auto word){return word>3;}))return false;
        const auto proxies=payload.subspan(12+groups_.size(),proxies_.size()*ProxyPayload);
        for(size_t at=0;at<proxies.size();at+=ProxyPayload){
            if(proxies[at]>7)return false;
            for(size_t axis=0;axis<BoundsBytes;axis+=4)
                if(!Finite(Get32(proxies.subspan(at+1+axis))))return false;
        }
        const auto transforms=payload.last(moving_transforms_*TransformBytes);
        for(size_t at=0;at<transforms.size();at+=4)
            if(!Finite(Get32(transforms.subspan(at))))return false;
        return true;
    }
    void Apply(std::span<const uint8_t> payload)noexcept override{
        size_t cursor=12;
        for(const auto& group:groups_){
            const auto word=payload[cursor++];
            Write(group.memory,0x68,word&1u);
            Write(group.memory,0x6c,word>>1);
        }
        for(const auto& proxy:proxies_){
            const auto word=payload[cursor++];
            for(size_t at=0;at<BoundsBytes;at+=4,cursor+=4)
                Write(proxy.memory,at,Get32(payload.subspan(cursor)));
            Write(proxy.memory,0x20,word&1u);
            Write(proxy.memory,0x24,(word>>1)&1u);
            Write(proxy.memory,0x28,word>>2);
        }
        for(const auto& proxy:proxies_){
            if(!proxy.moving)continue;
            for(size_t at=0;at<TransformBytes;at+=4,cursor+=4)
                Write(proxy.transform,at,Get32(payload.subspan(cursor)));
        }
    }
};
}
