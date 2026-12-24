// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_health_hooks.hpp"
#include "rollback_worker_hooks.hpp"
#include <bit>

namespace JStarsRollbackContacts {
using namespace JStarsRollbackHealthHooks;
using Detail::Fetch;
using CalculateFn = uintptr_t (__attribute__((sysv_abi)) *)(void*, int32_t*, int32_t*, void*, void*);
inline CalculateFn original{};
inline uintptr_t title{};
struct Pending {
    uintptr_t context{}, fighter{}, frame{};
    uint32_t count{};
    std::array<ContactTerm,8> terms{};
};
inline thread_local Pending pending{};
inline thread_local ContactTerm* active{};

extern "C" inline __attribute__((sysv_abi,used,noinline)) void JStarsContactScales(float attack, float defense) noexcept {
    if (active) {
        active->attack_scale = std::bit_cast<uint32_t>(attack);
        active->defense_scale = std::bit_cast<uint32_t>(defense);
        active->scaled = true;
    }
}
extern "C" { inline __attribute__((used)) uintptr_t JStarsContactScaleOriginal{}; }
// At this instruction R14/R15 hold the output addresses. The following native
// block consumes XMM0/1, overwrites EAX, then calls a helper with fresh RDI/RSI.
// Keep the original floating point instructions and operands in the trampoline.
inline __attribute__((sysv_abi,naked)) void Scale() {
    asm("subq $16,%rsp\n\t"
        "vmovss %xmm0,(%rsp)\n\tvmovss %xmm1,4(%rsp)\n\t"
        "call JStarsContactScales\n\t"
        "vmovss (%rsp),%xmm0\n\tvmovss 4(%rsp),%xmm1\n\t"
        "addq $16,%rsp\n\tjmp *JStarsContactScaleOriginal(%rip)");
}

inline uintptr_t __attribute__((sysv_abi)) Calculate(void* object, int32_t* hp, int32_t* recoverable,
                                                      void* record, void* fighter) {
    if (uintptr_t(__builtin_return_address(0)) != title + 0x57b2f) {
        [[clang::musttail]] return original(object,hp,recoverable,record,fighter);
    }
    const uintptr_t ctx = uintptr_t(object), rec = uintptr_t(record), frame = uintptr_t(hp) + 0x34;
    ContactTerm term{};
    int32_t* values[] = {&term.source_slot,&term.type,&term.variant,&term.hp,&term.recoverable,&term.stamina};
    constexpr size_t offsets[]{4,0x14,0x18,0x64,0x68,0x6c};
    // These are title-owned contact records passed synchronously by the reducer.
    for (size_t i = 0; i < std::size(offsets); ++i)
        std::memcpy(values[i], static_cast<const uint8_t*>(record) + offsets[i], sizeof(int32_t));
    auto* parent = active;
    active = &term;
    const auto result = original(object,hp,recoverable,record,fighter);
    active = parent;
    term.computed_hp = *hp;
    term.computed_recoverable = *recoverable;
    if (rec == ctx + 0x280) pending = {ctx,uintptr_t(fighter),frame};
    if (pending.context == ctx && pending.fighter == uintptr_t(fighter) && pending.frame == frame &&
        pending.count < pending.terms.size() && rec == ctx + 0x280 + 0xd0 * pending.count)
        pending.terms[pending.count++] = term;
    else pending = {};
    return result;
}

inline bool SurvivalSkill(uintptr_t ctx, bool& enabled) noexcept {
    int32_t slot{};
    if (!Fetch(ctx,0x2c,slot)) return false;
    if (slot==-1) return true;
    Detail::Binding scene{};
    uintptr_t record{}, list{};
    int32_t count{};
    if (slot<0 || slot>=6 || !Detail::ResolveScene(title,scene) ||
        !Fetch(scene.teams,0x20+sizeof(uintptr_t)*slot,record)) return false;
    if (!record) return true;
    if (!Fetch(record,0x30+0x28,count) || count<0 || count>1024) return false;
    if (!count) return true;
    if (!Fetch(record,0x30+8,list) || !list) return false;
    int low=0, high=count-1;
    while (low<=high) {
        const int mid=low+(high-low)/2;
        int key{};
        if (!Fetch(list,sizeof(int)*mid,key)) return false;
        if (key==0x28) { enabled=true; break; }
        if (key<0x28) low=mid+1;
        else high=mid-1;
    }
    return true;
}

inline void Describe(uintptr_t ctx, uintptr_t fighter, uintptr_t owner, uintptr_t frame,
                     uintptr_t stack, ContactBatch& out) noexcept {
    const auto batch = pending;
    pending = {};
    // Frame size through the five saved registers, local allocation and call.
    if (frame <= stack || frame-stack != 0x78) return;
    uintptr_t bound{}, descriptor_link{};
    int32_t count{}, suppression{}, ordinal{}, class_id{}, action{}, predicate{};
    ContactBatch observed{};
    if (!Fetch(ctx,0x10,bound) || bound != owner || !Fetch(ctx,0x270,count) || count < 1 ||
        size_t(count) > observed.terms.size() || !Fetch(ctx,0x250,suppression) ||
        !Fetch(frame-0x48,0,observed.hp_sum) || !Fetch(frame-0x4c,0,observed.recoverable_sum) ||
        !Fetch(frame-0x54,0,observed.stamina_debit) || !Fetch(fighter,0xb8,observed.stamina_before) ||
        !Fetch(fighter,0x50,descriptor_link) || !Fetch(fighter,0x30,ordinal) || !Fetch(fighter,0x34,class_id) ||
        !Fetch(fighter,0x250,action) || !Fetch(fighter,0x270,predicate)) return;
    observed.spend_eligible = (!descriptor_link || !ordinal) && class_id != 3;
    observed.double_spend = action != -1 && predicate == 2;
    observed.suppressed = suppression != 0;
    observed.context = ctx;
    observed.owner = owner;
    int32_t current_hp{};
    const auto units = [](int32_t hp){return std::bit_cast<int32_t>(uint32_t(hp)+99u)/100;};
    if (Fetch(fighter,0xac,current_hp) && units(current_hp)<=units(observed.hp_sum)) {
        auto& s = observed.survival;
        s.observed = Fetch(fighter,0x28+0x4c,s.descriptor_guard) && Fetch(frame-0x3c,0,s.ignores_guard) &&
            Fetch(ctx,0x24c,s.mode) && Fetch(ctx,0xac0,s.accumulated) && (s.mode!=0 || SurvivalSkill(ctx,s.skill));
    }
    if (!observed.suppressed) {
        if (batch.context != ctx || batch.fighter != fighter || batch.frame != frame ||
            batch.count != uint32_t(count)) return;
        observed.count = batch.count;
        observed.terms = batch.terms;
    }
    observed.observed = true;
    out = observed;
}

inline void Prepare(uintptr_t base,size_t size) {
    if (!observe) return;
    using JStarsRollbackWorkerHooks::Detail::PrepareSubmit;
    auto [calc, calc_code] = PrepareSubmit(base,size,0x58220,"554889e54157415641554154534883ec28",17,
        uintptr_t(&Calculate),"diagnostic:contact-calculation");
    auto [scale, scale_code] = PrepareSubmit(base,size,0x587b0,"c5fa59c1c4c17a2a0ec5fa59c9c5fa2cc1418906",20,
        uintptr_t(&Scale),"diagnostic:contact-scaling");
    auto& patches = JStarsMods::plan.patches;
    patches.reserve(patches.size()+2);
    patches.push_back(std::move(calc));
    patches.push_back(std::move(scale));
    original = JStarsGuest::Cast<CalculateFn>(calc_code.release());
    JStarsContactScaleOriginal = uintptr_t(scale_code.release());
    title = base;
    describe_contacts = &Describe;
}

// Both native queue call sites have already selected the destination and the
// authored attack bank. Observe the producer after any Re:+ contact modifiers.
struct Production {
    uintptr_t owner{}, context{};
    int32_t actor{}, attacker{}, slot{}, action{}, authored_hp{}, authored_stamina{}, result{};
    uint32_t family{}, bank_scale{}, recoverable_scale{};
    bool bound{}, has_operands{}, has_output{}, has_modifiers{}, allies{}, reduced{};
    std::array<int32_t,6> output{}; // Same six fields consumed by Calculate.
    DamageOrigin caller{};
};
inline void (*on_production)(const Production&) noexcept{};
using Producer = int (__attribute__((sysv_abi)) *)(void*,void*,const void*,const void*,const void*);
inline bool FighterModifiers(int actor, uint32_t& team, int32_t& reduced) noexcept {
    if (actor<0 || actor>=24) return false;
    uintptr_t registry{}, table{}, owner{}, components{}, fighter{}, vtable{};
    uint32_t slots{}, count{};
    return Fetch(title,Detail::EntityRegistryRva,registry) && Fetch(registry,0x98,count) && uint32_t(actor)<(count>>1) &&
        Fetch(registry,0x90,table) && Fetch(table,sizeof(uintptr_t)*actor,owner) &&
        Fetch(owner,0x20,slots) && (slots>>1)>Detail::FighterSlot && Fetch(owner,0x18,components) &&
        Fetch(components,sizeof(uintptr_t)*Detail::FighterSlot,fighter) && Fetch(fighter,0,vtable) &&
        vtable==title+Detail::FighterVtableRva && Fetch(fighter,0x28,team) && Fetch(fighter,0x78,reduced);
}
template<unsigned Family>
inline int Produce(void* context, void* destination, const void* point, const void* body, const void* bank,
                   uintptr_t caller,uintptr_t frame) {
    const auto native = JStarsGuest::Cast<Producer>(title + (Family==5 ? 0x58d50 : 0x59480));
    const auto observer = on_production;
    if (!observer) return native(context,destination,point,body,bank);
    Production p{};
    uintptr_t parent{};
    if (Fetch(frame,0,parent)) p.caller=Detail::DamageCaller(caller,parent,frame);
    p.context = uintptr_t(context);
    p.family = Family;
    uintptr_t instance{}, definition{};
    const auto hit = uintptr_t(destination);
    p.bound = Fetch(p.context,0x10,p.owner) && Fetch(p.owner,8,p.actor) &&
        Fetch(p.context,0x270,p.slot) && p.slot>=0 && p.slot<8 &&
        hit == p.context + 0x280 + 0xd0 * p.slot && Fetch(uintptr_t(body),8,p.attacker);
    if (p.bound && Fetch(uintptr_t(body),0x28,instance) &&
        Fetch(instance,Family==5 ? 0x1a0 : 0x270,p.action) &&
        Fetch(instance,Family==5 ? 0x48 : 0x38,definition) &&
        Fetch(definition,Family==5 ? 0x28 : 0x9c,p.authored_hp) &&
        Fetch(definition,Family==5 ? 0x2c : 0xa0,p.recoverable_scale) &&
        Fetch(uintptr_t(bank),4,p.bank_scale)) {
        if constexpr (Family==5) {
            int16_t stamina{};
            p.has_operands = Fetch(definition,0x30,stamina);
            p.authored_stamina = stamina;
        } else p.has_operands = Fetch(definition,0xa4,p.authored_stamina);
        uint32_t source_team{}, target_team{};
        int32_t reduced{}, ignored{};
        uint8_t traits{};
        p.has_modifiers = FighterModifiers(p.attacker,source_team,reduced) &&
            FighterModifiers(p.actor,target_team,ignored) && (Family==6 || Fetch(definition,0x9a,traits));
        p.reduced = reduced!=0;
        p.allies = source_team==target_team && !(traits & 0x20);
    }
    p.result = native(context,destination,point,body,bank);
    if (p.bound && p.result) {
        constexpr size_t offsets[]{4,0x14,0x18,0x64,0x68,0x6c};
        p.has_output = true;
        for (size_t i=0; i<std::size(offsets); ++i)
            p.has_output &= Fetch(hit,offsets[i],p.output[i]);
    }
    observer(p);
    return p.result;
}

extern "C" inline __attribute__((sysv_abi,used,noinline)) int JStarsBodyProducer(
        void* c,void* h,const void* p,const void* b,const void* bank) {
    return Produce<5>(c,h,p,b,bank,uintptr_t(__builtin_return_address(0)),uintptr_t(__builtin_frame_address(0)));
}
extern "C" inline __attribute__((sysv_abi,used,noinline)) int JStarsEffectProducer(
        void* c,void* h,const void* p,const void* b,const void* bank) {
    return Produce<6>(c,h,p,b,bank,uintptr_t(__builtin_return_address(0)),uintptr_t(__builtin_frame_address(0)));
}
// The original block sets four arguments and calls the producer. RSI already
// contains the output slot. The replacement call supplies the same stack frame.
inline __attribute__((sysv_abi,naked)) void BodyCall() {
    asm("movq %rbx,%rdi\n\tmovq %r15,%rdx\n\tmovq %r14,%rcx\n\tmovq %r12,%r8\n\tjmp JStarsBodyProducer");
}
inline __attribute__((sysv_abi,naked)) void EffectCall() {
    asm("movq %rbx,%rdi\n\tmovq %r15,%rdx\n\tmovq %r14,%rcx\n\tmovq %r12,%r8\n\tjmp JStarsEffectProducer");
}
inline void PrepareProducers(uintptr_t base, size_t size) {
    if (!on_production) return;
    const auto add = [&](size_t rva,const char* encoding,uintptr_t bridge) {
        auto before = JStarsMods::Hex(encoding);
        JStarsRollbackWorkerHooks::Detail::RequireCode(base,size,rva,before);
        // call [rip+2], jump past the embedded address, then resume native code.
        auto after = JStarsMods::Hex("ff1502000000eb08000000000000000090");
        std::memcpy(after.data()+8,&bridge,sizeof(bridge));
        JStarsMods::plan.patches.push_back({"diagnostic:contact-producer",rva,std::move(before),std::move(after)});
    };
    add(0x58cfb,"4889df4c89fa4c89f14d89e0e874070000",uintptr_t(&EffectCall));
    add(0x58d13,"4889df4c89fa4c89f14d89e0e82c000000",uintptr_t(&BodyCall));
    title = base;
}
}
