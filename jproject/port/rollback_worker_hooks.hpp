// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_hooks.hpp"
#include "rollback_clock_hooks.hpp"
#include "rollback_particle_observation.hpp"
#include "rollback_sort_access.hpp"
#include <array>
#include <limits>
#include <memory>
#include <optional>

namespace JStarsRollbackWorkerHooks {
inline void (*observe)(uint32_t,void*,uint32_t,bool) noexcept{};
struct CopyObservation {
    uintptr_t descriptor,job,destination;
    uint32_t serial;
    int32_t length;
    uintptr_t manager;
    uint32_t descriptor_index{UINT32_MAX};
};
inline void (*observe_copy)(const CopyObservation&,bool) noexcept{};
struct CopySubmission {
    uintptr_t job,destination;
    uint64_t token;
    uint32_t caller_rva;
    int32_t length;
};
inline void (*observe_copy_submit)(const CopySubmission&,bool) noexcept{};
struct UiObservation {
    uintptr_t descriptor{},job{},manager{},item{};
    uint32_t serial{},descriptor_index{UINT32_MAX},callback_rva{};
};
inline void (*observe_ui)(const UiObservation&,bool) noexcept{};
struct SortPayload {
    uintptr_t destination{},head{},tail{};
    int32_t mode{},count{};
};
struct SortObservation {
    uintptr_t descriptor{},job{},manager{};
    uint32_t serial{},descriptor_index{UINT32_MAX};
    SortPayload payload{};
    std::array<uintptr_t,2> range{};
};
struct SortSubmission {
    uintptr_t job{};
    uint64_t token{};
    uint32_t caller_rva{};
    SortPayload payload{};
};
inline void (*observe_sort)(const SortObservation&,bool) noexcept{};
inline void (*observe_sort_submit)(const SortSubmission&,bool) noexcept{};

namespace Detail {
inline constexpr size_t WorkerSpliceRva=0x34db38;
inline constexpr uint32_t WorkerCallRva=0x34db45;
inline constexpr size_t WorkerCompleteRva=0x34db47;
inline constexpr size_t BatchWaitRva=0x34d8e0;
inline constexpr size_t CopyJobRva=0x3816a0;
inline constexpr size_t CopySubmitRva=0x381770;
inline constexpr size_t UiJobRva=0x2631b0;
inline constexpr size_t SortJobRva=0x3818a0;
inline constexpr size_t SortJobVtableRva=0x7d8b80;
inline constexpr size_t SortSubmitRva=0x381ae0;
inline constexpr auto WorkerPrefix="c70302000000488b7b08488b07ff10";
inline constexpr auto WorkerComplete="c70300000000";
inline constexpr auto BatchWaitPrefix="554889e54157415641554154534883ec28";
inline constexpr auto CopyJobBody="554889e5488b4720488b7728486357304889c7e838751b005dc3";
inline constexpr auto CopySubmitBody="554889e553504889fb4889732048895328894b304489c6e834bcfcff488b43184883c4085b5dc3";
inline constexpr auto UiJobBody="488b7f204885ff7406488b07ff6020c3";
inline constexpr auto SortJobThunk="4883c720e907000000";
inline constexpr auto SortSubmitBody="554889e553504889fb48897320895328488b411048894340488b01488b490848894b38488943304489c6e8b1b8fcff488b43184883c4085b5dc3";
inline constexpr size_t CopySubmitPrefixSize=23;
inline constexpr size_t SortSubmitPrefixSize=16;
inline constexpr size_t JumpSize=14;
inline uintptr_t module_base{};
inline size_t module_size{};
// Keep executable bridges until process exit. Recorder shutdown may run
// while an observed native producer is still returning through one of them.
inline JStarsTraining::EntryHook* batch_wait{};
inline void* worker_code{};
inline void* copy_submit_code{};
inline void* sort_submit_code{};

using Job=void (__attribute__((sysv_abi)) *)(void*);
using Submit=uint64_t (__attribute__((sysv_abi)) *)(void*,void*,const void*,int32_t,int32_t);
inline uint32_t ModuleRva(uintptr_t address){
    const auto displacement=address>=module_base?address-module_base:module_size;
    return displacement<module_size && displacement<=UINT32_MAX?static_cast<uint32_t>(displacement):0;
}

inline void __attribute__((sysv_abi)) WorkerCall(void* job,Job callback){
    std::optional<JStarsRollback::ActivityGate::NativeCall> active;
    if(observe_sort)active.emplace(JStarsRollback::worker_access);
    const auto scope=observe;
    if(!scope){callback(job);return;}
    const auto target=ModuleRva(reinterpret_cast<uintptr_t>(callback));
    scope(WorkerCallRva,job,target,true);
    callback(job);
    scope(WorkerCallRva,job,target,false);
}

template<class T> inline T CopyField(const void* object,size_t offset){
    T value;
    std::memcpy(&value,static_cast<const unsigned char*>(object)+offset,sizeof(value));
    return value;
}

inline uint32_t DescriptorIndex(void* manager,uintptr_t descriptor){
    if(!manager)return UINT32_MAX;
    // Native enqueue and wait access this descriptor pool through the manager.
    // Only match the already owned descriptor against the pool coordinates.
    const auto base=CopyField<uintptr_t>(manager,0x30);
    const auto count=CopyField<int32_t>(manager,0x38);
    if(!base || descriptor<base || count<=0)return UINT32_MAX;
    const auto offset=descriptor-base;
    const auto index=offset/0x18;
    return offset%0x18==0 && index<static_cast<uint32_t>(count) && index<=0x0fffffff?
        static_cast<uint32_t>(index):UINT32_MAX;
}

inline void __attribute__((sysv_abi)) WorkerCopyCall(void* job,Job callback,void* descriptor,void* manager){
    const auto scope=observe_copy;
    CopyObservation copy{};
    if(scope){
        // The pinned copy callback is about to read the same job fields. The
        // worker still owns the descriptor, so take its serial before release.
        copy={reinterpret_cast<uintptr_t>(descriptor),reinterpret_cast<uintptr_t>(job),
            CopyField<uintptr_t>(job,0x20),CopyField<uint32_t>(descriptor,0x10),
            CopyField<int32_t>(job,0x30),reinterpret_cast<uintptr_t>(manager)};
        if(observe_copy_submit)copy.descriptor_index=DescriptorIndex(manager,copy.descriptor);
        scope(copy,true);
    }
    WorkerCall(job,callback);
    // The displaced native store at 0x34db47. It makes the descriptor reusable.
    __asm__ __volatile__("movl $0, (%%rbx)" :: "b"(descriptor) : "memory");
    if(scope)scope(copy,false);
}

inline void __attribute__((sysv_abi)) WorkerParticleCall(void* job,Job callback,void* descriptor,void* manager){
    const auto scope=JStarsRollbackParticle::observe_worker;
    JStarsRollbackParticle::WorkerObservation observation{};
    if(scope){
        observation.descriptor=reinterpret_cast<uintptr_t>(descriptor);
        observation.job=reinterpret_cast<uintptr_t>(job);
        observation.manager=reinterpret_cast<uintptr_t>(manager);
        observation.serial=CopyField<uint32_t>(descriptor,0x10);
        observation.descriptor_index=DescriptorIndex(manager,observation.descriptor);
        observation.footprint=JStarsRollbackParticle::ReadWorkerJob(job);
        scope(observation,true);
    }
    WorkerCall(job,callback);
    __asm__ __volatile__("movl $0, (%%rbx)" :: "b"(descriptor) : "memory");
    if(scope)scope(observation,false);
}

inline void __attribute__((sysv_abi)) WorkerUiCall(void* job,Job callback,void* descriptor,void* manager){
    const auto scope=observe_ui;
    UiObservation observation{};
    if(scope){
        using JStarsRollbackClockHooks::Detail::Fetch;
        observation.descriptor=reinterpret_cast<uintptr_t>(descriptor);
        observation.job=reinterpret_cast<uintptr_t>(job);
        observation.manager=reinterpret_cast<uintptr_t>(manager);
        observation.serial=CopyField<uint32_t>(descriptor,0x10);
        observation.descriptor_index=DescriptorIndex(manager,observation.descriptor);
        uintptr_t vtable{}, target{};
        if(Fetch(observation.job,0x20,observation.item) && Fetch(observation.item,0,vtable) &&
           Fetch(vtable,0x20,target))observation.callback_rva=ModuleRva(target);
        scope(observation,true);
    }
    WorkerCall(job,callback);
    __asm__ __volatile__("movl $0, (%%rbx)" :: "b"(descriptor) : "memory");
    if(scope)scope(observation,false);
}

inline std::array<uintptr_t,2> SortRange(const SortPayload& payload) noexcept{
    const auto start=payload.destination;
    if(!start || start%alignof(uintptr_t) || payload.mode<0 || payload.mode>4 || payload.count<=0)return {};
    const auto count=static_cast<uintptr_t>(payload.count);
    if(count>(UINTPTR_MAX-start)/sizeof(uintptr_t))return {};
    return {start,start+count*sizeof(uintptr_t)};
}

inline void __attribute__((sysv_abi)) WorkerSortCall(void* job,Job callback,void* descriptor,void* manager){
    JStarsRollback::ActivityGate::NativeCall active(JStarsRollback::sort_access);
    const auto scope=observe_sort;
    SortObservation observation{};
    if(scope){
        using JStarsRollbackClockHooks::Detail::Fetch;
        observation.descriptor=reinterpret_cast<uintptr_t>(descriptor);
        observation.job=reinterpret_cast<uintptr_t>(job);
        observation.manager=reinterpret_cast<uintptr_t>(manager);
        observation.serial=CopyField<uint32_t>(descriptor,0x10);
        observation.descriptor_index=DescriptorIndex(manager,observation.descriptor);
        struct Fields {
            uintptr_t destination;
            int32_t mode;
            uint32_t reserved;
            uintptr_t head,tail;
            int32_t count;
        } fields{};
        static_assert(offsetof(Fields,count)==0x20);
        uintptr_t vtable{};
        if(Fetch(observation.job,0,vtable) && vtable==module_base+SortJobVtableRva &&
           Fetch(observation.job,0x20,fields)){
            observation.payload={fields.destination,fields.head,fields.tail,fields.mode,fields.count};
            observation.range=SortRange(observation.payload);
        }
        scope(observation,true);
    }
    WorkerCall(job,callback);
    __asm__ __volatile__("movl $0, (%%rbx)" :: "b"(descriptor) : "memory");
    if(scope)scope(observation,false);
}

using SortSubmitFunction=uint64_t (__attribute__((sysv_abi)) *)(void*,void*,int32_t,const void*,int32_t);
inline uint64_t __attribute__((sysv_abi,noinline)) SortSubmit(void* job,void* destination,int32_t mode,
                                                              const void* list,int32_t priority){
    const auto scope=observe_sort_submit;
    const auto original=JStarsGuest::Cast<SortSubmitFunction>(sort_submit_code);
    if(!scope)return original(job,destination,mode,list,priority);
    JStarsRollback::ActivityGate::NativeCall active(JStarsRollback::sort_access);
    using JStarsRollbackClockHooks::Detail::Fetch;
    struct List {uintptr_t head,tail;int32_t count;} source{};
    SortSubmission submission{};
    submission.job=reinterpret_cast<uintptr_t>(job);
    submission.caller_rva=ModuleRva(reinterpret_cast<uintptr_t>(__builtin_return_address(0)));
    if(Fetch(reinterpret_cast<uintptr_t>(list),0,source))
        submission.payload={reinterpret_cast<uintptr_t>(destination),source.head,source.tail,mode,source.count};
    scope(submission,true);
    submission.token=original(job,destination,mode,list,priority);
    scope(submission,false);
    return submission.token;
}

inline uint64_t __attribute__((sysv_abi)) CopySubmit(void* job,void* destination,const void* source,
                                                     int32_t length,int32_t priority){
    const auto scope=observe_copy_submit;
    const auto original=JStarsGuest::Cast<Submit>(copy_submit_code);
    if(!scope)return original(job,destination,source,length,priority);
    CopySubmission submission{reinterpret_cast<uintptr_t>(job),reinterpret_cast<uintptr_t>(destination),0,
        ModuleRva(reinterpret_cast<uintptr_t>(__builtin_return_address(0))),length};
    scope(submission,true);
    submission.token=original(job,destination,source,length,priority);
    scope(submission,false);
    return submission.token;
}

inline void __attribute__((sysv_abi)) BatchWait(void* manager){
    const auto scope=observe;
    if(scope)scope(BatchWaitRva,manager,0,true);
    JStarsGuest::Cast<Job>(batch_wait->Original())(manager);
    if(scope)scope(BatchWaitRva,manager,0,false);
}

inline void WriteJump(unsigned char* destination,uintptr_t target){
    constexpr unsigned char instruction[]{0xff,0x25,0,0,0,0};
    std::memcpy(destination,instruction,sizeof(instruction));
    std::memcpy(destination+sizeof(instruction),&target,sizeof(target));
}

inline void RequireCode(uintptr_t base,size_t size,size_t offset,const std::vector<unsigned char>& expected){
    using JStarsMods::Require;
    Require(base && size<=std::numeric_limits<uintptr_t>::max()-base && offset<=size &&
        expected.size()<=size-offset,"rollback worker code outside title mapping");
    const auto* site=reinterpret_cast<const unsigned char*>(base+offset);
    MEMORY_BASIC_INFORMATION memory{};
    Require(VirtualQuery(site,&memory,sizeof(memory))==sizeof(memory) &&
        memory.State==MEM_COMMIT && !(memory.Protect&(PAGE_NOACCESS|PAGE_GUARD)),
        "inaccessible rollback worker hook prefix");
    const auto protection=memory.Protect&0xff;
    Require((protection==PAGE_EXECUTE_READ || protection==PAGE_EXECUTE_READWRITE ||
        protection==PAGE_EXECUTE_WRITECOPY) &&
        expected.size()<=memory.RegionSize-(reinterpret_cast<uintptr_t>(site)-reinterpret_cast<uintptr_t>(memory.BaseAddress)),
        "rollback worker hook prefix must be executable");
    Require(std::memcmp(site,expected.data(),expected.size())==0,"rollback worker hook original bytes mismatch");
}

struct FreeBridge {
    void operator()(void* code)const noexcept{if(code)VirtualFree(code,0,MEM_RELEASE);}
};
using Bridge=std::unique_ptr<void,FreeBridge>;

inline Bridge SealCode(const std::vector<unsigned char>& code){
    Bridge page(VirtualAlloc(nullptr,code.size(),MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    JStarsMods::Require(bool(page),"rollback worker code allocation failed");
    std::memcpy(page.get(),code.data(),code.size());
    DWORD previous{};
    JStarsMods::Require(VirtualProtect(page.get(),code.size(),PAGE_EXECUTE_READ,&previous) &&
        FlushInstructionCache(GetCurrentProcess(),page.get(),code.size()),"rollback worker code sealing failed");
    return page;
}

inline std::pair<JStarsMods::Patch,Bridge> PrepareSubmit(uintptr_t base,size_t size,size_t rva,
        const char* pinned_body,size_t prefix,uintptr_t observer,const char* name){
    auto before=JStarsMods::Hex(pinned_body);
    RequireCode(base,size,rva,before);
    before.resize(prefix);
    auto code=before;
    code.resize(before.size()+JumpSize);
    WriteJump(code.data()+before.size(),base+rva+before.size());
    auto bridge=SealCode(code);
    std::vector<unsigned char> after(before.size(),0x90);
    WriteJump(after.data(),observer);
    JStarsMods::Patch patch{name,rva,std::move(before),std::move(after)};
    return {std::move(patch),std::move(bridge)};
}

inline JStarsMods::Patch PrepareWorker(uintptr_t base,size_t size){
    using JStarsMods::Require;
    Require(!worker_code && base && size<=std::numeric_limits<uintptr_t>::max()-base,
        "invalid or repeated rollback worker hook preparation");
    auto before=JStarsMods::Hex(WorkerPrefix);
    RequireCode(base,size,WorkerSpliceRva,before);
    const bool trace_copy=observe_copy!=nullptr;
    const bool trace_particle=JStarsRollbackParticle::observe_worker!=nullptr;
    const bool trace_ui=observe_ui!=nullptr;
    const bool trace_sort=observe_sort!=nullptr;
    const auto complete=JStarsMods::Hex(WorkerComplete);
    if(trace_copy || trace_particle || trace_ui || trace_sort)
        RequireCode(base,size,WorkerCompleteRva,complete);
    if(trace_copy)
        RequireCode(base,size,CopyJobRva,JStarsMods::Hex(CopyJobBody));
    if(trace_particle)
        Require(JStarsRollbackParticle::ValidateNativeWorker(base,size),"rollback particle callback original bytes mismatch");
    if(trace_ui)
        RequireCode(base,size,UiJobRva,JStarsMods::Hex(UiJobBody));
    if(trace_sort)
        RequireCode(base,size,SortJobRva,JStarsMods::Hex(SortJobThunk));

    // Retain the native state=2 store and job/vtable loads. At this call site
    // RSP is aligned and only RDI carries an argument. Move the virtual target
    // into RSI for the bridge, then resume at the unchanged state=0 store.
    constexpr unsigned char load_target[]{0x48,0x8b,0x30};
    constexpr unsigned char call_bridge[]{0xff,0x15,2,0,0,0,0xeb,8};
    constexpr size_t body=13;
    constexpr unsigned char descriptor_arguments[]{0x48,0x89,0xda,0x4c,0x89,0xe9}; // RDX=RBX, RCX=R13
    constexpr size_t branch_size=sizeof(descriptor_arguments)+sizeof(call_bridge)+sizeof(uintptr_t)+JumpSize;
    static_assert(branch_size<=0x7f);
    constexpr unsigned char compare_target[]{0x48,0x39,0xd6,0x75,branch_size}; // CMP RSI,RDX; JNE
    std::vector<unsigned char> code(before.begin(),before.begin()+body);
    const auto emit=[&](const unsigned char* bytes,size_t length){code.insert(code.end(),bytes,bytes+length);};
    const auto emit_address=[&](uintptr_t address){
        emit(reinterpret_cast<const unsigned char*>(&address),sizeof(address));
    };
    const auto bridge_and_resume=[&](uintptr_t bridge,uintptr_t resume){
        emit(call_bridge,sizeof(call_bridge));
        emit_address(bridge);
        const auto jump=code.size();
        code.resize(jump+JumpSize);
        WriteJump(code.data()+jump,resume);
    };
    const auto observe_callback=[&](uintptr_t rva,uintptr_t bridge){
        constexpr unsigned char load_callback[]{0x48,0xba}; // MOV RDX, imm64
        emit(load_callback,sizeof(load_callback));
        emit_address(base+rva);
        emit(compare_target,sizeof(compare_target));
        emit(descriptor_arguments,sizeof(descriptor_arguments));
        bridge_and_resume(bridge,base+WorkerCompleteRva+complete.size());
    };
    emit(load_target,sizeof(load_target));
    if(trace_copy)observe_callback(CopyJobRva,JStarsGuest::Address(&WorkerCopyCall));
    if(trace_particle)observe_callback(JStarsRollbackParticle::NativeWorkerRva,JStarsGuest::Address(&WorkerParticleCall));
    if(trace_ui)observe_callback(UiJobRva,JStarsGuest::Address(&WorkerUiCall));
    if(trace_sort)observe_callback(SortJobRva,JStarsGuest::Address(&WorkerSortCall));
    bridge_and_resume(JStarsGuest::Address(&WorkerCall),base+WorkerCompleteRva);

    std::vector<unsigned char> after(before.size(),0x90);
    auto bridge=SealCode(code);
    worker_code=bridge.release();
    WriteJump(after.data(),reinterpret_cast<uintptr_t>(worker_code));
    return {"diagnostic:native-job-callback",WorkerSpliceRva,std::move(before),std::move(after)};
}
}

inline void Prepare(uintptr_t base,size_t size){
    if(!observe && !observe_copy && !observe_copy_submit && !observe_ui && !observe_sort && !observe_sort_submit &&
       !JStarsRollbackParticle::observe_worker)return;
    std::pair<JStarsMods::Patch,Detail::Bridge> submit;
    if(observe_copy_submit)submit=Detail::PrepareSubmit(base,size,Detail::CopySubmitRva,Detail::CopySubmitBody,
        Detail::CopySubmitPrefixSize,JStarsGuest::Address(&Detail::CopySubmit),"diagnostic:native-copy-submission");
    std::pair<JStarsMods::Patch,Detail::Bridge> sort_submit;
    if(observe_sort_submit)sort_submit=Detail::PrepareSubmit(base,size,Detail::SortSubmitRva,Detail::SortSubmitBody,
        Detail::SortSubmitPrefixSize,JStarsGuest::Address(&Detail::SortSubmit),"diagnostic:native-sort-submission");
    std::unique_ptr<JStarsTraining::EntryHook> batch_wait;
    JStarsMods::Patch wait;
    if(observe){
        batch_wait=std::make_unique<JStarsTraining::EntryHook>();
        wait=batch_wait->Prepare(base,size,Detail::BatchWaitRva,JStarsMods::Hex(Detail::BatchWaitPrefix),
            JStarsGuest::Address(&Detail::BatchWait));
        wait.owner="diagnostic:native-job-batch-wait";
    }
    auto worker=Detail::PrepareWorker(base,size);
    Detail::module_base=base;
    Detail::module_size=size;
    if(batch_wait){
        Detail::batch_wait=batch_wait.release();
        JStarsMods::plan.patches.push_back(std::move(wait));
    }
    JStarsMods::plan.patches.push_back(std::move(worker));
    if(submit.second){
        Detail::copy_submit_code=submit.second.release();
        JStarsMods::plan.patches.push_back(std::move(submit.first));
    }
    if(sort_submit.second){
        Detail::sort_submit_code=sort_submit.second.release();
        JStarsMods::plan.patches.push_back(std::move(sort_submit.first));
    }
}
}
