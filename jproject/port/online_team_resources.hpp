// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_runtime.hpp"

namespace JStarsOnlineTeamResources {
enum class Status {Idle,Loading,Ready,Failed};
using Unary=void(__attribute__((sysv_abi))*)(uintptr_t);
using Getter=uintptr_t(__attribute__((sysv_abi))*)();
inline uintptr_t base{};
inline thread_local unsigned depth{};
inline JStarsTraining::EntryHook allocate_hook;
struct Buffer {
    int bank{},kind{},slot{},bytes{},alignment{},group{};
    uintptr_t arena{},handle{};
    bool bound{};
};
struct State {
    alignas(16) std::array<unsigned char,0x110> manager{};
    alignas(16) std::array<unsigned char,0x38> characters{};
    alignas(16) std::array<unsigned char,0x1b8> interface{};
    std::array<Buffer,6> buffers{{
        {0,0,0,0x2800,0x40,0x28},{0,1,1,0xd36000,0x1000,0x28},
        {1,0,0,0x2f800,0x40,0x29},{1,1,1,0xa3000,0x1000,0x29},
        {1,0,3,0x8800,0x40,0x29},{1,1,4,0x41e000,0x1000,0x29}}};
    Status status=Status::Idle;
    bool bound{},characters_constructed{},interface_constructed{},borrowed_characters{};
    uintptr_t character_bank{};
};
inline State state{};
struct Scope {Scope(){++depth;}~Scope(){--depth;}};
template<class T>inline T Read(uintptr_t p){return JStarsTraining::Live::Read<T>(p);}
template<class T>inline void Write(uintptr_t p,const T& value){std::memcpy(reinterpret_cast<void*>(p),&value,sizeof(value));}
template<class Fn>inline auto Function(size_t rva){return JStarsGuest::Cast<Fn>(base+rva);}
inline uintptr_t Address(const auto& value){return reinterpret_cast<uintptr_t>(value.data());}
inline bool Readable(uintptr_t p,size_t size){return JStarsTraining::Live::Readable(p,size);}
inline uintptr_t NativeManager(){return *reinterpret_cast<const uintptr_t*>(base+0x7f2b98);}
inline uintptr_t __attribute__((sysv_abi)) Manager(){return depth && state.bound?Address(state.manager):NativeManager();}
inline uintptr_t OwnBank(int index){return index?Address(state.interface):Address(state.characters);}
inline uint32_t Big32(uintptr_t p){const auto bytes=Read<std::array<uint8_t,4>>(p);return uint32_t(bytes[0])<<24|uint32_t(bytes[1])<<16|uint32_t(bytes[2])<<8|bytes[3];}
inline bool Serialized(uintptr_t data,size_t size,unsigned nesting=0,bool layouts=false){
    if(size<16 || size>16*1024*1024 || nesting>4 || !Readable(data,size))return false;
    if(Read<uint32_t>(data)==0x5354504b){
        const auto count=Read<uint32_t>(data+8);
        if(!count || count>128 || 16+size_t(count)*48>size)return false;
        for(unsigned index=0;index<count;++index){
            const auto record=data+16+index*48;
            const auto offset=Read<uint32_t>(record),bytes=Read<uint32_t>(record+4);
            if(offset>size || bytes>size-offset || !Serialized(data+offset,bytes,nesting+1,layouts))return false;
        }
        return true;
    }
    // Menu bundles also contain native LLFS layout leaves. Their complete
    // byte range was bounded by the enclosing KPTS records above.
    if(layouts && Read<uint32_t>(data)==0x53464c4c)return size>=16;
    if(size<32 || Big32(data)!=0x24434648)return false;
    size_t offset=0;
    for(unsigned count=0;count<2048;++count){
        if(offset>size || size-offset<16)return false;
        const auto at=data+offset;
        if(Big32(at)==0x24435430)return true;
        const uint64_t payload=Big32(at+4),children=Big32(at+8),extra=Read<uint8_t>(at+12)*16ull;
        const uint64_t advance=16+extra+payload+((-payload)&15)+children;
        if(advance<16 || advance>size-offset)return false;
        offset+=size_t(advance);
    }
    return false;
}
inline bool Pak(uintptr_t bank,int slot,bool serialized,const char* expected_name=nullptr,bool layouts=false){
    if(!Readable(bank,0x28))return false;
    const auto slots=Read<uintptr_t>(bank+8);
    if(!Readable(slots+size_t(slot)*16,16))return false;
    const auto request=Read<uintptr_t>(slots+size_t(slot)*16);
    if(!Readable(request,0x28) || Read<int>(request+0x20)!=0)return false;
    const auto file=Read<uintptr_t>(request+0x10);
    if(!Readable(file,0x80))return false;
    const auto pak=Read<uintptr_t>(file+0x58),table=Read<uintptr_t>(file+0x78);
    if(!Readable(pak,16) || Read<uint32_t>(pak)!=0x5354504b)return false;
    const auto count=Read<uint32_t>(pak+8);
    if(!count || count>2048 || !Readable(table,16+size_t(count)*48))return false;
    const auto offset=Read<uint32_t>(table+16),size=Read<uint32_t>(table+20);
    if(offset<16 || offset>32*1024*1024 || !size || size>32*1024*1024 || !Readable(pak+offset,size))return false;
    if(expected_name){
        const auto name=Read<std::array<char,32>>(table+32);
        if(std::find(name.begin(),name.end(),char{})==name.end() || std::string_view(name.data())!=expected_name)return false;
    }
    return !serialized || Serialized(pak+offset,size,0,layouts);
}
inline bool Borrowable(uintptr_t bank){
    // Friendly waits for the individual requests but never promotes this
    // ready bank's consumer state from 1 to 2. Both states can own the atlas.
    if(!Readable(bank,0x38) || Read<int>(bank+0x28)!=1)return false;
    const int phase=Read<int>(bank+0x34);
    return (phase==1 || phase==2) &&
        Pak(bank,0,true,"256_chara_ico.srd") && Pak(bank,1,false,"256_chara_ico.srdv");
}
inline void __attribute__((sysv_abi)) Allocate(uintptr_t bank,int kind,int slot,int bytes,int alignment){
    using Fn=void(__attribute__((sysv_abi))*)(uintptr_t,int,int,int,int);
    const bool owned=depth && state.bound && (bank==OwnBank(0) || bank==OwnBank(1));
    if(!owned){JStarsGuest::Cast<Fn>(allocate_hook.Original())(bank,kind,slot,bytes,alignment);return;}
    for(auto& buffer:state.buffers){
        if(OwnBank(buffer.bank)!=bank || buffer.slot!=slot)continue;
        if(buffer.kind!=kind || buffer.bytes!=bytes || buffer.alignment!=alignment || !buffer.handle || buffer.bound){state.status=Status::Failed;return;}
        const auto slots=Read<uintptr_t>(bank+8);
        if(!Readable(slots+size_t(slot)*16,16)){state.status=Status::Failed;return;}
        Write<uintptr_t>(slots+size_t(slot)*16+8,buffer.handle);
        using Bind=void(__attribute__((sysv_abi))*)(uintptr_t,uintptr_t);
        Function<Bind>(0x2876f0)(Read<uintptr_t>(slots+size_t(slot)*16),buffer.handle);
        buffer.bound=true;return;
    }
    state.status=Status::Failed;
}
inline void Reset(){
    if(!base)return;
    Scope scope;
    using Release=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    using FreeBuffer=void(__attribute__((sysv_abi))*)(uintptr_t,uintptr_t*);
    // These native unloads cancel each bank's own request list and release
    // only its stored buffer handles. They never reset a shared arena/pool.
    if(state.interface_constructed){Function<Unary>(0x294630)(OwnBank(1));Function<Release>(0x294580)(OwnBank(1),0x29);Function<Unary>(0x293de0)(OwnBank(1));}
    if(state.characters_constructed){Function<Unary>(0x294630)(OwnBank(0));Function<Release>(0x294580)(OwnBank(0),0x28);Function<Unary>(0x293de0)(OwnBank(0));}
    for(auto& buffer:state.buffers)if(buffer.handle && !buffer.bound)Function<FreeBuffer>(0x2a81e0)(buffer.arena,&buffer.handle);
    state={};
}
inline bool Begin(){
    if(!base)return false;
    Reset();
    const auto original=NativeManager();
    if(!Readable(original,state.manager.size())){state.status=Status::Failed;return false;}
    std::memcpy(state.manager.data(),reinterpret_cast<void*>(original),state.manager.size());
    state.character_bank=Read<uintptr_t>(original+0x90);
    state.borrowed_characters=Borrowable(state.character_bank);
    if(!state.borrowed_characters)state.character_bank=OwnBank(0);
    Write<uintptr_t>(Address(state.manager)+0x90,state.character_bank);
    Write<uintptr_t>(Address(state.manager)+0x98,OwnBank(1));
    state.bound=true;state.status=Status::Loading;
    Scope scope;
    if(!state.borrowed_characters){Function<Unary>(0x29bfd0)(OwnBank(0));state.characters_constructed=true;}
    Function<Unary>(0x2a0640)(OwnBank(1));state.interface_constructed=true;
    using Arena=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int,int);
    using Reserve=uintptr_t(__attribute__((sysv_abi))*)(uintptr_t,int,int,int);
    const auto arenas=Function<Getter>(0x2a86c0)();
    // Reserve concurrently, before issuing any file request. The native bank
    // initializer otherwise assumes a successful allocation and dereferences
    // null when a fixed arena has insufficient free space.
    for(auto& buffer:state.buffers){
        if(buffer.bank==0 && state.borrowed_characters)continue;
        buffer.arena=arenas?Function<Arena>(0x2a8b40)(arenas,buffer.group,buffer.kind):0;
        buffer.handle=buffer.arena?Function<Reserve>(0x2a8180)(buffer.arena,buffer.bytes,buffer.alignment,0):0;
        if(!buffer.handle){Reset();state.status=Status::Failed;return false;}
        // The native allocator's tail path can return an out-of-range handle.
        // Reject it before binding or starting any I/O.
        const auto first=Read<uintptr_t>(buffer.arena+0x10),limit=Read<uintptr_t>(buffer.arena+0x18);
        const auto start=Read<uintptr_t>(buffer.handle+8),end=Read<uintptr_t>(buffer.handle+0x10);
        if(!first || start<first || end<start || end>limit || end-start<size_t(buffer.bytes)){
            Reset();state.status=Status::Failed;return false;
        }
    }
    using Configure=void(__attribute__((sysv_abi))*)(uintptr_t,int,int);
    if(!state.borrowed_characters)Function<Configure>(0x29c040)(OwnBank(0),0x28,1);
    Function<Configure>(0x2a0770)(OwnBank(1),0x29,1);
    if(state.status==Status::Failed){Reset();state.status=Status::Failed;return false;}
    if(!state.borrowed_characters)Function<Unary>(0x29c1a0)(OwnBank(0));
    using Load=void(__attribute__((sysv_abi))*)(uintptr_t,int);
    Function<Load>(0x2a3690)(OwnBank(1),0);
    std::fputs("JSTARS_LOBBY_RESOURCES loading=1 private_ui=1\n",stderr);
    return true;
}
inline Status Poll(){
    if(state.status!=Status::Loading)return state.status;
    Scope scope;
    using ReadyFn=int(__attribute__((sysv_abi))*)(uintptr_t);
    if(!state.borrowed_characters && Function<ReadyFn>(0x29c3a0)(OwnBank(0))!=2)return state.status;
    if(Function<ReadyFn>(0x2946a0)(state.character_bank) || Function<ReadyFn>(0x2946a0)(OwnBank(1)))return state.status;
    if(!Pak(state.character_bank,0,true,"256_chara_ico.srd") || !Pak(state.character_bank,1,false,"256_chara_ico.srdv") ||
       !Pak(OwnBank(1),0,true,nullptr,true) || !Pak(OwnBank(1),1,false) || !Pak(OwnBank(1),3,true,nullptr,true) || !Pak(OwnBank(1),4,false)){
        state.status=Status::Failed;return state.status;
    }
    state.status=Status::Ready;std::fputs("JSTARS_LOBBY_RESOURCES ready=1 private_ui=1\n",stderr);return state.status;
}
inline bool Ready(){return state.status==Status::Ready;}
inline void Prepare(uintptr_t address,size_t size){
    if(!JStarsOnline::friendly_formats)return;
    base=address;
    auto patch=allocate_hook.Prepare(address,size,0x293e70,JStarsMods::Hex("554889e541574156415541545350448945d4"),JStarsGuest::Address(&Allocate));
    patch.owner="online:lobby-private-assets";JStarsMods::plan.patches.push_back(std::move(patch));
    auto before=JStarsMods::Hex("488d05a16f5500488b00c30f1f440000"),after=before;
    const auto jump=JStarsMods::Hex("ff25000000000000000000000000");std::fill(after.begin(),after.end(),0x90);std::copy(jump.begin(),jump.end(),after.begin());
    const auto callback=JStarsGuest::Address(&Manager);std::memcpy(after.data()+6,&callback,sizeof(callback));
    JStarsMods::plan.patches.push_back({"online:lobby-private-assets",0x29bbf0,std::move(before),std::move(after)});
}
}
