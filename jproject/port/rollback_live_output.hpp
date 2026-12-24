// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_frame_journal.hpp"

namespace JStarsRollback::LiveOutput {

struct Intent {
    void (*emit)(const Intent&) noexcept{};
    uintptr_t owner{};
    std::array<int,4> arguments{};
    alignas(16) std::array<std::array<float,4>,3> vectors{};
    uint64_t generation{};
};

class Journal {
    FrameJournal<Intent,128> frames_;

public:
    class Scope {
        inline static thread_local Scope* current_{};
        Journal* owner_{};
        bool replay_{};
        friend class Journal;

        Scope(Journal& owner,Frame frame,bool replay) noexcept : replay_(replay) {
            if(!current_&&owner.frames_.Begin(frame)){
                owner_=&owner;
                current_=this;
            }
        }

    public:
        Scope(const Scope&)=delete;
        Scope& operator=(const Scope&)=delete;
        ~Scope(){
            if(owner_){owner_->frames_.Reject();Finish();}
        }
        explicit operator bool()const noexcept{return owner_!=nullptr;}
        bool Finish() noexcept {
            if(!owner_)return false;
            current_=nullptr;
            auto* owner=std::exchange(owner_,nullptr);
            return owner->frames_.Finish();
        }
    };

    // An overflow during the driver rejects the original step through its
    // native transaction, before Session accepts its speculative result.
    inline static void (*reject_step)() noexcept{};

    explicit Journal(unsigned history=16):frames_(history){}
    Scope Begin(Frame frame,bool replay) noexcept{return Scope(*this,frame,replay);}
    bool Commit(Frame frame) noexcept {
        return frames_.Publish(frame,[](Frame,const Intent& operation) noexcept {operation.emit(operation);});
    }
    static bool Active() noexcept{return Scope::current_!=nullptr;}
    static bool Replaying() noexcept{return Active()&&Scope::current_->replay_;}
    static bool Record(const Intent& intent) noexcept {
        auto* current=Scope::current_;
        if(!current)return false;
        auto& frames=current->owner_->frames_;
        const bool recorded=intent.emit?frames.Record(intent):frames.Reject();
        if(!recorded&&reject_step)reject_step();
        return true;
    }
};

}
