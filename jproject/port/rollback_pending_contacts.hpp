// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_snapshot.hpp"
#include <cstring>

namespace JStarsRollback {
// Native 58c90 appends up to eight melee/effect records before arbitration.
// The priority pass can also persist the selected record at +0x80.
// The context owner must pin the referenced native assets through replay.
class PendingContacts final : public StateDomain {
public:
    static constexpr unsigned Capacity=8;
    static constexpr size_t Queue=0x280, Count=0x270, Record=0xd0;
    static constexpr size_t ContextBytes=Queue+Capacity*Record, Chosen=0x80, ChosenCharacter=0x150;
    static constexpr size_t RepeatFlags=0x154, RepeatFlagBytes=0x86, LiveContextBytes=0xac8;
    enum class Link : size_t { Reaction, Melee, Effect, Attacker, Callback, Projectile, Count };
    struct Binding {
        Link kind;
        uint32_t key;
        uintptr_t address;
        uintptr_t restore{};
        uintptr_t Destination()const noexcept{return restore?restore:address;}
    };
private:
    static constexpr auto Words=std::to_array<size_t>({
        0x00,0x04,0x08,0x0c,0x10,0x14,0x18,0x1c,0x20,
        0x30,0x34,0x38,0x3c,0x40,0x44,0x48,0x4c,
        0x50,0x54,0x58,0x5c,0x60,0x64,0x68,0x6c,0x70,0x74,0x78,0x7c,0x80,0x84,0x88,0x8c,0x90});
    static constexpr auto Links=std::to_array<size_t>({0x98,0xa0,0xa8,0xb0,0xb8,0xc0});
    static constexpr auto LiveWords=std::to_array<size_t>({0x248,0x24c,0x250,0x254,0x258,0x25c,
                                                           0x260,0x264,0x268,0x26c,0xac0,0xac4});
    static_assert(Links.size()==size_t(Link::Count));
    static constexpr size_t Encoded=4*(Words.size()+Links.size());
    uint32_t id_;
    std::span<uint8_t> context_;
    uintptr_t owner_{};
    bool chosen_;
    std::vector<int> actors_;
    std::vector<unsigned> roster_;
    std::vector<Binding> links_;
    std::function<bool()> live_;

    template<class T> static T Read(const uint8_t* p,size_t offset) noexcept {
        T value;
        std::memcpy(&value,p+offset,sizeof(value));
        return value;
    }
    template<class T> static void Write(uint8_t* p,size_t offset,T value) noexcept {
        std::memcpy(p+offset,&value,sizeof(value));
    }
    uint32_t ActorKey(int actor) const {
        if(actor==-1)return 0;
        const auto found=std::find(actors_.begin(),actors_.end(),actor);
        if(found==actors_.end())throw std::runtime_error("pending contact actor");
        return uint32_t(found-actors_.begin()+1);
    }
    uint32_t RosterKey(int slot) const {
        if(slot==-1)return 0;
        const auto found=std::find(roster_.begin(),roster_.end(),uint32_t(slot));
        if(found==roster_.end())throw std::runtime_error("pending contact roster slot");
        return uint32_t(found-roster_.begin()+1);
    }
    uint32_t LinkKey(Link kind,uintptr_t address) const {
        if(!address)return 0;
        const auto found=std::find_if(links_.begin(),links_.end(),[&](const Binding& link){
            return link.kind==kind&&link.address==address;
        });
        if(found==links_.end())throw std::runtime_error("pending contact reference");
        return found->key;
    }
    uintptr_t LocalLink(Link kind,uint32_t key) const noexcept {
        const auto found=std::find_if(links_.begin(),links_.end(),[&](const Binding& link){
            return link.kind==kind&&link.key==key;
        });
        return found==links_.end()?0:found->Destination();
    }
    static bool ActorField(size_t offset) noexcept {return offset==0||offset==8;}
    void Encode(Bytes& out,const uint8_t* row) const {
        for(const auto offset:Words){
            uint32_t value=Read<uint32_t>(row,offset);
            if(ActorField(offset))value=ActorKey(Read<int>(row,offset));
            if(offset==4&&!roster_.empty())value=RosterKey(Read<int>(row,offset));
            Put32(out,value);
        }
        for(size_t link=0;link<Links.size();++link)
            Put32(out,LinkKey(Link(link),Read<uintptr_t>(row,Links[link])));
    }
    bool CheckRecord(std::span<const uint8_t> record) const noexcept {
        uint32_t family{};
        for(const auto offset:Words){
            const auto value=Get32(record);
            if(ActorField(offset)&&value>actors_.size())return false;
            if(offset==4&&!roster_.empty()&&value>roster_.size())return false;
            if(offset==0x0c){
                if(value>1)return false;
                family=value;
            }
            record=record.subspan(4);
        }
        std::array<uint32_t,Links.size()> keys{};
        for(size_t link=0;link<Links.size();++link){
            const auto key=keys[link]=Get32(record);
            if(key&&!LocalLink(Link(link),key))return false;
            record=record.subspan(4);
        }
        const auto melee=keys[size_t(Link::Melee)], effect=keys[size_t(Link::Effect)];
        const auto callback=keys[size_t(Link::Callback)], projectile=keys[size_t(Link::Projectile)];
        return !(family&&melee)&&!(!family&&(effect||callback||projectile))&&
               !(!effect&&(callback||projectile))&&bool(callback)==bool(projectile);
    }
    void Decode(uint8_t* row,std::span<const uint8_t> record) noexcept {
        for(const auto offset:Words){
            const auto value=Get32(record);
            if(ActorField(offset))Write(row,offset,value?actors_[value-1]:-1);
            else if(offset==4&&!roster_.empty())Write(row,offset,value?roster_[value-1]:UINT32_MAX);
            else Write(row,offset,value);
            record=record.subspan(4);
        }
        for(size_t link=0;link<Links.size();++link){
            Write(row,Links[link],LocalLink(Link(link),Get32(record)));
            record=record.subspan(4);
        }
    }
public:
    PendingContacts(uint32_t id,std::span<uint8_t> context,std::span<const int> actors,
                    std::span<const Binding> links,std::function<bool()> live,bool chosen=false,
                    std::span<const unsigned> roster={}):
        id_(id),context_(context),chosen_(chosen),actors_(actors.begin(),actors.end()),
        roster_(roster.begin(),roster.end()),links_(links.begin(),links.end()),live_(std::move(live)){
        if(!id_||context_.size()<ContextBytes||!live_||!live_()||actors_.empty()||actors_.size()>24)
            throw std::invalid_argument("pending contact binding");
        if(!roster_.empty()&&(!chosen_||context_.size()<LiveContextBytes||roster_.size()!=actors_.size()))
            throw std::invalid_argument("live contact metadata binding");
        uint32_t roster_mask{};
        for(auto slot:roster_){
            if(slot>=6||(roster_mask&(1u<<slot)))throw std::invalid_argument("pending contact roster binding");
            roster_mask|=1u<<slot;
        }
        owner_=Read<uintptr_t>(context_.data(),0x10);
        if(!owner_)
            throw std::invalid_argument("pending contact binding");
        uint32_t seen{};
        for(const auto actor:actors_){
            if(actor<0||actor>=24||(seen&(1u<<actor)))throw std::invalid_argument("pending contact roster");
            seen|=1u<<actor;
        }
        for(auto link=links_.begin();link!=links_.end();++link){
            if(!link->key||!link->address||link->kind>=Link::Count||
               std::any_of(links_.begin(),link,[&](const Binding& prior){
                   return prior.kind==link->kind&&(prior.address==link->address||
                       (prior.key==link->key&&prior.Destination()!=link->Destination()));
               }))throw std::invalid_argument("pending contact reference binding");
        }
    }
    uint32_t Id() const noexcept override{return id_;}
    uint32_t Version() const noexcept override{return roster_.empty()?(chosen_?2:1):3;}
    size_t Size() const noexcept override{return 4+Capacity*Encoded+(chosen_?Encoded+4+RepeatFlagBytes:0)+
        (roster_.empty()?0:LiveWords.size()*4);}
    template<class Visit>
    static bool VisitLinks(std::span<const uint8_t> context,Visit&& visit){
        if(context.size()<ContextBytes)return false;
        const auto count=Read<uint32_t>(context.data(),Count);
        if(count>Capacity)return false;
        for(size_t slot=0;slot<=count;++slot){
            const auto* row=context.data()+(slot==count?Chosen:Queue+slot*Record);
            for(size_t link=0;link<Links.size();++link){
                const auto address=Read<uintptr_t>(row,Links[link]);
                if(address&&!visit(Link(link),address))return false;
            }
        }
        return true;
    }
    bool Stable() const noexcept override {
        try{return live_()&&Read<uintptr_t>(context_.data(),0x10)==owner_;}
        catch(...){return false;}
    }
    Bytes Capture() const override {
        if(!Stable())throw std::runtime_error("pending contact lifetime");
        Bytes out;
        out.reserve(Size());
        const auto count=Read<uint32_t>(context_.data(),Count);
        if(count>Capacity)throw std::runtime_error("pending contact count");
        Put32(out,count);
        for(unsigned slot=0;slot<count;++slot)
            Encode(out,context_.data()+Queue+slot*Record);
        out.resize(4+Capacity*Encoded);
        if(chosen_){
            Encode(out,context_.data()+Chosen);
            Put32(out,Read<uint32_t>(context_.data(),ChosenCharacter));
            const auto flags=context_.subspan(RepeatFlags,RepeatFlagBytes);
            out.insert(out.end(),flags.begin(),flags.end());
        }
        if(!roster_.empty())for(const auto offset:LiveWords)Put32(out,Read<uint32_t>(context_.data(),offset));
        return out;
    }
    bool Validate(std::span<const uint8_t> payload) const noexcept override {
        if(payload.size()!=Size()||!Stable())return false;
        const auto count=Get32(payload);
        if(count>Capacity)return false;
        auto records=payload.subspan(4,Capacity*Encoded);
        for(unsigned slot=0;slot<count;++slot){
            if(!CheckRecord(records.first(Encoded)))return false;
            records=records.subspan(Encoded);
        }
        return std::all_of(records.begin(),records.end(),[](uint8_t byte){return byte==0;})&&
               (!chosen_||CheckRecord(payload.subspan(4+Capacity*Encoded,Encoded)));
    }
    void Apply(std::span<const uint8_t> payload) noexcept override {
        const auto count=Get32(payload);
        for(unsigned slot=0;slot<count;++slot)
            Decode(context_.data()+Queue+slot*Record,payload.subspan(4+slot*Encoded,Encoded));
        if(chosen_){
            Decode(context_.data()+Chosen,payload.subspan(4+Capacity*Encoded,Encoded));
            const auto state=payload.subspan(4+Capacity*Encoded+Encoded);
            Write(context_.data(),ChosenCharacter,Get32(state));
            std::memcpy(context_.data()+RepeatFlags,state.data()+4,RepeatFlagBytes);
            if(!roster_.empty()){
                auto live=state.subspan(4+RepeatFlagBytes);
                for(const auto offset:LiveWords){
                    Write(context_.data(),offset,Get32(live));
                    live=live.subspan(4);
                }
            }
        }
        Write(context_.data(),Count,count);
    }
};

// The arbitration pass writes the grab graph by native roster slot, not by
// actor address. This owner must be restored along with the pending records.
class ContactGrabRegistry final : public StateDomain {
public:
    static constexpr size_t Slots=6, Offset=0x1c10, Extent=Offset+Slots*4;
private:
    uint32_t id_;
    std::span<uint8_t> registry_;
    std::function<bool()> live_;
    std::array<unsigned,Slots> local_{};
    size_t count_{};
    uint32_t mask_{};

    uint32_t Read(unsigned slot)const noexcept{
        uint32_t value;
        std::memcpy(&value,registry_.data()+Offset+slot*4,4);
        return value;
    }
public:
    ContactGrabRegistry(uint32_t id,std::span<uint8_t> registry,std::function<bool()> live,
                        std::span<const unsigned> participant_slots={}):
        id_(id),registry_(registry),live_(std::move(live)){
        if(!id_||registry_.size()<Extent||!live_||!live_()||participant_slots.size()>Slots)
            throw std::invalid_argument("contact grab registry binding");
        count_=participant_slots.empty()?Slots:participant_slots.size();
        for(unsigned slot=0;slot<count_;++slot){
            const auto row=participant_slots.empty()?slot:participant_slots[slot];
            if(row>=Slots||(mask_&(1u<<row)))throw std::invalid_argument("contact grab roster binding");
            local_[slot]=row;
            mask_|=1u<<row;
        }
        if(!Stable())throw std::invalid_argument("contact grab registry contains an unowned slot");
    }
    uint32_t Id() const noexcept override{return id_;}
    uint32_t Version() const noexcept override{return 1;}
    size_t Size() const noexcept override{return count_*4;}
    bool Stable() const noexcept override{
        try{
            if(!live_())return false;
            for(unsigned row=0;row<Slots;++row){
                const auto defender=Read(row);
                if(defender==UINT32_MAX)continue;
                if(!(mask_&(1u<<row))||defender>=Slots||!(mask_&(1u<<defender)))return false;
            }
            return true;
        }catch(...){return false;}
    }
    Bytes Capture() const override {
        Bytes out;
        out.reserve(Size());
        AppendCapture(out);
        return out;
    }
    void AppendCapture(Bytes& out)const override{
        if(!Stable())throw std::runtime_error("contact grab registry lifetime");
        for(size_t slot=0;slot<count_;++slot){
            const auto target=Read(local_[slot]);
            const auto end=local_.begin()+count_;
            const auto match=std::find(local_.begin(),end,target);
            Put32(out,match==end?UINT32_MAX:uint32_t(match-local_.begin()));
        }
    }
    bool Validate(std::span<const uint8_t> payload) const noexcept override {
        if(payload.size()!=Size()||!Stable())return false;
        for(size_t slot=0;slot<count_;++slot){
            const auto value=Get32(payload.subspan(slot*4));
            if(value!=UINT32_MAX&&value>=count_)return false;
        }
        return true;
    }
    void Apply(std::span<const uint8_t> payload) noexcept override {
        for(size_t slot=0;slot<count_;++slot){
            const auto value=Get32(payload.subspan(slot*4));
            const auto defender=value==UINT32_MAX?value:local_[value];
            std::memcpy(registry_.data()+Offset+local_[slot]*4,&defender,4);
        }
    }
};
}
