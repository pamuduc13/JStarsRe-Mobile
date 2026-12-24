// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace JStarsRollbackFixture {
struct FighterRandomRoutines {
    uint32_t (__attribute__((sysv_abi)) *next)(void*);
    void (__attribute__((sysv_abi)) *seed)(void*,const void*);
};

// Use closed instruction blocks in the private fixture mapping. The original
// call sites supply R12 for the draw and RBX/RAX for the seed operation.
inline FighterRandomRoutines InstallFighterRandomFixture(uint8_t* image){
    const auto base=reinterpret_cast<uintptr_t>(image);
    constexpr size_t next_at=0x600000,seed_at=0x600100;
    constexpr uint8_t draw_return[]{0x89,0xd0,0xc3};
    std::memcpy(image+0x5d3bf,draw_return,sizeof(draw_return));
    image[0x5ae6f]=0xc3;
    constexpr uint8_t random_shim[]{0x41,0x54,0x49,0x89,0xfc,0x49,0xbb,0,0,0,0,0,0,0,0,0x41,0xff,0xd3,0x41,0x5c,0xc3};
    constexpr uint8_t seed_shim[]{0x53,0x48,0x89,0xfb,0x48,0x89,0xf0,0x49,0xbb,0,0,0,0,0,0,0,0,0x41,0xff,0xd3,0x5b,0xc3};
    const auto draw_target=base+0x5d36a,seed_target=base+0x5ae39;
    std::memcpy(image+next_at,random_shim,sizeof(random_shim));
    std::memcpy(image+next_at+7,&draw_target,sizeof(draw_target));
    std::memcpy(image+seed_at,seed_shim,sizeof(seed_shim));
    std::memcpy(image+seed_at+9,&seed_target,sizeof(seed_target));
    return {reinterpret_cast<decltype(FighterRandomRoutines::next)>(image+next_at),
            reinterpret_cast<decltype(FighterRandomRoutines::seed)>(image+seed_at)};
}
}
