// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace JStarsGalleryReplay {
inline constexpr size_t MaxActors=6;
inline constexpr size_t MaxFrames=9150;
inline constexpr size_t MaxSignals=96;
inline constexpr uint8_t MaxActorId=29;
using Digest=std::array<uint8_t,32>;

struct Identity {
    Digest runtime{},gameplay{};
    uint8_t ruleset{},hz{30};
    bool operator==(const Identity&) const=default;
};

struct Settings {
    Identity identity{};
    uint16_t map{};
    uint8_t tag_players{},online_format{},native_mode{},local_tag_cpu_mask{};
    std::array<int8_t,2> local_slots{-1,-1};
    uint32_t gameplay_features{};
    bool online{},destroyed{},player_only_tag{};
    bool operator==(const Settings&) const=default;
};

struct ActorInput {
    uint8_t actor{};
    int8_t device{-1},source{-1},route{},replay_slot{-1};
    uint8_t raw_flags{}; // Native flag in bit 0, sampled camera speed profile in bits 1–7.
    uint32_t buttons{};
    // Store the original float representations, including signed zero.
    std::array<uint32_t,4> axes{};
    bool operator==(const ActorInput&) const=default;
};

struct Signal {
    uint8_t actor{},kind{},detail{},value{};
    bool operator==(const Signal&) const=default;
};

struct Frame {
    uint32_t tick{};
    uint8_t input_count{};
    std::array<ActorInput,MaxActors> inputs{};
    // Zero means no request. Values 1 through 4 are Tag::Direction plus one.
    std::array<uint8_t,2> tag{};
    bool tag_step{};
    uint64_t state_hash{};
    std::vector<Signal> signals;

    const ActorInput* FindActor(uint8_t actor) const noexcept {
        if(input_count>inputs.size()) return nullptr;
        const auto used=std::span(inputs).first(input_count);
        const auto found=std::ranges::find(used,actor,&ActorInput::actor);
        return found==used.end()?nullptr:&*found;
    }
    bool operator==(const Frame&) const=default;
};

inline bool Valid(const Settings& settings) noexcept {
    const auto& identity=settings.identity;
    const auto valid_digest=[](const Digest& digest) {
        return std::ranges::any_of(digest,[](uint8_t byte){return byte!=0;});
    };
    return identity.ruleset<=2 && (identity.hz==30 || identity.hz==60) &&
        valid_digest(identity.runtime) && valid_digest(identity.gameplay) &&
        settings.map!=UINT16_MAX && settings.tag_players<=2 && settings.online_format<=2 &&
        settings.native_mode<=2 && (settings.online==(settings.native_mode==2)) &&
        settings.local_tag_cpu_mask<=3 && (settings.tag_players || !settings.local_tag_cpu_mask) &&
        (!settings.player_only_tag || (!settings.online && settings.tag_players==1 && !settings.local_tag_cpu_mask)) &&
        std::ranges::all_of(settings.local_slots,[](int slot){return slot>=-1 && slot<=5;}) &&
        ((!settings.tag_players && !settings.destroyed) || identity.ruleset==1);
}

inline bool Valid(const Frame& frame,const Settings& settings) noexcept {
    if(frame.input_count>frame.inputs.size() || frame.tag[0]>4 || frame.tag[1]>4 ||
       (frame.tag_step && !settings.tag_players) ||
       (!frame.tag_step && (frame.tag[0] || frame.tag[1])) ||
       frame.signals.size()>MaxSignals ||
       std::ranges::any_of(frame.signals,[](const Signal& signal){return signal.actor>MaxActorId && signal.actor!=255;}))
        return false;
    uint32_t actors{};
    for(const auto& input:std::span(frame.inputs).first(frame.input_count)) {
        if(input.actor>MaxActorId || input.device<-1 || input.device>31 ||
           input.source<-1 || input.source>31 || input.route<0 || input.route>4 ||
           input.replay_slot<-1 || input.replay_slot>3 || (input.raw_flags>>1)>81 ||
           std::ranges::any_of(input.axes,[](uint32_t bits){return (bits&0x7f800000u)==0x7f800000u;}))
            return false;
        const uint32_t bit=uint32_t{1}<<input.actor;
        if(actors&bit) return false;
        actors|=bit;
    }
    return true;
}

struct Record {
    Settings settings{};
    std::vector<Frame> frames;

    bool Append(Frame frame) {
        if(frames.size()>=MaxFrames || !Valid(frame,settings) ||
           (frames.empty() && !Valid(settings))) return false;
        if(!frames.empty() && (frames.back().tick==UINT32_MAX || frame.tick!=frames.back().tick+1))
            return false;
        frames.push_back(std::move(frame));
        return true;
    }

    const Frame* Find(uint32_t tick) const noexcept {
        if(frames.empty() || tick<frames.front().tick) return nullptr;
        const auto index=tick-frames.front().tick;
        return index<frames.size() && frames[index].tick==tick?&frames[index]:nullptr;
    }
};

namespace Detail {
inline constexpr std::array<uint8_t,8> Magic{'J','R','E','R','E','P','L','Y'};
inline constexpr uint16_t Version=1;
inline constexpr size_t HeaderBytes=100;
inline constexpr size_t FrameBytes=12;
inline constexpr size_t ActorBytes=26;
inline constexpr size_t SignalBytes=4;
inline constexpr size_t ChecksumBytes=4;

constexpr auto CrcTable(){
    std::array<uint32_t,256> table{};
    for(uint32_t i=0;i<table.size();++i){
        auto value=i;
        for(int bit=0;bit<8;++bit)
            value=(value>>1)^((value&1u)?0xedb88320u:0u);
        table[i]=value;
    }
    return table;
}

inline uint32_t Checksum(std::span<const uint8_t> bytes) noexcept {
    static constexpr auto table=CrcTable();
    uint32_t value=0xffffffffu;
    for(uint8_t byte:bytes) value=(value>>8)^table[(value^byte)&0xff];
    return ~value;
}

template<size_t Bytes>
inline void Write(std::vector<uint8_t>& output,uint64_t value) {
    static_assert(Bytes>0 && Bytes<=sizeof(value));
    for(size_t i=0;i<Bytes;++i) output.push_back(uint8_t(value>>(i*8)));
}

struct Reader {
    std::span<const uint8_t> buffer;
    size_t at{};
    bool valid=true;

    template<size_t Bytes>
    uint64_t Read() noexcept {
        static_assert(Bytes>0 && Bytes<=sizeof(uint64_t));
        if(Bytes>buffer.size()-at){
            valid=false;
            return 0;
        }
        uint64_t value=0;
        for(size_t i=0;i<Bytes;++i) value|=uint64_t(buffer[at++])<<(i*8);
        return value;
    }

    Digest ReadDigest() noexcept {
        Digest digest{};
        for(auto& byte:digest) byte=uint8_t(Read<1>());
        return digest;
    }
};

inline void WriteActor(std::vector<uint8_t>& output,const ActorInput& input){
    output.push_back(input.actor);
    // Signed fields use plus one on disk so zero encodes the native sentinel.
    output.push_back(uint8_t(input.device+1));
    output.push_back(uint8_t(input.source+1));
    output.push_back(uint8_t(input.route));
    output.push_back(uint8_t(input.replay_slot+1));
    output.push_back(input.raw_flags);
    Write<4>(output,input.buttons);
    for(auto axis:input.axes) Write<4>(output,axis);
}

inline ActorInput ReadActor(Reader& input) noexcept {
    ActorInput actor;
    actor.actor=uint8_t(input.Read<1>());
    const auto device=input.Read<1>(),source=input.Read<1>();
    const auto route=input.Read<1>(),replay_slot=input.Read<1>();
    if(device>32 || source>32 || route>4 || replay_slot>4) input.valid=false;
    actor.device=int8_t(int(device)-1);
    actor.source=int8_t(int(source)-1);
    actor.route=int8_t(route);
    actor.replay_slot=int8_t(int(replay_slot)-1);
    actor.raw_flags=uint8_t(input.Read<1>());
    actor.buttons=uint32_t(input.Read<4>());
    for(auto& axis:actor.axes) axis=uint32_t(input.Read<4>());
    return actor;
}
}

inline constexpr size_t MaxEncodedBytes=Detail::HeaderBytes+Detail::ChecksumBytes+
    MaxFrames*(Detail::FrameBytes+MaxActors*Detail::ActorBytes+MaxSignals*Detail::SignalBytes);

inline std::vector<uint8_t> Encode(const Record& record) {
    using namespace Detail;
    if(!Valid(record.settings) || record.frames.empty() || record.frames.size()>MaxFrames ||
       record.frames.size()-1>UINT32_MAX-record.frames.front().tick) return {};

    size_t length=HeaderBytes+ChecksumBytes;
    uint32_t tick=record.frames.front().tick;
    for(const auto& frame:record.frames){
        if(frame.tick!=tick || !Valid(frame,record.settings)) return {};
        ++tick;
        length+=FrameBytes+ActorBytes*frame.input_count+SignalBytes*frame.signals.size();
    }

    const auto& settings=record.settings;
    const auto& identity=settings.identity;
    std::vector<uint8_t> output;
    output.reserve(length);
    output.insert(output.end(),Magic.begin(),Magic.end());
    Write<2>(output,Version);
    Write<2>(output,HeaderBytes);
    output.insert(output.end(),identity.runtime.begin(),identity.runtime.end());
    output.insert(output.end(),identity.gameplay.begin(),identity.gameplay.end());
    output.push_back(identity.ruleset);
    output.push_back(identity.hz);
    output.push_back(settings.tag_players);
    output.push_back(settings.online_format);
    output.push_back(uint8_t(settings.online)|(uint8_t(settings.destroyed)<<1));
    output.push_back(settings.native_mode);
    Write<2>(output,settings.map);
    Write<4>(output,settings.gameplay_features);
    for(auto slot:settings.local_slots) output.push_back(uint8_t(slot+1));
    output.push_back(settings.local_tag_cpu_mask);
    output.push_back(settings.player_only_tag?1:0); // Zero preserves earlier Tag recordings.
    Write<4>(output,record.frames.size());
    Write<4>(output,record.frames.front().tick);
    for(const auto& frame:record.frames){
        output.push_back(frame.input_count|(uint8_t(frame.tag_step)<<7));
        output.push_back(uint8_t(frame.signals.size()));
        output.insert(output.end(),frame.tag.begin(),frame.tag.end());
        Write<8>(output,frame.state_hash);
        for(const auto& actor:std::span(frame.inputs).first(frame.input_count)) WriteActor(output,actor);
        for(const auto& signal:frame.signals){
            output.push_back(signal.actor);
            output.push_back(signal.kind);
            output.push_back(signal.detail);
            output.push_back(signal.value);
        }
    }
    Write<ChecksumBytes>(output,Checksum(output));
    return output;
}

inline std::optional<Record> Decode(std::span<const uint8_t> bytes) {
    using namespace Detail;
    if(bytes.size()<HeaderBytes+ChecksumBytes+FrameBytes || bytes.size()>MaxEncodedBytes ||
       !std::equal(Magic.begin(),Magic.end(),bytes.begin())) return {};
    Reader trailer{bytes.last(ChecksumBytes)};
    const auto payload=bytes.first(bytes.size()-ChecksumBytes);
    if(Checksum(payload)!=trailer.Read<ChecksumBytes>()) return {};

    Reader input{payload,Magic.size()};
    if(input.Read<2>()!=Version || input.Read<2>()!=HeaderBytes) return {};
    Record record;
    auto& settings=record.settings;
    auto& identity=settings.identity;
    identity.runtime=input.ReadDigest();
    identity.gameplay=input.ReadDigest();
    identity.ruleset=uint8_t(input.Read<1>());
    identity.hz=uint8_t(input.Read<1>());
    settings.tag_players=uint8_t(input.Read<1>());
    settings.online_format=uint8_t(input.Read<1>());
    const auto flags=input.Read<1>();
    settings.online=(flags&1)!=0;
    settings.destroyed=(flags&2)!=0;
    settings.native_mode=uint8_t(input.Read<1>());
    settings.map=uint16_t(input.Read<2>());
    settings.gameplay_features=uint32_t(input.Read<4>());
    for(auto& slot:settings.local_slots){
        const auto encoded_slot=input.Read<1>();
        if(encoded_slot>6) input.valid=false;
        slot=int8_t(int(encoded_slot)-1);
    }
    settings.local_tag_cpu_mask=uint8_t(input.Read<1>());
    const auto tag_scope=input.Read<1>();
    settings.player_only_tag=tag_scope==1;
    const auto count=input.Read<4>();
    const auto first=input.Read<4>();
    if(!input.valid || flags>3 || tag_scope>1 || input.at!=HeaderBytes || !Valid(settings) ||
       !count || count>MaxFrames || count-1>UINT32_MAX-first ||
       count>(payload.size()-input.at)/FrameBytes) return {};

    record.frames.reserve(size_t(count));
    for(size_t n=0;n<count;++n){
        Frame frame;
        frame.tick=uint32_t(first+n);
        const auto frame_flags=input.Read<1>();
        frame.input_count=uint8_t(frame_flags&0xf);
        frame.tag_step=(frame_flags&0x80)!=0;
        const auto signals=input.Read<1>();
        for(auto& tag:frame.tag) tag=uint8_t(input.Read<1>());
        frame.state_hash=input.Read<8>();
        if(!input.valid || (frame_flags&0x70) || frame.input_count>MaxActors || signals>MaxSignals ||
           frame.input_count*ActorBytes+signals*SignalBytes>payload.size()-input.at) return {};
        for(auto& actor:std::span(frame.inputs).first(frame.input_count)) actor=ReadActor(input);
        frame.signals.reserve(size_t(signals));
        for(size_t i=0;i<signals;++i) {
            const auto actor=uint8_t(input.Read<1>());
            const auto kind=uint8_t(input.Read<1>());
            const auto detail=uint8_t(input.Read<1>());
            const auto value=uint8_t(input.Read<1>());
            frame.signals.push_back({actor,kind,detail,value});
        }
        if(!input.valid || !record.Append(std::move(frame))) return {};
    }
    if(input.at!=payload.size()) return {};
    return record;
}
}
