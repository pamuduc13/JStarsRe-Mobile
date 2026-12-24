// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_live_output.hpp"
#include "rollback_live_haptics.hpp"
#include "rollback_native_battle_input.hpp"
#include "rollback_world_writers.hpp"
#include "training_runtime.hpp"
#include "voice_stream_pool.hpp"

namespace JStarsRollback::LiveOutput::NativeAudio {

using Mixer=void* (__attribute__((sysv_abi)) *)();
using Flat=WorldWriters::Guard<0x2ec9e0,int,void*,int,int,int>;
using Spatial=WorldWriters::Guard<0x2ecce0,int,void*,int,int,const void*>;
using VoiceStop=WorldWriters::Guard<0x94160,void,void*>;
using ActionSound=WorldWriters::Guard<0x742d0,int,void*,const void*>;
inline Mixer current_mixer{};
inline uintptr_t title{};

inline void EmitFlat(const Intent& sound) noexcept {
    auto* mixer=current_mixer();
    if(mixer&&uintptr_t(mixer)==sound.owner)
        Flat::original(mixer,sound.arguments[0],sound.arguments[1],sound.arguments[2]);
}

inline void EmitSpatial(const Intent& sound) noexcept {
    struct alignas(16) Config {
        std::array<std::array<float,4>,3> vectors;
        int channel;
    } spatial{sound.vectors,sound.arguments[2]};
    auto* mixer=current_mixer();
    if(mixer&&uintptr_t(mixer)==sound.owner)
        Spatial::original(mixer,sound.arguments[0],sound.arguments[1],&spatial);
}

// Only the action sample router and its documented no-handle tracker are
// admitted here. Other consumers of this general mixer entry own handles.
inline int __attribute__((sysv_abi)) QueueFlat(void* mixer,int bank,int cue,int channel){
    if(Journal::Active()&&uintptr_t(__builtin_return_address(0))==title+0x75b4a){
        if(mixer&&cue>=0)Journal::Record({&EmitFlat,uintptr_t(mixer),{bank,cue,channel,0}});
        return -1;
    }
    return Flat::original(mixer,bank,cue,channel);
}

inline int __attribute__((sysv_abi)) QueueSpatial(void* mixer,int bank,int cue,const void* config){
    if(Journal::Active()&&uintptr_t(__builtin_return_address(0))==title+0x75ba7){
        if(mixer&&config&&cue>=0){
            Intent sound{&EmitSpatial,uintptr_t(mixer),{bank,cue,0,0}};
            // 2ecce0 reads three 16-byte vectors and the channel at +0x30.
            std::memcpy(sound.vectors.data(),config,0x30);
            std::memcpy(&sound.arguments[2],static_cast<const uint8_t*>(config)+0x30,4);
            Journal::Record(sound);
        }
        return -1;
    }
    return Spatial::original(mixer,bank,cue,config);
}

inline void __attribute__((sysv_abi)) StopVoice(void* voice) {
    if(!Journal::Replaying())VoiceStop::original(voice);
}

inline void Prepare(uintptr_t image,size_t size, bool native_stop_owned_by_tag) {
    using WorldWriters::Code::RequireCode;
    using JStarsMods::Hex;
    RequireCode(image,size,0x75b45,Hex("e8966e2700"));
    RequireCode(image,size,0x75ba2,Hex("e839712700"));
    RequireCode(image,size,0x7534d,Hex("4183fcff0f849e020000"));
    RequireCode(image,size,0x2ebbd0,Hex("488d0571d85100488b0831c04885c97404488b4110c3"));
    RequireCode(image,size,0x52adc0,Hex("b80a000000c3"));
    title=image;
    current_mixer=JStarsGuest::Cast<Mixer>(image+0x2ebbd0);
    Journal::reject_step=&NativeBattleInput::ReplayCommandBatch::RejectCurrent;
    NativeHaptics::Prepare(image,size);
    JStarsVoicePool::suppress_stream_output=&Journal::Replaying;
    if(native_stop_owned_by_tag)JStarsTraining::Live::suppress_voice_stop=&Journal::Replaying;
    else VoiceStop::Prepare(image,size,"554889e54156534889fb488b8320010000","rollback:rewind-voice-stop",&StopVoice);
    Flat::Prepare(image,size,"554889e541574156415541545350","rollback:confirmed-action-voice",&QueueFlat);
    Spatial::Prepare(image,size,"554889e54883ec108b41308904244c8d4110","rollback:confirmed-spatial-voice",&QueueSpatial);
    ActionSound::Prepare(image,size,"554889e5415741564154534889f34989ff","rollback:action-voice-selector");
}

}
