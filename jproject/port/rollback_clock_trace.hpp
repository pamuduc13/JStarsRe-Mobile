// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_clock_hooks.hpp"
#include "rollback_step_capture.hpp"

namespace JStarsRollbackClockTrace {
struct Format {
    using Step=JStarsRollbackClockHooks::Step;
    static constexpr auto Schema="jstars.rollback.clock-steps.v1";
    static constexpr auto FilePrefix=L"rollback-clock-steps-";

    static bool Accepted(const Step& step)noexcept{
        return step.failure==JStarsRollbackClockHooks::Failure::None;
    }

    static nlohmann::json Encode(const Step& step){
        const auto hex=[](const auto& bytes){
            constexpr char digits[]="0123456789abcdef";
            std::string result;
            result.reserve(bytes.size()*2);
            for(const auto byte:bytes){
                result.push_back(digits[byte>>4]);
                result.push_back(digits[byte&15]);
            }
            return result;
        };
        return {{"flags",step.flags},{"before",hex(step.before)},{"after",hex(step.after)}};
    }
};

using Recorder=JStarsRollbackStepCapture::Recorder<Format,16384>;
inline constexpr size_t Capacity=Recorder::Capacity;
inline bool Start(const std::filesystem::path& path,unsigned rate)noexcept{return Recorder::Start(path,rate);}
inline void Record(const Format::Step& step)noexcept{Recorder::Record(step);}
inline bool Flush()noexcept{return Recorder::Flush();}
}
