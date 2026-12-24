// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "mods.hpp"
#include <array>
#include <bcrypt.h>
#include <cstdio>
#include <optional>

namespace JStarsGalleryReplayNative {
using Byte=uint8_t;
using Digest=std::array<Byte,32>;
using Bytes=std::vector<Byte>;
using View=std::span<const Byte>;
namespace fs=std::filesystem;

inline constexpr size_t NativeFileBytes=400000;
inline constexpr size_t NativeTapeOffset=0x80;
inline constexpr size_t NativeTapeBytes=0x47d78;
inline constexpr size_t MarkerOffset=NativeTapeOffset+NativeTapeBytes;
inline constexpr size_t PayloadLimit=8*1024*1024;
inline constexpr std::array<Byte,8> Magic{'J','R','E','P',1,0,0,0};
inline constexpr size_t MarkerBytes=Magic.size()+Digest{}.size();
static_assert(MarkerOffset+MarkerBytes<=NativeFileBytes);

inline fs::path storage_root;
inline std::optional<Bytes> (*capture)(View stock){};
inline bool (*load)(View payload){};
inline void (*reset)(){};

inline bool Sha256(View bytes,Digest& out) noexcept {
    return BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,const_cast<Byte*>(bytes.data()),
                      static_cast<ULONG>(bytes.size()),out.data(),static_cast<ULONG>(out.size()))>=0;
}

inline bool Key(View stock,View payload,Digest& out) noexcept {
    if(stock.size()!=NativeTapeBytes || payload.empty() || payload.size()>PayloadLimit)return false;
    Digest stock_hash{},payload_hash{};
    if(!Sha256(stock,stock_hash)||!Sha256(payload,payload_hash))return false;
    std::array<Byte,2*Digest{}.size()> pair{};
    std::copy(stock_hash.begin(),stock_hash.end(),pair.begin());
    std::copy(payload_hash.begin(),payload_hash.end(),pair.begin()+stock_hash.size());
    return Sha256(pair,out);
}

inline fs::path PayloadPath(const Digest& key) {
    std::wstring name;
    name.reserve(64+8);
    constexpr wchar_t digits[]=L"0123456789abcdef";
    for(Byte digit:key){
        name.push_back(digits[digit>>4]);
        name.push_back(digits[digit&15]);
    }
    name+=L".jreplay";
    return storage_root/name;
}

inline bool Store(const fs::path& path,View bytes) {
    if(storage_root.empty())return false;
    fs::create_directories(storage_root);
    // The runtime holds the isolated profile lock. Publish atomically so a
    // stopped recording cannot truncate an extension used by an earlier save.
    auto temporary=path;
    temporary+=L".tmp."+std::to_wstring(GetCurrentProcessId())+L"."+
        std::to_wstring(GetCurrentThreadId())+L"."+std::to_wstring(GetTickCount64());
    struct RemoveTemporary {
        const fs::path& path;
        ~RemoveTemporary(){DeleteFileW(path.c_str());}
    } cleanup{temporary};
    std::ofstream file(temporary,std::ios::binary|std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    file.close();
    return bool(file) && MoveFileExW(temporary.c_str(),path.c_str(),
        MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
}

inline Bytes Read(const fs::path& path) {
    if(storage_root.empty())return {};
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    const auto size=file.tellg();
    if(size<=0 || size>static_cast<std::streamoff>(PayloadLimit))return {};
    Bytes bytes(static_cast<size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    if(!file || file.peek()!=std::char_traits<char>::eof())return {};
    return bytes;
}

inline bool OwnMarker(View marker) noexcept {
    return std::equal(Magic.begin(),Magic.begin()+4,marker.begin());
}

inline void SaveExtension(std::span<Byte> file) noexcept {
    if(file.size()!=NativeFileBytes)return;
    const auto stock=file.subspan(NativeTapeOffset,NativeTapeBytes);
    const auto marker=file.subspan(MarkerOffset,MarkerBytes);
    // The native body copy ends at MarkerOffset. The native header checksum
    // covers [0x08,0x78). Preserve a foreign trailer occupying these bytes.
    if(!OwnMarker(marker) && std::ranges::any_of(marker,[](Byte b){return b!=0;}))return;
    std::ranges::fill(marker,0);
    if(!capture)return;
    try{
        const auto payload=capture(stock);
        if(!payload)return;
        std::copy(Magic.begin(),Magic.end(),marker.begin());
        Digest key{};
        if(Key(stock,*payload,key) && Store(PayloadPath(key),*payload)){
            std::copy(key.begin(),key.end(),marker.begin()+Magic.size());
            std::fprintf(stdout,"JSTARS_GALLERY_REPLAY saved payload_bytes=%zu\n",payload->size());
            return;
        }
    }catch(...){
        std::copy(Magic.begin(),Magic.end(),marker.begin());
    }
    // Recognize a failed modern recording so Gallery can reject it safely.
    std::fputs("JSTARS_GALLERY_REPLAY extension-save-failed\n",stderr);
}

inline bool Admit(View file) noexcept {
    try{
        if(reset)reset();
        if(file.size()!=NativeFileBytes)return false;
        const auto marker=file.subspan(MarkerOffset,MarkerBytes);
        if(!OwnMarker(marker)){
            std::fputs("JSTARS_GALLERY_REPLAY legacy-load (no recorded Tag or stage variant)\n",stdout);
            return true;
        }
        if(!std::equal(Magic.begin(),Magic.end(),marker.begin()) || !load)return false;
        Digest key{};
        std::copy(marker.begin()+Magic.size(),marker.end(),key.begin());
        if(key==Digest{})return false;
        const auto payload=Read(PayloadPath(key));
        Digest computed{};
        if(!Key(file.subspan(NativeTapeOffset,NativeTapeBytes),payload,computed) || computed!=key)return false;
        return load(payload);
    }catch(...){return false;}
}

namespace Detail {
inline uintptr_t image{};
inline void* stock_save{};
inline void* stock_sample{};
inline void* stock_tape_read{};
struct Sample;
inline thread_local Sample* active_sample{};
struct Sample {
    Sample* previous;
    bool playing;
    std::optional<uint64_t> tick;

    explicit Sample(bool replay) noexcept:previous(active_sample),playing(replay){active_sample=this;}
    ~Sample(){active_sample=previous;}
    Sample(const Sample&)=delete;
    Sample& operator=(const Sample&)=delete;
};

inline void __attribute__((sysv_abi)) SampleAccepted(int slot,uint64_t tick,const void* command) noexcept {
    // Native 84e20 reaches this call only after its own input gates and
    // before publishing the converted axes and buttons. A CPU can take
    // that route even if the stock tape discards its slot (-1).
    if(active_sample)active_sample->tick=tick;
    using Native=void(__attribute__((sysv_abi))*)(int,uint64_t,const void*);
    JStarsGuest::Cast<Native>(stock_sample)(slot,tick,command);
}

inline void __attribute__((sysv_abi)) ReadTape(void* command,int slot,uint64_t tick) noexcept {
    using Native=void(__attribute__((sysv_abi))*)(void*,int,uint64_t);
    // Keep the stock sampler's gates and neutral-axis conversion. During
    // modern playback its real commands are published by the extension.
    // The out-of-range tick returns neutral before indexing any tape slot.
    JStarsGuest::Cast<Native>(stock_tape_read)(command,slot,
        active_sample && active_sample->playing?UINT64_MAX:tick);
}
inline std::vector<void*> code_pages;
inline std::array<Byte,14> Jump(uintptr_t target) noexcept {
    std::array<Byte,14> result{0xff,0x25,0,0,0,0};
    std::memcpy(result.data()+6,&target,sizeof(target));
    return result;
}
inline void Append(Bytes& code,const auto& addition){
    code.insert(code.end(),addition.begin(),addition.end());
}
inline uintptr_t Executable(View bytes){
    auto* address=VirtualAlloc(nullptr,bytes.size(),MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
    JStarsMods::Require(address!=nullptr,"Gallery replay adapter allocation");
    try{
        std::memcpy(address,bytes.data(),bytes.size());
        DWORD protection;
        JStarsMods::Require(VirtualProtect(address,bytes.size(),PAGE_EXECUTE_READ,&protection)!=0 &&
            FlushInstructionCache(GetCurrentProcess(),address,bytes.size())!=0,"Gallery replay adapter protection");
        code_pages.push_back(address);
        return reinterpret_cast<uintptr_t>(address);
    }catch(...){VirtualFree(address,0,MEM_RELEASE);throw;}
}
struct ReleaseCode {
    ~ReleaseCode(){for(auto* address:code_pages)VirtualFree(address,0,MEM_RELEASE);}
};
inline ReleaseCode release_code;

inline void* __attribute__((sysv_abi)) Save(void* container,const void* tape) noexcept {
    using Native=void*(__attribute__((sysv_abi))*)(void*,const void*);
    auto* result=JStarsGuest::Cast<Native>(stock_save)(container,tape);
    Byte* file{};
    std::memcpy(&file,static_cast<const Byte*>(container)+8,sizeof(file));
    if(file)SaveExtension({file,NativeFileBytes});
    return result;
}

inline bool __attribute__((sysv_abi)) Load(const Byte* file) noexcept {
    if(!file || !Admit({file,NativeFileBytes})){
        std::fputs("JSTARS_GALLERY_REPLAY extension-load-rejected\n",stderr);
        return false;
    }
    using Config=void*(__attribute__((sysv_abi))*)();
    using Import=void(__attribute__((sysv_abi))*)(void*,const void*);
    auto* config=JStarsGuest::Cast<Config>(image+0x17220)();
    JStarsGuest::Cast<Import>(image+0x17630)(config,file+NativeTapeOffset);
    return true;
}

inline void Verify(uintptr_t base,size_t size,size_t rva,View bytes) {
    JStarsMods::Require(rva<=size && bytes.size()<=size-rva &&
        std::memcmp(reinterpret_cast<const void*>(base+rva),bytes.data(),bytes.size())==0,
        "Gallery replay native code identity");
}
inline void Patch(size_t rva,Bytes expected,uintptr_t target){
    Bytes replacement(expected.size(),0x90);
    const auto jump=Jump(target);
    std::copy(jump.begin(),jump.end(),replacement.begin());
    JStarsMods::plan.patches.push_back({"gallery-replay:storage",rva,std::move(expected),std::move(replacement)});
}
}

inline void Prepare(uintptr_t base,size_t size){
    using namespace Detail;
    constexpr size_t SaveAt=0x2744b0,LoadAt=0x13834e,Resume=0x138364,Reject=0x1383a0;
    auto expected_save=JStarsMods::Hex("554889e5b88000000048034708ba787d04004889c7");
    auto expected_load=JStarsMods::Hex("e8cdeeedffbe80000000490376084889c7e8ccf2edff");
    Verify(base,size,SaveAt,expected_save);
    Verify(base,size,LoadAt,expected_load);
    Verify(base,size,Resume,JStarsMods::Hex("e80726faff"));
    Verify(base,size,Reject,JStarsMods::Hex("488d0565346b00"));
    JStarsMods::Require(!image,"Gallery replay storage prepared twice");
    image=base;

    auto save_adapter=expected_save;
    Append(save_adapter,Jump(base+SaveAt+expected_save.size()));
    stock_save=reinterpret_cast<void*>(Executable(save_adapter));
    Patch(SaveAt,std::move(expected_save),JStarsGuest::Address(&Save));
    const auto prepare_sample=[&](size_t rva,const char* prefix,void*& original,uintptr_t callback){
        auto expected=JStarsMods::Hex(prefix);
        Verify(base,size,rva,expected);
        auto trampoline=expected;
        Append(trampoline,Jump(base+rva+expected.size()));
        original=reinterpret_cast<void*>(Executable(trampoline));
        Patch(rva,std::move(expected),callback);
    };
    prepare_sample(0x85640,"554889e54157415653504989d64989f789fb",stock_sample,
                   JStarsGuest::Address(&SampleAccepted));
    prepare_sample(0x85590,"554889e54157415653504989d64189f7",stock_tape_read,
                   JStarsGuest::Address(&ReadTape));

    // R14 names the loaded Gallery container. Replace the stock calls and
    // carry the new loader result to the existing incompatible-save dialog.
    // The original call site has the required SysV stack alignment.
    Bytes load_adapter{0x49,0x8b,0x7e,0x08,0xff,0x15,0x02,0,0,0,0xeb,0x08};
    const auto callback=JStarsGuest::Address(&Load);
    const auto* address=reinterpret_cast<const Byte*>(&callback);
    Append(load_adapter,View{address,sizeof(callback)});
    Append(load_adapter,std::array<Byte,4>{0x84,0xc0,0x74,0x0e});
    Append(load_adapter,Jump(base+Resume));
    Append(load_adapter,Jump(base+Reject));
    Patch(LoadAt,std::move(expected_load),Executable(load_adapter));
}
}

