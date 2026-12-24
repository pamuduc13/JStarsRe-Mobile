// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "title_gate.hpp"
#include "online_compatibility.hpp"
namespace JStarsOnlineCompat {
inline Digest ExecutableDigest(){
    std::array<wchar_t,32768> path{};
    const DWORD length=GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size()));
    JStars::check(length>0 && length<path.size(),"Cannot identify online runtime build");
    std::ifstream file(std::filesystem::path(path.data()),std::ios::binary|std::ios::ate);
    JStars::check(bool(file),"Cannot read online runtime build");
    const auto size=file.tellg();
    JStars::check(size>0 && size<=512*1024*1024,"Unexpected online runtime build size");
    std::vector<unsigned char> bytes(static_cast<size_t>(size));file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()),bytes.size());
    JStars::check(bool(file),"Cannot hash online runtime build");Digest digest{};
    JStars::check(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,bytes.data(),
        static_cast<ULONG>(bytes.size()),digest.data(),32)>=0,"Online runtime build SHA256 failed");
    return digest;
}
}
