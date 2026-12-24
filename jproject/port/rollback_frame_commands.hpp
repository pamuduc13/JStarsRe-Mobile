// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_native_commands.hpp"
#include <utility>

namespace JStarsRollback::NativeCommands {
// Pair the native input barrier's accepted batch with the two controller
// reads in one actual driver call. Driver calls without input do not advance
// the simulation frame number. All access belongs to the battle thread.
class FrameCommands {
public:
    struct Epoch {
        uint64_t room{}, battle{};
        bool operator==(const Epoch&) const = default;
    };
    struct Completed {
        Epoch epoch;
        uintptr_t driver{}, scene{};
        uintptr_t combat{};
        uint32_t tick{};
        std::array<Word,4> words{};
        std::array<uintptr_t,4> addresses{};
        unsigned sources{};
        bool Matches(Sources wanted,std::array<int,2> seats) const noexcept {
            if(wanted[0]==wanted[1]||seats[0]==seats[1])return false;
            unsigned mask{};
            for(unsigned slot=0;slot<wanted.size();++slot){
                const int source=wanted[slot],seat=seats[slot];
                if(source<0||source>=4||seat<0||seat>=4||addresses[source]<scene||
                   addresses[source]-scene!=0x168+20u*unsigned(seat))return false;
                mask|=1u<<source;
            }
            return mask==sources;
        }
    };
private:
    struct Input {
        Epoch epoch;
        uintptr_t scene;
        uint32_t tick;
    };
    Epoch epoch_{};
    std::optional<Input> accepted_;
    std::optional<uint32_t> last_;
    uintptr_t driver_{};
    uintptr_t combat_{};
    uint32_t previous_counter_{};
    unsigned phase_{};
    bool inside_phase_{};
    std::array<Word,4> words_{};
    std::array<uintptr_t,4> addresses_{};
    unsigned observed_{},depth_{};
    bool invalid_{};
    static bool Valid(Epoch epoch) noexcept {return epoch.room&&epoch.battle;}
    void Refresh(Epoch epoch) noexcept {
        if(epoch!=epoch_&&!depth_){
            epoch_=epoch;
            last_.reset();
            accepted_.reset();
            invalid_=false;
        }
    }
public:
    void Accept(Epoch epoch,uintptr_t scene,uint32_t tick) noexcept {
        Refresh(epoch);
        if(!Valid(epoch)||epoch!=epoch_||!scene||accepted_||observed_){
            invalid_=true;
            return;
        }
        accepted_=Input{epoch,scene,tick};
    }
    void Enter(Epoch epoch,uintptr_t driver) noexcept {
        Refresh(epoch);
        if(depth_++||epoch_!=epoch||!driver||!Valid(epoch)){
            invalid_=true;
            return;
        }
        driver_=driver;
        observed_=0;
        combat_=0;
        phase_=0;
        inside_phase_=false;
    }
    void Phase(unsigned phase,uintptr_t combat,bool entering,uint32_t counter=0) noexcept {
        if(depth_!=1)return;
        if(!combat||phase!=phase_+1||entering==inside_phase_||
           (combat_&&combat_!=combat)){
            invalid_=true;
            return;
        }
        combat_=combat;
        inside_phase_=entering;
        if(phase==1){
            if(entering)previous_counter_=counter;
            else if(counter!=previous_counter_+uint32_t{1})invalid_=true;
        }
        if(!entering)++phase_;
    }
    void Read(int source,uintptr_t address,Word word) noexcept {
        if(!depth_)return;
        if(!accepted_||source<0||source>=4||address<accepted_->scene||
           address-accepted_->scene<0x168||address-accepted_->scene>=0x168+4*20||
           (address-accepted_->scene-0x168)%20){
            invalid_=true;
            return;
        }
        const unsigned bit=1u<<source;
        if(observed_&bit){
            if(addresses_[source]!=address||
               std::bit_cast<uint64_t>(words_[source])!=std::bit_cast<uint64_t>(word))invalid_=true;
        }else{
            words_[source]=word;
            addresses_[source]=address;
            observed_|=bit;
        }
    }
    std::optional<Completed> Leave(Epoch epoch,uintptr_t driver) noexcept {
        if(!depth_)return {};
        if(--depth_)return {};
        const auto batch=std::exchange(accepted_,std::nullopt);
        const auto observed=std::exchange(observed_,0);
        const bool valid=!std::exchange(invalid_,false)&&driver_==driver&&epoch_==epoch&&
            phase_==4&&!inside_phase_;
        if(!valid||!batch||!observed||batch->epoch!=epoch)return {};
        const bool consecutive=!last_||batch->tick==*last_+uint32_t{1};
        last_=batch->tick;
        if(!consecutive)return {};
        return Completed{epoch,driver,batch->scene,combat_,batch->tick,words_,addresses_,observed};
    }
};
}
