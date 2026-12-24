// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
namespace JStarsDualView {
template<class Chain,class Semaphore> struct PresentRequest {
    Chain chain{};
    Semaphore ready{};
    uint32_t image{};
};
template<class Chain,class Semaphore> struct PresentBatch {
    std::array<Chain,2> chains{};
    std::array<Semaphore,2> ready{};
    std::array<uint32_t,2> images{};
    uint32_t count{1};
    PresentBatch(PresentRequest<Chain,Semaphore> primary,const PresentRequest<Chain,Semaphore>* secondary){
        chains[0]=primary.chain;ready[0]=primary.ready;images[0]=primary.image;
        if(secondary){chains[1]=secondary->chain;ready[1]=secondary->ready;images[1]=secondary->image;count=2;}
    }
};
template<class Mode,class Range> Mode SecondaryPresentMode(const Range& available,Mode mailbox,Mode fifo){
    for(auto mode:available)if(mode==mailbox)return mailbox;
    return fifo; // FIFO is Vulkan's required fallback; never force tearing.
}
template<class Result> std::array<Result,2> ResolvePresentResults(Result aggregate,
        std::array<Result,2> surfaces,Result unknown,bool surface_status){
    // Device/host failures apply to the whole queue operation. Resize and
    // surface statuses can be separated when the driver supplied pResults.
    if(!surface_status)return {aggregate,aggregate};
    for(auto& result:surfaces)if(result==unknown)result=aggregate;
    return surfaces;
}
inline bool RecreateSecondary(bool missing,bool invalid,uint32_t width,uint32_t height,
        uint32_t requested_width,uint32_t requested_height,bool format_changed){
    // Compare to the last requested client size, not a driver-clamped extent.
    return missing || invalid || width!=requested_width || height!=requested_height || format_changed;
}
inline bool RefreshSecondary(bool fresh_frame,bool recreated,bool ever_presented){
    return fresh_frame || recreated || !ever_presented;
}
}
