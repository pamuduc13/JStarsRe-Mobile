// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "online_build_identity.hpp"
#include <nlohmann/json.hpp>
#include <cstdio>
#include <limits>

namespace JStarsOnlineCompat {
namespace DataIdentity {
using Json=nlohmann::json;
inline std::string Utf8(const std::filesystem::path& path){
    const auto value=path.generic_u8string();return {reinterpret_cast<const char*>(value.data()),value.size()};
}
struct File {std::filesystem::path absolute;std::string relative;uint64_t size;int64_t modified;};
inline std::vector<File> Files(const std::filesystem::path& game){
    const auto root=std::filesystem::canonical(game/"data");std::vector<File> files;
    for(const auto& entry:std::filesystem::recursive_directory_iterator(root)){
        auto preferred=entry.path();preferred.make_preferred();auto native=preferred.native();
        if(native.rfind(L"\\\\?\\",0)!=0)native=native.rfind(L"\\\\",0)==0?L"\\\\?\\UNC\\"+native.substr(2):L"\\\\?\\"+native;
        const auto attributes=GetFileAttributesW(native.c_str());
        JStars::check(attributes!=INVALID_FILE_ATTRIBUTES && !(attributes&FILE_ATTRIBUTE_REPARSE_POINT),
                      "Online game data must contain readable ordinary files and directories");
        if(entry.is_directory())continue;
        JStars::check(entry.is_regular_file(),"Unsupported online game-data entry");
        auto relative=Utf8(entry.path().lexically_relative(root));
        // The Windows game filesystem is insensitive to ASCII filename case.
        for(char& c:relative)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
        files.push_back({entry.path(),std::move(relative),entry.file_size(),
            static_cast<int64_t>(entry.last_write_time().time_since_epoch().count())});
    }
    std::sort(files.begin(),files.end(),[](const auto& a,const auto& b){return a.relative<b.relative;});
    JStars::check(!files.empty(),"Online game data is empty");
    for(size_t i=1;i<files.size();++i)JStars::check(files[i-1].relative!=files[i].relative,"Ambiguous online game-data names");
    return files;
}
inline Json Metadata(const std::vector<File>& files){
    auto result=Json::array();for(const auto& file:files)
        result.push_back({{"path",file.relative},{"bytes",file.size},{"modified",file.modified}});
    return result;
}
struct Hasher {
    BCRYPT_HASH_HANDLE handle{};
    Hasher(){JStars::check(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE,&handle,nullptr,0,nullptr,0,0)>=0,"Cannot initialize online identity hash");}
    ~Hasher(){if(handle)BCryptDestroyHash(handle);}
    Hasher(const Hasher&)=delete;Hasher& operator=(const Hasher&)=delete;
    void Add(const void* data,size_t size){
        JStars::check(size<=ULONG_MAX,"Online identity hash chunk too large");
        JStars::check(BCryptHashData(handle,const_cast<PUCHAR>(static_cast<const unsigned char*>(data)),static_cast<ULONG>(size),0)>=0,"Online identity hash failed");
    }
    void Number(uint64_t n){std::array<unsigned char,8> bytes{};for(unsigned i=0;i<8;++i)bytes[i]=static_cast<unsigned char>(n>>(i*8));Add(bytes.data(),bytes.size());}
    Digest Finish(){Digest result{};JStars::check(BCryptFinishHash(handle,result.data(),static_cast<ULONG>(result.size()),0)>=0,"Cannot finish online identity hash");return result;}
};
inline std::string Hex(const Digest& digest){
    constexpr char digits[]="0123456789abcdef";std::string result;result.reserve(64);
    for(auto c:digest){result+=digits[c>>4];result+=digits[c&15];}return result;
}
inline Digest Parse(const std::string& hex){
    JStars::check(hex.size()==64,"Invalid online data digest");Digest result{};
    auto digit=[](char c)->unsigned{if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;throw std::runtime_error("Invalid online data digest");};
    for(unsigned i=0;i<32;++i)result[i]=static_cast<unsigned char>((digit(hex[i*2])<<4)|digit(hex[i*2+1]));return result;
}
inline void Save(const std::filesystem::path& path,const Json& data){
    // This cache is expendable. A write failure must not alter the computed ID
    // or prevent online play, and interrupted writes cause a fresh hash later.
    std::filesystem::path temp;
    try{
        std::filesystem::create_directories(path.parent_path());
        temp=path;temp+=L".tmp."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64());
        {std::ofstream out(temp,std::ios::binary|std::ios::trunc);out<<data.dump();out.flush();if(!out)throw std::runtime_error("cache write failed");}
        if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("cache replace failed");
    }catch(...){if(!temp.empty())DeleteFileW(temp.c_str());}
}
}
inline Digest GameDataDigest(const std::filesystem::path& game,const std::filesystem::path& cache,bool* cache_hit=nullptr){
    using namespace DataIdentity;
    if(cache_hit)*cache_hit=false;
    const auto files=Files(game);const auto metadata=Metadata(files);
    const auto location=Utf8(std::filesystem::canonical(game));
    try{
        if(std::filesystem::is_regular_file(cache) && std::filesystem::file_size(cache)<=2*1024*1024){
            std::ifstream input(cache);const auto saved=Json::parse(input);
            if(saved.at("version")==1 && saved.at("game")==location && saved.at("files")==metadata){
                const auto digest=Parse(saved.at("sha256").get<std::string>());
                if(cache_hit)*cache_hit=true;return digest;
            }
        }
    }catch(...){/* Missing/corrupt/stale metadata never substitutes for content. */}
    Hasher hash;constexpr char domain[]="JRE-GAME-DATA-1";hash.Add(domain,sizeof(domain));hash.Number(files.size());
    std::vector<unsigned char> buffer(1024*1024);
    for(const auto& file:files){
        hash.Number(file.relative.size());hash.Add(file.relative.data(),file.relative.size());hash.Number(file.size);
        std::ifstream input(file.absolute,std::ios::binary);JStars::check(bool(input),"Cannot read online game data");
        uint64_t total=0;
        while(input){input.read(reinterpret_cast<char*>(buffer.data()),buffer.size());const auto size=input.gcount();
            if(size>0){hash.Add(buffer.data(),static_cast<size_t>(size));total+=static_cast<uint64_t>(size);}}
        JStars::check(input.eof() && total==file.size,"Game data changed or could not be read while preparing online identity");
    }
    const auto digest=hash.Finish();
    JStars::check(Metadata(Files(game))==metadata,"Game data changed while preparing online identity; retry after updates finish");
    Save(cache,{{"version",1},{"game",location},{"files",metadata},{"sha256",Hex(digest)}});
    return digest;
}
inline Digest CombineDataIdentity(const Digest& runtime,const std::filesystem::path& game,const std::filesystem::path& cache){
    bool hit=false;const auto data=GameDataDigest(game,cache,&hit);DataIdentity::Hasher hash;
    constexpr char domain[]="JRE-RUNTIME-AND-DATA-1";hash.Add(domain,sizeof(domain));
    hash.Add(runtime.data(),runtime.size());hash.Add(data.data(),data.size());
    std::fprintf(stderr,"JSTARS_ONLINE_DATA cache=%s identity=%s\n",hit?"hit":"rebuilt",DataIdentity::Hex(data).c_str());
    return hash.Finish();
}
}
