// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "rollback_command_hooks.hpp"
#include "rollback_native_input_forecast.hpp"
#include <thread>

namespace command_tests {
using namespace JStarsRollback;
namespace source = NativeCommands;
static source::Word next{};
static uintptr_t mapper_caller{};
static uint32_t command_flags = 3;
static bool predicting{};
static uint32_t hint{};
static void ForecastChecks(unsigned char* image) {
    namespace f=NativeInputForecast;
    auto sample=reinterpret_cast<f::Finish>(image+0x84d90);
    f::next_command=[](int)->std::optional<uint32_t>{return hint;};
    for(unsigned rate : {30u,60u}) {
        f::hz=rate;
        f::Reset();
        alignas(16) std::array<uint8_t,0x400> state{},reference{};
        Put(state.data(),0xc,2); Put(state.data(),0x10,0); Put(state.data(),0x14,2);
        Put(state.data(),0x18,-1); Put(state.data(),0x2c,UINT32_MAX);
        reference=state;
        for(unsigned n=0;n<512;++n) {
            uint32_t cmd=n%13<7 ? 0x00100010u : 0x00100020u;
            hint=n%19==0 ? 0x00100040u : cmd;
            source::Word packet{cmd,uint8_t(n),uint8_t(n*7),uint8_t(n*11),uint8_t(n*31)};
            Put(cache.data(),0x168+40,packet);
            if(n%35==0) {
                Put(state.data(),0x34,n); Put(reference.data(),0x34,n);
                Put(state.data(),0x2c,n%70 ? UINT32_MAX : ~0x10u);
                Put(reference.data(),0x2c,n%70 ? UINT32_MAX : ~0x10u);
            }
            if(n==200)f::Reset();
            predicting=false; sample(reference.data());
            predicting=true; sample(state.data());
            Check(state==reference,"real controller and analog state equal native lockstep after forecast correction");
        }
    }
    predicting=false;
    Check(f::totals.hits>0 && f::totals.corrections>0 && f::totals.rebases>2 &&
          f::totals.replayed>f::totals.corrections,"native speculative histories adopted, restored and replayed at both rates");
    Put(cache.data(),0x168+40,uint32_t(0x40));
}
static void* __attribute__((sysv_abi)) Copy(void* destination, const void* input, size_t bytes) {
    return std::memcpy(destination, input, bytes);
}
static uint32_t* __attribute__((sysv_abi)) NativeFlags() { return &command_flags; }
static void __attribute__((sysv_abi,noinline)) Mapped(void* packet, const void*, const void*) {
    mapper_caller = uintptr_t(__builtin_return_address(0));
    std::memcpy(packet, &next, sizeof(next));
}
using SubmittedPacket = std::array<uint8_t,12>;
static std::vector<SubmittedPacket> submitted_packets;
static std::vector<std::pair<uint32_t,SubmittedPacket>> observed_packets;
static bool native_send_accepted{};
static int __attribute__((sysv_abi)) AcceptedByTitle() { return native_send_accepted; }
static void __attribute__((sysv_abi)) SubmitNative(
        void*, const void* input, uint32_t input_size, const void* echo, uint32_t echo_size, int) {
    Check(input_size==12 && echo_size==12 && input==echo,"native publication submits the same 12-byte packet");
    SubmittedPacket data{};
    std::memcpy(data.data(),input,data.size());
    submitted_packets.push_back(data);
}
static void ObserveSubmitted(uint32_t frame, source::Packet packet) noexcept {
    observed_packets.emplace_back(frame,std::bit_cast<SubmittedPacket>(packet));
}
static void CheckShadowFinalizer(unsigned char* image) {
    namespace forecast=NativeInputForecast;
    const auto native=reinterpret_cast<forecast::Finish>(image+0x850b0);
    uint32_t generator=0xd31c5e6b;
    const auto next_value=[&]{
        generator^=generator<<13;
        generator^=generator>>17;
        generator^=generator<<5;
        return generator;
    };
    for(unsigned n=0;n<4096;++n) {
        forecast::Work saved{};
        saved.current=next_value();
        saved.previous=next_value();
        saved.mask=next_value();
        if(n<128) {
            // Each possible held, pressed, released and idle bit, including
            // the three packet extension bits above the native history range.
            const auto key=uint32_t{1}<<(n%32);
            saved.current=(n&32) ? key : 0;
            saved.previous=(n&64) ? key : 0;
        }
        for(auto& value:saved.counters) {
            const auto random=next_value();
            value=random%4==0 ? UINT32_MAX : random;
        }
        auto copy=saved;
        native(&saved);
        forecast::FinalizeCopy(&copy);
        Check(std::memcmp(&saved,&copy,sizeof(copy))==0,
              "the shadow finalizer matches native zero-seeded edge handling and counter wraparound");
    }
    std::cout<<"ROLLBACK_SHADOW_FINALIZER_OK native_samples=4096\n";
}
static void RunPublicationOnly(unsigned char* image, size_t size,bool tag_basis=false) {
    constexpr auto Sampler = 0x84d90;
    constexpr auto FinalizerEnd = 0x85189;
    const std::vector<uint8_t> native_reader(image+Sampler,image+FinalizerEnd);
    const auto base=uintptr_t(image);
    Jump(image,0x85ac0,uintptr_t(&Mapped));
    Jump(image,0xaabc0,uintptr_t(&NativeFlags));
    Jump(image,0x538bf0,uintptr_t(&Copy));
    Jump(image,0x2e87d0,uintptr_t(&SubmitNative));
    Jump(image,0x2e8730,uintptr_t(&AcceptedByTitle));
    for (auto at : {0x2e8030,0x2e7a00}) Jump(image,at,uintptr_t(&Zero));
    CheckShadowFinalizer(image);

    struct Sample {
        std::array<uint8_t,0x820> sender_state{};
        std::array<uint8_t,0x400> reader{};
        std::array<uint8_t,12> map_packet{};
        std::vector<SubmittedPacket> native_packets;
        unsigned count{};
    };
    const auto map=reinterpret_cast<source::Mapped>(image+0x2e91c0);
    const auto update=reinterpret_cast<source::Update>(image+0x2e9200);
    const auto read=reinterpret_cast<NativeInputForecast::Finish>(image+Sampler);
    const auto run_title=[&](unsigned hz, bool publication_installed) {
        submitted_packets.clear();
        observed_packets.clear();
        Sample result;
        auto* sender=result.sender_state.data();
        auto* controller=result.reader.data();
        Put(sender,0x7d8,UINT32_MAX-40);
        Put(sender,0x7f0,1u);
        Put(controller,0xc,2);
        Put(controller,0x10,2);
        Put(controller,0x14,2);
        Put(controller,0x18,-1);
        const auto frame_count=hz*10;
        const auto live_epoch=publication_installed?source::live_input.Reset():0;
        for(unsigned n=0;n<frame_count;++n) {
            native_send_accepted=n%9!=6;
            const auto flags=n%4;
            command_flags=flags;
            next={0x00100000u | (1u<<(n%29)),uint8_t(n),uint8_t(n*7),uint8_t(n*11),uint8_t(n*31)};
            const auto frame=Get<uint32_t>(sender,0x7d8);
            const auto previously_observed=observed_packets.size();
            update(sender);
            Check(mapper_caller==base+0x2e9277,"real second mapper return address is retained");
            const bool observe=publication_installed && native_send_accepted;
            Check(observed_packets.size()==previously_observed+observe,
                  "observe each accepted native input once and skip blocked sends");
            if(observe) {
                Check(observed_packets.back()==std::pair{frame,submitted_packets.back()},
                      "accepted frame number and all twelve bytes match the native packet across retries");
                const auto input=source::live_input.Peek(live_epoch,frame);
                const auto expected=Get<source::Packet>(submitted_packets.back().data(),0).ToPad();
                Check(input&&input->pad==expected&&!source::live_input.Consume(live_epoch,frame+1)&&
                      source::live_input.Peek(live_epoch,frame)==input&&source::live_input.Consume(live_epoch,frame),
                      "live driver keeps the exact accepted packet until the matching tick advances");
            }
            Check(!source::live_input.Peek(live_epoch),"unaccepted packets do not enter the live queue");
            result.map_packet.fill(0x10);
            command_flags=flags;
            Check(map(nullptr,result.map_packet.data(),nullptr,nullptr,n+11)==flags &&
                  mapper_caller==base+0x2e91de &&
                  result.map_packet[8]==(0x10 | flags),"real first mapper and native flags are retained");
            Check(std::equal(result.map_packet.begin(),result.map_packet.begin()+8,submitted_packets.back().begin()) &&
                  submitted_packets.back()[8]==flags,"native packet mapping and finalization agree at both callsites");
            Put(controller,0x2c,n%11<6 ? UINT32_MAX : ~0x20u);
            Put(cache.data(),0x168+40,next);
            if(publication_installed) {
                // Shadow replays may bind different packets. The live reader must still use the title cache.
                source::TickInputs shadow({0,2},{Pad{0x100010},Pad{0x100040}});
                read(controller);
                Check(shadow.Valid() && shadow.Observed()==0,"the observer build never substitutes shadow packets");
            } else {
                read(controller);
            }
            result.count+=unsigned(native_send_accepted);
        }
        if(live_epoch){
            Check(!source::live_input.Failed(live_epoch),"accepted ordinals stay contiguous across wrap and retries");
            source::live_input.End(live_epoch);
        }
        result.native_packets=submitted_packets;
        Check(result.native_packets.size()==frame_count,"every native send attempt survives including retry");
        Check(Get<uint32_t>(sender,0x7d8)==(UINT32_MAX-40+result.count),"title sender advances only on success");
        Check(observed_packets.size()==(publication_installed?result.count:0),
              "only native-observed accepted updates publish");
        return result;
    };
    submitted_packets.reserve(600);
    observed_packets.reserve(600);
    const auto baseline30=run_title(30,false);
    const auto baseline60=run_title(60,false);
    source::PreparePublication(base,size,tag_basis);
    source::on_submitted=&ObserveSubmitted;
    std::ranges::sort(JStarsMods::plan.patches,{},&JStarsMods::Patch::rva);
    JStarsMods::Apply(base,size,{{base,size}});
    Check(JStarsMods::transaction.Count()==(tag_basis?3:2),"tag build covers both producers and never patches native controller sampling");
    Check(std::equal(native_reader.begin(),native_reader.end(),image+Sampler),
          "sampler, synchronized cache and native finalizer instructions are byte-identical");
    const auto observed30=run_title(30,true);
    const auto observed60=run_title(60,true);
    for(const auto& [control,observed] : {std::pair{&baseline30,&observed30},std::pair{&baseline60,&observed60}}) {
        Check(control->reader==observed->reader,"native controller history is byte-identical with observer enabled");
        Check(control->sender_state==observed->sender_state,"native sender frame and retry status are unaffected");
        Check(control->native_packets==observed->native_packets && control->map_packet==observed->map_packet,
              "native buttons, analog, flags and transmitted packet history are unchanged");
    }
    if(tag_basis){
        TagBasisWire::in_scope=[]() noexcept{return true;};
        static uint32_t owner_basis{};
        TagBasisWire::sample_local=[]() noexcept{return owner_basis;};
        for(unsigned hz:{30u,60u}){
            alignas(16) std::array<uint8_t,0x820> sender{};
            Put(sender.data(),0x7f0,1u);
            for(unsigned tick=0;tick<hz*4;++tick){
                constexpr std::array<std::array<float,2>,5> directions{{
                    {0.f,0.f},{1.f,0.f},{-1.f,0.f},{0.f,-1.f},{-.5f,.875f}}};
                const auto& d=directions[tick%directions.size()];
                owner_basis=TagBasisWire::Encode(d[0],d[1]);
                const auto vector=TagBasisWire::Decode(owner_basis);
                Check((owner_basis?std::array{d[0],0.f,d[1],0.f}:std::array{0.f,0.f,1.f,0.f})==vector,
                      "both roles reconstruct the same signed horizontal direction or shared fallback");
                next={uint32_t(0x900201+tick),uint8_t(tick),0x7f,0xfd,0x90};
                const auto flags=tick&3;
                command_flags=flags;
                native_send_accepted=tick%4!=0;
                SubmittedPacket prefill{};
                prefill[8]=0x70;
                map(nullptr,prefill.data(),nullptr,nullptr,tick+1);
                update(sender.data());
                auto regular=submitted_packets.back();
                if(native_send_accepted)Check(observed_packets.back().second==regular,
                    "the confirmed tape sees the native flag word including the heading bits");
                Check(TagBasisWire::Detach(prefill.data())==owner_basis && TagBasisWire::Detach(regular.data())==owner_basis,
                      "the title's real prefill and regular network submissions publish the sampled heading");
                Check(std::equal(prefill.begin(),prefill.begin()+8,regular.begin()) &&
                      prefill[8]==(0x70|flags) && regular[8]==flags &&
                      Get<uint32_t>(regular.data(),8)==flags,
                      "tag heading preserves native input, native flags and all synchronized button extensions");
            }
        }
        TagBasisWire::in_scope=nullptr;
        TagBasisWire::sample_local=nullptr;
        std::cout<<"TAG_BASIS_PUBLICATION_OK native_producers=2 rates=30,60 attempts=360\n";
    }
    source::on_submitted=nullptr;
    JStarsMods::transaction.Rollback();
    Put(cache.data(),0x168+40,uint32_t(0x40));
    std::cout<<"ROLLBACK_PUBLICATION_OK live_native_frames=900 rates=30,60 packets_unchanged=true native_reader_unpatched=true\n";
}
static void Run(unsigned char* image, size_t size) {
    auto base = uintptr_t(image);
    source::Prepare(base, size);
    NativeInputForecast::Prepare(base,size,30,[]{return predicting;});
    std::ranges::sort(JStarsMods::plan.patches, {}, &JStarsMods::Patch::rva);
    JStarsMods::Apply(base, size, {{base, size}});
    Jump(image, 0x85ac0, uintptr_t(&Mapped));
    Jump(image, 0xaabc0, uintptr_t(&NativeFlags));
    Jump(image, 0x538bf0, uintptr_t(&Copy));
    for (auto at : {0x2e87d0, 0x2e8730, 0x2e8030, 0x2e7a00}) Jump(image, at, uintptr_t(&Zero));
    const auto epoch = source::local.Begin();
    alignas(8) std::array<uint8_t, 16> packet{};
    next = {0x30100010u, 10, 63, 213, 87};
    auto map = reinterpret_cast<source::Mapped>(image + 0x2e91c0);
    auto publish = [&](uint32_t frame) {
        return map(nullptr, packet.data(), nullptr, nullptr, frame);
    };
    Check(publish(27) == 3 && packet[8] == 3 && mapper_caller == base + 0x2e91de,
          "native mapper side effects, Re:+ callsite and return preserved");
    const auto first = source::Packet{next,3}.ToPad();
    Check(source::local.Peek(epoch) == first, "local commands captured after mapping and before suppression");
    next = {0x40100020u, 13, 221, 19, 201};
    publish(27);
    alignas(16) std::array<uint8_t, 0x820> sender{};
    Put(sender.data(), 0x7d8, 28u);
    Put(sender.data(), 0x7f0, 1u);
    reinterpret_cast<source::Update>(image + 0x2e9200)(sender.data());
    Check(mapper_caller == base + 0x2e9277 && Get<int>(sender.data(), 0x800) == 1,
          "original second final publisher continues through network frame update");
    const auto other = source::Packet{next,3}.ToPad();
    Check(source::local.Consume(epoch) && source::local.Peek(epoch) == other,
          "same native tick retry cannot overwrite a short input");
    const auto stale = source::local.Ticket();
    source::local.End(epoch);
    const auto replacement = source::local.Begin();
    source::local.Publish(stale, 500, {next,3});
    Check(replacement != epoch && !source::local.Peek(replacement), "reused native room isolates queued input");
    // The two on-field humans occupy nonconsecutive slots. The title's
    // participant-to-cache permutation is deliberately opposite.
    Put(config.data(), 0xd0 + 2 * 0x94, 0);
    Put(config.data(), 0xd0, 2);
    alignas(16) std::array<std::array<uint8_t, 0x400>, 2> players{};
    for (unsigned p = 0; p < 2; ++p) {
        auto* state = players[p].data();
        Put(state, 0xc, 1 + 2 * p);
        Put(state, 0x10, p ? 0 : 2);
        Put(state, 0x14, 2);
        Put(state, 0x18, -1);
        Put(state, 0x2c, UINT32_MAX);
    }
    using Read = void (__attribute__((sysv_abi)) *)(void*);
    auto read = JStarsGuest::Cast<Read>(image + 0x84d90);
    auto word = [&](unsigned slot, unsigned field) { return Get<uint32_t>(players[slot].data(), field); };
    read(players[0].data());
    Check(word(0, 0x1c) == 0x10, "unmanaged native packet cache preserved");
    {
        source::TickInputs tick({2, 0}, {first, other});
        for (auto& player : players) read(player.data());
        Check(tick.Valid() && tick.Observed() == 3 && word(0, 0x1c) == first.buttons &&
              word(1, 0x1c) == other.buttons, "actual native route consumes the two canonical inputs by source");
        Check(word(0, 0x24) == (first.buttons & 0x1fffffefu), "native edge history advances");
        using Axis = float (__attribute__((sysv_abi)) *)(int);
        auto axis = JStarsGuest::Cast<Axis>(image + 0x343a0);
        Check(Get<float>(players[0].data(), 0x2e8) == axis(first.lx) &&
              Get<float>(players[1].data(), 0x2f4) == axis(other.ry), "synchronized axes use original title conversion");
        Put(players[0].data(), 0x2c, 0x10u);
        read(players[0].data());
        Check(word(0, 0x1c) == 0x10 && word(0, 0x28) == (first.buttons & 0x1fffffefu),
              "native allow mask and release edges still apply after substitution");
        std::jthread outsider([&] { read(players[1].data()); });
        outsider.join();
        Check(word(1, 0x1c) == 0x40, "outside simulation thread uses native cache");
        publish(29);
        Check(!source::local.Peek(replacement), "resimulating a tick does not publish new physical input");
        Put(players[1].data(), 0x10, 1);
        read(players[1].data());
        Check(!tick.Valid() && word(1, 0x1c) == 0x20, "unexpected network participant invalidates the tick");
    }
    source::local.End(replacement);
    ForecastChecks(image);
    Put(config.data(), 0xd0 + 2 * 0x94, 2);
    Put(config.data(), 0xd0, 0);
    JStarsMods::transaction.Rollback();
}
}
