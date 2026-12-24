// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_snapshot.hpp"
#include "replus_motion_probe.hpp"

namespace JStarsRollback {
// Fixed native 22a90 property bank: four actor records and one global store.
// This captures raw scalar values and dirty masks, not script/condition graphs.
class PropertyBankDomain final:public StateDomain {
    uint32_t id_;void* bank_;uintptr_t base_;unsigned hz_;
    std::function<bool()> lifetime_;
    struct Store {void* values{};void* table{};void* mask{};};
    std::array<Store,9> stores_{};
    std::array<void*,13> masks_{};
    static constexpr std::array<size_t,9> Offsets{0x30,0x58,0xa8,0xd0,0x120,0x148,0x198,0x1c0,0x1e8};
    static constexpr std::array<unsigned,9> Counts{11,13,11,13,11,13,11,13,2};
    template<class T>static T Read(const void* p,size_t at){T v;std::memcpy(&v,static_cast<const uint8_t*>(p)+at,sizeof(v));return v;}
    void* At(size_t at)const{return static_cast<uint8_t*>(bank_)+at;}
    static bool Range(const void* p,size_t n,size_t alignment){const auto at=reinterpret_cast<uintptr_t>(p);
        return at&&!(at&(alignment-1))&&at<=std::numeric_limits<uintptr_t>::max()-n;}
    bool Classes()const{
        if(Read<uintptr_t>(bank_,0)!=base_+0x7aea10)return false;
        for(size_t n=0;n<4;++n)
            if(Read<uintptr_t>(bank_,n*0x78+8)!=base_+0x7ae9d0||
               Read<uintptr_t>(masks_[n],0)!=base_+0x7aea50)return false;
        for(size_t n=0;n<stores_.size();++n){const auto& s=stores_[n];const auto* record=At(Offsets[n]);
            if(Read<uintptr_t>(record,0)!=base_+0x7ae990||Read<uint32_t>(record,0x10)!=3||
               Read<uint32_t>(record,0x20)!=Counts[n]*2+1||Read<void*>(record,8)!=s.table||
               Read<void*>(record,0x18)!=s.values||Read<void*>(s.table,0)!=s.mask||
               Read<uintptr_t>(s.mask,0)!=base_+0x7aea50)return false;
        }
        return true;
    }
public:
    // live must certify the bank AND all fixed child allocations/generations.
    // Native constructors prove extents, not the production worker barrier.
    PropertyBankDomain(uint32_t id,void* bank,size_t extent,unsigned hz,uintptr_t base,std::function<bool()> live):
        id_(id),bank_(bank),base_(base),hz_(hz),lifetime_(std::move(live)){
        if(!id_||!bank_||extent<0x210||!base_||(hz!=30&&hz!=60)||!lifetime_||!lifetime_())
            throw std::invalid_argument("native property bank binding");
        for(size_t n=0;n<4;++n)masks_[n]=At(n*0x78+0x10);
        for(size_t n=0;n<stores_.size();++n){auto& s=stores_[n];const auto* record=At(Offsets[n]);
            if(Read<uintptr_t>(record,0)!=base_+0x7ae990||Read<uint32_t>(record,0x10)!=3||
               Read<uint32_t>(record,0x20)!=Counts[n]*2+1)throw std::invalid_argument("native property store shape");
            s.table=Read<void*>(record,8);s.values=Read<void*>(record,0x18);
            if(!Range(s.table,8,8)||!Range(s.values,Counts[n]*4,4))throw std::invalid_argument("native property storage");
            s.mask=Read<void*>(s.table,0);
            if(!Range(s.mask,0x20,8))throw std::invalid_argument("native property masks");
            masks_[4+n]=s.mask;
        }
        if(!Classes())throw std::invalid_argument("native property bank class");
        // Prove the disjoint child-allocation shape created by 22a90. A values
        // pointer into bank metadata could otherwise serialize local pointers
        // and overwrite type/binding fields during Apply.
        std::vector<std::pair<uintptr_t,size_t>> ranges;
        const auto bank_start=reinterpret_cast<uintptr_t>(bank_);
        for(size_t n=0;n<stores_.size();++n){
            ranges.emplace_back(reinterpret_cast<uintptr_t>(stores_[n].values),Counts[n]*4);
            ranges.emplace_back(reinterpret_cast<uintptr_t>(stores_[n].table),8);
            ranges.emplace_back(reinterpret_cast<uintptr_t>(stores_[n].mask),0x20);
        }
        for(const auto& range:ranges)
            if(range.first<bank_start+0x210&&bank_start<range.first+range.second)
                throw std::invalid_argument("property child aliases bank metadata");
        for(size_t a=0;a<ranges.size();++a)for(size_t b=a+1;b<ranges.size();++b)
            if(ranges[a].first<ranges[b].first+ranges[b].second&&ranges[b].first<ranges[a].first+ranges[a].second)
                throw std::invalid_argument("overlapping property snapshot fields");
    }
    uint32_t Id()const noexcept override{return id_;}
    uint32_t Version()const noexcept override{return 1;}
    size_t Size()const noexcept override{return 704;}
    bool Stable()const noexcept override{try{return lifetime_()&&JStarsRate::mode==int(hz_)&&Classes();}catch(...){return false;}}
    Bytes Capture()const override{
        Bytes b;
        for(size_t n=0;n<stores_.size();++n)for(unsigned k=0;k<Counts[n];++k)Put32(b,Read<uint32_t>(stores_[n].values,k*4));
        for(auto* p:masks_)for(size_t at=8;at<0x20;at+=8)Put64(b,Read<uint64_t>(p,at));
        return b;
    }
    // Values are untyped native 32-bit properties, not exclusively floats.
    bool Validate(std::span<const uint8_t> b)const noexcept override{return b.size()==Size();}
    void Apply(std::span<const uint8_t> b)noexcept override{
        size_t input=0;
        for(size_t n=0;n<stores_.size();++n)for(unsigned k=0;k<Counts[n];++k,input+=4){const auto word=Get32(b.subspan(input));
            std::memcpy(static_cast<uint8_t*>(stores_[n].values)+k*4,&word,4);}
        for(auto* p:masks_)for(size_t at=8;at<0x20;at+=8,input+=8){const auto word=Get64(b.subspan(input));
            std::memcpy(static_cast<uint8_t*>(p)+at,&word,8);}
    }
};
}
