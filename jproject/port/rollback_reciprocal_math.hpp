// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <xbyak/xbyak.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace JStarsRollback::Reciprocal {
// XOR values and input indexing used by the pinned shadPS4 AMD estimate tables.
inline constexpr int RcpXor[]{0,0x1000,0x800,0x1800,0x3000,0x7000,0x3800,0x7800,0xf800,
    0xf000,0x7f800,0x3f800,0xff000,0x1f000,0x1ff800,0xff800,0x1ff000};
inline constexpr int RsqrtXor[]{0,0x800,0x1800,0x1000,0x7000,0x3000,0xf000,0x3800,
    0x7800,0x3f800,0xf800,0x1f800,0x1f000,0x7f000,0x3f000,0xff000,0xff800,
    0x7f800,0x1ff800,0x3ff800,0x1ff000,0x7ff800};
inline constexpr size_t TableSize=1u<<21;

// Only VEX.128 register/register instructions occur at the admitted title sites.
// The tables contain zero correction for NaN/Inf/subnormal inputs. Leave the
// hardware quieting, sign, payload and MXCSR semantics intact on those lanes.
inline void EmitEstimate(Xbyak::CodeGenerator& c, bool rsqrt, int dst, int src,
                         const uint8_t* table, bool translate) {
    const Xbyak::Xmm output(dst), input(src);
    if (!translate) {
        if (rsqrt) c.vrsqrtps(output,input); else c.vrcpps(output,input);
        return;
    }
    using namespace Xbyak::util;
    // All audited title operands are XMM0..XMM7. Save the full YMM registers
    // and one integer register outside the original SysV red zone. None of
    // these instructions change the guest flags or MXCSR.
    if (src>=8 || dst>=8) throw std::runtime_error("unsupported reciprocal register");
    c.lea(rsp,ptr[rsp-240]);
    c.vmovups(ptr[rsp],ymm12);
    c.vmovups(ptr[rsp+32],ymm13);
    c.vmovups(ptr[rsp+64],ymm14);
    c.mov(ptr[rsp+96],rax);
    c.mov(rax,reinterpret_cast<uintptr_t>(table));
    c.vpsrld(xmm12,input,11);
    c.vpcmpeqd(xmm13,xmm13,xmm13);
    c.vgatherdps(xmm14,ptr[rax+xmm12],xmm13);
    c.vpslld(xmm12,xmm14,24);
    c.vpsrld(xmm12,xmm12,24);
    c.mov(rax,reinterpret_cast<uintptr_t>(rsqrt?RsqrtXor:RcpXor));
    c.vpcmpeqd(xmm13,xmm13,xmm13);
    c.vgatherdps(xmm14,ptr[rax+xmm12*4],xmm13);
    if (rsqrt) c.vrsqrtps(output,input); else c.vrcpps(output,input);
    c.vxorps(output,output,xmm14);
    c.mov(rax,ptr[rsp+96]);
    c.vmovups(ymm14,ptr[rsp+64]);
    c.vmovups(ymm13,ptr[rsp+32]);
    c.vmovups(ymm12,ptr[rsp]);
    c.lea(rsp,ptr[rsp+240]);
}

struct Pair { bool rsqrt; int dst,src; unsigned following_size; bool rip_relative; };
inline Pair Decode(const uint8_t* p) {
    if(p[0]!=0xc5 || p[1]!=0xf8 || (p[2]!=0x52 && p[2]!=0x53) || (p[3]&0xc0)!=0xc0)
        throw std::runtime_error("unexpected native estimate encoding");
    const auto* n=p+4;
    const size_t opcode=n[0]==0xc5?2:n[0]==0xc4?3:0;
    if(!opcode || (n[opcode]!=0x28 && n[opcode]!=0x58 && n[opcode]!=0x59))
        throw std::runtime_error("unexpected instruction after native estimate");
    const uint8_t modrm=n[opcode+1];
    const bool rip=(modrm&0xc7)==5;
    if(!rip && (modrm&0xc0)!=0xc0)throw std::runtime_error("unsupported estimate continuation");
    return {p[2]==0x52,(p[3]>>3)&7,p[3]&7,unsigned(opcode+2+(rip?4:0)),rip};
}
inline int32_t Rel32(uintptr_t to,uintptr_t from){
    const auto delta=int64_t(to)-int64_t(from);
    if(delta<std::numeric_limits<int32_t>::min() || delta>std::numeric_limits<int32_t>::max())
        throw std::runtime_error("native estimate branch out of range");
    return int32_t(delta);
}
inline void EmitFollow(Xbyak::CodeGenerator& c,const uint8_t* next,const Pair& pair) {
    if(pair.rip_relative){
        const auto offset=pair.following_size-4;
        int32_t disp;
        std::memcpy(&disp,next+offset,4);
        c.db(next,offset);
        c.dd(Rel32(reinterpret_cast<uintptr_t>(next+pair.following_size)+disp,
                   reinterpret_cast<uintptr_t>(c.getCurr())+4));
    }else{
        c.db(next,pair.following_size);
    }
}
}
