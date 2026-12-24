// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "replus_motion_probe.hpp"
#include "frame_rate.hpp"
#include <atomic>

namespace JStarsFriezaCharge {
inline JStarsTraining::EntryHook effect_start, effect_update;
inline constexpr size_t asset_size = 0x1f770;
inline constexpr uint64_t asset_fingerprint = 0xd17ed58df4d157b2;
inline constexpr size_t death_ball_size = 98880;
inline constexpr uint64_t death_ball_fingerprint = 0x500bdc6ecd732d9d;
inline constexpr size_t lucky_star_size=121632;
inline constexpr uint64_t lucky_star_fingerprint=0xdffdde84b0746b6e;
inline constexpr float LuckyStarPlaybackScale(uint64_t fingerprint,int rate,float scale){
    return rate==60 && fingerprint==lucky_star_fingerprint?scale*.5f:scale;
}

inline constexpr float DeathBallPlaybackScale(uint64_t fingerprint, int rate, float scale) {
    return rate == 60 && fingerprint == death_ball_fingerprint ? scale * .5f : scale;
}
using Effect = std::array<unsigned char, asset_size>;
using Color = std::array<float, 3>;
struct ClockIdentity {const void* instance{};const unsigned char* asset{};int kind{};uint64_t generation{};};
inline thread_local std::array<ClockIdentity,128> clock_identities;
inline std::array<std::atomic<uint64_t>,128> clock_generations;
inline size_t ClockSlotIndex(const void* instance){return (reinterpret_cast<uintptr_t>(instance)>>4)%clock_identities.size();}
inline ClockIdentity& ClockSlot(const void* instance){return clock_identities[ClockSlotIndex(instance)];}
inline void InvalidateClock(const void* instance){
    clock_generations[ClockSlotIndex(instance)].fetch_add(1,std::memory_order_relaxed);
    ClockSlot(instance)={};
}

inline void Recolor(Effect& effect) {
    // Frieza's authored charge-loop emitters share these three color keys.
    // Leave the fourth component (alpha), textures and timing untouched.
    constexpr std::array<Color, 3> colors{{
        {101.f, 22.f, 73.f}, {128.f, 101.f, 119.f}, {82.f, 10.f, 65.f}
    }};
    for (size_t emitter = 0x9330; emitter <= 0x10a30; emitter += 0x770)
        for (size_t key = 0; key < colors.size(); ++key)
            std::memcpy(effect.data() + emitter + key * 0x60, colors[key].data(), sizeof(Color));
    constexpr Color bright{236.f, 61.f, 183.f};
    for (const size_t offset : {0x4630, 0x4690, 0x46f0, 0x4d40, 0x4da0, 0x4e00, 0x5510,
                               0x5cd0, 0x63d0, 0x7720, 0x1b280, 0x1b930, 0x1bfe0, 0x1c690,
                               0x1cd40, 0x1d3f0, 0x1e260, 0x1e9c0})
        std::memcpy(effect.data() + offset, bright.data(), sizeof(Color));
}

inline bool Readable(const unsigned char* data, size_t length) {
    const auto begin = reinterpret_cast<uintptr_t>(data);
    if (!begin || length > UINTPTR_MAX - begin) return false;
    const auto end = begin + length;
    for (auto address = begin; address < end;) {
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof(region)) ||
            region.State != MEM_COMMIT || (region.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
            (region.Protect & 0xff) == PAGE_EXECUTE) return false;
        address = reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize;
    }
    return true;
}

inline int __attribute__((sysv_abi)) Start(void* instance, const unsigned char* effect,
                                          void* textures, void* alternate_textures,
                                          void* resources, void* state, int flags, float scale) {
    using StartEffect = int (__attribute__((sysv_abi)) *)(void*, const unsigned char*, void*, void*,
                                                         void*, void*, int, float);
    // A native instance can be recycled after unloading a stage. Invalidate
    // its identity at the real lifetime boundary rather than caching addresses
    // permanently, or hashing a 120 KB asset on every effect update.
    InvalidateClock(instance);
    // Check the Frieza burning bank before substituting a process-lifetime copy.
    // The engine keeps pointers into the resource while each effect plays.
    if (JStarsMotionProbe::fast_r2_animations &&
        Readable(effect, 12) && std::memcmp(effect, "EEDX204\0\x01\x00\x04\x06", 12) == 0 &&
        Readable(effect, asset_size) &&
        JStarsMotionProbe::SaikiAssetFingerprint(effect, asset_size) == asset_fingerprint) {
        alignas(16) static const Effect tinted = [effect] {
            Effect copy;
            std::memcpy(copy.data(), effect, copy.size());
            Recolor(copy);
            return copy;
        }();
        effect = tinted.data();
        JStarsLatency::Record("frieza_charge_fuchsia", 8, 0xca2c92, 0);
    }
    return JStarsGuest::Cast<StartEffect>(effect_start.Original())(
        instance, effect, textures, alternate_textures, resources, state, flags, scale);
}

inline void __attribute__((sysv_abi)) Update(void* instance, float step) {
    using Tick = void (__attribute__((sysv_abi)) *)(void*, float);
    const auto effect = JStarsMotionProbe::Field<const unsigned char*>(instance, 8);
    // Read the bank used by the actual effect update. Native callers can
    // replace instance+a4 after Start, so correct the consumed delta here.
    auto& identity=ClockSlot(instance);
    const auto generation=clock_generations[ClockSlotIndex(instance)].load(std::memory_order_relaxed);
    if(identity.instance!=instance || identity.asset!=effect || identity.generation!=generation){
        identity={instance,effect,0,generation};
        if(effect && std::memcmp(effect,"EEDX204\0\x01\x02\x08\x04",12)==0 && Readable(effect,death_ball_size) &&
           JStarsMotionProbe::SaikiAssetFingerprint(effect,death_ball_size)==death_ball_fingerprint)identity.kind=1;
        else if(effect && std::memcmp(effect,"EEDX204\0\x0e\x01\x08\x04",12)==0 && Readable(effect,lucky_star_size) &&
           JStarsMotionProbe::SaikiAssetFingerprint(effect,lucky_star_size)==lucky_star_fingerprint)identity.kind=2;
    }
    if (identity.kind==1) {
        step = DeathBallPlaybackScale(death_ball_fingerprint, JStarsRate::mode, step);
        static std::atomic<bool> reported{};
        if (!reported.load(std::memory_order_relaxed) && !reported.exchange(true,std::memory_order_relaxed)) {
            std::fputs("JSTARS_FRIEZA_DEATH_BALL update clock corrected\n", stderr);
        }
    }
    // Luckyman's skill_037_01 is the paired star/UFO timeline, distinct from
    // his beam, punch, and other characters' effects. Its authored frame clock
    // must advance once per original 30 Hz frame, while collision keeps 60 Hz.
    if(identity.kind==2)
        step=LuckyStarPlaybackScale(lucky_star_fingerprint,JStarsRate::mode,step);
    JStarsGuest::Cast<Tick>(effect_update.Original())(instance, step);
}

inline void Prepare(uintptr_t base, size_t size) {
    auto patch = effect_start.Prepare(base, size, 0x420ae0,
        JStarsMods::Hex("554889e54157415641554154534883ec28"),
        JStarsGuest::Address(&Start));
    patch.owner = "builtin:frieza-effect-clock-and-charge";
    JStarsMods::plan.patches.push_back(std::move(patch));
    if (JStarsRate::mode == 60) {
        auto tick = effect_update.Prepare(base, size, 0x248a70,
            JStarsMods::Hex("554889e54157415653504989fe418b4628"),
            JStarsGuest::Address(&Update));
        tick.owner = "builtin-fps60:frieza-death-ball-update-clock";
        JStarsMods::plan.patches.push_back(std::move(tick));
    }
}
}
