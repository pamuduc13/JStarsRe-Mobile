#include "jstars_guest.hpp"
// SPDX-License-Identifier: GPL-2.0-or-later
// Reconstruct the local HUD from a player's verified game; no game assets ship.
#include "title_gate.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstring>
#include <iostream>
#include <span>
using Bytes=std::vector<unsigned char>;
using Json=nlohmann::json;
static constexpr size_t Limit=32*1024*1024;
static void Need(bool ok,const char* message){JStars::check(ok,message);}
static Bytes Read(const std::filesystem::path& path,size_t limit){
    std::ifstream file(path,std::ios::binary|std::ios::ate);Need(bool(file),"Missing input file");
    auto size=file.tellg();Need(size>=0 && uint64_t(size)<=limit,"Input exceeds limit");
    Bytes bytes(static_cast<size_t>(size));file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()),bytes.size());Need(bool(file),"Cannot read input");return bytes;
}
static std::string Hash(std::span<const unsigned char> bytes){
    std::array<unsigned char,32> digest{};
    Need(bytes.size()<=ULONG_MAX && BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,
        const_cast<unsigned char*>(bytes.data()),ULONG(bytes.size()),digest.data(),32)>=0,"SHA256 failed");
    constexpr char hex[]="0123456789abcdef";std::string result;
    for(auto value:digest){result+=hex[value>>4];result+=hex[value&15];}return result;
}
static uint32_t Big(std::span<const unsigned char> b,size_t at){
    Need(at<=b.size() && b.size()-at>=4,"Truncated compression header");
    return uint32_t(b[at])<<24|uint32_t(b[at+1])<<16|uint32_t(b[at+2])<<8|b[at+3];
}
static bool Tag(std::span<const unsigned char> b,const char* value){return b.size()>=4&&!std::memcmp(b.data(),value,4);}
struct Huffman {
    unsigned char* image{};
    uint64_t cookie=0x13579bdf2468ace0;
    Huffman(const Bytes& executable,const Json& recipe){
        image=static_cast<unsigned char*>(VirtualAlloc(nullptr,0x900000,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
        Need(image!=nullptr,"Cannot allocate local decoder");
        const size_t offset=recipe.at("file_offset"),size=recipe.at("size");
        Need(size==0x240&&offset<=executable.size()&&size<=executable.size()-offset,"Decoder bounds");
        Need(Hash(std::span(executable).subspan(offset,size))==recipe.at("sha256").get<std::string>(),"Decoder source hash mismatch");
        std::memcpy(image+0x3e7250,executable.data()+offset,size);
        auto pointer=JStarsGuest::Address(&cookie);std::memcpy(image+0x7e3dd8,&pointer,8);
        DWORD old{};Need(VirtualProtect(image+0x3e7000,0x1000,PAGE_EXECUTE_READ,&old)!=0,"Cannot protect decoder");
        FlushInstructionCache(GetCurrentProcess(),image+0x3e7000,0x1000);
    }
    ~Huffman(){if(image)VirtualFree(image,0,MEM_RELEASE);}
    Bytes Decode(std::span<const unsigned char> source,size_t size){
        Bytes input(source.begin(),source.end());input.resize(input.size()+64,0);
        Bytes output(size+64,0xa5);
        using Decode=int(__attribute__((sysv_abi))*)(void*,int,const void*);
        Need(JStarsGuest::Cast<Decode>(image+0x3e7250)(output.data()+32,int(size),input.data())==1,"Native Huffman decode failed");
        Need(std::all_of(output.begin(),output.begin()+32,[](auto c){return c==0xa5;})&&
             std::all_of(output.end()-32,output.end(),[](auto c){return c==0xa5;}),"Decoder bounds check failed");
        return Bytes(output.begin()+32,output.end()-32);
    }
};
static Bytes Chunk(std::span<const unsigned char> bytes,Huffman& h,unsigned depth=0){
    Need(depth<=8&&bytes.size()>=16,"Compression nesting/header invalid");
    const auto size=Big(bytes,4),packed=Big(bytes,8);
    Need(size<=Limit&&packed>=16&&packed<=bytes.size(),"Compression packet bounds");bytes=bytes.first(packed);
    Bytes out;
    if(Tag(bytes,"$CR0")){Need(packed-16==size,"Raw size mismatch");out.assign(bytes.begin()+16,bytes.end());}
    else if(Tag(bytes,"$CLH")){const auto inner=Chunk(bytes.subspan(16),h,depth+1);out=Chunk(inner,h,depth+1);}
    else if(Tag(bytes,"$CH0"))out=h.Decode(bytes,size);
    else if(Tag(bytes,"$CL0")){
        size_t pos=16;out.reserve(size);
        while(pos<packed){
            const auto flag=bytes[pos++];const size_t count=flag&1?(flag>>1)&31:flag>>1;
            Need(count>0&&out.size()<=size&&count<=size-out.size(),"CL0 output bounds");
            if(flag&1){
                Need(pos<packed,"Truncated CL0 reference");const size_t distance=((flag>>6)<<8)|bytes[pos++];
                Need(distance>0&&distance<=out.size(),"Invalid CL0 distance");
                for(size_t i=0;i<count;++i)out.push_back(out[out.size()-distance]);
            }else{Need(count<=packed-pos,"Truncated CL0 literal");out.insert(out.end(),bytes.begin()+pos,bytes.begin()+pos+count);pos+=count;}
        }
    }else throw std::runtime_error("Unknown compression packet");
    Need(out.size()==size,"Decoded packet size mismatch");return out;
}
static Bytes Unpack(std::span<const unsigned char> b,Huffman& h){
    if(!Tag(b,"$CMP"))return Bytes(b.begin(),b.end());
    const size_t size=Big(b,16);Need(size<=Limit,"Pack output too large");Bytes out;out.reserve(size);size_t pos=32;
    while(out.size()<size){
        Need(pos<=b.size()&&b.size()-pos>=16,"Truncated CMP packet");const size_t packed=Big(b,pos+8);
        Need(packed>=16&&packed<=b.size()-pos,"CMP bounds");auto part=Chunk(b.subspan(pos,packed),h);
        Need(part.size()<=size-out.size(),"CMP output overflow");out.insert(out.end(),part.begin(),part.end());pos+=packed;
    }
    Need(b.size()-pos<16&&std::all_of(b.begin()+pos,b.end(),[](auto v){return v==0;}),"CMP trailing data");return out;
}
int wmain(int argc,wchar_t** argv){try{
    std::filesystem::path game,out;for(int i=1;i<argc;++i){
        const std::wstring arg=argv[i];Need(i+1<argc,"Expected --game and --out");
        if(arg==L"--game")game=argv[++i];else if(arg==L"--out")out=argv[++i];else throw std::runtime_error("Unknown option");
    }
    Need(!game.empty()&&!out.empty(),"Expected --game and --out");
    const auto eboot=JStars::validated_eboot(game);
    std::wstring self(32768,0);const auto length=GetModuleFileNameW(nullptr,self.data(),DWORD(self.size()));
    Need(length&&length<self.size(),"Cannot locate HUD recipe");self.resize(length);
    const auto raw=Read(std::filesystem::path(self).parent_path()/"hud-recipe.json",1024*1024);
    const auto recipe=Json::parse(raw);Need(recipe.at("version")==1,"Unsupported HUD recipe");
    const std::string expected=recipe.at("sha256");
    if(std::filesystem::is_regular_file(out)&&Hash(Read(out,Limit))==expected){std::cout<<"JSTARS_HUD_READY cached\n";return 0;}
    Huffman h(Read(eboot,128*1024*1024),recipe.at("huffman"));std::vector<Bytes> sources;
    std::ifstream cpk(eboot.parent_path()/"data/PS4/partition_op_battle_ps4.cpk",std::ios::binary|std::ios::ate);
    Need(bool(cpk),"Battle archive is missing");const auto cpk_size=uint64_t(cpk.tellg());
    for(const auto& item:recipe.at("sources")){
        const uint64_t offset=item.at("offset"),size=item.at("size");
        Need(offset<=cpk_size&&size<=Limit&&size<=cpk_size-offset,"Battle member bounds");
        Bytes bytes(size);cpk.seekg(offset);cpk.read(reinterpret_cast<char*>(bytes.data()),size);
        Need(bool(cpk)&&Hash(bytes)==item.at("sha256").get<std::string>(),"Battle archive does not match supported version");
        sources.push_back(Unpack(bytes,h));
        Need(Hash(sources.back())==item.at("decoded_sha256").get<std::string>(),"Decoded asset hash mismatch");
    }
    Bytes result;result.reserve(recipe.at("bytes").get<size_t>());
    for(const auto& op:recipe.at("ops")){
        const std::string kind=op.at(0);
        if(kind=="copy"){
            const size_t index=op.at(1),offset=op.at(2),size=op.at(3);
            Need(index<sources.size()&&offset<=sources[index].size()&&size<=sources[index].size()-offset&&size<=Limit-result.size(),"Copy recipe bounds");
            result.insert(result.end(),sources[index].begin()+offset,sources[index].begin()+offset+size);
        }else if(kind=="zero"){
            const size_t size=op.at(1);Need(size<=Limit-result.size(),"Zero recipe bounds");result.resize(result.size()+size,0);
        }else if(kind=="hex"){
            const auto value=op.at(1).get<std::string>();Need(value.size()%2==0&&value.size()/2<=Limit-result.size(),"Literal recipe bounds");
            const auto digit=[](char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;throw std::runtime_error("Invalid hex literal");};
            for(size_t i=0;i<value.size();i+=2)result.push_back((digit(value[i])<<4)|digit(value[i+1]));
        }else throw std::runtime_error("Unknown recipe operation");
    }
    Need(result.size()==recipe.at("bytes").get<size_t>()&&Hash(result)==expected,"Reconstructed HUD hash mismatch");
    const auto temp=out.wstring()+L".pending";std::ofstream file(temp,std::ios::binary|std::ios::trunc);
    file.write(reinterpret_cast<const char*>(result.data()),result.size());file.close();Need(bool(file),"Cannot write local HUD");
    Need(MoveFileExW(temp.c_str(),out.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0,"Cannot install local HUD");
    std::cout<<"JSTARS_HUD_READY generated bytes="<<result.size()<<" sha256="<<expected<<"\n";return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}}
