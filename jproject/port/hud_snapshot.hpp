// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <array>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace JStarsHudMemory {
// HUD callbacks serialize these counters with the existing Training gate.
struct Counters {uint64_t reads{},failures{},bytes{};};
inline Counters counters;
inline bool Copy(uintptr_t address,void* destination,size_t bytes){
    ++counters.reads;
    SIZE_T copied=0;
    const bool ok=address && bytes<=UINTPTR_MAX-address &&
        ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(address),
                          destination,bytes,&copied) && copied==bytes;
    if(ok)counters.bytes+=bytes;else ++counters.failures;
    return ok;
}
// A pass may share page copies between adjacent widgets, but never between
// native callbacks or frames. Windows x64 protects memory at 4096-byte granularity.
template<size_t Capacity=64> class Pages {
    static constexpr size_t PageBytes=4096;
    struct Page {uintptr_t address{};std::array<std::byte,PageBytes> bytes;};
    std::array<Page,Capacity> pages;
    size_t count{};
public:
    void Reset(){count=0;}
    bool Read(uintptr_t address,void* destination,size_t bytes){
        if(!address || bytes>UINTPTR_MAX-address)return false;
        auto* output=static_cast<std::byte*>(destination);
        while(bytes){
            const auto page=address&~uintptr_t(PageBytes-1);
            const auto offset=size_t(address-page);
            const auto size=std::min(bytes,PageBytes-offset);
            size_t index=0;while(index<count && pages[index].address!=page)++index;
            if(index==count){
                // Scattered layouts beyond the bound retain checked exact reads.
                if(count==Capacity)return Copy(address,output,bytes);
                if(!Copy(page,pages[index].bytes.data(),PageBytes))return false;
                pages[index].address=page;++count;
            }
            std::memcpy(output,pages[index].bytes.data()+offset,size);
            address+=size;output+=size;bytes-=size;
        }
        return true;
    }
};
inline Pages<>& BeginPass(){static thread_local Pages<> pages;pages.Reset();return pages;}
template<size_t Size> struct Snapshot {
    std::array<std::byte,Size> bytes{};
    bool Load(uintptr_t address){return Copy(address,bytes.data(),Size);}
    bool Load(Pages<>& pages,uintptr_t address){return pages.Read(address,bytes.data(),Size);}
    template<class T> T Field(size_t offset)const {
        static_assert(std::is_trivially_copyable_v<T>);
        T value{};
        if(offset<=Size && sizeof(T)<=Size-offset)
            std::memcpy(&value,bytes.data()+offset,sizeof(T));
        return value;
    }
};
template<class T> inline T Read(uintptr_t address){
    static_assert(std::is_trivially_copyable_v<T>);
    T value{};
    if(!Copy(address,&value,sizeof(value)))return T{};
    return value;
}
template<class T> inline T Read(Pages<>& pages,uintptr_t address){
    static_assert(std::is_trivially_copyable_v<T>);
    T value{};if(!pages.Read(address,&value,sizeof(value)))return T{};return value;
}
}
