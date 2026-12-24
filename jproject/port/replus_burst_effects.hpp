// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include <bit>

#include "replus_burst_state.hpp"
#include "replus_motion_probe.hpp"

namespace JStarsBurstEffects {
using JStarsBurstTypes::Native;
using JStarsBurstTypes::Read;
using JStarsBurstTypes::image;
inline constexpr int GuardBreakCue = 45; // BATTLE.acb, BTL_GUARD_BREAK.
inline constexpr uint64_t CancelCueDuration = 3 * JStarsBurstTypes::TimeUnitsPerSecond / 60;

struct Effect {
    int id, flags;
    float x, y, z, yaw, pitch, roll;
    float blend, scale;
    int control, slot;
};
static_assert(sizeof(Effect) == 48 && offsetof(Effect, slot) == 0x2c);
struct EffectCall {
    int type, bone;
    float frame;
    int filters[3];
    const Effect* effect;
};
static_assert(sizeof(EffectCall) == 32 && offsetof(EffectCall, effect) == 0x18);

// Use Gon's native shield without the forward offset from his special stance.
inline constexpr Effect Shield{0x8c, 0x41, 0.f, 1.f, 0.f, 180.f, 0.f, 0.f, .25f, 1.f, -1, -1};

inline Effect ForwardShield(int id) {
    using Bone = void (__attribute__((sysv_abi)) *)(void*, int, int);
    const auto position = Native<Bone>(0x3dff0);
    alignas(16) std::array<float, 4> root{}, head{};
    position(root.data(), id, 0);
    position(head.data(), id, 7);
    const float measured = head[1] - root[1];
    const float height = std::isfinite(measured) && measured > .25f && measured < 8.f ? measured : 2.f;
    auto shield = Shield;
    // The native effect handler rotates this positive local Z along the
    // fighter's forward axis. Raise the center and fit tall fighters.
    shield.scale = std::clamp(height / 2.f, 1.f, 1.55f);
    shield.z = .85f * shield.scale;
    shield.y = height * .56f;
    return shield;
}
// The common 00_03_guard_break FEFF event, kept across the transition to guard.
inline constexpr Effect Spark{5, 0x40, 0.f, 0.f, -1.1f, 0.f, 0.f, 0.f, .8f, 1.5f, -1, -1};
// Negative effect ID, force-stop flag and control 32 are the native
// command for stopping an existing attachment immediately.
inline constexpr Effect Stop{-1, 2, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 32, -1};
struct Attachment {
    const void* instance{};
    int slot{-1}, handle{-1};
};
struct Presentation {
    const void* controller{};
    uint64_t until{};
    Attachment spark_effect{};
};
struct ShieldState {
    const void* controller{};
    Attachment effect{};
    uint64_t retry{};
};
inline std::array<Presentation, JStarsBurstTypes::ActorSlots> actors{};
inline std::array<ShieldState, JStarsBurstTypes::ActorSlots> shields{};
inline std::atomic<uint32_t> pending_cancels{};
inline uint32_t active_cancels{};
inline uint32_t previous_shields{};
inline JStarsTraining::EntryHook bind_material_hook;
inline std::array<std::atomic<const void*>, JStarsBurstTypes::ActorSlots> flash_models{};
inline std::atomic<uint32_t> flash_actors{};
constexpr std::array<float, 4> WhiteRim{.25f, .25f, .25f, 1.f};

inline void Reset() {
    actors = {};
    shields = {};
    pending_cancels.store(0, std::memory_order_relaxed);
    active_cancels = 0;
    flash_actors.store(0, std::memory_order_release);
    for (auto& model : flash_models) model.store(nullptr, std::memory_order_relaxed);
    previous_shields = 0;
}

inline void PlayGuardBreak() {
    using Play = void (__attribute__((sysv_abi)) *)(int);
    Native<Play>(0x3fd40)(GuardBreakCue);
}

inline void Particle(const void* controller, const Effect& effect) {
    alignas(16) const EffectCall call{effect.id < 0 ? 1 : 0, 0, 0.f, {0, 0, -1}, &effect};
    using Apply = void (__attribute__((sysv_abi)) *)(const void*, const EffectCall*);
    Native<Apply>(0x700f0)(controller, &call);
}

inline const void* EffectController(int id) {
    return JStarsMotionProbe::LandingComponent(id, 7, 0x7b20a0);
}

inline const void* AttachmentAt(const void* controller, int slot) {
    return Read<const void*>(controller, 0x2620 + sizeof(void*) * slot);
}

inline Attachment Attach(const void* controller, Effect effect) {
    if (!controller) return {};
    // Native attacks can occupy the high slots too. Borrow an empty slot and
    // retire it only if it still contains the effect instance we started.
    for (int slot = 31; slot >= 0; --slot) {
        if (AttachmentAt(controller, slot)) continue;
        effect.slot = slot;
        Particle(controller, effect);
        const auto* instance = AttachmentAt(controller, slot);
        if (instance && Read<int>(instance, 0) == effect.id)
            return {instance, slot, Read<int>(instance, 4)};
        break;
    }
    return {};
}

inline bool Owns(const void* controller, const Attachment& attachment, int id) {
    if (!controller || !attachment.instance) return false;
    const auto* instance = AttachmentAt(controller, attachment.slot);
    return instance == attachment.instance && Read<int>(instance, 0) == id &&
        Read<int>(instance, 4) == attachment.handle;
}

inline void Detach(const void* controller, Attachment& attachment, int effect_id) {
    if (Owns(controller, attachment, effect_id)) {
        auto stop = Stop;
        stop.slot = attachment.slot;
        Particle(controller, stop);
    }
    attachment = {};
}

inline void UpdateShields(uint32_t eligible, uint64_t now) {
    for (uint32_t pending = eligible | previous_shields; pending; pending &= pending - 1) {
        const int id = std::countr_zero(pending);
        auto& state = shields[id];
        const auto* current = EffectController(id);
        if (state.controller != current) state = {current};
        if (!(eligible & (1u << id))) {
            Detach(current, state.effect, Shield.id);
            state = {};
        } else if (current && now >= state.retry && !Owns(current, state.effect, Shield.id)) {
            state.effect = Attach(current, ForwardShield(id));
            state.retry = now + JStarsBurstTypes::TimeUnitsPerSecond / 10;
            JStarsLatency::Record("effort_burst_shield", id, state.effect.slot, state.effect.handle);
        }
    }
    previous_shields = eligible;
}

inline void SetFlash(int id, const void* model) {
    const auto bit = 1u << id;
    flash_models[id].store(model, std::memory_order_relaxed);
    if (model) flash_actors.fetch_or(bit, std::memory_order_release);
    else flash_actors.fetch_and(~bit, std::memory_order_release);
}

inline bool Flashes(const void* model) {
    if (!model) return false;
    for (uint32_t actors = flash_actors.load(std::memory_order_acquire); actors; actors &= actors - 1)
        if (flash_models[std::countr_zero(actors)].load(std::memory_order_relaxed) == model)
            return true;
    return false;
}

using BindMaterial = void (__attribute__((sysv_abi)) *)(void*, int, const void*);
inline void DrawWithFlash(void* material, int pass, const void* model, BindMaterial bind) {
    if (!material || !Flashes(model)) return bind(material, pass, model);

    using JStarsBurstTypes::Write;
    // The model's material binder uploads rimLightColor from this field.
    // Rebuild that one cached constant for the draw and restore the material.
    const auto rim = Read<std::array<float, 4>>(material, 0x1c0);
    const auto flags = Read<uint32_t>(material, 0x1b0);
    Write(material, 0x1b0, flags | 1u);
    Write(material, 0x1c0, WhiteRim);
    Write(material, 0x118, Read<uint32_t>(material, 0x118) & ~1u);
    bind(material, pass, model);
    Write(material, 0x1c0, rim);
    Write(material, 0x1b0, (Read<uint32_t>(material, 0x1b0) & ~1u) | (flags & 1u));
    Write(material, 0x118, Read<uint32_t>(material, 0x118) & ~1u);
}

inline void __attribute__((sysv_abi)) BindFighterMaterial(void* material, int pass, const void* model) {
    DrawWithFlash(material, pass, model, JStarsGuest::Cast<BindMaterial>(bind_material_hook.Original()));
}

inline void Prepare(uintptr_t base, size_t size) {
    auto patch = bind_material_hook.Prepare(base, size, 0x1e6150,
        JStarsMods::Hex("554889e54157415641554154534881ecb8000000"), uintptr_t(&BindFighterMaterial));
    patch.owner = "replus:triumph-flash";
    JStarsMods::plan.patches.push_back(std::move(patch));
}

inline void UpdateCancelCues(uint64_t now) {
    // Apply after native guard entry retires the cancelled attack's effects.
    const uint32_t pending = pending_cancels.exchange(0, std::memory_order_relaxed);
    for (uint32_t work = active_cancels | pending; work; work &= work - 1) {
        const int id = std::countr_zero(work);
        const uint32_t bit = 1u << id;
        auto& state = actors[id];
        const auto* controller = EffectController(id);
        if (state.controller != controller) state = {controller};

        if (pending & bit) {
            state.until = now + CancelCueDuration;
            Detach(controller, state.spark_effect, Spark.id);
            state.spark_effect = Attach(controller, Spark);
            PlayGuardBreak();
            active_cancels |= bit;
        } else if (now >= state.until) {
            Detach(controller, state.spark_effect, Spark.id);
            SetFlash(id, nullptr);
            state = {};
            active_cancels &= ~bit;
            continue;
        }

        using Model = const void* (__attribute__((sysv_abi)) *)(int);
        SetFlash(id, Native<Model>(0x3cf10)(id));
    }
}

inline void Triumph(int id) {
    pending_cancels.fetch_or(1u << id, std::memory_order_relaxed);
}
}
