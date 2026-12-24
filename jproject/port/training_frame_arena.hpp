// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>

namespace JStarsTraining {
struct NativeFrameArena {
    uintptr_t begin=0,end=0,cursor=0;
    uint32_t generation=0,index=0;
    size_t available()const{return end-cursor;}
};
// Snapshot must be taken inside the owning native UI pass, not a polling
// thread. 4386d0 creates the three-buffer arena with 3e87b0; 3e8b50 rotates it.
// All arithmetic is full pointer width, avoiding the original diagnostic's
// truncated 32-bit subtraction. This never allocates a second guest arena.
inline std::optional<NativeFrameArena> DecodeNativeFrameArena(
        std::span<const std::byte> object,uintptr_t expected_vtable) {
    if(object.size()!=0x60 || !expected_vtable)return {};
    auto read=[&]<class T>(size_t offset){T n;std::memcpy(&n,object.data()+offset,sizeof(n));return n;};
    if(read.template operator()<uintptr_t>(0)!=expected_vtable)return {};
    auto index=read.template operator()<int32_t>(0x40);
    auto capacity=read.template operator()<int32_t>(0x44);
    if(index<0 || index>=5 || capacity<=0)return {};
    auto begin=read.template operator()<uintptr_t>(8+8*index);
    auto cursor=read.template operator()<uintptr_t>(0x30);
    if(!begin || begin>UINTPTR_MAX-static_cast<uint32_t>(capacity))return {};
    auto end=begin+static_cast<uint32_t>(capacity);
    if(cursor<begin || cursor>end || (begin&15) || (cursor&15))return {};
    return NativeFrameArena{begin,end,cursor,read.template operator()<uint32_t>(0x50),static_cast<uint32_t>(index)};
}
inline bool SameNativeFrame(const NativeFrameArena& admitted,const NativeFrameArena& now) {
    return admitted.begin==now.begin && admitted.end==now.end &&
           admitted.cursor==now.cursor && admitted.index==now.index &&
           admitted.generation==now.generation;
}
}
