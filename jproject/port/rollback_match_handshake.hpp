// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_session.hpp"
#include <optional>

namespace JStarsRollback {
// Run inside the authenticated room route. Both peers must answer a fresh
// challenge for every match, even when the route and virtual ports are reused.
class MatchHandshake {
public:
    using Nonce=std::array<uint8_t,16>;
    using Digest=std::array<uint8_t,32>;
    using Hello=std::array<uint8_t,72>;
    enum class Result { Ignore, Respond, Established };
private:
    unsigned hz_,role_;
    Digest content_;
    Nonce own_,other_{};
    bool established_{};
    static bool Nonzero(const auto& b){return std::any_of(b.begin(),b.end(),[](auto x){return x!=0;});}
public:
    MatchHandshake(unsigned hz,unsigned role,const Digest& content,Nonce own):
        hz_(hz),role_(role),content_(content),own_(own){
        if((hz!=30 && hz!=60) || role>1 || !Nonzero(content) || !Nonzero(own))
            throw std::invalid_argument("invalid private match handshake");
    }
    Hello Packet() const {
        Hello data{'J','R','H','2',2,uint8_t(hz_),uint8_t(role_),uint8_t(established_)};
        std::copy(content_.begin(),content_.end(),data.begin()+8);
        std::copy(own_.begin(),own_.end(),data.begin()+40);
        std::copy(other_.begin(),other_.end(),data.begin()+56);
        return data;
    }
    Result Receive(std::span<const uint8_t> bytes){
        if(bytes.size()!=Hello{}.size() ||
           bytes[0]!='J'||bytes[1]!='R'||bytes[2]!='H'||bytes[3]!='2'||bytes[4]!=2||
           bytes[5]!=hz_ || bytes[6]!=1-role_ || bytes[7]>1 ||
           !std::equal(content_.begin(),content_.end(),bytes.begin()+8))return Result::Ignore;
        Nonce remote{},echo{};
        std::copy_n(bytes.begin()+40,16,remote.begin());std::copy_n(bytes.begin()+56,16,echo.begin());
        if(!Nonzero(remote) || remote==own_ || (Nonzero(echo) && echo!=own_) ||
           (bytes[7] && echo!=own_))return Result::Ignore;
        if(established_){
            // Never reopen a running match on a delayed hello from an old
            // socket. A matching peer may still be waiting for our final echo.
            return remote==other_ && !bytes[7] ? Result::Respond : Result::Ignore;
        }
        other_=remote;
        if(echo!=own_)return Result::Respond;
        established_=true;
        return Result::Established;
    }
    std::optional<Identity> Negotiated()const{
        if(!established_)return {};
        Identity id;
        id.content=content_;id.hz=hz_;
        id.session=role_==0 ? own_ : other_;
        return id;
    }
};
}
