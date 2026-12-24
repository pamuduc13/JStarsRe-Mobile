// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_snapshot.hpp"
#include "rollback_tag_basis_wire.hpp"

namespace JStarsRollback::NativeBattleInput {
inline constexpr size_t Cache=0x168, Seats=4, Stride=20, Wire=12, CacheExtent=Cache+Seats*Stride;

// Cache rows are assigned by the native room configuration. The payload uses
// participant order instead, even when the host and guest swap native seats.
// The local FIFO and native transport counters are outside the snapshot.
class CommandCacheDomain final : public StateDomain {
public:
    struct Command {
        std::array<uint32_t,3> words{};
        uint32_t basis{};

        static Command FromPad(const Pad& pad,bool tagged)noexcept{
            const auto axes=uint32_t(pad.lx)|(uint32_t(pad.ly)<<8)|(uint32_t(pad.rx)<<16)|(uint32_t(pad.ry)<<24);
            return {{pad.buttons,axes,tagged?pad.native_flags&0xffu:pad.native_flags},tagged?pad.native_flags>>8:0};
        }
    };
private:
    struct Row {
        Command command{};
        uint32_t last{}, pressed{};
    };
    uint32_t id_,epoch_;
    std::span<uint8_t> scene_;
    std::array<unsigned,2> seats_;
    std::function<bool()> live_;
    bool tag_;
    static constexpr size_t RowBytes=24;
    static_assert(sizeof(std::array<uint32_t,3>)==Wire);

    uint8_t* Address(unsigned slot) const noexcept {return scene_.data()+Cache+Stride*seats_[slot];}
    Row Read(unsigned slot) const noexcept {
        Row row;
        const auto* source=Address(slot);
        std::memcpy(row.command.words.data(),source,Wire);
        std::memcpy(&row.last,source+Wire,4);
        std::memcpy(&row.pressed,source+Wire+4,4);
        if(tag_)row.command.basis=TagBasisWire::ForSeat(seats_[slot]);
        return row;
    }
    void Write(const std::array<Row,2>& rows) noexcept {
        TagBasisWire::Seats directions{};
        for(unsigned slot=0;slot<rows.size();++slot){
            auto* target=Address(slot);
            const auto& row=rows[slot];
            std::memcpy(target,row.command.words.data(),Wire);
            std::memcpy(target+Wire,&row.last,4);
            std::memcpy(target+Wire+4,&row.pressed,4);
            directions[seats_[slot]]=row.command.basis;
        }
        if(tag_)TagBasisWire::Commit(epoch_,directions);
    }
    bool ValidCommand(const Command& command) const noexcept {
        const auto basis=command.basis;
        if(!tag_)return !basis;
        if((command.words[2]&0xffffff00u)||(basis&0xff000000u))return false;
        const auto valid_axis=[](uint32_t axis){return axis<=1024||axis>=3072;};
        return valid_axis(basis&0xfffu)&&valid_axis(basis>>12);
    }
    static Row Decode(std::span<const uint8_t> bytes) noexcept {
        return {{{Get32(bytes),Get32(bytes.subspan(4)),Get32(bytes.subspan(8))},Get32(bytes.subspan(12))},
                Get32(bytes.subspan(16)),Get32(bytes.subspan(20))};
    }
public:
    CommandCacheDomain(uint32_t id,std::span<uint8_t> scene,std::array<unsigned,2> seats,
                       std::function<bool()> live):
        id_(id),epoch_(TagBasisWire::Epoch()),scene_(scene),seats_(seats),live_(std::move(live)),
        tag_(TagBasisWire::Active()){
        if(!id_||!epoch_||scene_.size()<CacheExtent||seats_[0]>=Seats||seats_[1]>=Seats||
           seats_[0]==seats_[1]||!live_||!Stable())throw std::invalid_argument("native battle command cache binding");
    }
    uint32_t Id()const noexcept override{return id_;}
    const void* Scene()const noexcept{return scene_.data();}
    uint32_t Version()const noexcept override{return 1;}
    size_t Size()const noexcept override{return seats_.size()*RowBytes;}
    bool Stable()const noexcept override{
        try{return live_()&&epoch_==TagBasisWire::Epoch()&&tag_==TagBasisWire::Active();}
        catch(...){return false;}
    }
    Bytes Capture()const override{
        Bytes payload;
        payload.reserve(Size());
        AppendCapture(payload);
        return payload;
    }
    void AppendCapture(Bytes& payload)const override{
        for(unsigned slot=0;slot<seats_.size();++slot){
            const auto row=Read(slot);
            for(const auto word:row.command.words)Put32(payload,word);
            Put32(payload,row.command.basis);
            Put32(payload,row.last);
            Put32(payload,row.pressed);
        }
    }
    bool Validate(std::span<const uint8_t> payload)const noexcept override{
        if(payload.size()!=Size()||!Stable())return false;
        for(unsigned slot=0;slot<seats_.size();++slot){
            const auto row=Decode(payload.subspan(slot*RowBytes));
            if(!ValidCommand(row.command)||row.last!=row.command.words[0]||(row.pressed&~row.last))return false;
        }
        return true;
    }
    void Apply(std::span<const uint8_t> payload)noexcept override{
        Write({Decode(payload),Decode(payload.subspan(RowBytes))});
    }

    // Recreate AB5F0's accepted cache writes from corrected commands. The
    // simulation thread must own the battle boundary while calling this.
    bool PublishFrame(const std::array<Command,2>& commands) noexcept {
        if(!Stable())return false;
        std::array<Row,2> records{};
        for(unsigned slot=0;slot<records.size();++slot){
            const auto& command=commands[slot];
            if(!ValidCommand(command))return false;
            const auto buttons=command.words[0];
            records[slot]={command,buttons,buttons&~Read(slot).last};
        }
        if(!Stable())return false;
        Write(records);
        return true;
    }
};
}
