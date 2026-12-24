// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_session.hpp"
#include <memory>

namespace JStarsRollback {
// Domain bindings belong to a quiescent simulation epoch. No raw pointers,
// allocator links, mutexes or host object layouts enter the canonical format.
struct StateDomain {
    virtual ~StateDomain()=default;
    virtual uint32_t Id()const noexcept=0;
    virtual uint32_t Version()const noexcept=0;
    virtual size_t Size()const noexcept=0;
    virtual bool Stable()const noexcept=0;
    virtual Bytes Capture()const=0;
    // Established domains may encode directly into the pre-sized frame buffer.
    virtual void AppendCapture(Bytes& out)const {
        const auto payload=Capture();
        out.insert(out.end(),payload.begin(),payload.end());
    }
    virtual bool Validate(std::span<const uint8_t>)const noexcept=0;
    // Called only after every domain has passed validation. Implementations
    // must only assign prevalidated fixed fields; no allocation or side effects.
    virtual void Apply(std::span<const uint8_t>)noexcept=0;
};
inline void Put32(Bytes& out,uint32_t n){for(int shift=24;shift>=0;shift-=8)out.push_back(uint8_t(n>>shift));}
inline void Put64(Bytes& out,uint64_t n){for(int shift=56;shift>=0;shift-=8)out.push_back(uint8_t(n>>shift));}
inline uint32_t Get32(std::span<const uint8_t> b){uint32_t n=0;for(auto x:b.first(4))n=(n<<8)|x;return n;}
inline uint64_t Get64(std::span<const uint8_t> b){uint64_t n=0;for(auto x:b.first(8))n=(n<<8)|x;return n;}
struct StateRecord {
    uint32_t id{};
    std::span<const uint8_t> payload;
};
class StateRecords {
    std::span<const StateRecord> records_;
public:
    explicit StateRecords(std::span<const StateRecord> records):records_(records){}
    std::span<const uint8_t> Find(uint32_t id)const noexcept{
        const auto item=std::lower_bound(records_.begin(),records_.end(),id,
            [](const StateRecord& record,uint32_t value){return record.id<value;});
        return item!=records_.end()&&item->id==id?item->payload:std::span<const uint8_t>{};
    }
};
class StateSchema {
    Identity identity_;
    // Agreed logical match/round generation; NEVER a machine-local heap epoch.
    // Local allocation/topology generations belong in StateDomain::Stable().
    uint64_t epoch_;
    std::function<bool()> quiescent_;
    std::function<bool(StateRecords)> links_;
    std::vector<std::unique_ptr<StateDomain>> domains_;
    bool sealed_{};
    size_t size_{};
    static constexpr size_t Header=80,MaxDomains=128;
    bool Ready()const{
        if(!sealed_||!quiescent_||!quiescent_())return false;
        return std::all_of(domains_.begin(),domains_.end(),[](const auto& d){return d->Stable();});
    }
public:
    StateSchema(Identity identity,uint64_t epoch,std::function<bool()> quiescent):
        identity_(identity),epoch_(epoch),quiescent_(std::move(quiescent)){
        if(!identity.Valid()||!epoch||!quiescent_)throw std::invalid_argument("snapshot epoch/profile");
    }
    void Add(std::unique_ptr<StateDomain> domain){
        if(sealed_||!domain||!domain->Id()||!domain->Version()||!domain->Size()||domain->Size()>8*1024*1024||
           domains_.size()>=MaxDomains||std::any_of(domains_.begin(),domains_.end(),[&](const auto& d){return d->Id()==domain->Id();}))
            throw std::invalid_argument("snapshot domain registration");
        domains_.push_back(std::move(domain));
    }
    // Several native owners can refer to the same logical slot. Validate the
    // relationship while all domains are staged, before any owner is changed.
    void CheckLinks(std::function<bool(StateRecords)> links){
        if(sealed_||!links||links_)throw std::invalid_argument("snapshot link validation");
        links_=std::move(links);
    }
    void Seal(){
        if(sealed_||domains_.empty())throw std::invalid_argument("snapshot schema empty/sealed");
        size_=Header+8;
        for(const auto& d:domains_){
            if(size_>8*1024*1024-12||d->Size()>8*1024*1024-size_-12)throw std::invalid_argument("snapshot schema budget");
            size_+=12+d->Size();
        }
        std::sort(domains_.begin(),domains_.end(),[](const auto& a,const auto& b){return a->Id()<b->Id();});sealed_=true;
    }
    Bytes Capture(Frame frame)const{
        if(!Ready())throw std::runtime_error("snapshot boundary/topology unavailable");
        Bytes out;out.reserve(size_);
        out.insert(out.end(),{'J','R','S','1'});Put32(out,1);Put32(out,identity_.hz);Put32(out,uint32_t(domains_.size()));
        Put64(out,epoch_);Put64(out,frame);
        out.insert(out.end(),identity_.session.begin(),identity_.session.end());
        out.insert(out.end(),identity_.content.begin(),identity_.content.end());
        std::array<StateRecord,MaxDomains> records;
        size_t index=0;
        for(const auto& d:domains_){
            const auto length=d->Size();
            Put32(out,d->Id());Put32(out,d->Version());Put32(out,uint32_t(length));
            const auto start=out.size();
            d->AppendCapture(out);
            if(out.size()!=start+length)
                throw std::runtime_error("invalid captured domain extent");
            const auto payload=std::span<const uint8_t>(out).subspan(start,length);
            if(!d->Validate(payload))
                throw std::runtime_error("invalid captured domain");
            if(links_)records[index++]={d->Id(),payload};
        }
        if(out.size()!=size_-8||(links_&&!links_(StateRecords(std::span(records).first(index))))||!Ready())
            throw std::runtime_error("snapshot boundary or domain links changed during capture");
        Put64(out,Checksum(out));return out;
    }
    // Parse, validate identity/schema/checksum and validate ALL lifetimes before
    // applying ANY bytes. Corrupt or wrong-epoch snapshots cannot partially load.
    bool Restore(std::span<const uint8_t> bytes,Frame& restored)noexcept{
        return RestoreWith(bytes,restored,[](StateRecords,auto apply){return apply();});
    }
    // Commit may preflight and lock an external lifetime registry before
    // invoking the once-only, no-fail writes. It must return the apply result.
    template<class Commit>
    bool RestoreWith(std::span<const uint8_t> bytes,Frame& restored,Commit&& commit)noexcept{
        try{
            if(!Ready()||bytes.size()!=size_)return false;
            // Own the input through commit, so a caller cannot alias encoded
            // payload bytes with a destination domain being restored.
            const Bytes owned(bytes.begin(),bytes.end());bytes=owned;
            if(bytes[0]!='J'||bytes[1]!='R'||bytes[2]!='S'||bytes[3]!='1'||
               Get32(bytes.subspan(4))!=1||Get32(bytes.subspan(8))!=identity_.hz||
               Get32(bytes.subspan(12))!=domains_.size()||Get64(bytes.subspan(16))!=epoch_||
               !std::equal(identity_.session.begin(),identity_.session.end(),bytes.begin()+32)||
               !std::equal(identity_.content.begin(),identity_.content.end(),bytes.begin()+48)||
               Get64(bytes.last(8))!=Checksum(bytes.first(bytes.size()-8)))return false;
            std::array<StateRecord,MaxDomains> staged;
            size_t index=0;
            size_t offset=Header;
            for(const auto& d:domains_){
                if(offset>bytes.size()-8||bytes.size()-8-offset<12)return false;
                auto record=bytes.subspan(offset);offset+=12;
                if(Get32(record)!=d->Id()||Get32(record.subspan(4))!=d->Version()||Get32(record.subspan(8))!=d->Size()||
                   d->Size()>bytes.size()-8-offset)return false;
                auto payload=bytes.subspan(offset,d->Size());offset+=d->Size();
                if(!d->Validate(payload))return false;
                staged[index++]={d->Id(),payload};
            }
            const StateRecords records(std::span(staged).first(index));
            if(offset!=bytes.size()-8||(links_&&!links_(records))||!Ready())return false;
            return std::forward<Commit>(commit)(records,[&]() noexcept{
                for(size_t i=0;i<domains_.size();++i)domains_[i]->Apply(staged[i].payload);
                restored=Get64(bytes.subspan(24));
                return true;
            });
        }catch(...){return false;}
    }
};
}
