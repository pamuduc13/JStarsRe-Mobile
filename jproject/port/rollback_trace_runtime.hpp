// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_trace.hpp"
#include <windows.h>
#include <nlohmann/json.hpp>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <new>
#include <string>

// Optional process-local observations only. No guest reads, writes, clocks,
// allocation or file I/O occur in observation callbacks. This is not a restore gate.
namespace JStarsRollbackTraceRuntime {
inline constexpr size_t Capacity=524288;
inline constexpr size_t DispatchSampleBudget=262144;
inline constexpr size_t WorkerSampleBudget=131072;
static_assert(DispatchSampleBudget%2==0 && WorkerSampleBudget%2==0 &&
              DispatchSampleBudget+WorkerSampleBudget<Capacity);
namespace Detail {
struct PairedBudget {
    std::atomic<size_t> admitted{};
    std::atomic<uint64_t> omitted{},tracking_failures{};
};
struct WorkerCapture {
    std::atomic<bool> armed{};
    std::atomic<uint64_t> pre_driver_calls{},crossed_recording_start{};
};
struct Context {
    JStarsRollbackTrace::Recorder<Capacity> recorder;
    std::filesystem::path directory;
    unsigned hz{};
    uint64_t export_number{};
    std::atomic<uint64_t> rejected_sites{},busy_exports{};
    PairedBudget dispatch_budget,worker_budget;
    WorkerCapture worker_capture;
    std::atomic_flag exporting=ATOMIC_FLAG_INIT;
};
enum class CallAdmission { Recorded, BudgetOmitted, BeforeDriver };
struct CallScope {
    uintptr_t object{};
    uint32_t detail{};
    CallAdmission admission{};
};
struct CallStack {
    std::array<CallScope,64> scopes{};
    size_t depth{};
};
inline constinit thread_local CallStack dispatch_stack{},worker_stack{};
// Intentionally process-lifetime storage: neither shutdown nor an export proves
// producers stopped. Never detach, reset or destroy this instance after publish.
inline std::atomic<Context*> context{};
inline std::atomic_flag starting=ATOMIC_FLAG_INIT;
inline std::atomic<DWORD> error{};
inline void Increment(std::atomic<uint64_t>& counter,std::memory_order order=std::memory_order_relaxed)noexcept{
    auto old=counter.load(std::memory_order_relaxed);
    while(old!=UINT64_MAX&&!counter.compare_exchange_weak(old,old+1,order,std::memory_order_relaxed)){}
}
inline bool AdmitPair(PairedBudget& budget,size_t sample_budget)noexcept{
    auto pairs=budget.admitted.load(std::memory_order_relaxed);
    while(pairs<sample_budget/2){
        if(budget.admitted.compare_exchange_weak(pairs,pairs+1,std::memory_order_relaxed))
            return true;
    }
    return false;
}
inline bool TrackCall(PairedBudget& budget,size_t sample_budget,CallStack& stack,
                      uintptr_t object,uint32_t detail,bool entering,WorkerCapture* worker=nullptr)noexcept{
    CallAdmission admission;
    // Keep a single global sequence for the accepted rows. Spend a call
    // permit on entry for both endpoints so ordinary quota exhaustion cannot
    // orphan an admitted call, even when nested calls exhaust the quota.
    if(entering){
        const bool before_driver=worker && !worker->armed.load(std::memory_order_acquire);
        if(before_driver)Increment(worker->pre_driver_calls);
        const auto depth=stack.depth++;
        if(depth>=stack.scopes.size()){
            Increment(budget.tracking_failures);
            return false;
        }
        if(before_driver)admission=CallAdmission::BeforeDriver;
        else admission=AdmitPair(budget,sample_budget)?CallAdmission::Recorded:CallAdmission::BudgetOmitted;
        stack.scopes[depth]={object,detail,admission};
    }else{
        if(!stack.depth || --stack.depth>=stack.scopes.size()){
            Increment(budget.tracking_failures);
            return false;
        }
        const auto& scope=stack.scopes[stack.depth];
        if(scope.object!=object || scope.detail!=detail){
            Increment(budget.tracking_failures);
            return false;
        }
        admission=scope.admission;
        if(admission==CallAdmission::BeforeDriver && worker && worker->armed.load(std::memory_order_acquire))
            Increment(worker->crossed_recording_start,std::memory_order_release);
    }
    if(admission==CallAdmission::BudgetOmitted)Increment(budget.omitted);
    return admission==CallAdmission::Recorded;
}
inline bool Fail(DWORD code,const char* where)noexcept{
    error.store(code?code:ERROR_GEN_FAILURE,std::memory_order_relaxed);
    std::fprintf(stderr,"Rollback observation %s failed (Windows error %lu).\n",where,
        static_cast<unsigned long>(code?code:ERROR_GEN_FAILURE));
    return false;
}
inline bool Write(HANDLE file,const std::string& bytes,DWORD& failure)noexcept{
    size_t done{};
    while(done<bytes.size()){
        const auto left=bytes.size()-done;
        const DWORD wanted=static_cast<DWORD>(left>0x100000u?0x100000u:left);DWORD written{};
        if(!WriteFile(file,bytes.data()+done,wanted,&written,nullptr)||!written){
            failure=GetLastError();if(!failure)failure=ERROR_WRITE_FAULT;return false;
        }
        done+=written;
    }
    return true;
}
inline const char* Kind(JStarsRollbackTrace::Kind kind)noexcept{
    using K=JStarsRollbackTrace::Kind;
    switch(kind){case K::PhaseEnter:return "phase_enter";case K::PhaseLeave:return "phase_leave";
        case K::DispatchEnter:return "dispatch_enter";case K::DispatchLeave:return "dispatch_leave";
        case K::WorkerEnter:return "worker_enter";case K::WorkerLeave:return "worker_leave";
        case K::WaitEnter:return "wait_enter";case K::WaitLeave:return "wait_leave";
        default:return "unexpected";}
}
}
inline bool Flush()noexcept;
inline DWORD LastErrorCode()noexcept{return Detail::error.load(std::memory_order_relaxed);}
inline void OnExit()noexcept{if(Detail::context.load(std::memory_order_acquire))(void)Flush();}
// Call before loading/running the guest. Failure leaves observation disabled.
inline bool Start(const std::filesystem::path& session_directory,unsigned hz)noexcept{
    if(hz!=30&&hz!=60)return Detail::Fail(ERROR_INVALID_PARAMETER,"start/rate");
    if(Detail::starting.test_and_set(std::memory_order_acquire))return Detail::Fail(ERROR_BUSY,"start");
    struct Unlock {~Unlock(){Detail::starting.clear(std::memory_order_release);}} unlock;
    if(Detail::context.load(std::memory_order_acquire))return Detail::Fail(ERROR_ALREADY_INITIALIZED,"start");
    Detail::Context* pending{};
    try{
        if(session_directory.empty())return Detail::Fail(ERROR_INVALID_PARAMETER,"start/directory");
        std::error_code ec;std::filesystem::create_directories(session_directory,ec);
        if(ec||!std::filesystem::is_directory(session_directory,ec)||ec)
            return Detail::Fail(ec?static_cast<DWORD>(ec.value()):ERROR_DIRECTORY,"start/directory");
        pending=new Detail::Context;
        pending->directory=std::filesystem::absolute(session_directory);pending->hz=hz;
        // The compatibility core exits through quick_exit; normal return is
        // also covered. Neither callback asserts native-thread quiescence.
        if(std::at_quick_exit(&OnExit)!=0||std::atexit(&OnExit)!=0){
            delete pending;return Detail::Fail(ERROR_NOT_ENOUGH_MEMORY,"start/exit-handler");
        }
        Detail::context.store(pending,std::memory_order_release);Detail::error.store(0,std::memory_order_relaxed);return true;
    }catch(const std::bad_alloc&){delete pending;return Detail::Fail(ERROR_NOT_ENOUGH_MEMORY,"start/allocation");}
    catch(...){delete pending;return Detail::Fail(ERROR_GEN_FAILURE,"start");}
}
inline void Phase(uint32_t rva,void* object,bool entering)noexcept{
    constexpr uint32_t driver=0x912e0;
    auto* context=Detail::context.load(std::memory_order_acquire);if(!context)return;
    if(rva!=driver&&rva!=0x37250&&rva!=0x375d0&&rva!=0x376e0&&rva!=0x377c0){
        Detail::Increment(context->rejected_sites);return;
    }
    JStarsRollbackTrace::Observation record;record.thread=GetCurrentThreadId();record.object=uintptr_t(object);record.rva=rva;
    record.kind=entering?JStarsRollbackTrace::Kind::PhaseEnter:JStarsRollbackTrace::Kind::PhaseLeave;
    // An admitted worker row must follow a published driver-entry row.
    if(context->recorder.Append(record) && rva==driver && entering)
        context->worker_capture.armed.store(true,std::memory_order_release);
}
inline void Operation(void* manager,const void* operation,int detail,bool entering)noexcept{
    (void)operation; // No operation dereference or invented lifetime identity.
    auto* context=Detail::context.load(std::memory_order_acquire);if(!context)return;
    const auto object=uintptr_t(manager);
    const auto detail_bits=static_cast<uint32_t>(detail);
    if(!Detail::TrackCall(context->dispatch_budget,DispatchSampleBudget,Detail::dispatch_stack,
                          object,detail_bits,entering))return;
    JStarsRollbackTrace::Observation record;record.thread=GetCurrentThreadId();record.object=object;
    record.rva=0x8b2e0;record.detail=detail_bits;
    record.kind=entering?JStarsRollbackTrace::Kind::DispatchEnter:JStarsRollbackTrace::Kind::DispatchLeave;
    context->recorder.Append(record);
}
inline void WorkerBoundary(uint32_t site,void* object,uint32_t detail,bool entering)noexcept{
    using Kind=JStarsRollbackTrace::Kind;
    auto* context=Detail::context.load(std::memory_order_acquire);if(!context)return;
    const auto address=uintptr_t(object);
    Kind kind;
    if(site==0x34db45){
        if(!Detail::TrackCall(context->worker_budget,WorkerSampleBudget,Detail::worker_stack,
                              address,detail,entering,&context->worker_capture))return;
        kind=entering?Kind::WorkerEnter:Kind::WorkerLeave;
    }else if(site==0x34d8e0 && detail==0){
        kind=entering?Kind::WaitEnter:Kind::WaitLeave;
    }else{
        Detail::Increment(context->rejected_sites);return;
    }
    JStarsRollbackTrace::Observation record;
    record.thread=GetCurrentThreadId();record.object=address;record.rva=site;record.detail=detail;record.kind=kind;
    context->recorder.Append(record);
}
// Every call creates a new CREATE_NEW export. Ready records are immutable, so
// producers may still run. The reservation cut and each skipped gap are explicit;
// ready records are sampled as visited, not an atomic all-thread snapshot.
inline bool Flush()noexcept{
    auto* context=Detail::context.load(std::memory_order_acquire);
    if(!context)return Detail::Fail(ERROR_NOT_READY,"export/disabled");
    if(context->exporting.test_and_set(std::memory_order_acquire)){
        Detail::Increment(context->busy_exports);return Detail::Fail(ERROR_BUSY,"export");
    }
    struct Unlock {std::atomic_flag& flag;~Unlock(){flag.clear(std::memory_order_release);}} unlock{context->exporting};
    HANDLE file=INVALID_HANDLE_VALUE;
    try{
        for(unsigned attempt=0;attempt<128;++attempt){
            if(context->export_number==UINT64_MAX)return Detail::Fail(ERROR_ARITHMETIC_OVERFLOW,"export/identity");
            const auto name=L"rollback-observation-"+std::to_wstring(GetCurrentProcessId())+L"-"+
                std::to_wstring(++context->export_number)+L".jsonl";
            const auto path=context->directory/name;
            file=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(file!=INVALID_HANDLE_VALUE)break;
            const auto code=GetLastError();if(code!=ERROR_FILE_EXISTS&&code!=ERROR_ALREADY_EXISTS)return Detail::Fail(code,"export/create");
        }
        if(file==INVALID_HANDLE_VALUE)return Detail::Fail(ERROR_FILE_EXISTS,"export/unique-name");
        struct Close {HANDLE& handle;~Close(){if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);}} close{file};
        using nlohmann::json;DWORD failure{};uint64_t written_records{};
        const auto emit=[&](const json& row){return Detail::Write(file,row.dump()+"\n",failure);};
        bool output=emit(json{{"record","header"},{"schema","jstars.rollback.observation.v4"},{"rate",context->hz},
            {"capacity",Capacity},{"dispatch_sample_budget",DispatchSampleBudget},
            {"worker_sample_budget",WorkerSampleBudget},
            {"worker_capture_starts_at_first_driver",true},
            {"coverage","incomplete: driver, phases 1-4, operation dispatch, queued worker callbacks and batch waits"},
            {"operation_pointer_captured",false},{"recorder_guest_memory_read",false},
            {"operation_id_read_by_shared_wrapper",true},{"lifetime_generation_known",false},
            {"worker_completion_proven",false},{"restore_admitted",false},{"driver_window_known",false},
            {"simulation_frame_known",false},{"all_producers_stopped",false},{"private_diagnostic",true}});
        JStarsRollbackTrace::Snapshot snapshot;
        const bool sampled=context->recorder.ForEachReady([&](const JStarsRollbackTrace::Sample& sample){
            if(!output)return;const auto& record=sample.observation;
            output=emit(json{{"record","sample"},{"sequence",sample.sequence},{"kind",Detail::Kind(record.kind)},
                {"thread",record.thread},{"object",record.object},{"site_rva",record.rva},{"detail_bits",record.detail},
                {"generation",nullptr},{"window",nullptr},{"simulation_frame",nullptr}});
            if(output)++written_records;
        },snapshot);
        const auto crossed_start=context->worker_capture.crossed_recording_start.load(std::memory_order_acquire);
        const bool summary=emit(json{{"record","summary"},{"reservation_cut",snapshot.reserved},{"ready_seen",snapshot.published},
            {"samples_written",written_records},{"gaps",snapshot.gaps},{"dropped",snapshot.dropped},{"invalid",snapshot.invalid},
            {"reentrant_flushes",snapshot.reentrant_flushes},{"failed_flushes",snapshot.failed_flushes},
            {"rejected_sites",context->rejected_sites.load(std::memory_order_relaxed)},
            {"busy_exports",context->busy_exports.load(std::memory_order_relaxed)},
            {"dispatch_budget_omitted",context->dispatch_budget.omitted.load(std::memory_order_relaxed)},
            {"dispatch_tracking_failures",context->dispatch_budget.tracking_failures.load(std::memory_order_relaxed)},
            {"worker_budget_omitted",context->worker_budget.omitted.load(std::memory_order_relaxed)},
            {"worker_tracking_failures",context->worker_budget.tracking_failures.load(std::memory_order_relaxed)},
            {"worker_pre_driver_calls",context->worker_capture.pre_driver_calls.load(std::memory_order_relaxed)},
            {"worker_crossed_recording_start",crossed_start},
            {"native_read_failures",0},{"sample_read_failure",!sampled},{"output_failure",failure},
            {"all_producers_stopped",false},{"atomic_multithread_snapshot",false},{"restore_admitted",false}});
        if(!output||!sampled||!summary)return Detail::Fail(failure?failure:ERROR_READ_FAULT,"export/write");
        if(!FlushFileBuffers(file))return Detail::Fail(GetLastError(),"export/flush");
        Detail::error.store(0,std::memory_order_relaxed);return true;
    }catch(const std::bad_alloc&){return Detail::Fail(ERROR_NOT_ENOUGH_MEMORY,"export/allocation");}
    catch(...){return Detail::Fail(ERROR_GEN_FAILURE,"export");}
}
}
