// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "training_text.hpp"
#include <limits>

// Original routines execute from the version-checked image fixture. Only the
// imported memcpy crosses a mocked boundary; clipping/layout/string copying,
// allocation, font state stack and linked queue are the original game code.
template<class Check> void TestNativeText(unsigned char* memory,Check check) {
    using namespace JStarsTraining;
    DWORD old=0;
    JStarsMods::Require(VirtualProtect(memory+0x81a000,0x1000,PAGE_READWRITE,&old),"font fixture globals");
    auto put=[](void* p,const auto& value){std::memcpy(p,&value,sizeof(value));};
    auto read=[]<class T>(const void* p){T value;std::memcpy(&value,p,sizeof(value));return value;};
    alignas(32) std::array<unsigned char,8192> storage{};
    alignas(32) std::array<unsigned char,0xd0> renderer{};
    alignas(32) std::array<unsigned char,0x60> arena{};
    alignas(32) std::array<float,12> viewport{};viewport[0]=1920;viewport[1]=1080;
    auto start=reinterpret_cast<uintptr_t>(storage.data()+32);
    // Exercise the actual triple-buffer constructor and rotation, not a host
    // mirror of those methods. Three small non-overlapping fixture regions.
    std::array<uintptr_t,3> buffers{start,start+2048,start+4096};
    using ArenaInit=void(__attribute__((sysv_abi))*)(void*,const uintptr_t*,int,int);
    using ArenaNext=void(__attribute__((sysv_abi))*)(void*);
    auto init_arena=JStarsGuest::Cast<ArenaInit>(memory+0x3e87b0);
    auto next_arena=JStarsGuest::Cast<ArenaNext>(memory+0x3e8b50);
    init_arena(arena.data(),buffers.data(),3,2048);
    auto arena_vtable=reinterpret_cast<uintptr_t>(memory)+0x7d97d0;
    auto arena_view=[&](){return DecodeNativeFrameArena(std::as_bytes(std::span(arena)),arena_vtable);};
    auto initial=arena_view();
    check(initial && initial->begin==start && initial->end==start+2048 && initial->available()==2048,
          "original arena constructor establishes logical byte capacity");
    for(unsigned i=1;i<=3;++i) {
        next_arena(arena.data());auto current=arena_view();
        check(current && current->index==i%3 && current->begin==buffers[i%3] &&
              current->generation==i && !SameNativeFrame(*initial,*current),
              "original arena rotates buffers and invalidates stale generation");
    }
    auto valid_arena=arena;
    for(int bad_index:{-1,5}) {
        put(arena.data()+0x40,bad_index);check(!arena_view(),"invalid active arena slot rejected");arena=valid_arena;
    }
    put(arena.data()+0x44,int32_t{-1});check(!arena_view(),"invalid logical capacity rejected");arena=valid_arena;
    put(arena.data()+0x30,start+2056);check(!arena_view(),"cursor outside logical arena rejected");arena=valid_arena;
    put(arena.data()+0x30,start+1);check(!arena_view(),"unaligned arena cursor rejected");arena=valid_arena;
    put(arena.data()+8,UINTPTR_MAX-15);put(arena.data()+0x30,UINTPTR_MAX-15);
    check(!arena_view(),"overflowing arena end rejected");arena=valid_arena;
    check(!DecodeNativeFrameArena(std::as_bytes(std::span(arena)).first(0x58),arena_vtable),"truncated arena descriptor rejected");
    check(!DecodeNativeFrameArena(std::as_bytes(std::span(arena)),arena_vtable+8),"foreign allocator vtable rejected");
    put(renderer.data()+0x10,reinterpret_cast<uintptr_t>(arena.data()));
    put(renderer.data()+0xc8,reinterpret_cast<uintptr_t>(viewport.data()));
    put(memory+0x81a8f8,reinterpret_cast<uintptr_t>(renderer.data()));
    put(memory+0x81abd0,uint32_t{1});
    put(memory+0x81a940+0x50,32.f); // Synthetic initialized font-0 height.
    put(memory+0x81ab58,1.f);put(memory+0x81ab5c,1.f);
    put(memory+0x81ab68,1.f);
    put(memory+0x81ab48,uint32_t{0xaabbccdd});
    auto api=NativeFontApi::AtVerifiedBase(reinterpret_cast<uintptr_t>(memory));
    auto cursor=[&](){return read.template operator()<uintptr_t>(arena.data()+0x30);};
    auto count=[&](){return read.template operator()<int>(memory+0x81ac30);};
    std::array<unsigned char,0x88> before{};
    std::memcpy(before.data(),memory+0x81ab20,before.size());
    storage.fill(0xcd);put(arena.data()+0x30,start);
    char training[]="Training";
    std::array<NativeLabel,3> labels{{{training,440,360,.7f,0xffffffff},
        {"Infinite Match Time",480,410,1.f,0xff00ffff},{"On",960,410,1.f,0xff00ffff}}};
    auto bytes=NativeLabelBytes(labels);
    auto pass=NativeFontPass::FromArena(*arena_view(),true,true);
    check(pass.available_bytes==2048,"native text admission uses allocator capacity");
    pass.available_bytes=bytes; // Exact lower bound also must be sufficient.
    check(QueueNativeLabels(api,pass,labels),"native text producer accepts admitted UI pass");
    check(cursor()==start+bytes,"native frame allocation matches exact bounded admission");
    check(count()==3,"native font queue contains three commands");
    check(std::memcmp(before.data(),memory+0x81ab20,before.size())==0 &&
          read.template operator()<int>(memory+0x81abe8)==0 &&
          read.template operator()<uintptr_t>(memory+0x81abd8)==0,
          "native font state and stack restored");
    auto node=read.template operator()<uintptr_t>(memory+0x81ac20);
    for(auto& label:labels) {
        check(node>=start && node+0xc8<=cursor(),"native queued command belongs to frame arena");
        auto p=reinterpret_cast<unsigned char*>(node);
        auto string=read.template operator()<uintptr_t>(p+0x18);
        check(string>=start && string+2*(label.text.size()+1)<=cursor(),"native text copy belongs to frame arena");
        auto copied=reinterpret_cast<const uint16_t*>(string);
        bool equal=copied[label.text.size()]==0;
        for(size_t i=0;i<label.text.size();++i)equal &= copied[i]==static_cast<unsigned char>(label.text[i]);
        check(equal,"original byte-to-wide conversion preserves label and terminator");
        check(read.template operator()<float>(p+0x20)==label.x &&
              read.template operator()<float>(p+0x24)==label.y &&
              read.template operator()<float>(p+0x58)==label.scale &&
              read.template operator()<uint32_t>(p+0x38)==label.color,
              "native command captures coordinates scale and color");
        check(read.template operator()<float>(p+0x9c)==1920 &&
              read.template operator()<float>(p+0xa0)==1080,
              "original layout uses native viewport");
        node=read.template operator()<uintptr_t>(p+8);
    }
    check(node==0,"native queue terminates after last label");
    training[0]='X';
    auto first=reinterpret_cast<unsigned char*>(read.template operator()<uintptr_t>(memory+0x81ac20));
    auto copied=reinterpret_cast<const uint16_t*>(read.template operator()<uintptr_t>(first+0x18));
    check(copied[0]=='T',"caller string lifetime does not leak into deferred native rendering");
    check(std::all_of(storage.begin(),storage.begin()+32,[](auto x){return x==0xcd;}) &&
          std::all_of(storage.begin()+32+bytes,storage.end(),[](auto x){return x==0xcd;}),
          "native producers preserve arena guard bytes");
    auto unchanged=cursor();
    for(int missing=0;missing<4;++missing) {
        auto denied=pass;
        if(missing==0)denied.resident_font_ready=false;
        if(missing==1)denied.on_ui_thread=false;
        if(missing==2)denied.aligned_cursor=false;
        if(missing==3)denied.available_bytes=bytes-1;
        check(!QueueNativeLabels(api,denied,labels) && cursor()==unchanged && count()==3,
              "unsafe render pass rejected without state or queue mutation");
    }
    for(auto text:{std::string_view{},std::string_view("bad\0text",8),std::string_view("line\nfeed"),std::string_view("\x80")}) {
        NativeLabel invalid{text,0,0};
        check(!QueueNativeLabels(api,pass,std::span(&invalid,1)),"unsupported text rejected");
    }
    std::array<char,65> too_long{};too_long.fill('A');NativeLabel invalid{{too_long.data(),too_long.size()},0,0};
    check(!QueueNativeLabels(api,pass,std::span(&invalid,1)),"overlong label rejected");
    invalid={"Training",std::numeric_limits<float>::infinity(),0};
    check(!QueueNativeLabels(api,pass,std::span(&invalid,1)),"nonfinite native position rejected");
    invalid={"Training",0,0,0};
    check(!QueueNativeLabels(api,pass,std::span(&invalid,1)),"invalid scale rejected");
    auto incomplete=api;incomplete.pop=nullptr;
    check(!QueueNativeLabels(incomplete,pass,labels) && cursor()==unchanged && count()==3,
          "incomplete ABI rejected before native calls");
    auto prior_tail=read.template operator()<uintptr_t>(memory+0x81ac28);
    check(QueueNativeLabels(api,pass,labels,2.f) && count()==6,
          "second admitted pass preserves native command ordering");
    const auto* composed=reinterpret_cast<void*>(read.template operator()<uintptr_t>(reinterpret_cast<void*>(prior_tail+8)));
    check(composed && read.template operator()<float>(static_cast<const unsigned char*>(composed)+0x48)==2.f &&
          read.template operator()<float>(static_cast<const unsigned char*>(composed)+0x4c)==1.f &&
          read.template operator()<float>(static_cast<const unsigned char*>(composed)+0x20)==labels.front().x,
          "32:9 authored menu restores glyph width without moving the text anchor");
    check(std::memcmp(before.data(),memory+0x81ab20,before.size())==0,"repeated labels leave native style unchanged");
    // Fixture globals contain stack addresses; clear before their lifetime ends.
    std::memset(memory+0x81a8f8,0,8);std::memset(memory+0x81ab20,0,0x120);
    JStarsMods::Require(VirtualProtect(memory+0x81a000,0x1000,old,&old),"restore font fixture protection");
}
