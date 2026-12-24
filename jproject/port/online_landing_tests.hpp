// SPDX-License-Identifier: GPL-2.0-or-later
// Part of the native landing fixture. It provides the original grounded flag
// reader at 0x608d0. Substitute roster lookups and the transition sink only.
#pragma once
#include "jstars_guest.hpp"
namespace OnlineLandingTest {
using namespace JStarsMotionProbe;
struct Fighter {
    alignas(16) std::array<unsigned char, 0xc00> actor{};
    alignas(16) std::array<unsigned char, 0x960> model{};
    alignas(16) std::array<unsigned char, 0x300> input{};
    alignas(16) std::array<unsigned char, 0x100> context{}, physics{};
    int accepted{}, destination{};
    bool admit{true};
};
inline std::array<Fighter, 4> fighters;
inline std::array<uint64_t, 4> groups, edges;
inline std::array<unsigned char, 0xa0> manager;
inline int __attribute__((sysv_abi)) Goku(int) { return 7; }
inline const void* __attribute__((sysv_abi)) Input(int id) { return fighters.at(id).input.data(); }
inline int __attribute__((sysv_abi)) Character(int) { return 4; }
inline const void* __attribute__((sysv_abi)) Part(const void*, int id, int slot) {
    auto& f = fighters.at(id);
    return slot == 9 ? f.physics.data() : slot == 3 ? f.model.data() : nullptr;
}
inline const void* __attribute__((sysv_abi)) ActionRow(const void* resource, int group) {
    static constexpr int rows[] = {0, 45, 23, 35};
    for (const auto& f : fighters) {
        if (resource == f.model.data() + 0x6e0 && !f.admit) return nullptr;
    }
    return &rows[group];
}
inline void __attribute__((sysv_abi)) Dispatch(void* runner, const void* edge) {
    for (auto& f : fighters) if (runner == f.model.data() + 0x6d0) {
        f.destination = Field<uint8_t>(edge, 0) == 2 ? 23 : 35;
        ++f.accepted;
        // Native transitions may synchronously revisit motion.
        if (JStarsGalleryReplayInput::SimulatedOnline() && f.accepted == 1) CancelAerialGroundChain(f.actor.data());
        return;
    }
}
inline void Setup(int id, int route, int hz) {
    auto& f = fighters[id];
    f = {};
    Write(f.actor.data(), 8, id);
    Write(f.actor.data(), 0x158, 150);
    Write(f.actor.data(), 0x16c, -1);
    Write(f.actor.data(), 0xbe4, 1.f / hz);
    Write(f.model.data(), 0, guest_base + 0x7b1340);
    Write(f.model.data(), 0x594, 45);
    auto* runner = f.model.data() + 0x6d0;
    auto* resource = runner + 0x10;
    Write(runner, 0xd0, f.context.data());
    Write(runner, 0xe0, 1);
    Write(resource, 0x10, groups.data());
    Write(resource, 0x18, uint32_t{8});
    Write(resource, 0x20, edges.data());
    Write(resource, 0x28, uint32_t{4});
    Write(f.context.data(), 0, guest_base + 0x7aee40);
    Write(f.context.data(), 8, id);
    Write(f.context.data(), 0x30, resource);
    Write(runner, 0, guest_base + 0x7aedd0);
    Write(f.physics.data(), 0, guest_base + 0x7b1780);
    f.physics[0x80] = 4;
    Write(f.input.data(), 0, guest_base + 0x7b1e20);
    Write(f.input.data(), 0x20c, id);
    Write(f.input.data(), 0x214, route);
}
inline void Tick(int id, int action, uint32_t buttons) {
    auto& f = fighters[id];
    Write(f.input.data(), 0x21c, buttons);
    Write(f.actor.data(), 0xb4, action);
    CancelAerialGroundChain(f.actor.data());
}
namespace Gallery=JStarsGalleryReplayInput;
struct LandingTape {
    std::array<uint8_t,8> face{};
    size_t written{},read{};
    bool playing{},online{},mismatch{};
};
inline LandingTape landing_tape;
inline bool Playing() noexcept { return landing_tape.playing; }
inline bool RecordedOnline() noexcept { return landing_tape.online; }
inline Gallery::Role RecordedRole(int actor) noexcept {
    return actor==0?Gallery::Role{landing_tape.online?2:1,0}:Gallery::Role{3,-1};
}
inline void Record(int actor,Gallery::Signal signal,uint8_t detail,uint8_t value) noexcept {
    auto& tape=landing_tape;
    if(actor==0 && signal==Gallery::Signal::LandingFace && !detail && tape.written<tape.face.size())
        tape.face[tape.written++]=value;
    else tape.mismatch=true;
}
inline uint8_t Play(int actor,Gallery::Signal signal,uint8_t detail) noexcept {
    auto& tape=landing_tape;
    if(actor==0 && signal==Gallery::Signal::LandingFace && !detail && tape.read<tape.written)
        return tape.face[tape.read++];
    tape.mismatch=true;
    return 0;
}
inline void CheckGalleryLanding(int hz) {
    JStarsNetworkInput::SelectBattleMode(0);
    Setup(0,1,hz);
    offline_landings[0]={};
    landing_tape={};
    Gallery::playback=&Playing;
    Gallery::playback_online=&RecordedOnline;
    Gallery::read_role=&RecordedRole;
    Gallery::read_signal=&Play;
    Gallery::write_signal=&Record;
    ObserveLandingPad(0,0);
    Tick(0,45,0);
    ObserveLandingPad(0,0x1000);
    Tick(0,0,0);
    Check(fighters[0].accepted==1 && fighters[0].destination==35 &&
          landing_tape.written==2 && landing_tape.face[0]==0 && landing_tape.face[1]==2,
          "the live local recording observes the consumed Triangle landing edge");
    landing_tape.playing=true;
    Setup(0,4,hz);
    offline_landings[0]={};
    ObserveLandingPad(0,0);
    Tick(0,45,0);
    ObserveLandingPad(0,0x8000);
    Tick(0,0,0);
    Check(fighters[0].accepted==1 && fighters[0].destination==35 && !landing_tape.mismatch &&
          landing_tape.read==landing_tape.written,
          "Gallery route 4 repeats the recorded Triangle despite a physical Square press");

    // Online playback derives the choice from synchronized battle commands.
    // Its own worker history remains active with native network routing off.
    landing_tape.online=true;
    Setup(0,4,hz);
    ResetOnlineLandings();
    Tick(0,45,0);
    std::thread([] { Tick(0,0,1u<<4); }).join();
    Check(!JStarsNetworkInput::enabled && fighters[0].accepted==1 && fighters[0].destination==23 &&
          !landing_tape.mismatch && landing_tape.read==landing_tape.written,
          "Gallery online playback uses committed Square across workers without physical edges or live transport");
    Gallery::playback=nullptr;
    Gallery::playback_online=nullptr;
    Gallery::read_role=nullptr;
    Gallery::read_signal=nullptr;
    Gallery::write_signal=nullptr;
}
inline unsigned char* queued_runner{};
inline int __attribute__((sysv_abi)) AcceptGokuCommand(void* runner, const int* transition) {
    Check(runner == queued_runner && (transition[0] == 27 || transition[0] == 1),
          "ground cancel originates from Goku's native aerial or standing command group");
    return 1;
}
inline void __attribute__((sysv_abi)) QueueGokuCommand(void* runner) {
    Check(runner == queued_runner, "Goku's native transition queues on the same command runner");
}

inline void CheckGoku(unsigned char* image, const void* commands) {
    guest_base = reinterpret_cast<uintptr_t>(image);
    fast_r2_animations = true;
    CallLocal(image + 0x3b7d0, JStarsGuest::Address(&Input));
    CallLocal(image + 0x3cd40, JStarsGuest::Address(&Goku));
    CallLocal(image + 0x8b0e0, JStarsGuest::Address(&Part));
    Write(image, 0x7e5bb8, manager.data());
    Write(manager.data(), 0x98, 8);
    Write(image, 0x7aedd0 + 0x40, JStarsGuest::Address(&AcceptGokuCommand));
    Write(image, 0x7aedd0 + 0x38, JStarsGuest::Address(&QueueGokuCommand));
    using Parse = void (__attribute__((sysv_abi)) *)(void*, const void*);
    using Row = const void* (__attribute__((sysv_abi)) *)(const void*, int);

    for (int hz : {30, 60}) for (int route : {1, 2}) for (bool triangle : {false, true}) {
        JStarsNetworkInput::connection_online = true;
        JStarsNetworkInput::SelectBattleMode(route == 2 ? 2 : 0);
        Setup(0, route, hz);
        ResetOnlineLandings();
        offline_landings[0] = {};
        auto& fighter = fighters[0];
        auto* runner = fighter.model.data() + 0x6d0;
        auto* resource = runner + 0x10;
        queued_runner = runner;
        JStarsGuest::Cast<Parse>(guest_base + 0x89090)(resource, commands);
        Write(runner, 0xe0, 27);
        Write(fighter.model.data(), 0x594, 46);
        Write(fighter.actor.data(), 0x158, 34);
        Write(fighter.actor.data(), 0x16c, 0);
        ObserveLandingPad(0, 0);

        fighter.physics[0x80] = 0;
        Tick(0, 46, 0);
        Check(!Field<const void*>(runner, 0xe8), "Goku cannot cancel in the air");
        fighter.physics[0x80] = 4;
        if (route == 1) ObserveLandingPad(0, triangle ? 0x1000 : 0x8000);
        Tick(0, 46, triangle ? 1u << 5 : 1u << 4);
        Check(!Field<const void*>(runner, 0xe8), "first grounded tick still renders the native landing");
        if (triangle) {
            Write(runner, 0xe0, 1);
            Write(fighter.model.data(), 0x594, 0);
        }
        Tick(0, triangle ? 0 : 46, 0);
        const auto* edge = Field<const void*>(runner, 0xe8);
        Check(edge && (Field<uint8_t>(runner, 8) & 1), "native runner queued the buffered landing cancel");
        const auto* action = JStarsGuest::Cast<Row>(guest_base + 0x89340)(resource, Field<uint8_t>(edge, 0));
        Check(action && Field<int>(action, 0) == (triangle ? 35 : 23) &&
              Field<uint8_t>(edge, 1) == (triangle ? 1 : 0),
              "Goku Air Square enters the authored standing Triangle or Square");
    }
    JStarsNetworkInput::SelectBattleMode(0);
}

inline void Run(unsigned char* image) {
    guest_base = reinterpret_cast<uintptr_t>(image);
    fast_r2_animations = true;
    CallLocal(image + 0x3b7d0, JStarsGuest::Address(&Input));
    CallLocal(image + 0x3cd40, JStarsGuest::Address(&Character));
    CallLocal(image + 0x8b0e0, JStarsGuest::Address(&Part));
    CallLocal(image + 0x89340, JStarsGuest::Address(&ActionRow));
    CallLocal(image + 0x89ac0, JStarsGuest::Address(&Dispatch));
    Write(image, 0x7e5bb8, manager.data());
    Write(manager.data(), 0x98, 8);
    groups[1] = 1ull | (2ull << 48);
    edges[0] = 2ull | (0xffffull << 16);
    edges[1] = 3ull | (0xffffull << 16);
    JStarsNetworkInput::connection_online = true;
    Check(JStarsNetworkInput::RegisterBattleReset(&ResetOnlineLandings), "landing reset registered");
    for (const auto hz : {30, 60}) {
        // Original TLS loses a one-tick landing window on another worker.
        JStarsNetworkInput::SelectBattleMode(0);
        Setup(0, 1, hz);
        ObserveLandingPad(0, 0);
        Tick(0, 23, 0);
        Tick(0, 45, 0);
        std::thread([&] { Tick(0, 0, 0); ObserveLandingPad(0, 0x8000); Tick(0, 0, 0); }).join();
        Check(fighters[0].accepted == 0, "TLS negative control lost its cross-worker landing window");
        ObserveLandingPad(0, 0);
        Tick(0, 45, 0); ObserveLandingPad(0, 0x8000); Tick(0, 0, 0);
        Check(fighters[0].accepted == 1, "same-worker physical edge still dispatches the native transition");

        JStarsNetworkInput::SelectBattleMode(2);
        for (int id : {0, 2}) Setup(id, id == 0 ? 1 : 2, hz);
        Tick(0, 45, 0); Tick(2, 45, 0);
        std::thread([] {
            ObserveLandingPad(0, 0); ObserveLandingPad(0, 0x8000);
            Tick(2, 0, 0);
            Tick(0, 0, 1u << 4);
            Tick(0, 0, 1u << 4);
        }).join();
        Check(fighters[0].accepted == 1 && fighters[0].destination == 23,
              "migrating local fighter's synchronized Square dispatched once, including reentry");
        Check(fighters[2].accepted == 0, "other actor and physical edges did not trigger remote fighter");
        fighters[2].admit = false;
        Tick(2, 0, 1u << 5);
        Check(fighters[2].accepted == 0, "rejected native transition was not reported as accepted");
        fighters[2].admit = true;
        std::thread([] { Tick(2, 0, 0); }).join();
        Check(fighters[2].accepted == 1 && fighters[2].destination == 35,
              "migrating remote fighter retried buffered Triangle through its own transition");
        JStarsNetworkInput::SelectBattleMode(2);
        Tick(0, 45, 0);
        JStarsNetworkInput::SelectBattleMode(2);
        Tick(0, 0, 1u << 4);
        Check(fighters[0].accepted == 1, "same-address rematch cannot resume the old cancel");
        CheckGalleryLanding(hz);
    }
}
}
