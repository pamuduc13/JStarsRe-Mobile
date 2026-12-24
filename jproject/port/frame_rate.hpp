// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "mods.hpp"
#include <atomic>

namespace JStarsRate {
// ELF virtual offsets, admitted only after the existing title/version/SHA gate.
// No clock virtualization: audio and kernel time retain real time.
inline int mode=30;
inline std::atomic<bool> movie_active{false};
inline std::atomic<uintptr_t> module_base{0};
inline JStarsMods::Patch AuthoredDurationCall(const char* owner,size_t rva,const char* expected){
    // Authored frame counts remain in the title's original 30 Hz units. This
    // helper changes only an audited CALL target, retaining the guest ABI.
    auto bytes=JStarsMods::Hex("e800000000");
    const int32_t displacement=static_cast<int32_t>(0x404311-rva-5);
    std::memcpy(bytes.data()+1,&displacement,4);
    return {owner,rva,JStarsMods::Hex(expected),std::move(bytes)};
}
inline std::vector<JStarsMods::Patch> Patches(int rate){
    using namespace JStarsMods;
    Require(rate==30||rate==60,"frame rate must be 30 or 60");
    if(rate==30)return {};
    return {
        // Authored keyframe sampler: elapsed update count is doubled for the
        // original 30 Hz loop (18ec8 -> 2f2cb0 -> 18ecd). At 60 Hz use it once.
        {"builtin-fps60:keyframe-units",0x18ecd,Hex("c5fa58c0"),Hex("c5f828c0")},
        // Script callback 26450 compares an authored frame threshold with
        // elapsed seconds * Hz. Keep its conversion basis at the original 30,
        // independently of the live update rate; its comparison modes stay intact.
        {"builtin-fps60:script-frame-basis",0x26476,Hex("e8d5de3d00"),Hex("e896de3d00")},
        // Reaction/event durations: raw authored counts, not update deltas.
        // 34be0 -> 34b30 -> actor+dc/e8 -> 2c040 -> seconds+ad4/ad8.
        // The countdown consumers keep using the live seconds step at +be4.
        AuthoredDurationCall("builtin-fps60:authored-duration-reaction-a",0x2bd55,"e8f6853d00"),
        AuthoredDurationCall("builtin-fps60:authored-duration-motion",0x2c441,"e80a7f3d00"),
        AuthoredDurationCall("builtin-fps60:authored-duration-state",0x2c469,"e8e27e3d00"),
        AuthoredDurationCall("builtin-fps60:authored-duration-reaction-b",0x2da09,"e842693d00"),
        AuthoredDurationCall("builtin-fps60:authored-duration-event-a",0x30111,"e83a423d00"),
        AuthoredDurationCall("builtin-fps60:authored-duration-event-b",0x30159,"e8f2413d00"),
        // Timed-ID registry: callers pass signed short data fields unchanged.
        // Negative duration still retains the original indefinite-entry branch.
        AuthoredDurationCall("builtin-fps60:authored-duration-id",0x33b81,"e8ca073d00"),
        // Two-stage state window: raw data counts from 57330 (+c/+10) and
        // 5d580/5bb64 (signed16 +28/+2a). Preserve authored duration, including
        // restart. The two live-step getters 348b6/348d8 remain unchanged.
        // Predicate 34990 feeds state selector 13; exact gameplay role unverified.
        AuthoredDurationCall("builtin-fps60:state-window-delay",0x3481d,"e82efb3c00"),
        AuthoredDurationCall("builtin-fps60:state-window-restart",0x3486e,"e8ddfa3c00"),
        AuthoredDurationCall("builtin-fps60:state-window-duration",0x34914,"e837fa3c00"),
        // Experimental action-entry correction: 512a0 commits a new action,
        // then 51c40 advances its selector script once BEFORE recursively
        // arbitrating queued transitions. This is a per-entry sample, not a
        // recurring simulation tick. Retain the original scale/30 advance;
        // recurring script calls 51069/510c0/511c9/51219 remain scale/liveHz.
        // Hypothesis for rapid-chain misses; Naruto gameplay is unverified.
        AuthoredDurationCall("builtin-fps60:action-entry-sample",0x51cc7,"e884263b00"),
        // Character action records: signed16 activation delay, signed8 active
        // duration. Live updates in 649b0 remain scale/Hz; <=0 duration retains
        // the original untimed mode. These clocks are separate from reactions.
        AuthoredDurationCall("builtin-fps60:attack-window-delay",0x657be,"e88deb3900"),
        AuthoredDurationCall("builtin-fps60:attack-window-lifetime",0x65809,"e842eb3900"),
        // The synchronized L1 hold counter uses input update ticks. Keep the
        // unlock and held-button reacquire gates on the same 30 FPS duration.
        {"builtin-fps60:lock-hold-release",0x691a3,Hex("83f809"),Hex("83f813")},
        {"builtin-fps60:lock-hold-reacquire",0x69245,Hex("83f809"),Hex("83f813")},
        // Five delayed child entries in the shared 0xe8-byte projectile table.
        // 7f3d0 compares these seconds thresholds with the live timer; keep
        // the update delta, collision checks and seconds-based expiry native.
        AuthoredDurationCall("builtin-fps60:projectile-stage-delay-1",0x7e835,"e8165b3800"),
        AuthoredDurationCall("builtin-fps60:projectile-stage-delay-2",0x7e871,"e8da5a3800"),
        AuthoredDurationCall("builtin-fps60:projectile-stage-delay-3",0x7e8b0,"e89b5a3800"),
        AuthoredDurationCall("builtin-fps60:projectile-stage-delay-4",0x7e8ef,"e85c5a3800"),
        AuthoredDurationCall("builtin-fps60:projectile-stage-delay-5",0x7e931,"e81a5a3800"),
        // The projectile's +250 is authored travel per original update.
        // The effect server integrates the resulting speed once per update.
        // Convert authored travel to the effect server's per-tick step.
        // The helper uses the existing 0.5 at 578eb0 and tail-calls 245150.
        {"builtin-fps60:projectile-travel-step",0x7efb7,Hex("e894611c00"),Hex("e895240000")},
        // Ballistic projectiles feed the effect's last displacement back into
        // the speed calculation. Convert that displacement to authored units
        // before adding gravity, then let the normal publisher convert it back.
        // The gravity increment keeps its native live-Hz divisor at 0x7f656.
        {"builtin-fps60:projectile-ballistic-feedback",0x7f6da,Hex("c5f8298570ffffff"),Hex("e802310000909090")},
        {"builtin-fps60:projectile-travel-helper",0x81451,Hex("6666666666662e0f1f840000000000"),Hex("c5fa5905577a4f00e9f23c1c009090")},
        {"builtin-fps60:projectile-ballistic-helper",0x827e1,Hex("6666666666662e0f1f840000000000"),Hex("c5f858c0c5f8298570ffffffc39090")},
        // Main initialization calls the engine's shared integer/float Hz setter.
        {"builtin-fps60:engine-rate",0x1e01b1,Hex("bf1e000000"),Hex("bf3c000000")},
        // Read the same live rate the game uses for timing. The helper sets
        // ESI to 1 at 60 Hz or 2 at 30 Hz and leaves the vtable in RAX intact.
        {"builtin-fps60:live-flip-interval",0x1e158a,Hex("be02000000"),Hex("e8120e0000")},
        {"builtin-fps60:live-flip-interval-leaf",0x1e23a1,Hex("6666666666662e0f1f840000000000"),
            Hex("31f6803d1a655c003c83d601c39090")},
        // The shared model expression update advances LIPS cues by two
        // 60 Hz units per call at 30 FPS. The 60 FPS caller consumes one.
        // Give the jaw envelope the same decay over two half-duration updates.
        {"builtin-fps60:speech-cue-step",0x1e6881,Hex("c5fa580553e23800"),Hex("c5fa580577e23800")},
        {"builtin-fps60:speech-envelope-weight",0x1e6977,Hex("c5fa59057de13800"),Hex("c5fa590532030000")},
        {"builtin-fps60:speech-envelope-constant",0x1e6cb1,Hex("6666666666662e0f1f840000000000"),
            Hex("8f36d83d9090909090909090909090")}, // 1 - sqrt(1 - 0.2)
        // Model animation uses authored frames, not the shared seconds step.
        // 325ca0 advances record+8 by record+10, preserving previous+0xc and
        // loop/end signals. Scale only the consumed increment, never the stored
        // playback speed (which callers reuse). These two post-RET NOP regions
        // form a leaf helper; it changes only XMM2, as the replaced VADDSS did.
        // No host ABI call, GPR/flags change, or permanent executable edit.
        {"builtin-fps60:model-step-load",0x324381,Hex("6666666666662e0f1f840000000000"),Hex("c5fa10541010eb0890909090909090")},
        {"builtin-fps60:model-step-scale",0x324391,Hex("6666666666662e0f1f840000000000"),Hex("c5ea591533392600c5f258d2c39090")},
        {"builtin-fps60:model-frame-step",0x325ce6,Hex("c5f258541010"),Hex("e896e6ffff90")},
        // Verified 15-byte alignment NOP after RET at 404310, before 404320.
        // Leaf SysV helper: float 30 in XMM0; no stack or nonvolatile registers.
        {"builtin-fps60:authored-rate-leaf",0x404311,Hex("6666666666662e0f1f840000000000"),Hex("b80000f041c5f96ec0c39090909090")},
        // One verified RIP consumer: 2fa15c adds caller scale * 1/30 to
        // object+0x160. This path bypasses the engine Hz getter.
        {"builtin-fps60:scaled-timeline-step",0x585c08,Hex("8988083d"),Hex("8988883c")},
    };
}
inline void Configure(int rate){
    auto builtins=Patches(rate);mode=rate;
    auto& p=JStarsMods::plan.patches;p.insert(p.end(),builtins.begin(),builtins.end());
    std::sort(p.begin(),p.end(),[](auto&a,auto&b){return a.rva<b.rva;});
    for(size_t i=1;i<p.size();++i)JStarsMods::Require(p[i-1].rva+p[i-1].before.size()<=p[i].rva,"mod conflicts with selected frame-rate mode");
    if(rate==60)JStarsMods::plan.order.push_back("builtin-fps60-experimental");
}
inline void Loaded(uintptr_t base,size_t size){
    // Called after the atomic patch transaction, before guest entry. Includes BSS.
    JStarsMods::Require(size>=0x81f37c&&base<=UINTPTR_MAX-size,"timing diagnostics outside module");
    module_base.store(base,std::memory_order_release);
}
// Historical field name vblank_ticks is retained for diagnostic compatibility.
// 433f7e increments it by the requested frame interval for every native frame;
// it is NOT a separately sampled VideoOut/hardware vblank clock.
struct Snapshot {float engine_hz{};uint32_t integer_hz{},outer_loops{},vblank_ticks{},last_interval{};};
inline bool Sample(Snapshot& s){
    auto base=module_base.load(std::memory_order_acquire);if(!base)return false;
    SIZE_T got{};uint32_t rate[2]{},loop[3]{};
    // OS checked read avoids unchecked dereferences and C++ typed aliasing of
    // memory written by native guest code. Counters are observational snapshots,
    // not an atomic simulation state or proof of combat/pixel correctness.
    if(!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(base+0x7a88c0),rate,sizeof(rate),&got)||got!=sizeof(rate))return false;
    if(!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(base+0x81f370),loop,sizeof(loop),&got)||got!=sizeof(loop))return false;
    std::memcpy(&s.engine_hz,&rate[0],4);s.integer_hz=rate[1];s.outer_loops=loop[0];s.vblank_ticks=loop[1];s.last_interval=loop[2];return true;
}
}
