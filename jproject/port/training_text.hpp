// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include "training_frame_arena.hpp"

namespace JStarsTraining {
// CUSA01593 01.02 native font command producer. Addresses/ABI are established
// by the original d0810 caller, not by a replacement host text renderer.
// These functions MUST run inside the game's own UI command-building pass.
// This component does not install a hook or assert that queued text rendered.
struct NativeFontApi {
    using Void=void(__attribute__((sysv_abi))*)();
    using Integer=void(__attribute__((sysv_abi))*)(uint32_t);
    using Scalar=void(__attribute__((sysv_abi))*)(float);
    using GetAxes=void(__attribute__((sysv_abi))*)(float*,float*);
    using SetAxes=void(__attribute__((sysv_abi))*)(float,float);
    using Text=void*(__attribute__((sysv_abi))*)(const char*,float,float);
    Void push=nullptr,pop=nullptr;
    Integer queue=nullptr,font=nullptr,color=nullptr,effect=nullptr,effect_color=nullptr;
    Scalar scale=nullptr;
    Text text=nullptr;
    GetAxes get_axes=nullptr;
    SetAxes set_axes=nullptr;
    bool Complete()const {
        return push && pop && queue && font && color && effect && effect_color && scale && text;
    }
    // Binding is only valid AFTER the loader's executable hash/version gate.
    // Loaded font/arena ownership is a separate per-pass admission requirement.
    static NativeFontApi AtVerifiedBase(uintptr_t base) {
        return {JStarsGuest::Cast<Void>(base+0x348f20),JStarsGuest::Cast<Void>(base+0x347520),
            JStarsGuest::Cast<Integer>(base+0x348fc0),JStarsGuest::Cast<Integer>(base+0x348fd0),
            JStarsGuest::Cast<Integer>(base+0x348ff0),JStarsGuest::Cast<Integer>(base+0x349200),
            JStarsGuest::Cast<Integer>(base+0x349220),JStarsGuest::Cast<Scalar>(base+0x349050),
            JStarsGuest::Cast<Text>(base+0x3493a0), JStarsGuest::Cast<GetAxes>(base+0x349090),
            JStarsGuest::Cast<SetAxes>(base+0x349070)};
    }
};
struct NativeLabel {
    std::string_view text;
    float x=0,y=0,scale=1;
    uint32_t color=0xffffffff;
};
// Admission belongs to the native UI hook: font 0 has been initialized, the
// drawing pass owns the allocator, its cursor is 16-byte aligned, and available
// bytes are measured against the allocator's logical end (NOT VirtualQuery).
// Never populate this from a timer/polling thread or assume a writable page is
// an allocation. training_frame_arena.hpp decodes the logical capacity; the
// live UI-owner adapter is intentionally not enabled yet.
struct NativeFontPass {
    bool resident_font_ready=false;
    bool on_ui_thread=false;
    bool aligned_cursor=false;
    size_t available_bytes=0;
    static NativeFontPass FromArena(const NativeFrameArena& arena,bool font_ready,bool ui_owner) {
        return {font_ready,ui_owner,(arena.cursor&15)==0,arena.available()};
    }
};
inline constexpr size_t NativeLabelLimit=64,NativeLabelRows=16;
inline size_t NativeLabelBytes(std::span<const NativeLabel> labels) {
    // 348f20 saves 0x88 bytes, rounded up to 16. 34b180 then allocates a
    // 0xc8-byte command and a terminated uint16_t string, each rounded to 16.
    if(labels.empty() || labels.size()>NativeLabelRows)return 0;
    size_t total=0x90;
    for(const auto& label:labels) {
        if(label.text.empty() || label.text.size()>NativeLabelLimit ||
           !std::isfinite(label.x) || !std::isfinite(label.y) ||
           !std::isfinite(label.scale) || label.scale<=0 || label.scale>4)return 0;
        // 3493a0 sign-extends each byte, so this first profile is deliberately
        // printable ASCII. No format strings, embedded terminators or guesses
        // about UTF-8. Localized/wide text needs its separately verified API.
        for(unsigned char c:label.text)if(c<0x20 || c>0x7e)return 0;
        total+=0xd0+((2*(label.text.size()+1)+15)&~size_t{15});
    }
    return total;
}
inline bool QueueNativeLabels(const NativeFontApi& api,const NativeFontPass& pass,
                              std::span<const NativeLabel> labels,float glyph_width=1.f) {
    const auto bytes=NativeLabelBytes(labels);
    if(!api.Complete() || !bytes || !pass.resident_font_ready || !pass.on_ui_thread ||
       !pass.aligned_cursor || bytes>pass.available_bytes ||
       !std::isfinite(glyph_width) || glyph_width<=0 ||
       (glyph_width!=1.f && (!api.get_axes || !api.set_axes)))return false;
    // All validation precedes mutations. Original native producers copy the
    // text and state into the game's frame allocator; no host string pointer
    // survives this call. Verified with the actual 34b180 machine code.
    api.push();
    struct Restore {NativeFontApi::Void pop;~Restore(){pop();}} restore{api.pop};
    api.queue(1);api.font(0);api.effect(2);api.effect_color(0xff000000);
    if(glyph_width!=1.f) {
        float x{},y{};
        api.get_axes(&x,&y);
        api.set_axes(x*glyph_width,y);
    }
    for(const auto& label:labels) {
        std::array<char,NativeLabelLimit+1> terminated{};
        std::copy(label.text.begin(),label.text.end(),terminated.begin());
        api.color(label.color);api.scale(label.scale);
        api.text(terminated.data(),label.x,label.y);
    }
    // Native 3480d0 submission (batch/queue/layer) remains the UI hook's
    // responsibility. It must retain original ordering and renderer lifetime.
    return true;
}
}
