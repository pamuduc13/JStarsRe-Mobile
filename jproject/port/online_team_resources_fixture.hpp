// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
// File transport and arena/heap service boundaries for the unmodified native
// bank constructors, configurations, request tables, getters and unload paths.
#include "online_team_resources.hpp"
#include <map>
#include <set>
#include <stdexcept>
namespace JStarsOnlineTeamResourcesFixture {
namespace R=JStarsOnlineTeamResources;
inline std::set<void*> heap;
struct Allocation {uintptr_t arena{};int bytes{},kind{};};
inline std::map<uintptr_t,Allocation> buffers;
inline std::vector<uintptr_t> pending;
inline std::vector<std::string> paths;
inline int fail_after=-1;
inline unsigned reservations{},releases{},cancelled{};
inline uintptr_t image_base{};
inline std::array<unsigned char,0x110> global_manager{};
inline std::array<unsigned char,0x38> global_characters{};
inline std::array<unsigned char,0x1b8> global_interface{};
inline std::array<unsigned char,0x600> locale{};
inline std::array<uintptr_t,42*3> arenas{};
inline std::array<std::array<unsigned char,0x20>,4> arena_records{};
inline std::array<uintptr_t,14> file_vtable{};
inline std::vector<unsigned char> char_main,char_video,ui_main,ui_video;
inline std::array<std::array<unsigned char,0xa0>,4> borrowed_files{};
inline std::array<std::array<unsigned char,0x28>,4> borrowed_requests{};
inline std::array<uintptr_t,8> borrowed_slots{};
template<class T>inline void Put(void* p,size_t at,T value){std::memcpy(static_cast<unsigned char*>(p)+at,&value,sizeof(value));}
inline void* __attribute__((sysv_abi)) HeapAllocate(size_t bytes){auto* p=std::calloc(1,bytes?bytes:1);if(!p)throw std::bad_alloc();heap.insert(p);return p;}
inline void __attribute__((sysv_abi)) HeapRelease(void* p){if(!p)return;if(!heap.erase(p))throw std::runtime_error("fixture release outside owned heap");std::free(p);}
inline void* __attribute__((sysv_abi)) Fill(void* p,int value,size_t bytes){return std::memset(p,value,bytes);}
inline uintptr_t __attribute__((sysv_abi)) ArenaManager(){return reinterpret_cast<uintptr_t>(arenas.data());}
inline uintptr_t __attribute__((sysv_abi)) Reserve(uintptr_t arena,int bytes,int alignment,int flags){
    if(flags || alignment<=0 || (alignment&(alignment-1)))throw std::runtime_error("native arena reserve arguments");
    if(fail_after>=0 && int(reservations)>=fail_after)return 0;
    ++reservations;const auto handle=reinterpret_cast<uintptr_t>(HeapAllocate(0x28));
    const auto start=R::Read<uintptr_t>(arena+0x10);
    R::Write<uintptr_t>(handle+8,start);
    R::Write<uintptr_t>(handle+0x10,start+bytes);
    const int kind=arena==reinterpret_cast<uintptr_t>(arena_records[1].data()) || arena==reinterpret_cast<uintptr_t>(arena_records[3].data());
    buffers.emplace(handle,Allocation{arena,bytes,kind});return handle;
}
inline void __attribute__((sysv_abi)) Release(uintptr_t arena,uintptr_t* handle){
    if(!*handle)return;const auto found=buffers.find(*handle);
    if(found==buffers.end() || found->second.arena!=arena)throw std::runtime_error("unload tried releasing another arena's handle");
    buffers.erase(found);HeapRelease(reinterpret_cast<void*>(*handle));*handle=0;++releases;
}
inline int __attribute__((sysv_abi)) Kind(uintptr_t handle){auto i=buffers.find(handle);if(i==buffers.end())throw std::runtime_error("unknown native buffer");return i->second.kind?3:0;}
inline void __attribute__((sysv_abi)) FileConstruct(uintptr_t file){Put(reinterpret_cast<void*>(file),0,reinterpret_cast<uintptr_t>(file_vtable.data()));}
inline void __attribute__((sysv_abi)) FileClear(uintptr_t file){Put(reinterpret_cast<void*>(file),0x40,0);}
inline void __attribute__((sysv_abi)) Cancel(uintptr_t request){Put(reinterpret_cast<void*>(request),0x20,0);FileClear(R::Read<uintptr_t>(request+0x10));std::erase(pending,request);++cancelled;}
inline void __attribute__((sysv_abi)) Load(uintptr_t request,const char* path){
    paths.emplace_back(path);const bool character=paths.back().find("character_img/")!=std::string::npos;
    if(!character && paths.back().find("character_select/")==std::string::npos)throw std::runtime_error("native loader requested non-CSS assets");
    const bool video=paths.back().find("_v.pak")!=std::string::npos;
    const auto& blob=character?(video?char_video:char_main):(video?ui_video:ui_main);
    const auto file=R::Read<uintptr_t>(request+0x10);
    Put(reinterpret_cast<void*>(file),0x58,reinterpret_cast<uintptr_t>(blob.data()));Put(reinterpret_cast<void*>(file),0x78,reinterpret_cast<uintptr_t>(blob.data()));
    Put(reinterpret_cast<void*>(file),0x40,4);Put(reinterpret_cast<void*>(request),0x20,1);pending.push_back(request);
}
inline uintptr_t __attribute__((sysv_abi)) Locale(){return reinterpret_cast<uintptr_t>(locale.data());}
inline const char* __attribute__((sysv_abi)) Language(uintptr_t){return "US";}
inline int __attribute__((sysv_abi)) Format(char* out,size_t bytes,const char* pattern,const char* language){return std::snprintf(out,bytes,pattern,language);}
inline void Jump(size_t at,uintptr_t target){const unsigned char code[]{0xff,0x25,0,0,0,0};std::memcpy(reinterpret_cast<void*>(image_base+at),code,6);std::memcpy(reinterpret_cast<void*>(image_base+at+6),&target,8);}
inline std::vector<unsigned char> Pak(const char* name,const std::vector<unsigned char>& payload){
    std::vector<unsigned char> result(64+payload.size());Put(result.data(),0,0x5354504bu);Put(result.data(),4,1u);Put(result.data(),8,1u);Put(result.data(),12,64u);Put(result.data(),16,64u);Put(result.data(),20,uint32_t(payload.size()));std::memcpy(result.data()+32,name,std::min<size_t>(std::strlen(name),31));std::copy(payload.begin(),payload.end(),result.begin()+64);return result;
}
inline void Complete(){for(auto request:pending)Put(reinterpret_cast<void*>(request),0x20,0);pending.clear();}
inline void BorrowGlobalCharacters(){
    global_characters={};borrowed_slots={};
    for(int i=0;i<4;++i){const auto& blob=i?char_video:char_main;borrowed_files[i]={};borrowed_requests[i]={};Put(borrowed_files[i].data(),0x40,i<2?4:0);Put(borrowed_files[i].data(),0x58,reinterpret_cast<uintptr_t>(blob.data()));Put(borrowed_files[i].data(),0x78,reinterpret_cast<uintptr_t>(blob.data()));Put(borrowed_requests[i].data(),0x10,reinterpret_cast<uintptr_t>(borrowed_files[i].data()));borrowed_slots[i*2]=reinterpret_cast<uintptr_t>(borrowed_requests[i].data());}
    Put(global_characters.data(),8,reinterpret_cast<uintptr_t>(borrowed_slots.data()));Put(global_characters.data(),0x10,9);Put(global_characters.data(),0x28,1);Put(global_characters.data(),0x34,1);
}
inline void Install(uintptr_t mapped_image,bool install_heap=true){
    image_base=mapped_image;
    if(install_heap)Jump(0x3e8fb0,JStarsGuest::Address(&HeapAllocate));
    Jump(0x3e9010,JStarsGuest::Address(&HeapAllocate));Jump(0x3e91d0,JStarsGuest::Address(&HeapRelease));Jump(0x3e9220,JStarsGuest::Address(&HeapRelease));Jump(0x538b70,JStarsGuest::Address(&Fill));
    Jump(0x343d90,JStarsGuest::Address(&FileConstruct));Jump(0x3441a0,JStarsGuest::Address(&FileClear));Jump(0x287730,JStarsGuest::Address(&Load));Jump(0x287800,JStarsGuest::Address(&Cancel));
    Jump(0x2a86c0,JStarsGuest::Address(&ArenaManager));Jump(0x2a8180,JStarsGuest::Address(&Reserve));Jump(0x2a81e0,JStarsGuest::Address(&Release));Jump(0x2a7480,JStarsGuest::Address(&Kind));
    Jump(0x2af5a0,JStarsGuest::Address(&Locale));Jump(0x2af650,JStarsGuest::Address(&Language));Jump(0x538ca0,JStarsGuest::Address(&Format));
    file_vtable[0x68/8]=JStarsGuest::Address(&HeapRelease);
    for(auto [vtable,slot,target]:std::initializer_list<std::tuple<size_t,size_t,size_t>>{
        {0x7d2290,0x10,0x29c0a0},{0x7d2290,0x18,0x29c130},{0x7d2290,0x20,0x294530},{0x7d2290,0x28,0x2946a0},
        {0x7d2430,0x10,0x2a07d0},{0x7d2430,0x18,0x2a2770},{0x7d2430,0x20,0x294530},{0x7d2430,0x28,0x2946a0}})R::Write<uintptr_t>(image_base+vtable+slot,image_base+target);
    for(unsigned group=0;group<2;++group)for(unsigned kind=0;kind<2;++kind){auto& record=arena_records[group*2+kind];Put(record.data(),0x10,uintptr_t(1));Put(record.data(),0x18,uintptr_t(0x1600001));arenas[(0x28+group)*3+kind]=reinterpret_cast<uintptr_t>(record.data());}
    std::vector<unsigned char> serial(32);Put(serial.data(),0,0x48464324u);Put(serial.data(),16,0x30544324u);
    char_main=Pak("256_chara_ico.srd",serial);char_video=Pak("256_chara_ico.srdv",std::vector<unsigned char>(32));ui_main=Pak("title.pak",Pak("title.srd",serial));ui_video=Pak("title.pak",std::vector<unsigned char>(32));
    Put(global_manager.data(),0x90,reinterpret_cast<uintptr_t>(global_characters.data()));Put(global_manager.data(),0x98,reinterpret_cast<uintptr_t>(global_interface.data()));R::Write<uintptr_t>(image_base+0x7f2b98,reinterpret_cast<uintptr_t>(global_manager.data()));
}
}
