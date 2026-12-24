// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
namespace JStars {
inline void check(bool value,const char* error){if(!value)throw std::runtime_error(error);}
inline std::map<std::string,std::string> read_sfo(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);check(bool(file),"sce_sys/param.sfo is missing");
    auto length=file.tellg();check(length>=20 && length<=1024*1024,"invalid param.sfo length");
    file.seekg(0);std::vector<unsigned char> b(static_cast<std::size_t>(length));
    file.read(reinterpret_cast<char*>(b.data()),b.size());check(bool(file),"cannot read param.sfo");
    auto number=[&](std::size_t off,unsigned size){check(off<=b.size() && size<=b.size()-off,"SFO field outside file");
        std::uint32_t n=0;for(unsigned i=0;i<size;++i)n|=std::uint32_t(b[off+i])<<(i*8);return n;};
    check(number(0,4)==0x46535000,"invalid SFO magic");
    auto keys=number(8,4),data=number(12,4),count=number(16,4);
    check(count<=10000 && 20+std::size_t(count)*16<=b.size(),"invalid SFO table");
    std::map<std::string,std::string> values;
    for(std::uint32_t i=0;i<count;++i){std::size_t p=20+16*i;
        std::uint64_t key=std::uint64_t(keys)+number(p,2),start=std::uint64_t(data)+number(p+12,4);auto size=number(p+4,4);
        check(key<b.size() && start<=b.size() && size<=b.size()-start,"invalid SFO offsets");
        auto end=key;while(end<b.size() && b[end])++end;check(end<b.size(),"unterminated SFO key");
        if(number(p+2,2)==0x204 || number(p+2,2)==4){auto last=start+size;while(last>start && !b[last-1])--last;
            std::string k(reinterpret_cast<char*>(b.data()+key),end-key);
            check(values.emplace(k,std::string(reinterpret_cast<char*>(b.data()+start),last-start)).second,"duplicate SFO key");}
    }return values;
}
inline std::filesystem::path validated_eboot(std::filesystem::path input) {
    if(std::filesystem::is_directory(input))input/="eboot.bin";
    input=std::filesystem::absolute(input);
    check(std::filesystem::is_regular_file(input) && input.filename()=="eboot.bin","select the game folder containing eboot.bin");
    auto fields=read_sfo(input.parent_path()/"sce_sys"/"param.sfo");
    auto id=fields.find("TITLE_ID");check(id!=fields.end() && id->second=="CUSA01593","requires CUSA01593");
    auto version=fields.find("APP_VER");check(version!=fields.end() && version->second=="01.02","requires application version 01.02");
    std::ifstream executable(input,std::ios::binary|std::ios::ate);
    check(bool(executable),"cannot read executable");auto length=executable.tellg();
    check(length>0 && length<=128*1024*1024,"unexpected executable length");
    executable.seekg(0);std::vector<unsigned char> bytes(static_cast<std::size_t>(length));
    executable.read(reinterpret_cast<char*>(bytes.data()),bytes.size());check(bool(executable),"cannot read executable");
    std::array<unsigned char,32> digest{};
    check(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,bytes.data(),static_cast<ULONG>(bytes.size()),digest.data(),32)>=0,"SHA-256 failed");
    constexpr char hex[]="0123456789abcdef";std::string actual;
    for(auto x:digest){actual+=hex[x>>4];actual+=hex[x&15];}
    check(actual=="d43b7b5db10b5808c06691b27ef0ce1b5d27da6b1e07d811db5bea125ceaed54","unrecognized executable SHA-256");
    for (const auto* archive : {"partition_op_game_ps4.cpk", "partition_op_battle_ps4.cpk"}) {
        const auto path = input.parent_path() / "data/PS4" / archive;
        if (!std::filesystem::is_regular_file(path)) {
            throw std::runtime_error(std::string("Missing data/PS4/") + archive +
                ". Select the complete game folder with update 01.02 applied.");
        }
    }
    return input;
}
}
