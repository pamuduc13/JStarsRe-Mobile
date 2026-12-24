// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "rollback_hosted_commands.hpp"

namespace JStarsRollback {
inline void* __attribute__((sysv_abi)) FixtureCommandCopy(void* dst,const void* src,size_t n) {
    return std::memcpy(dst,src,n);
}
inline int CheckNativeCommandRoom(const HostedBattleRoom& room,const JStarsMods::Json& fixture) {
    namespace Asm=JStarsRollbackWorkerHooks::Detail;
    namespace F=NativeInputForecast;
    using Time=JStarsGameplay::Clock;
    using namespace std::chrono_literals;
    // Accept only this build's original, audited counter function in the
    // headless entry point. The client archive contains no game code.
    auto bytes=JStarsMods::Hex(fixture.at("finalizer").get<std::string>());
    auto expected=JStarsMods::Hex("4c249814738866e4a65de351d87aa1bc5f2285773f438c2e26667b2377d6c469");
    std::array<uint8_t,32> digest{};
    if(bytes.size()!=217 || BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,bytes.data(),217,
        digest.data(),32)<0 || !std::equal(expected.begin(),expected.end(),digest.begin()))return 1;
    const int32_t offset=217-0x21;
    std::memcpy(bytes.data()+0x1d,&offset,4);
    bytes.resize(217+Asm::JumpSize);
    Asm::WriteJump(bytes.data()+217,uintptr_t(&FixtureCommandCopy));
    auto executable=Asm::SealCode(bytes);
    const auto native_finalize=reinterpret_cast<F::Finish>(executable.get());
    std::atomic<uint64_t> remote{};
    HostedCommands::Match match(room,remote);
    HostedCommands::CommandWorld reference(native_finalize);
    using Commands=std::array<uint32_t,2>;
    const auto recorded=fixture.at("commands").get<std::vector<Commands>>();
    auto end=recorded.size();
    const unsigned rate=room.Rate(),role=room.LocalSlot();
    if(end!=rate*2)return 1;
    for(auto row:recorded)reference.Step({Pad{row[0]},Pad{row[1]}});
    auto now=Time::now(),next=now+(role?85ms:0ms);
    const auto deadline=now+18s;
    unsigned emitted=0;
    Time::time_point done{};
    while((now=Time::now())<deadline) {
        if(now>=next && emitted<end) {
            const Pad p{recorded[emitted][role]};
            if(!match.Submit(emitted,NativeCommands::Packet::From(p)))return 1;
            ++emitted;
            next=now+std::chrono::microseconds(1000000/rate);
        } else if(emitted && !match.Poll())return 1;
        const auto& peer=match.Peer();
        if(match.Committed()==end && !peer.PendingInputs() && peer.VerifiedThrough()==end) {
            auto actual=match.World().Save();
            if(actual!=reference.Save() || uint32_t(remote.load())!=recorded.back()[1-role])return 1;
            if(done==Time::time_point{})done=now;
            if(now-done>450ms) {
                std::printf("JRE_ROLLBACK_PEER hz=%u role=%u committed=%llu replays=%llu checksum=%016llx verified=%llu native_command_world=1\n",
                    rate,role,match.Committed(),peer.Simulation()->ReplayedFrames(),Checksum(actual),peer.VerifiedThrough());
                return 0;
            }
        }
        std::this_thread::sleep_for(1ms);
    }
    return 1;
}
}
