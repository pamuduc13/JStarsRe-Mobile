// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "mods.hpp"
#include "rollback_reciprocal_math.hpp"
#include "rollback_reciprocal_sites.hpp"
#include <cmrc/cmrc.hpp>
#include <zstd.h>
#include <xbyak/xbyak_util.h>
#include <cstdio>

CMRC_DECLARE(res);
namespace JStarsRollback::Reciprocal {
inline constexpr size_t CodeSize=128*1024;
using Lanes=std::array<uint32_t,4>;
struct Calibration {Lanes input,rsqrt,rcp;};
inline constexpr std::array<Calibration,5> Reference{{
    {{0,0x80000000,1,0x80000001},{0x7f800000,0xff800000,0x7f800000,0xff800000},
     {0x7f800000,0xff800000,0x7f800000,0xff800000}},
    {{0x7f800000,0xff800000,0x7fc54321,0x7fa54321},{0,0xffc00000,0x7fc54321,0x7fe54321},
     {0,0x80000000,0x7fc54321,0x7fe54321}},
    {{0x3f000000,0x3f800000,0x40000000,0xbf800000},{0x3fb50000,0x3f7ff800,0x3f350000,0xffc00000},
     {0x3ffff000,0x3f7ff000,0x3efff000,0xbf7ff000}},
    {{0x00800000,0x7f7fffff,0x3fc00000,0x3f123456},{0x5efff800,0x1f800000,0x3f510800,0x3fa96000},
     {0x7e7ff000,0,0x3f2aa800,0x3fe02800}},
    {{0x3f010000,0x40012345,0x40800000,0x40400000},{0x3fb45000,0x3f343800,0x3efff800,0x3f13c800},
     {0x3ffdf800,0x3efdc000,0x3e7ff000,0x3eaaa800}}
}};
// Pad by three bytes for the last unaligned 32-bit gather.
inline std::vector<uint8_t> rcp,rsqrt;
inline void LoadTable(std::vector<uint8_t>& buffer,const char* filename){
    const auto file=cmrc::res::get_filesystem().open(filename);
    buffer.resize(TableSize+3);
    JStarsMods::Require(ZSTD_decompress(buffer.data(),TableSize,file.begin(),file.size())==TableSize,
                        "AMD reciprocal correction table is incomplete");
}
inline bool Calibrate(Xbyak::CodeGenerator& code,bool translate){
    using namespace Xbyak::util;
    using Evaluate=void(*)(const uint32_t*,uint32_t*);
    for(bool root:{false,true}){
        const auto function=JStarsGuest::Cast<Evaluate>(const_cast<uint8_t*>(code.getCurr()));
        code.vmovups(xmm0,ptr[rcx]);
        EmitEstimate(code,root,1,0,(root?rsqrt:rcp).data(),translate);
        code.vmovups(ptr[rdx],xmm1);
        code.ret();
        JStarsMods::Require(FlushInstructionCache(GetCurrentProcess(),
            reinterpret_cast<const void*>(function),size_t(code.getCurr()-reinterpret_cast<const uint8_t*>(function))),
            "could not publish estimate calibration code");
        for(const auto& sample:Reference){
            Lanes result;
            function(sample.input.data(),result.data());
            if(result!=(root?sample.rsqrt:sample.rcp)) return false;
        }
    }
    return true;
}
inline unsigned RegisterSites(uintptr_t image,size_t size,Xbyak::CodeGenerator& code,bool translate){
    unsigned converted=0;
    for(const uint32_t at:Sites){
        JStarsMods::Require(at+12<=size,"estimate outside the verified title image");
        const auto* source=reinterpret_cast<const uint8_t*>(image+at);
        const Pair pair=Decode(source);
        if(!translate)continue;
        const auto length=4+pair.following_size;
        const auto* stub=code.getCurr();
        EmitEstimate(code,pair.rsqrt,pair.dst,pair.src,(pair.rsqrt?rsqrt:rcp).data(),true);
        EmitFollow(code,source+4,pair);
        code.jmp(source+length,Xbyak::CodeGenerator::T_NEAR);
        std::vector<uint8_t> jump(length,0x90);
        jump[0]=0xe9;
        const auto displacement=Rel32(reinterpret_cast<uintptr_t>(stub),image+at+5);
        std::memcpy(jump.data()+1,&displacement,4);
        JStarsMods::plan.patches.push_back({"online:amd-estimate",at,{source,source+length},std::move(jump)});
        ++converted;
    }
    return converted;
}
inline void Prepare(uintptr_t image,size_t size,void* storage){
    Xbyak::CodeGenerator code(CodeSize,storage);
    const Xbyak::util::Cpu cpu;
    const bool translate=cpu.has(Xbyak::util::Cpu::tINTEL);
    if(translate){
        JStarsMods::Require(cpu.has(Xbyak::util::Cpu::tAVX2),"online reciprocal translation requires AVX2");
        LoadTable(rcp,"src/resources/amd_rcp_index_table.bin.zstd");
        LoadTable(rsqrt,"src/resources/amd_rsqrt_index_table.bin.zstd");
    }
    JStarsMods::Require(Calibrate(code,translate),"CPU estimates differ from the supported online simulation");
    const unsigned converted=RegisterSites(image,size,code,translate);
    JStarsMods::Require(FlushInstructionCache(GetCurrentProcess(),storage,code.getSize()),
                        "could not publish canonical online estimate functions");
    std::fprintf(stderr,"JRE_ONLINE_MATH model=amd-estimate-v1 calibrated=1 sites=%zu translated=%u\n",
                 Sites.size(),converted);
}
}
