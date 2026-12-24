// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_step_capture.hpp"
#include "rollback_worker_hooks.hpp"

namespace JStarsRollbackWorkerCopyTrace {
using Copy=JStarsRollbackWorkerHooks::CopyObservation;
using Submission=JStarsRollbackWorkerHooks::CopySubmission;
enum class Kind { DriverEnter, DriverLeave, WaitEnter, WaitLeave, CopyBegin, CopyComplete,
                  CopySubmitBegin, CopySubmitReturn, FighterHealthFields };

struct Format {
    inline static constexpr auto Schema="jstars.rollback.worker-copy.v2";
    inline static constexpr auto FilePrefix=L"rollback-worker-copy-";
    struct Step {
        Kind kind{};
        uintptr_t object{};
        Copy copy{};
        Submission submission{};
        uint32_t actor{},team{};
    };

    static bool Accepted(const Step&) noexcept { return true; }

    static nlohmann::json Encode(const Step& step) {
        switch(step.kind){
            case Kind::DriverEnter: return {{"kind","driver_enter"},{"object",step.object}};
            case Kind::DriverLeave: return {{"kind","driver_leave"},{"object",step.object}};
            case Kind::WaitEnter: return {{"kind","wait_enter"},{"object",step.object}};
            case Kind::WaitLeave: return {{"kind","wait_leave"},{"object",step.object}};
            case Kind::CopyBegin:
            case Kind::CopyComplete:
                return {{"kind",step.kind==Kind::CopyBegin?"copy_begin":"copy_complete"},
                    {"descriptor",step.copy.descriptor},{"manager",step.copy.manager},
                    {"serial",step.copy.serial},{"job",step.copy.job},
                    {"destination",step.copy.destination},{"length",step.copy.length},
                    {"slot",step.copy.descriptor_index==UINT32_MAX?nlohmann::json(nullptr):
                        nlohmann::json(step.copy.descriptor_index)}};
            case Kind::CopySubmitBegin:
            case Kind::CopySubmitReturn:
                return {{"kind",step.kind==Kind::CopySubmitBegin?"copy_submit_begin":"copy_submit_return"},
                    {"job",step.submission.job},{"destination",step.submission.destination},
                    {"length",step.submission.length},{"token",step.submission.token},
                    {"caller_return_rva",step.submission.caller_rva}};
            case Kind::FighterHealthFields:
                return {{"kind","fighter_health_fields"},{"fighter",step.object},
                    {"actor",step.actor},{"team",step.team}};
        }
        throw std::logic_error("unexpected worker copy observation");
    }
};
using Recorder=JStarsRollbackStepCapture::Recorder<Format,262144,true>;
inline std::atomic<bool> armed{};

inline void Phase(uint32_t rva,void* object,bool entering) noexcept {
    JStarsRollbackTraceRuntime::Phase(rva,object,entering);
    if(rva!=0x912e0)return;
    Recorder::Record({entering?Kind::DriverEnter:Kind::DriverLeave,uintptr_t(object)});
    if(entering)armed.store(true,std::memory_order_release);
}

inline void WorkerBoundary(uint32_t site,void* object,uint32_t detail,bool entering) noexcept {
    JStarsRollbackTraceRuntime::WorkerBoundary(site,object,detail,entering);
    if(site==0x34d8e0 && !detail && armed.load(std::memory_order_acquire))
        Recorder::Record({entering?Kind::WaitEnter:Kind::WaitLeave,uintptr_t(object)});
}

inline void ObserveCopy(const Copy& copy,bool entering) noexcept {
    // Export only opaque range metadata. The allocation and contents remain
    // unknown, and this record is never used to admit a live restore.
    if(armed.load(std::memory_order_acquire))
        Recorder::Record({entering?Kind::CopyBegin:Kind::CopyComplete,0,copy});
}

inline void ObserveSubmission(const Submission& submission,bool entering) noexcept {
    if(armed.load(std::memory_order_acquire))
        Recorder::Record({entering?Kind::CopySubmitBegin:Kind::CopySubmitReturn,0,{},submission});
}

inline void ObserveFighterRanges(uintptr_t fighter,uint32_t actor,uint32_t team) noexcept {
    // The health observer has checked registration at both ends of the call.
    // This sample by itself does not extend the actor's allocation lifetime.
    if(armed.load(std::memory_order_acquire))
        Recorder::Record({Kind::FighterHealthFields,fighter,{},{},actor,team});
}
}
