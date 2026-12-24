// SPDX-License-Identifier: GPL-2.0-or-later
// Test-only adapters for 51cb8..51d13. Production has only one CALL redirect.
// Original script dispatch/clock bodies run; condition selection, record
// application and subsequent arbitration are observers, not a combat emulator.
#pragma once

namespace ActionEntryFixture {
__attribute__((naked,sysv_abi)) int Enter(void*,void*){
    __asm__("push rbp\nmov rbp,rsp\npush r15\npush r14\npush rbx\npush rax\n"
            "mov r15,rdi\njmp rsi");
}
// Verify the five SysV saved GPRs used across the actual native tail. The return
// value also includes its original boolean result (0 = sampled, 1 = no action).
__attribute__((naked,sysv_abi)) unsigned CheckedEnter(void*,void*){
    __asm__("push rbx\npush r12\npush r13\npush r14\npush r15\n"
            "mov ebx,0x1357\nmov r12d,0x2468\nmov r13d,0x3579\n"
            "mov r14d,0x468a\nmov r15d,0x579b\ncall %c[enter]\n"
            "cmp rbx,0x1357\njne 1f\ncmp r12,0x2468\njne 1f\n"
            "cmp r13,0x3579\njne 1f\ncmp r14,0x468a\njne 1f\n"
            "cmp r15,0x579b\njne 1f\nor eax,0x100\n1:\n"
            "pop r15\npop r14\npop r13\npop r12\npop rbx\nret"
            ::[enter]"i"(Enter));
}
template<class T> T Read(void* p,size_t offset){T v;std::memcpy(&v,static_cast<unsigned char*>(p)+offset,sizeof(v));return v;}
template<class T> void Write(void* p,size_t offset,T v){std::memcpy(static_cast<unsigned char*>(p)+offset,&v,sizeof(v));}
struct Observation {
    unsigned polls{},consumed{},acknowledged{},arbitrations{};
    std::vector<unsigned> order;
    float elapsed{},authored_frames{1};
    uintptr_t token{0x1234}; // Opaque fixture record, never dereferenced.
};
inline Observation observation;
inline int(GUEST* compare)(void*,void*,int,void*);
uintptr_t GUEST Poll(void* node){
    ++observation.polls;observation.order.push_back(1);
    observation.elapsed=Read<float>(node,0x1c);
    float args[2]={observation.authored_frames,0};auto pointer=args;
    // Actual 26450 authored-frame comparison, with a synthetic one-frame
    // threshold. Neither Naruto's script data nor collision is simulated.
    return compare(nullptr,node,0,&pointer)?observation.token:0;
}
void GUEST Acknowledge(void*){++observation.acknowledged;observation.order.push_back(2);}
void GUEST Consume(void* script,uintptr_t token){
    if(token==observation.token)++observation.consumed;
    observation.order.push_back(3);
    Write<uintptr_t>(Read<void*>(script,0xd0),0x48,0);
}
void GUEST Arbitrate(void*){++observation.arbitrations;observation.order.push_back(4);}
inline void ObserverJump(unsigned char* at,uintptr_t callback){
    const unsigned char jump[]={0xff,0x25,0,0,0,0};
    std::memcpy(at,jump,6);std::memcpy(at+6,&callback,8);
}
inline void InstallObservers(unsigned char* m){
    ObserverJump(m+0x512a0,reinterpret_cast<uintptr_t>(Arbitrate));
    ObserverJump(m+0x89ac0,reinterpret_cast<uintptr_t>(Consume));
}
struct Fixture {
    alignas(16) std::array<unsigned char,0x8e0> guarded{};
    alignas(16) std::array<unsigned char,0x40> group{},script_vtable{},node_vtable{};
    alignas(16) std::array<unsigned char,0x78> guarded_node{};
    unsigned char* controller(){return guarded.data()+16;}
    unsigned char* node(){return guarded_node.data()+16;}
    unsigned char* script(){return controller()+0x6d0;}
    void Reset(unsigned char* m,float scale){
        guarded.fill(0xa5);guarded_node.fill(0xa5);
        std::memset(controller(),0,0x8c0);std::memset(node(),0,0x58);
        group.fill(0);script_vtable.fill(0);node_vtable.fill(0);observation={};
        compare=reinterpret_cast<decltype(compare)>(m+0x26450);
        Write(controller(),0x10,group.data());Write(group.data(),0x10,scale);
        Write<uintptr_t>(controller(),0x8a8,1);
        Write(script(),0,script_vtable.data());Write(script(),0xd0,node());
        Write(script_vtable.data(),0x28,m+0x89a60);
        Write(node(),0,node_vtable.data());
        Write(node_vtable.data(),0x18,m+0x8a080);
        Write(node_vtable.data(),0x28,reinterpret_cast<uintptr_t>(Acknowledge));
        Write(node_vtable.data(),0x30,reinterpret_cast<uintptr_t>(Poll));
        Write<uint32_t>(node(),0x18,1); // Original timer running state.
    }
    bool Guards(){
        auto intact=[](auto& a){return std::all_of(a.begin(),a.begin()+16,[](auto b){return b==0xa5;})&&std::all_of(a.end()-16,a.end(),[](auto b){return b==0xa5;});};
        return intact(guarded)&&intact(guarded_node);
    }
};
template<class Check> JStarsMods::Json Run(unsigned char* m,uintptr_t base,size_t size,
    const std::vector<std::pair<uintptr_t,size_t>>& segments,JStarsMods::Transaction& transaction,Check check){
    using namespace JStarsMods;
    auto init=reinterpret_cast<void(GUEST*)()>(m+0x1e01b0);
    auto recurring=reinterpret_cast<void(GUEST*)(void*)>(m+0x511c0);
    Json evidence=Json::array();Fixture f;
    for(int variant:{0,1,2}){
        auto patches=JStarsRate::Patches(variant?60:30);
        if(variant==1)std::erase_if(patches,[](auto& p){return p.owner=="builtin-fps60:action-entry-sample";});
        transaction.Apply(base,size,segments,patches);init();
        const int rate=variant?60:30;const float entry_rate=variant==1?60.f:30.f;
        for(float scale:{0.f,.5f,1.f,2.f}){
            f.Reset(m,scale);auto result=CheckedEnter(f.controller(),m+0x51cb8);
            const float expected=scale/entry_rate;
            check(result==0x100,"entry return and SysV saved registers preserved");
            check(std::abs(Read<float>(f.node(),0x1c)-expected)<1e-7,"original script receives per-entry time sample");
            check(observation.polls==1&&observation.arbitrations==1,"entry polls then arbitrates exactly once");
            check(observation.order.front()==1&&observation.order.back()==4,"script condition precedes recursive arbitration");
            const bool eligible=expected>=observation.authored_frames/30;
            check(observation.consumed==unsigned(eligible)&&observation.acknowledged==unsigned(eligible),"synthetic one-frame condition follows original callback order");
            const auto before=Read<float>(f.node(),0x1c);
            recurring(f.controller());
            check(std::abs(Read<float>(f.node(),0x1c)-before-scale/rate)<1e-7,"recurring script step remains at live rate");
            check(observation.arbitrations==1&&f.Guards(),"recurring tick adds no arbitration and preserves object bounds");
            evidence.push_back({{"variant",variant==0?"original30":variant==1?"candidate6_60_negative_control":"candidate7_60"},{"scale",scale},{"entry_seconds",before},{"next_live_delta",Read<float>(f.node(),0x1c)-before},{"synthetic_entry_condition",eligible}});
        }
        f.Reset(m,1);Write<uintptr_t>(f.controller(),0x8a8,0);
        check(CheckedEnter(f.controller(),m+0x51cb8)==0x101&&observation.order.empty(),"no active action retains early exit without script callbacks");
        f.Reset(m,1);Write<uint8_t>(f.script(),8,1);
        check(CheckedEnter(f.controller(),m+0x51cb8)==0x100&&observation.polls==0&&observation.arbitrations==1,"disabled script retains original arbitration path");
        f.Reset(m,1);Write<uintptr_t>(f.node(),0x48,observation.token);
        CheckedEnter(f.controller(),m+0x51cb8);
        check(observation.polls==0&&observation.consumed==1&&Read<float>(f.node(),0x1c)==0,"already pending transition bypasses extra timer advancement");
        check(observation.order==std::vector<unsigned>({2,3,4}),"pending record acknowledged and consumed before arbitration");
        f.Reset(m,1);Write<void*>(f.controller(),0x10,nullptr);
        CheckedEnter(f.controller(),m+0x51cb8);
        check(Read<float>(f.node(),0x1c)==0&&observation.consumed==0,"missing time-scale group retains zero-step behavior");
        f.Reset(m,1);Write<uint32_t>(f.group.data(),0xc,1);
        CheckedEnter(f.controller(),m+0x51cb8);
        check(Read<float>(f.node(),0x1c)==0&&observation.consumed==0,"paused group retains zero-step behavior");
        f.Reset(m,1);observation.authored_frames=3000;
        for(int i=0;i<rate;++i)recurring(f.controller());
        check(std::abs(Read<float>(f.node(),0x1c)-1.f)<2e-6&&observation.polls==unsigned(rate),"one second of recurring script updates is unchanged");
        check(f.Guards(),"script and controller canaries intact after repeated updates");
        transaction.Rollback();init();
        check(std::memcmp(m+0x51cc7,Hex("e884263b00").data(),5)==0,"entry CALL rollback restores original bytes");
    }
    return evidence;
}
}
