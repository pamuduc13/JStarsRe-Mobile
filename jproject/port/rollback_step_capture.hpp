// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_trace_runtime.hpp"
#include <memory>
#include <vector>

namespace JStarsRollbackStepCapture {
template<class Format,size_t Limit=8192,bool Concurrent=false> class Recorder {
public:
    static constexpr size_t Capacity=Limit;
    using Step=typename Format::Step;

private:
    static constexpr bool HasRejectionReasons=requires{Format::RejectionNames;};
    static constexpr size_t RejectionCount=[]{
        if constexpr(HasRejectionReasons)return Format::RejectionNames.size();
        else return size_t{1};
    }();

    struct Row {
        Step step;
        uint32_t thread{};
    };
    struct LockedStorage {
        SRWLOCK lock=SRWLOCK_INIT;
        std::array<Row,Capacity> rows{};
        size_t size{};
        std::atomic<uint64_t> dropped{};
    };
    using Storage=std::conditional_t<Concurrent,JStarsRollbackTrace::Recorder<Capacity,Row>,LockedStorage>;
    struct Context {
        std::filesystem::path directory;
        unsigned rate{};
        Storage storage;
        std::array<std::atomic<uint64_t>,RejectionCount> rejections{};
        std::atomic_flag exporting=ATOMIC_FLAG_INIT;
    };
    // Process lifetime. Exit handlers do not establish producer quiescence.
    static inline std::atomic<Context*> context_{};
    static inline std::atomic_flag starting_=ATOMIC_FLAG_INIT;

    static void OnExit()noexcept{
        if(context_.load(std::memory_order_acquire)&&!Flush())
            std::fprintf(stderr,"%s export failed\n",Format::Schema);
    }

    static void RecordImpl(const Step& step,size_t* published)noexcept{
        using JStarsRollbackTraceRuntime::Detail::Increment;
        auto* context=context_.load(std::memory_order_acquire);
        if(!context)return;
        if(!Format::Accepted(step)){
            size_t index=0;
            if constexpr(HasRejectionReasons)index=Format::RejectionIndex(step);
            Increment(context->rejections[index]);
            return;
        }
        auto& storage=context->storage;
        Row row{step,GetCurrentThreadId()};
        if constexpr(Concurrent){
            storage.Append(row);
        }else{
            if(!TryAcquireSRWLockExclusive(&storage.lock)){
                Increment(context->rejections.back());
                return;
            }
            if(storage.size<Capacity){
                storage.rows[storage.size++]=row;
                if(published)*published=storage.size;
            }
            else Increment(storage.dropped);
            ReleaseSRWLockExclusive(&storage.lock);
        }
    }

public:
    static void Record(const Step& step)noexcept{RecordImpl(step,nullptr);}
    // The locked recorder exports its committed rows in this exact order.
    static size_t RecordIndexed(const Step& step)noexcept requires (!Concurrent) {
        size_t sequence{};
        RecordImpl(step,&sequence);
        return sequence;
    }

    static bool Flush()noexcept{
        auto* context=context_.load(std::memory_order_acquire);
        if(!context||context->exporting.test_and_set(std::memory_order_acquire))return false;
        struct ExportLock {std::atomic_flag& lock;~ExportLock(){lock.clear(std::memory_order_release);}} exporting{context->exporting};
        try{
            // Copy a bounded prefix before writing. Disk writes never hold
            // the capture lock or touch native game addresses.
            std::vector<Row> rows;
            rows.reserve(Capacity);
            uint64_t dropped{};
            std::array<uint64_t,RejectionCount> rejections{};
            auto& storage=context->storage;
            if constexpr(Concurrent){
                JStarsRollbackTrace::Snapshot snapshot;
                if(!storage.ForEachReady([&](const auto& entry){rows.push_back(entry.observation);},snapshot))
                    return false;
                dropped=snapshot.dropped;
                // A producer may still own an unpublished slot during export.
                rejections.back()=snapshot.gaps;
            }else{
                if(!TryAcquireSRWLockExclusive(&storage.lock))return false;
                struct CaptureLock {SRWLOCK& lock;~CaptureLock(){ReleaseSRWLockExclusive(&lock);}} capture{storage.lock};
                rows.insert(rows.end(),storage.rows.begin(),storage.rows.begin()+storage.size);
                dropped=storage.dropped.load(std::memory_order_relaxed);
            }
            for(size_t i=0;i<RejectionCount;++i){
                const auto count=context->rejections[i].load(std::memory_order_relaxed);
                rejections[i]+=std::min(count,UINT64_MAX-rejections[i]);
            }

            HANDLE handle=INVALID_HANDLE_VALUE;
            for(unsigned attempt=1;attempt<=128;++attempt){
                const auto name=Format::FilePrefix+std::to_wstring(GetCurrentProcessId())+L"-"+
                                std::to_wstring(attempt)+L".jsonl";
                handle=CreateFileW((context->directory/name).c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,
                                   CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
                if(handle!=INVALID_HANDLE_VALUE)break;
                const auto error=GetLastError();
                if(error!=ERROR_FILE_EXISTS&&error!=ERROR_ALREADY_EXISTS)return false;
            }
            if(handle==INVALID_HANDLE_VALUE)return false;
            struct File {HANDLE handle;~File(){CloseHandle(handle);}} file{handle};
            using nlohmann::json;
            DWORD error{};
            const auto emit=[&](const json& row){return JStarsRollbackTraceRuntime::Detail::Write(handle,row.dump()+"\n",error);};
            if(!emit({{"record","header"},{"schema",Format::Schema},{"rate",context->rate},{"capacity",Capacity}}))return false;
            size_t sequence{};
            for(const auto& row:rows){
                auto data=Format::Encode(row.step);
                data["record"]="step";
                data["sequence"]=++sequence;
                data["thread"]=row.thread;
                if(!emit(data))return false;
            }
            uint64_t rejected{};
            for(const auto count:rejections)rejected+=std::min(count,UINT64_MAX-rejected);
            json summary={{"record","summary"},{"steps",sequence},{"dropped",dropped},{"rejected",rejected}};
            if constexpr(HasRejectionReasons){
                auto& reasons=summary["rejection_reasons"];
                for(size_t i=0;i<RejectionCount;++i)reasons[Format::RejectionNames[i]]=rejections[i];
            }
            if constexpr(requires{Format::AddSummary(summary);})Format::AddSummary(summary);
            return emit(summary)&&FlushFileBuffers(handle);
        }catch(...){return false;}
    }

    static bool Start(const std::filesystem::path& session,unsigned rate)noexcept{
        if(session.empty()||(rate!=30&&rate!=60)||starting_.test_and_set(std::memory_order_acquire))return false;
        struct StartLock {~StartLock(){starting_.clear(std::memory_order_release);}} starting;
        if(context_.load(std::memory_order_acquire))return false;
        try{
            std::filesystem::create_directories(session);
            auto context=std::make_unique<Context>();
            context->directory=std::filesystem::absolute(session);
            context->rate=rate;
            if(std::atexit(&OnExit)!=0||std::at_quick_exit(&OnExit)!=0)return false;
            context_.store(context.release(),std::memory_order_release);
            return true;
        }catch(...){return false;}
    }
};
}
