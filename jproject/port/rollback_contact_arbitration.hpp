// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_contact_observer.hpp"

namespace JStarsRollbackArbitration {
using JStarsRollbackHealthHooks::Detail::Fetch;
struct Slot {
    uintptr_t context{}, owner{};
    int actor{}, defender{}, phase{}, count{}, index{}, decision{};
    std::array<int,6> grab_map{};
    // Attack owner, source slot, reaction, classification, variant, grab flag,
    // conditional suppression flag, signed priority.
    std::array<int,8> inputs{};
    int result{};
    bool valid{};
};
inline void (*publish)(const Slot&) noexcept{};
using Pass = void (__attribute__((sysv_abi)) *)(void*);
using Filter = void (__attribute__((sysv_abi)) *)(void*,void*);
inline Filter filter{};
inline Pass grabs{}, priority{};
inline uintptr_t title{};
inline thread_local int* decision{};
extern "C" {
inline __attribute__((used)) uintptr_t JStarsFilterContinue{}, JStarsPriorityPresent{}, JStarsPriorityAbsent{};
inline __attribute__((sysv_abi,used,noinline)) void JStarsRememberDecision(int value) noexcept {
    if (decision) *decision=value;
}
}
inline __attribute__((sysv_abi,naked)) void FilterDecision() {
    // EAX is the queue length, DIL is the predicate. Native code initializes
    // RDX, RSI and R8 immediately after this point.
    asm("pushq %rax\n\tpushq %rdi\n\tmovzbl %dil,%edi\n\tcall JStarsRememberDecision\n\t"
        "popq %rdi\n\tpopq %rax\n\tjmp *JStarsFilterContinue(%rip)");
}
inline __attribute__((sysv_abi,naked)) void PriorityTarget() {
    // Run the original virtual getter once. R14D carries the result through
    // the remaining queue loop, including the original no-target branch.
    asm("movq (%rax),%rcx\n\tmovq %rax,%rdi\n\tcall *0x70(%rcx)\n\t"
        "movl %eax,%r14d\n\tmovl %eax,%edi\n\tcall JStarsRememberDecision\n\t"
        "cmpl $-1,%r14d\n\tje 1f\n\tjmp *JStarsPriorityPresent(%rip)\n\t"
        "1: jmp *JStarsPriorityAbsent(%rip)");
}

template<int Phase, class Run>
inline void Observe(void* ptr,Run run) {
    const uintptr_t ctx=uintptr_t(ptr);
    Slot common{};
    common.context=ctx;
    common.phase=Phase;
    auto* parent=decision;
    // A nested native invocation has its own decision, even if its binding
    // cannot be read. Never attach a nested result to the outer queue.
    int value=Phase==1 ? -2 : -1;
    decision=&value;
    struct Restore {int* parent; ~Restore(){decision=parent;}} restore{parent};
    if (!publish || !Fetch(ctx,0x270,common.count) || common.count<1 || common.count>8 ||
        !Fetch(ctx,0x10,common.owner) || !Fetch(common.owner,8,common.actor)) {
        run(); return;
    }
    common.valid=Fetch(ctx,0x2c,common.defender);
    if constexpr(Phase==2) {
        uintptr_t registry{};
        common.valid=common.valid && Fetch(title,0x7e53a0,registry) && Fetch(registry,0x1c10,common.grab_map);
    }
    std::array<Slot,8> slots{};
    for (int i=0;i<common.count;++i) {
        auto& s=slots[i];
        s=common;
        s.index=i;
        const auto hit=ctx+0x280+0xd0*i;
        constexpr size_t offsets[]{0,4,0x10,0x14,0x18,0x74,0x78};
        for (size_t j=0;j<std::size(offsets);++j) s.valid &= Fetch(hit,offsets[j],s.inputs[j]);
        uintptr_t descriptor{};
        int16_t rank{};
        s.valid &= Fetch(hit,0x98,descriptor) && (!descriptor || Fetch(descriptor,2,rank));
        s.inputs[7]=rank;
    }
    run();
    int count{},actor{};
    uintptr_t owner{};
    const bool same=Fetch(ctx,0x270,count) && count==common.count && Fetch(ctx,0x10,owner) &&
        owner==common.owner && Fetch(owner,8,actor) && actor==common.actor;
    for (int i=0;i<common.count;++i) {
        auto& s=slots[i];
        s.decision=value;
        s.valid &= same && (Phase!=1 || value==0 || value==1) && Fetch(ctx,0x294+0xd0*i,s.result);
        publish(s);
    }
}
inline void __attribute__((sysv_abi)) FilterPass(void* ctx,void* fighter) {
    Observe<1>(ctx,[&]{filter(ctx,fighter);});
}
inline void __attribute__((sysv_abi)) GrabPass(void* ctx) {
    Observe<2>(ctx,[&]{grabs(ctx);});
}
inline void __attribute__((sysv_abi)) PriorityPass(void* ctx) {
    Observe<3>(ctx,[&]{priority(ctx);});
}
inline void Prepare(uintptr_t base,size_t size) {
    namespace hooks=JStarsRollbackWorkerHooks::Detail;
    if (!publish) return;
    auto add=[&](size_t rva,const char* bytes,uintptr_t entry) {
        const auto length=JStarsMods::Hex(bytes).size();
        auto [patch,original]=hooks::PrepareSubmit(base,size,rva,bytes,length,entry,"diagnostic:contact-arbitration");
        JStarsMods::plan.patches.push_back(std::move(patch));
        return uintptr_t(original.release());
    };
    // Each copied entry prefix ends before its first relative instruction.
    filter=JStarsGuest::Cast<Filter>(add(0x57690,"554889e5415741564154534989f64889fb",uintptr_t(&FilterPass)));
    grabs=JStarsGuest::Cast<Pass>(add(0x57790,"554889e5415741564155415453504989fc",uintptr_t(&GrabPass)));
    priority=JStarsGuest::Cast<Pass>(add(0x57870,"554889e5415741564155415453504989ff",uintptr_t(&PriorityPass)));
    JStarsFilterContinue=add(0x57710,"488d93f802000031f64531c00f1f4000",uintptr_t(&FilterDecision));
    auto before=JStarsMods::Hex("488b084889c7ff51704189c64183feff745f");
    hooks::RequireCode(base,size,0x57892,before);
    std::vector<unsigned char> after(before.size(),0x90);
    hooks::WriteJump(after.data(),uintptr_t(&PriorityTarget));
    JStarsMods::plan.patches.push_back({"diagnostic:contact-priority-target",0x57892,std::move(before),std::move(after)});
    JStarsPriorityPresent=base+0x578a4;
    JStarsPriorityAbsent=base+0x57903;
    title=base;
}
}
