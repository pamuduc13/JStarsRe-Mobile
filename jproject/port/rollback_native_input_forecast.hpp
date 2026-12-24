// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_worker_hooks.hpp"
#include <array>
#include <atomic>
#include <cstring>
#include <optional>

namespace JStarsRollback::NativeInputForecast {
using Finish = void (__attribute__((sysv_abi)) *)(void*);
// 850b0 owns six arrays of 29 counters. The command gates, player/source,
// analog conversion, haptics and recording are handled elsewhere in the title.
using Counters = std::array<uint32_t, 6 * 29>;
struct Result {
    uint32_t pressed{}, released{};
    Counters counters{};
};
struct Work {
    std::array<uint8_t, 0x1c> unused{};
    uint32_t current{}, previous{}, pressed{}, released{}, mask{};
    Counters counters{};
};
static_assert(offsetof(Work, counters) == 0x30 && sizeof(Work) == 0x2e8);

// Equivalent to the pinned title's 850b0 on a fresh Work. The hosted observer
// runs outside the guest threads, so it uses this routine for its own counters.
inline void __attribute__((sysv_abi)) FinalizeCopy(void* state) {
    auto& work=*static_cast<Work*>(state);
    constexpr unsigned width=29;
    constexpr uint32_t mask=(uint32_t{1}<<width)-1;
    work.pressed=(work.current & ~work.previous) & mask;
    work.released=(work.previous & ~work.current) & mask;
    auto& c=work.counters;
    std::copy_n(c.begin()+2*width,width,c.begin()+4*width);
    for(unsigned bit=0;bit<width;++bit) {
        const uint32_t key=uint32_t{1}<<bit;
        if(work.released & key)c[5*width+bit]=c[bit];
        c[bit]=(work.current & key) ? c[bit]+1 : 0;
        c[width+bit]=(work.current & key) ? 0 : c[width+bit]+1;
        c[2*width+bit]=(work.pressed & key) ? 0 : c[2*width+bit]+1;
        c[3*width+bit]=(work.released & key) ? 0 : c[3*width+bit]+1;
    }
}
inline constexpr unsigned Capacity = 8;
inline Finish original{};
inline uintptr_t image{};
inline bool (*active)(){};
inline std::optional<uint32_t> (*next_command)(int){};
inline unsigned hz{};
inline std::atomic<uint64_t> epoch{1};
struct Totals { std::atomic<uint64_t> hits{}, corrections{}, rebases{}, replayed{}; };
inline Totals totals;

struct History {
    uintptr_t controller{};
    uint64_t epoch{};
    int actor{};
    uint32_t repeated{}, predicted{};
    Counters before{};
    std::array<Result, Capacity> future{};
    unsigned head{};
    bool ready{};

    static Result Step(Finish body, const Counters& start, uint32_t previous, uint32_t actual) {
        Work work;
        work.current=actual;
        work.previous=previous;
        work.counters=start;
        body(&work);
        return {work.pressed, work.released, work.counters};
    }
    void Predict(Finish body,unsigned depth,uint32_t next) {
        head=0;
        predicted=next;
        for(unsigned n=0;n<depth;++n)
            future[n]=Step(body,n ? future[n-1].counters : before,n ? predicted : repeated,predicted);
        ready=true;
    }
    template<class T> static T Read(const uint8_t* data, size_t at) {
        T result;
        std::memcpy(&result,data+at,sizeof(result));
        return result;
    }
    void FinishFrame(uint8_t* live, uint64_t generation, unsigned depth, Finish body,
                     std::optional<uint32_t> hint={}) {
        const auto current=Read<uint32_t>(live,0x1c), previous=Read<uint32_t>(live,0x20);
        const auto who=Read<int>(live,0xc);
        const auto next=hint ? (*hint & Read<uint32_t>(live,0x2c) & 0x1fffffffu) : current;
        // A tag, a rematch, or another title subsystem resetting a timer starts
        // a fresh branch. Nonzero edge seeds are valid inputs to native 850b0.
        if(!ready || epoch!=generation || controller!=uintptr_t(live) || actor!=who ||
           repeated!=previous || Read<uint64_t>(live,0x24)!=0 ||
           std::memcmp(live+0x30,before.data(),sizeof(before))!=0) {
            body(live);
            controller=uintptr_t(live); epoch=generation; actor=who; repeated=current;
            std::memcpy(before.data(),live+0x30,sizeof(before));
            Predict(body,depth,next);
            ++totals.rebases;
            return;
        }
        const bool corrected=current!=predicted;
        // Restore the last accepted boundary before replaying this edge. Only
        // the native finalizer runs speculatively; no guest pointer escapes.
        Result result=corrected ? Step(body,before,previous,current) : future[head];
        std::memcpy(live+0x24,&result.pressed,4);
        std::memcpy(live+0x28,&result.released,4);
        std::memcpy(live+0x30,result.counters.data(),sizeof(before));
        before=result.counters;
        repeated=current;
        if(corrected) {
            Predict(body,depth,next);
            ++totals.corrections;
            totals.replayed+=depth;
        } else if(next!=predicted) {
            Predict(body,depth,next);
            ++totals.hits;
        } else {
            const unsigned last=(head+depth-1)%depth;
            future[head]=Step(body,future[last].counters,repeated,repeated);
            head=(head+1)%depth;
            ++totals.hits;
        }
    }
};
inline thread_local std::array<History,4> predictions;
inline void Reset() { ++epoch; }
inline void __attribute__((sysv_abi)) Finalize(void* state) {
    auto* p=static_cast<uint8_t*>(state);
    const auto source=History::Read<int>(p,0x10);
    if(!active() || History::Read<int>(p,0x14)!=2 || unsigned(source)>=predictions.size()) {
        original(state);
        return;
    }
    predictions[source].FinishFrame(p,epoch.load(),hz==30 ? 4 : 8,original,
                                    next_command ? next_command(source) : std::nullopt);
}
inline void Prepare(uintptr_t base,size_t size,unsigned rate,bool (*in_hosted_battle)()) {
    namespace Asm=JStarsRollbackWorkerHooks::Detail;
    JStarsMods::Require(!image && in_hosted_battle && (rate==30 || rate==60),"private input forecast configuration");
    // Patch the synchronized sampler's tail, after all binding / tag / camera
    // extensions have run. Other callers of the game's native finalizer retain it.
    auto prefix=JStarsMods::Hex("4883c4085b5de9d30200000f1f00");
    Asm::RequireCode(base,size,0x84dd2,prefix);
    Asm::RequireCode(base,size,0x850b0,JStarsMods::Hex("554889e553504889fb488dbb00020000"));
    std::vector<uint8_t> code(prefix.begin(),prefix.begin()+6);
    code.resize(code.size()+Asm::JumpSize);
    Asm::WriteJump(code.data()+6,uintptr_t(&Finalize));
    auto bridge=Asm::SealCode(code);
    auto after=prefix;
    Asm::WriteJump(after.data(),uintptr_t(bridge.get()));
    JStarsMods::plan.patches.push_back({"rollback:hosted-controller-history",0x84dd2,std::move(prefix),std::move(after)});
    original=JStarsGuest::Cast<Finish>(base+0x850b0);
    hz=rate; image=base; active=in_hosted_battle;
    bridge.release();
}
}
