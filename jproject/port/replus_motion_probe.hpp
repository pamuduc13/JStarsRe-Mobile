// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "gallery_replay_input.hpp"
#include <cmath>
#include <cstdio>
#include <mutex>
#include <optional>
#include "frame_rate.hpp"
#include "replus_burst_state.hpp"
#include "latency_trace.hpp"
#include "training_hooks.hpp"
#include "network_gameplay_input.hpp"

namespace JStarsMotionProbe {
inline bool enabled = false;
inline bool fast_r2_animations{};
inline bool probe_clone_model = false;
inline bool persistent_clone_hooks{};
inline bool independent_clone_resources{};
inline bool battle_lifecycle_hooks{};
inline bool (*second_clone_allowed)(){};
inline void (*observe_battle_actor)(int, const void*){};

inline JStarsTraining::EntryHook update_hook, action_hook, action_reset_hook;
inline JStarsTraining::EntryHook runner_hook, model_event_hook, playback_mask_hook, model_action_hook;
inline JStarsTraining::EntryHook battle_actor_hook, model_binding_hook;
inline JStarsTraining::EntryHook animation_advance_hook;
inline JStarsTraining::EntryHook attack_record_hook, attack_window_hook;
inline JStarsTraining::EntryHook projectile_start_hook;
inline JStarsTraining::EntryHook action_queue_hook;
inline bool (*defer_action_branch)(const void*, const void*){};
inline const void* (*select_character_branch)(const void*, const void*){};
inline JStarsTraining::EntryHook normal_hit_hook;
inline std::atomic<bool> naruto_jab_reported{};
struct AttackTrace {
    int actor{-1};
    int record{-1};
    int animation{-1};
};
inline thread_local AttackTrace attack_trace;
struct DashAnimation {
    const void* animation_state{};
    const void* actor{};
    const void* context{};
    int action{-1};
    int animation{-1};
    bool applied{};
    bool tsuna_air_sidestep{};
    int character{-1};
};
inline thread_local std::array<DashAnimation, 24> dash_animations{};
inline std::array<DashAnimation, 24> online_dash_animations{};
inline std::mutex online_dash_animations_mutex;

// The action runner and animation/motion hooks can execute on different guest
// workers. Release this lock before calling native code that can run a hook.
template<class Visit>
inline auto WithDashAnimations(Visit&& visit) {
    if (JStarsGalleryReplayInput::SimulatedOnline()) {
        std::lock_guard lock(online_dash_animations_mutex);
        return visit(online_dash_animations);
    }
    return visit(dash_animations);
}

inline DashAnimation ReadDashAnimation(int id) {
    if (static_cast<unsigned>(id) >= dash_animations.size()) return {};
    return WithDashAnimations([&](const auto& tracks) { return tracks[id]; });
}

inline bool SameDashAnimation(const DashAnimation& a, const DashAnimation& b) {
    return a.animation_state == b.animation_state && a.actor == b.actor &&
           a.context == b.context && a.action == b.action && a.animation == b.animation;
}

inline void ResetOnlineDashAnimations() {
    std::lock_guard lock(online_dash_animations_mutex);
    online_dash_animations = {};
}
inline thread_local const void* detached_model_record{};
inline thread_local bool detached_binding_skipped{};
inline uintptr_t guest_base{};
inline std::filesystem::path saiki_flight_prototype;
inline bool momo_instant_air_square{};
inline thread_local const void* momo_action_runner{};
struct ExtraJumpPad {
    std::atomic<bool> cross_down{};
    std::atomic<uint64_t> cross_serial{};
};
inline std::array<ExtraJumpPad, 2> extra_jump_pads;

inline void ObserveExtraJumpPad(int player, uint32_t buttons) {
    if (static_cast<unsigned>(player) >= extra_jump_pads.size()) return;
    auto& pad = extra_jump_pads[player];
    const bool cross = (buttons & 0x4000) != 0;
    if (!pad.cross_down.exchange(cross) && cross) ++pad.cross_serial;
}

alignas(16) inline std::array<unsigned char, 5652> saiki_flight_action{};
alignas(16) inline std::array<unsigned char, 6848> saiki_flight_movement{};
inline JStarsTraining::EntryHook movement_record_hook;
inline std::atomic<bool> saiki_r2_down{}, saiki_r2_pressed{};
inline thread_local const void* saiki_action_runner{};
inline thread_local const void* saiki_original_action{};
inline bool (*saiki_flight_allowed)(){};
inline void (*observe_model_action)(const void*, const void*){};
inline void (*observe_model_start)(void*, const void*, const void*){};
inline int (*before_model_start)(void*, const void*){};
inline const void* (*clone_reaction_descriptor)(void*,const void*,void*){};
inline bool (*reject_clone_model_action)(void*,const void*){};
inline void (*after_model_start)(void*, const void*, int, int){};
using ModelStart = int (__attribute__((sysv_abi)) *)(void*,const void*);
inline int (*dispatch_model_start)(void*,const void*,ModelStart){};
inline void (*before_battle_destroy)(void*){};
inline void (*after_battle_destroy)(void*){};
using NativeBattleDestroy = void (__attribute__((sysv_abi)) *)(void*);
inline void (*observe_battle_destroy)(void*,NativeBattleDestroy){};
inline bool (*persistent_clone)(int){};
using ReactionBuilder=void(__attribute__((sysv_abi))*)(void*,void*,int,int,int,int,int,const void*,int);
inline void (*adjust_clone_reaction)(void*,void*,int,int,int,int,int,const void*,int,ReactionBuilder){};
inline void (*adjust_hit_motion)(void*,const void*){};
inline const void* (*replace_action_resource)(void*, const void*){};
using NativeActionResourceLoad = void (__attribute__((sysv_abi)) *)(void*,const void*);
inline void (*around_action_resource_load)(void*,const void*,NativeActionResourceLoad){};
inline const void* (*pin_action_resource)(const void*,const void*) noexcept{};
inline const void* (*replace_attack_record)(void*, const void*){};
inline bool (*skip_attack_bundle)(void*, int){};
inline const void* (*replace_projectile_record)(const void*,const void*){};
inline void (*observe_projectile_start)(const void*,const void*){};
inline const void* (*replace_movement_record)(int,int,const void*){};
inline void (*after_action_phase)(void*, const void*){};
inline void (*track_extra_animation)(const void*, const void*){};
inline float (*extra_animation_scale)(const void*){};
inline float (*action_clock_scale)(const void*){};
inline bool (*intercept_selected_action)(const void*, void*){};
inline void (*after_model_tick)(void*){};
inline constexpr int battle_roster_entries = 6;
inline constexpr int battle_entity_slots = 24;
inline constexpr uint32_t battle_entity_capacity_tag = battle_entity_slots * 2 + 1;
template<class T> inline T Field(const void* object, size_t offset);
inline void TraceCloneActorSlot(const void* roster, const void* descriptor, int id, int64_t when);

inline void __attribute__((sysv_abi)) PlaybackMask(void* component, int bit, int set) {
    using Setter = void (__attribute__((sysv_abi)) *)(void*, int, int);
    const auto* owner = Field<const void*>(component, 0x10);
    if (owner) {
        const auto caller = reinterpret_cast<uintptr_t>(__builtin_return_address(0));
        const int id = Field<int32_t>(owner, 8);
        const auto when = JStarsLatency::Stamp();
        JStarsLatency::Record("playback_mask_writer", id, bit, set != 0, when);
        JStarsLatency::Record("playback_mask_caller", id,
                              caller >= guest_base ? caller - guest_base : 0,
                              Field<uint32_t>(component, 0x80), when);
    }
    JStarsGuest::Cast<Setter>(playback_mask_hook.Original())(component, bit, set);
}
using Update = void (__attribute__((sysv_abi)) *)(void*);
using Action = uintptr_t (__attribute__((sysv_abi)) *)(void*, const void*);
inline void (*motion_override)(void*, Update){};
inline void (*after_motion)(void*){};
inline void (*resolved_hit)(void*,int,const void*,void*){};
inline void (*adjust_resolved_damage)(int&,int&,const void*,const void*){};

template<class T>
inline T Field(const void* object, size_t offset) {
    T value;
    std::memcpy(&value, static_cast<const unsigned char*>(object) + offset, sizeof(value));
    return value;
}

using BattleActorDescriptor = std::array<unsigned char, 0x54>;

// The setup loop constructs this layout and 0x346C0 copies through +0x53.
// Preserve the native authored parameters while changing only roster placement
// and the resource reference. Admission to the live roster is a separate step.
inline bool MakeSecondCloneDescriptor(BattleActorDescriptor& output, const void* original,
                                      const void* independent_resource) {
    if (!original || !independent_resource ||
        Field<int32_t>(original, 8) != 1 || Field<int32_t>(original, 0xc) != 1 ||
        Field<int32_t>(original, 0x14) != 4 ||
        Field<int32_t>(original, 0x34) != -1)
        return false;
    const auto* live_resource = Field<const void*>(original, 0x28);
    if (!live_resource || independent_resource == live_resource) return false;
    std::memcpy(output.data(), original, output.size());
    const int32_t ordinal = 3;
    std::memcpy(output.data() + 8, &ordinal, sizeof(ordinal));
    std::memcpy(output.data() + 0x28, &independent_resource, sizeof(independent_resource));
    return true;
}

inline void __attribute__((sysv_abi)) RegisterBattleActor(void* roster, const void* descriptor) {
    using Register = void (__attribute__((sysv_abi)) *)(void*, const void*);
    const int id = Field<int32_t>(reinterpret_cast<const void*>(guest_base + 0x7e53f0), 0);
    const auto when = JStarsLatency::Stamp();
    JStarsLatency::Record("battle_actor_descriptor", id, Field<int32_t>(descriptor, 0),
                          Field<int32_t>(descriptor, 4), when);
    JStarsLatency::Record("battle_actor_route", id, Field<int32_t>(descriptor, 8),
                          Field<int32_t>(descriptor, 0xc), when);
    const auto* resource = Field<const void*>(descriptor, 0x28);
    bool trace_clone_slot = false;
    if (when) {
        const auto type = resource ? Field<uintptr_t>(resource, 0) : 0;
        JStarsLatency::Record("battle_actor_resource_route", id,
                              reinterpret_cast<uintptr_t>(resource),
                              type >= guest_base ? type - guest_base : type, when);
        if (type == guest_base + 0x7ad560) {
            // Alternate resource initialized by 0xF760. Its virtual model
            // accessor at 0x5288D0 returns the pointer at +0x2E8.
            JStarsLatency::Record("battle_actor_alternate_model", id,
                                  Field<uintptr_t>(resource, 0x2e8),
                                  Field<int32_t>(resource, 0x2c8), when);
            trace_clone_slot = probe_clone_model && Field<int32_t>(descriptor, 8) == 1;
        }
    }
    if (when && resource && Field<uintptr_t>(resource, 0) == guest_base + 0x7ad860) {
        const auto* backing = Field<const void*>(resource, 0x68);
        JStarsLatency::Record("battle_actor_character_resource", id,
                              reinterpret_cast<uintptr_t>(resource),
                              Field<int32_t>(descriptor, 0x14), when);
        // 0x11F24 reads this backing key before the model publication call.
        if (backing)
            JStarsLatency::Record("battle_actor_model_binding", id,
                                  Field<int32_t>(backing, 0x10),
                                  Field<int32_t>(resource, 0x2cc), when);
    }
    JStarsGuest::Cast<Register>(battle_actor_hook.Original())(roster, descriptor);
    if (observe_battle_actor) observe_battle_actor(id, descriptor);
    if (trace_clone_slot) TraceCloneActorSlot(roster, descriptor, id, when);
}

inline void TraceCloneActorSlot(const void* roster, const void* descriptor, int id, int64_t when) {
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(guest_base + 0x7e5bb8), 0);
    if (!manager || Field<uint32_t>(manager, 0x98) != battle_entity_capacity_tag) return;
    const int roster_index = Field<int32_t>(descriptor, 4);
    if (roster_index < 0 || roster_index >= battle_roster_entries || id < 0 || id >= battle_entity_slots)
        return;
    const auto* entry = Field<const void*>(roster, 0x20 + sizeof(void*) * roster_index);
    const auto* entities = Field<const void*>(manager, 0x90);
    if (!entry || !entities) return;
    const bool first_clone_attached = Field<const void*>(entry, 0x10) != nullptr &&
        Field<const void*>(entry, 0x10) == Field<const void*>(entities, sizeof(void*) * id);
    JStarsLatency::Record("clone_actor_slot_state", id, first_clone_attached,
                          Field<const void*>(entry, 0x20) == nullptr, when);
}

inline const void* FindFighterComponent(int id) {
    if (id < 0 || !guest_base) return nullptr;
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(guest_base + 0x7e5bb8), 0);
    if (!manager) return nullptr;
    // 0x8AAF0 encodes the entity table length as capacity * 2 + 1.
    const uint32_t capacity = Field<uint32_t>(manager, 0x98) >> 1;
    if (static_cast<uint32_t>(id) >= capacity) return nullptr;
    const auto* entities = Field<const void*>(manager, 0x90);
    if (!entities) return nullptr;
    const auto* node = Field<const void*>(entities, sizeof(void*) * id);
    if (!node || Field<int32_t>(node, 8) != id || (Field<uint32_t>(node, 0x20) >> 1) <= 6)
        return nullptr;
    const auto* components = Field<const void*>(node, 0x18);
    if (!components) return nullptr;
    const auto* fighter = Field<const void*>(components, 6 * sizeof(void*));
    if (!fighter || Field<uintptr_t>(fighter, 0) != guest_base + 0x7b1620 ||
        Field<const void*>(fighter, 0x10) != node)
        return nullptr;
    return fighter;
}

inline void TraceSummonStamina(const void* actor, const char* event, int64_t when) {
    const int id = Field<int32_t>(actor, 8);
    const auto* fighter = FindFighterComponent(id);
    if (!fighter) return;
    JStarsLatency::Record(event, id, Field<int32_t>(fighter, 0xb8),
                          Field<int32_t>(fighter, 0xbc), when);
}

inline void __attribute__((sysv_abi)) PublishModelBinding(void* table, int key, const void* model) {
    using Publish = void (__attribute__((sysv_abi)) *)(void*, int, const void*);
    if (model && detached_model_record && model == Field<const void*>(detached_model_record, 0)) {
        detached_binding_skipped = true;
        return;
    }
    JStarsGuest::Cast<Publish>(model_binding_hook.Original())(table, key, model);
}

inline JStarsTraining::EntryHook battle_destroy_hook;
inline void* second_clone_manager{};
inline void* second_clone_resource{};
inline bool creating_second_clone{};
inline int second_clone_id{-1}, first_clone_id{-1}, clone_player_id{-1};
inline bool separate_clone_on_idle{};
inline uint64_t clone_walk_sample{};
inline std::array<uint64_t, 2> clone_last_step{};
inline std::array<int, 2> clone_pursuit_target{-1, -1};
inline std::array<float, 2> clone_walk_step{};
inline bool clone_walk_step_ready{};
inline bool clone_player_grounded{};

using CloneTransform = std::array<float, 16>;

inline bool ReadCloneTransform(int id, CloneTransform& matrix) {
    using GetTransform = int (__attribute__((sysv_abi)) *)(void*, int);
    return JStarsGuest::Cast<GetTransform>(guest_base + 0x3d0e0)(matrix.data(), id) &&
        std::isfinite(matrix[12]) && std::isfinite(matrix[13]) && std::isfinite(matrix[14]);
}

inline void PlaceClonesBesideNaruto(bool only_if_overlapping = false) {
    using GetComponent = void* (__attribute__((sysv_abi)) *)(int);
    using SetPosition = void (__attribute__((sysv_abi)) *)(void*, const float*);
    const auto get_component = JStarsGuest::Cast<GetComponent>(guest_base + 0x3b710);
    const auto set_position = JStarsGuest::Cast<SetPosition>(guest_base + 0x52a6f0);
    alignas(16) CloneTransform player{};
    if (!ReadCloneTransform(clone_player_id, player)) return;
    if (only_if_overlapping) {
        alignas(16) CloneTransform first{}, second{};
        if (!ReadCloneTransform(first_clone_id, first) || !ReadCloneTransform(second_clone_id, second))
            return;
        const auto distance = [](const CloneTransform& a, const CloneTransform& b) {
            return std::hypot(a[12] - b[12], a[14] - b[14]);
        };
        if (distance(first, second) >= 1.5f && distance(player, first) >= 1.5f &&
            distance(player, second) >= 1.5f)
            return;
    }
    const float length = std::hypot(player[0], player[2]);
    if (!(length > 0.f) || !std::isfinite(length)) return;
    const std::array ids{first_clone_id, second_clone_id};
    for (size_t i = 0; i < ids.size(); ++i) {
        auto* component = get_component(ids[i]);
        if (!component || Field<uintptr_t>(component, 0) != guest_base + 0x7b1840) continue;
        const float lateral = (i == 0 ? -2.5f : 2.5f) / length;
        alignas(16) const std::array position{player[12] + player[0] * lateral, player[13],
                                             player[14] + player[2] * lateral, player[15]};
        set_position(component, position.data());
        JStarsLatency::Record("clone_spawn_side", ids[i], clone_player_id, i == 0 ? -1 : 1);
    }
}

inline void ScheduleSecondClonePlacement(int id) {
    if (id == second_clone_id && second_clone_allowed && second_clone_allowed())
        separate_clone_on_idle = true;
}

inline bool HasNativePursuit(const void* actor, int id, size_t clone_index,
                             const std::array<float, 4>& native_step) {
    // 0x2DC20 resolves modes 6 and 7 against the native target component
    // through 0x3DD80 -> 0x3D670. Preserve those requests verbatim.
    const auto* descriptor = Field<const void*>(actor, 0xa68);
    const auto mode = descriptor ? Field<uint32_t>(descriptor, 4) : 0;
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(guest_base + 0x7e5bb8), 0);
    if (manager != second_clone_manager) return true;
    using GetComponent = const void* (__attribute__((sysv_abi)) *)(const void*, int, int);
    using GetTarget = int (__attribute__((sysv_abi)) *)(const void*);
    const auto* targeting = JStarsGuest::Cast<GetComponent>(guest_base + 0x8b0e0)(manager, id, 4);
    const int target = targeting ? Field<GetTarget>(Field<const void*>(targeting, 0), 0x28)(targeting) : -1;
    auto& retained = clone_pursuit_target[clone_index];
    if (target >= 0 && target < battle_entity_slots) retained = target;
    if (mode == 6 || mode == 7 || target >= 0) return true;
    // Lock-off can clear the target handle before the authored run ends.
    // Keep that native run while its current step still points at the target.
    alignas(16) CloneTransform clone{}, opponent{};
    if (retained >= 0 && ReadCloneTransform(id, clone) && ReadCloneTransform(retained, opponent)) {
        const float x = opponent[12] - clone[12], z = opponent[14] - clone[14];
        const float step_length = std::hypot(native_step[0], native_step[2]);
        const float distance = std::hypot(x, z);
        if (step_length > 0.0001f && distance > 0.5f &&
            x * native_step[0] + z * native_step[2] > 0.5f * distance * step_length)
            return true;
    }
    retained = -1;
    return false;
}

inline void CaptureClonePlayerStep(const void* actor) {
    if (clone_player_id < 0 || Field<int32_t>(actor, 8) != clone_player_id) return;
    const int action = Field<int32_t>(actor, 0xb4);
    clone_player_grounded = action == 0 || action == 4 || action == 10 || action == 11;
    const float x = Field<float>(actor, 0xa90), z = Field<float>(actor, 0xa98);
    clone_walk_step_ready = clone_player_grounded && std::isfinite(x) && std::isfinite(z);
    if (clone_walk_step_ready) {
        clone_walk_step = action == 0 ? std::array<float, 2>{} : std::array{x, z};
        ++clone_walk_sample;
    }
}

inline bool MirrorCloneGroundStep(const void* actor, std::array<float, 4>& proposed) {
    if (second_clone_id < 0 || !clone_walk_step_ready ||
        !second_clone_allowed || !second_clone_allowed())
        return false;
    const int id = Field<int32_t>(actor, 8);
    if (id != first_clone_id && id != second_clone_id) return false;
    const size_t index = id == first_clone_id ? 0 : 1;
    auto& last = clone_last_step[index];
    if (last == clone_walk_sample) return false;
    last = clone_walk_sample;
    const int animation = Field<int32_t>(actor, 0x158);
    if (Field<int32_t>(actor, 0xb4) != 89 || (animation != 0 && animation != 38 &&
        animation != 39 && animation != 40) || HasNativePursuit(actor, id, index, proposed))
        return false;
    proposed[0] = clone_walk_step[0];
    proposed[2] = clone_walk_step[1];
    return true;
}

inline void CorrectSecondClonePlacement(const void* actor) {
    if (second_clone_id < 0 || Field<int32_t>(actor, 8) != second_clone_id ||
        !second_clone_allowed || !second_clone_allowed())
        return;
    const int action = Field<int32_t>(actor, 0xb4);
    const bool assisted = action == 29 || action == 37 || action == 40 ||
        action == 44 || action == 45 || action == 131;
    alignas(16) CloneTransform player{}, first{}, second{};
    if ((!assisted && !clone_player_grounded) || !ReadCloneTransform(clone_player_id, player) ||
        !ReadCloneTransform(first_clone_id, first) || !ReadCloneTransform(second_clone_id, second))
        return;
    const bool fallen = clone_player_grounded && second[13] + 3.f < std::min(first[13], player[13]);
    const bool overlapping = assisted && std::abs(first[13] - second[13]) < 0.75f &&
        std::hypot(first[12] - second[12], first[14] - second[14]) < 0.8f;
    if (!fallen && !overlapping) return;
    using GetComponent = void* (__attribute__((sysv_abi)) *)(int);
    using SetPosition = void (__attribute__((sysv_abi)) *)(void*, const float*);
    auto* component = JStarsGuest::Cast<GetComponent>(guest_base + 0x3b710)(second_clone_id);
    if (!component || Field<uintptr_t>(component, 0) != guest_base + 0x7b1840) return;
    alignas(16) std::array<float, 4> position{player[12], player[13], player[14], player[15]};
    if (overlapping && !fallen) {
        const float length = std::hypot(player[0], player[2]);
        if (!(length > 0.f) || !std::isfinite(length)) return;
        position = {first[12] + player[0] * 1.25f / length, second[13],
                    first[14] + player[2] * 1.25f / length, second[15]};
    }
    JStarsGuest::Cast<SetPosition>(guest_base + 0x52a6f0)(component, position.data());
    JStarsLatency::Record("second_clone_placement_corrected", second_clone_id, fallen, action);
}
inline void __attribute__((sysv_abi)) DestroyBattleComponentsBody(void* manager) {
    if (before_battle_destroy) before_battle_destroy(manager);
    auto* resource = manager == second_clone_manager ? second_clone_resource : nullptr;
    JStarsGuest::Cast<NativeBattleDestroy>(battle_destroy_hook.Original())(manager);
    if (after_battle_destroy) after_battle_destroy(manager);
    if (resource) {
        second_clone_manager = nullptr;
        second_clone_resource = nullptr;
        second_clone_id = first_clone_id = clone_player_id = -1;
        separate_clone_on_idle = clone_walk_step_ready = false;
        clone_last_step = {};
        clone_pursuit_target = {-1, -1};
        clone_player_grounded = false;
        clone_walk_sample = 0;
        JStarsGuest::Cast<Update>(guest_base + 0xf680)(resource);
        JStarsLatency::Record("second_clone_resource_released", 0, 1, 0);
    }
}
inline void __attribute__((sysv_abi)) DestroyBattleComponents(void* manager) {
    if(observe_battle_destroy)observe_battle_destroy(manager,&DestroyBattleComponentsBody);
    else DestroyBattleComponentsBody(manager);
}

inline void CreateSecondClone(int first_id, const void* first_model_component,
                              const void* summon_action, int64_t when) {
    if (!probe_clone_model || !persistent_clone || !persistent_clone(first_id) ||
        !second_clone_allowed || !second_clone_allowed() ||
        second_clone_resource || creating_second_clone)
        return;
    const auto* fighter = FindFighterComponent(first_id);
    if (!fighter) return;
    const auto* original = static_cast<const unsigned char*>(fighter) + 0x28;
    const auto* resource = Field<const unsigned char*>(original, 0x28);
    if (!resource || Field<uintptr_t>(resource, 0) != guest_base + 0x7ad560 ||
        Field<int32_t>(resource, 0x2e4) != 1 || Field<int32_t>(resource, 0x2f0) != 1)
        return;

    using GetScene = void* (__attribute__((sysv_abi)) *)();
    using GetRoster = void* (__attribute__((sysv_abi)) *)(void*);
    using Allocate = void* (__attribute__((sysv_abi)) *)(size_t);
    using Init = void (__attribute__((sysv_abi)) *)(void*, const void*);
    using CreateNode = void (__attribute__((sysv_abi)) *)(void*, int);
    using AttachNode = void (__attribute__((sysv_abi)) *)(void*, int, void*);
    using RegisterComponent = void (__attribute__((sysv_abi)) *)(void*, int, int, const void*);
    using ActorEvent = void (__attribute__((sysv_abi)) *)(int, int, int, const void*, uintptr_t, uint64_t);
    using Start = int (__attribute__((sysv_abi)) *)(void*, const void*);
    auto* manager = Field<void*>(reinterpret_cast<const void*>(guest_base + 0x7e5bb8), 0);
    if (!manager || Field<uint32_t>(manager, 0x98) != battle_entity_capacity_tag ||
        Field<int32_t>(manager, 0x58) != 26 || first_id >= battle_entity_slots)
        return;
    auto** entities = Field<void**>(manager, 0x90);
    auto* next_actor = reinterpret_cast<int32_t*>(guest_base + 0x7e53f0);
    const int id = *next_actor;
    const int roster_index = Field<int32_t>(original, 4);
    if (!entities || id <= first_id || id >= battle_entity_slots || entities[id] ||
        roster_index != 0 || Field<int32_t>(original, 0) != 0)
        return;
    auto* scene = JStarsGuest::Cast<GetScene>(guest_base + 0xd3790)();
    auto* roster = scene ? JStarsGuest::Cast<GetRoster>(guest_base + 0xd3930)(scene) : nullptr;
    auto* entry = roster ? Field<void*>(roster, 0x20) : nullptr;
    const auto* player_node = entry ? Field<const void*>(entry, 8) : nullptr;
    if (!player_node || Field<void*>(entry, 0x10) != entities[first_id] || Field<void*>(entry, 0x20))
        return;
    const int player_id = Field<int32_t>(player_node, 8);
    if (player_id < 0 || player_id >= battle_entity_slots || entities[player_id] != player_node)
        return;
    const auto* first_node = entities[first_id];
    const auto* first_components = Field<const void* const*>(first_node, 0x18);
    const auto component_count = Field<uint32_t>(first_node, 0x20) >> 1;
    if (!first_components || component_count != 26) return;
    const auto* model_slot = std::find(first_components, first_components + component_count,
                                       first_model_component);
    if (model_slot == first_components + component_count) return;
    const auto* loader = Field<const void*>(resource, 0x10);
    if (!loader || !Field<const void*>(loader, 0x40)) return;

    auto* scratch = static_cast<unsigned char*>(
        JStarsGuest::Cast<Allocate>(guest_base + 0x3e8fb0)(0x3a0));
    if (!scratch) return;
    alignas(16) BattleActorDescriptor descriptor{};
    const auto destroy = JStarsGuest::Cast<Update>(guest_base + 0xf680);
    JStarsGuest::Cast<Init>(guest_base + 0xf520)(scratch, loader);
    if (!MakeSecondCloneDescriptor(descriptor, original, scratch)) {
        destroy(scratch);
        return;
    }
    std::memcpy(scratch + 0x2c0, resource + 0x2c0, sizeof(void*));
    detached_binding_skipped = false;
    detached_model_record = scratch + 0x2e8;
    JStarsGuest::Cast<Init>(guest_base + 0xf760)(scratch, resource + 0x2c8);
    detached_model_record = nullptr;
    const auto* model = Field<const void*>(scratch, 0x2e8);
    if (!model || model == Field<const void*>(resource, 0x2e8) ||
        Field<int32_t>(scratch, 0x2e4) != 1 || !detached_binding_skipped) {
        destroy(scratch);
        return;
    }

    // Keep the authored alternate-1 form in component descriptors while
    // reserving roster ordinal 3 for this actor's independent node.
    const int ordinal = Field<int32_t>(descriptor.data(), 8);
    std::memcpy(descriptor.data() + 8, original + 8, sizeof(int32_t));
    creating_second_clone = true;
    second_clone_manager = manager;
    second_clone_resource = scratch;
    second_clone_id = id;
    first_clone_id = first_id;
    clone_player_id = player_id;
    ++*next_actor;
    JStarsGuest::Cast<CreateNode>(guest_base + 0x8afb0)(manager, id);
    auto* node = entities[id];
    JStarsGuest::Cast<AttachNode>(guest_base + 0x85fa0)(entry, ordinal, node);
    constexpr int factories[] = {0, 7, 3, 4, 8, 9, 0xa, 0xb, 0x25, 0x26, 0x10,
                                 2, 0xc, 0xe, 0x12, 5, 0x19, 0x24};
    const auto register_component = JStarsGuest::Cast<RegisterComponent>(guest_base + 0x8b000);
    for (const auto factory : factories) {
        std::fprintf(stderr, "JSTARS_SECOND_CLONE factory=%d\n", factory);
        std::fflush(stderr);
        register_component(manager, factory, id, descriptor.data());
    }
    auto** components = node ? Field<void**>(node, 0x18) : nullptr;
    auto* control = components ? components[0x10] : nullptr;
    auto* model_component = components ? components[model_slot - first_components] : nullptr;
    auto* transform_component = components ? components[0] : nullptr;
    if (control && transform_component && model_component &&
        Field<uintptr_t>(model_component, 0) == guest_base + 0x7b1340 &&
        Field<void*>(entry, 0x20) == node) {
        const auto event = JStarsGuest::Cast<ActorEvent>(guest_base + 0x3c730);
        std::fprintf(stderr, "JSTARS_SECOND_CLONE initialize id=%d\n", id);
        std::fflush(stderr);
        event(0, -1, id, nullptr, 0, 0);
        event(1, -1, id, nullptr, 0, 0);
        JStarsGuest::Cast<Update>(guest_base + 0x769b0)(control);
        std::fprintf(stderr, "JSTARS_SECOND_CLONE start id=%d\n", id);
        std::fflush(stderr);
        const auto result = JStarsGuest::Cast<Start>(model_action_hook.Original())(
            model_component, summon_action);
        if (result && observe_model_start) {
            const auto* context = Field<const void*>(model_component, 0x890);
            if (context) observe_model_start(model_component, context, summon_action);
        }
        if (result) {
            PlaceClonesBesideNaruto();
            ScheduleSecondClonePlacement(id);
        }
        std::fprintf(stderr, "JSTARS_SECOND_CLONE start returned=%d\n", result);
        std::fflush(stderr);
        JStarsLatency::Record("second_clone_started", id, first_id, result, when);
    } else {
        JStarsLatency::Record("second_clone_components_missing", id, control != nullptr,
                              model_component != nullptr, when);
    }
    creating_second_clone = false;
}
inline uintptr_t __attribute__((sysv_abi)) ActionReset(void* actor, const void* params) {
    const int action = Field<int32_t>(actor, 0xb4);
    switch (action) {
    case 29: case 37: case 40: case 44: case 45: case 89: case 131:
        JStarsLatency::Record("naruto_action_reset", Field<int32_t>(actor, 8), action, 0);
        break;
    }
    return JStarsGuest::Cast<Action>(action_reset_hook.Original())(actor, params);
}

inline void TraceModelRunner(const void* runner, const char* event) {
    const auto* context = Field<const void*>(runner, 0xd0);
    if (!context || Field<uintptr_t>(context, 0) != guest_base + 0x7aef10) return;
    const auto* record = Field<const void*>(context, 0x50);
    const int animation = record ? Field<int16_t>(record, 0) : -1;
    const auto slot = Field<uint32_t>(runner, 0xe0);
    const auto flags = Field<uint8_t>(runner, 8);
    const auto state = (slot & 0xffffu) | (uint32_t{flags} << 16) |
                       (Field<const void*>(context, 0x48) ? 1u << 24 : 0u) |
                       (Field<int32_t>(context, 0xc) != 0 ? 1u << 25 : 0u);
    JStarsLatency::Record(event, Field<int32_t>(context, 8), animation, state);
}

inline bool IsTsunaAirSidestep(int action, int animation, int descriptor, int character) {
    return character == 36 && action >= 16 && action <= 19 &&
           ((animation == 57 && descriptor == 12) || (animation == 58 && descriptor == 11));
}

inline bool IsGuardSidestep(int action, int animation) {
    return action >= 16 && action <= 19 && animation >= 49 && animation <= 56;
}

inline constexpr float SidestepSpeedRatio = 0.85f * 0.95f;

inline bool IsRyotsuProneMovement(int action, int clip, int movement, int character) {
    return character == 30 && (action == 91 || action == 92) && clip == 314 && movement == 114;
}

inline bool IsDashStartup(int action, int animation, int descriptor) {
    return descriptor == -1 &&
           ((action == 11 && (animation == 41 || animation == 44)) ||
            (action == 13 && animation == 44));
}

inline float DashAnimationSpeed(int action, int animation, int descriptor, int character = -1) {
    if (IsRyotsuProneMovement(action, animation, descriptor, character))
        return 4.f / 3.f;
    if (IsDashStartup(action, animation, descriptor))
        return 4.f;
    if (IsGuardSidestep(action, animation) || IsTsunaAirSidestep(action, animation, descriptor, character))
        return 3.f * SidestepSpeedRatio;
    return 1.f;
}

inline void TrackDashAnimation(const void* runner, const void* context) {
    using Lookup = const void* (__attribute__((sysv_abi)) *)(int);
    using GetComponent = const void* (__attribute__((sysv_abi)) *)(const void*, int, int);
    using AnimationState = const void* (__attribute__((sysv_abi)) *)(const void*);
    const int id = Field<int32_t>(context, 8);
    if (id < 0 || static_cast<size_t>(id) >= dash_animations.size()) return;
    // The action model advertises component slot 3 at 0x52A320.
    // The named lookup at 0x3BCE0 actually returns the slot-4 target component.
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(guest_base + 0x7e5bb8), 0);
    if (!manager || static_cast<uint32_t>(id) >= (Field<uint32_t>(manager, 0x98) >> 1)) return;
    const auto* action_model = JStarsGuest::Cast<GetComponent>(guest_base + 0x8b0e0)(manager, id, 3);
    if (!action_model || Field<uintptr_t>(action_model, 0) != guest_base + 0x7b1340 ||
        static_cast<const unsigned char*>(action_model) + 0x7c0 != runner)
        return;
    // Vtable 0x7B13C0 advertises slot 4 and its initializer stores the
    // gameplay actor at +0x28. 0x3BB30 requests slot 5 instead.
    const auto* controller = JStarsGuest::Cast<Lookup>(guest_base + 0x3bce0)(id);
    const auto* input = JStarsGuest::Cast<Lookup>(guest_base + 0x3b7d0)(id);
    const auto* record = Field<const void*>(context, 0x50);
    if (!controller || Field<uintptr_t>(controller, 0) != guest_base + 0x7b13c0 ||
        !input || Field<uintptr_t>(input, 0) != guest_base + 0x7b1e20 || !record) {
        WithDashAnimations([&](auto& tracks) { tracks[id] = {}; });
        return;
    }
    const auto* actor = Field<const void*>(controller, 0x28);
    if (!actor || Field<int32_t>(actor, 8) != id) return;
    const auto action = Field<int32_t>(actor, 0xb4);
    const auto animation = Field<int32_t>(actor, 0x158);
    const int descriptor = Field<int32_t>(actor, 0x16c);
    using Character = int (__attribute__((sysv_abi)) *)(int);
    const int character = (IsTsunaAirSidestep(action, animation, descriptor, 36) ||
        IsRyotsuProneMovement(action, animation, descriptor, 30))
        ? JStarsGuest::Cast<Character>(guest_base + 0x3cd40)(id) : -1;
    const float rate = DashAnimationSpeed(action, animation, descriptor, character);
    if (animation != Field<int16_t>(record, 0) || rate == 1.f) {
        WithDashAnimations([&](auto& tracks) { tracks[id] = {}; });
        return;
    }
    const auto* model = JStarsGuest::Cast<Lookup>(guest_base + 0x3cec0)(id);
    const auto* state = model ? JStarsGuest::Cast<AnimationState>(guest_base + 0x321ef0)(model) : nullptr;
    const DashAnimation observed{state, actor, context, action, animation, false, character == 36, character};
    const bool changed = WithDashAnimations([&](auto& tracks) {
        if (SameDashAnimation(tracks[id], observed)) return false;
        tracks[id] = observed;
        return true;
    });
    if (changed) {
        JStarsLatency::Record(character == 30 ? "ryotsu_prone_animation_matched" :
                              "r2_animation_matched", id, action, animation);
    }
}

inline bool FinishAcceleratedDashAnimation(const void* context, float elapsed) {
    if (!fast_r2_animations || !(elapsed > 0.f && elapsed < 1.f)) return false;
    const int id = Field<int32_t>(context, 8);
    if (id < 0 || static_cast<size_t>(id) >= dash_animations.size()) return false;
    const auto track = ReadDashAnimation(id);
    const auto* record = Field<const void*>(context, 0x50);
    if (track.context != context || !track.actor || !record ||
        Field<int16_t>(record, 0) != track.animation)
        return false;
    return IsDashStartup(track.action, track.animation, Field<int16_t>(record, 10)) &&
           elapsed >= 0.16f;
}

inline void __attribute__((sysv_abi)) AdvanceDashAnimation(void* state, unsigned slot) {
    using Advance = void (__attribute__((sysv_abi)) *)(void*, unsigned);
    using Lookup = const void* (__attribute__((sysv_abi)) *)(int);
    const auto original = JStarsGuest::Cast<Advance>(animation_advance_hook.Original());
    const float extra_scale = extra_animation_scale ? extra_animation_scale(state) : 1.f;
    if (extra_scale != 1.f && slot < Field<uint32_t>(state, 8)) {
        auto* slots = Field<unsigned char*>(state, 0x20);
        if (auto* entry = slots ? slots + slot * size_t{0x68} : nullptr;
            entry && Field<const void*>(entry, 0)) {
            const float increment = Field<float>(entry, 0x10);
            const float scaled = increment * extra_scale;
            std::memcpy(entry + 0x10, &scaled, sizeof(scaled));
            original(state, slot);
            std::memcpy(entry + 0x10, &increment, sizeof(increment));
            return;
        }
    }
    const auto matched = WithDashAnimations([&](const auto& tracks) -> std::optional<std::pair<int, DashAnimation>> {
        const auto match = std::find_if(tracks.begin(), tracks.end(),
            [state](const DashAnimation& entry) { return entry.animation_state == state && entry.actor; });
        if (match == tracks.end()) return std::nullopt;
        return std::pair{static_cast<int>(match - tracks.begin()), *match};
    });
    if (matched && slot < Field<uint32_t>(state, 8)) {
        const auto& [id, match] = *matched;
        const auto* controller = JStarsGuest::Cast<Lookup>(guest_base + 0x3bce0)(id);
        const auto* actor = controller && Field<uintptr_t>(controller, 0) == guest_base + 0x7b13c0
            ? Field<const void*>(controller, 0x28) : nullptr;
        if (actor != match.actor || Field<int32_t>(actor, 0xb4) != match.action ||
            Field<int32_t>(actor, 0x158) != match.animation) {
            WithDashAnimations([&](auto& tracks) {
                if (SameDashAnimation(tracks[id], match)) tracks[id] = {};
            });
            original(state, slot);
            return;
        }
        auto* slots = Field<unsigned char*>(state, 0x20);
        auto* entry = slots ? slots + slot * size_t{0x68} : nullptr;
        if (entry && Field<const void*>(entry, 0)) {
            const float increment = Field<float>(entry, 0x10);
            const float speed = DashAnimationSpeed(match.action, match.animation,
                                                   Field<int32_t>(actor, 0x16c), match.character);
            const float scaled = increment * speed;
            if (speed != 1.f && std::isfinite(scaled)) {
                const bool first_step = WithDashAnimations([&](auto& tracks) {
                    auto& track = tracks[id];
                    if (!SameDashAnimation(track, match) || track.applied) return false;
                    track.applied = true;
                    return true;
                });
                if (first_step) JStarsLatency::Record("r2_animation_accelerated", id, match.action, match.animation);
                std::memcpy(entry + 0x10, &scaled, sizeof(scaled));
                original(state, slot);
                std::memcpy(entry + 0x10, &increment, sizeof(increment));
                return;
            }
        }
    }
    original(state, slot);
}

inline void __attribute__((sysv_abi)) ModelRunnerUpdate(void* runner, float time_step) {
    using RunnerUpdate = void (__attribute__((sysv_abi)) *)(void*, float);
    const auto* context = Field<const void*>(runner, 0xd0);
    if (context && Field<uintptr_t>(context, 0) == guest_base + 0x7aef10) {
        if (track_extra_animation) track_extra_animation(runner, context);
        if (fast_r2_animations) TrackDashAnimation(runner, context);
        const auto* record = Field<const void*>(context, 0x50);
        if (record && Field<int16_t>(record, 0) == 102) {
            uint32_t step_bits;
            std::memcpy(&step_bits, &time_step, sizeof(step_bits));
            JStarsLatency::Record("clone_runner_step", Field<int32_t>(context, 8), step_bits,
                                  Field<uint32_t>(context, 0x24));
        }
    }
    TraceModelRunner(runner, "model_runner_before");
    if(action_clock_scale && context)time_step*=action_clock_scale(context);
    JStarsGuest::Cast<RunnerUpdate>(runner_hook.Original())(runner, time_step);
    if (after_action_phase && context &&
        Field<uintptr_t>(context, 0) == guest_base + 0x7aef10)
        after_action_phase(runner, context);
    TraceModelRunner(runner, "model_runner_after");
}

inline void TraceGuardSquareSelector(const void* context, const void* selected) {
    if (!enabled || !context || Field<uintptr_t>(context, 0) != guest_base + 0x7aef10)
        return;
    const auto* record = Field<const void*>(context, 0x50);
    if (!record || Field<int16_t>(record, 0) != 102) return;
    const auto* condition = Field<const void*>(context, 0x40);
    const auto vtable = condition ? Field<uintptr_t>(condition, 0) : 0;
    const int id = Field<int32_t>(context, 8);
    const auto when = JStarsLatency::Stamp();
    JStarsLatency::Record("clone_exit_condition", id,
                          vtable >= guest_base ? vtable - guest_base : 0, selected != nullptr, when);
    JStarsLatency::Record("clone_exit_clock", id, Field<uint32_t>(context, 0x18),
                          Field<uint32_t>(context, 0x1c), when);
}

inline int __attribute__((sysv_abi)) ModelEvent(void* model, const void* message) {
    using Handler = int (__attribute__((sysv_abi)) *)(void*, const void*);
    const bool tick = after_model_tick && Field<uintptr_t>(model, 0) == guest_base + 0x7b1340 &&
                      Field<int32_t>(message, 0x10) == 11;
    if (Field<uintptr_t>(model, 0) == guest_base + 0x7b1340) {
        const auto* context = Field<const void*>(model, 0x890);
        if (context && Field<uintptr_t>(context, 0) == guest_base + 0x7aef10) {
            if (observe_model_action && Field<int32_t>(message, 0x10) == 11)
                observe_model_action(Field<const void*>(model, 0x10), context);
            const auto* record = Field<const void*>(context, 0x50);
            const int animation = record ? Field<int16_t>(record, 0) : -1;
            switch (animation) {
            case 89: case 102: case 126: case 135: case 147: case 150: case 310:
                JStarsLatency::Record("clone_model_event", Field<int32_t>(context, 8),
                                      Field<int32_t>(message, 0x10), animation);
                if (animation == 102 && Field<int32_t>(message, 0x10) == 11) {
                    const auto* owner = Field<const void*>(model, 0x10);
                    if (owner)
                        JStarsLatency::Record("clone_model_rate", Field<int32_t>(context, 8),
                                              Field<uint32_t>(owner, 0xc),
                                              Field<uint32_t>(owner, 0x10));
                }
                break;
            }
        }
    }
    const int result = JStarsGuest::Cast<Handler>(model_event_hook.Original())(model, message);
    if (tick) after_model_tick(model);
    return result;
}

inline int __attribute__((sysv_abi)) StartModelAction(void* model, const void* descriptor) {
    if(reject_clone_model_action && reject_clone_model_action(model,descriptor))return 0;
    alignas(16) unsigned char inherited_descriptor[0xa0]{};
    if(clone_reaction_descriptor)descriptor=clone_reaction_descriptor(model,descriptor,inherited_descriptor);
    using Start = int (__attribute__((sysv_abi)) *)(void*, const void*);
    using Entity = int (__attribute__((sysv_abi)) *)(const void*);
    using Character = int (__attribute__((sysv_abi)) *)(int);
    const auto previous_runner = momo_action_runner;
    if (momo_instant_air_square && descriptor && Field<int32_t>(descriptor, 0) == 0 &&
        Field<int32_t>(descriptor, 4) == 44 && second_clone_allowed && second_clone_allowed() &&
        Field<uintptr_t>(model, 0) == guest_base + 0x7b1340) {
        const int id = JStarsGuest::Cast<Entity>(guest_base + 0x8a3a0)(model);
        if (id >= 0 && JStarsGuest::Cast<Character>(guest_base + 0x3cd40)(id) == 34)
            momo_action_runner = static_cast<const unsigned char*>(model) + 0x7c0;
    }
    const int start_token = before_model_start ? before_model_start(model, descriptor) : -1;
    const auto original = JStarsGuest::Cast<Start>(model_action_hook.Original());
    const auto result = dispatch_model_start ? dispatch_model_start(model,descriptor,original) :
        original(model,descriptor);
    if (after_model_start) after_model_start(model, descriptor, result, start_token);
    momo_action_runner = previous_runner;
    if (Field<uintptr_t>(model, 0) != guest_base + 0x7b1340) return result;
    const auto* context = Field<const void*>(model, 0x890);
    if (!context || Field<uintptr_t>(context, 0) != guest_base + 0x7aef10) return result;
    const auto* record = Field<const void*>(context, 0x50);
    if (!record) return result;
    const int animation = Field<int16_t>(record, 0);
    // 51c40 returns zero on its animation/blend update path as well as
    // returning one on the immediate path. The resolved native context below
    // is the evidence that the requested clone animation actually started.
    if (observe_model_start && animation == 307)
        observe_model_start(model, context, descriptor);
    if (animation == 307 && persistent_clone &&
        persistent_clone(Field<int32_t>(context, 8)) && Field<int32_t>(descriptor, 0) == 0 &&
        Field<int32_t>(descriptor, 4) == 89 && Field<int32_t>(descriptor, 0x20) == -1) {
        const auto id = Field<int32_t>(context, 8);
        if (id == second_clone_id) {
            PlaceClonesBesideNaruto();
            ScheduleSecondClonePlacement(id);
        } else {
            CreateSecondClone(id, model, descriptor, JStarsLatency::Stamp());
        }
    }
    if (animation == 307 || animation == 100) {
        const int id = Field<int32_t>(context, 8);
        const auto when = JStarsLatency::Stamp();
        JStarsLatency::Record("clone_model_start", id, Field<int32_t>(descriptor, 4),
                              Field<int32_t>(descriptor, 0), when);
        JStarsLatency::Record("clone_model_start_source", id, animation,
                              Field<int32_t>(descriptor, 0x20), when);
    }
    return result;
}

inline uintptr_t __attribute__((sysv_abi)) ActionParams(void* actor, const void* params) {
    const auto when = JStarsLatency::Stamp();
    int summon_actor = -1;
    if (when) {
        const auto id = Field<int32_t>(actor, 8);
        const auto action = Field<int32_t>(actor, 0xb4);
        const auto animation = Field<int32_t>(params, 8);
        // 0x35520 copies this parameter block to actor+150. The movement
        // descriptor index is consumed from +16c at 0x2bd1e.
        JStarsLatency::Record("action_params", id, Field<int32_t>(params, 0x1c),
                              Field<uint32_t>(params, 0x3c), when);
        JStarsLatency::Record("action_identity", id, action, animation, when);
        if (id >= 0 && id < battle_entity_slots && action >= 46 && action <= 62) {
            using Character = int (__attribute__((sysv_abi)) *)(int);
            const int character = JStarsGuest::Cast<Character>(guest_base + 0x3cd40)(id);
            JStarsLatency::Record("reaction_character", id, character, action, when);
            JStarsLatency::Record("reaction_timers", id, Field<uint32_t>(actor, 0xad4),
                                  Field<uint32_t>(actor, 0xad8), when);
        }
        // These are the authored base and alternate-form Naruto summon poses.
        // A pose entry is useful for correlating entities, but does not attest
        // that the native summon allocated or registered a fighter.
        if (action == 89 && (animation == 346 || animation == 307)) {
            summon_actor = id;
            JStarsLatency::Record("summon_pose_candidate", id, animation,
                                  Field<int16_t>(params, 0x94), when);
        }
        if (action == 89 && animation == 346)
            TraceSummonStamina(actor, "summon_stamina_pose", when);
    }
    // Sample after the native transition so the getter sees the selected model.
    // 0x3CEC0 is the game's own null-aware actor-to-render-model accessor.
    const auto result = JStarsGuest::Cast<Action>(action_hook.Original())(actor, params);
    if (separate_clone_on_idle && Field<int32_t>(actor, 8) == second_clone_id &&
        Field<int32_t>(actor, 0xb4) == 89 && Field<int32_t>(params, 8) == 0) {
        separate_clone_on_idle = false;
        PlaceClonesBesideNaruto(true);
    }
    if (summon_actor >= 0) {
        using RenderModel = const void* (__attribute__((sysv_abi)) *)(int);
        const auto get_model = JStarsGuest::Cast<RenderModel>(guest_base + 0x3cec0);
        const auto* model = get_model(summon_actor);
        JStarsLatency::Record("summon_render_model", summon_actor,
                              reinterpret_cast<uintptr_t>(model), 0, when);

    }
    return result;
}

inline uint64_t SaikiAssetFingerprint(const unsigned char* data, size_t size) {
    uint64_t hash = 0xcbf29ce484222325;
    for (size_t i = 0; i < size; ++i) hash = (hash ^ data[i]) * 0x100000001b3;
    return hash;
}

template<size_t Size>
inline void LoadSaikiAsset(const char* filename, std::array<unsigned char, Size>& data,
                           uint64_t fingerprint) {
    std::ifstream input(saiki_flight_prototype / filename, std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(data.data()), data.size()) ||
        input.peek() != std::char_traits<char>::eof() ||
        SaikiAssetFingerprint(data.data(), data.size()) != fingerprint)
        throw std::runtime_error(std::string("Invalid Saiki prototype asset: ") + filename);
}

inline void ObserveSaikiPad(int handle, uint32_t buttons) {
    if (handle != 1) return;
    const bool down = (buttons & 512) != 0;
    if (!saiki_r2_down.exchange(down) && down) saiki_r2_pressed.store(true);
}

inline const unsigned char* SaikiNativeDash(const void** runner = nullptr) {
    using GetComponent = const void* (__attribute__((sysv_abi)) *)(const void*, int, int);
    using GetAction = const unsigned char* (__attribute__((sysv_abi)) *)(const void*, int);
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(guest_base + 0x7e5bb8), 0);
    if (!manager || !FindFighterComponent(0)) return nullptr;
    const auto* model = JStarsGuest::Cast<GetComponent>(guest_base + 0x8b0e0)(manager, 0, 3);
    if (!model || Field<uintptr_t>(model, 0) != guest_base + 0x7b1340) return nullptr;
    const auto* action = Field<GetAction>(Field<const void*>(model, 0), 0x50)(model, 11);
    if (!action || Field<uint32_t>(action, 0) != 0x4f41464c ||
        Field<uint32_t>(action, 4) != 7 ||
        SaikiAssetFingerprint(action, 1160) != 0x6de8f1fc4a71aa5a)
        return nullptr;
    if (runner) *runner = static_cast<const unsigned char*>(model) + 0x7c0;
    return action;
}

inline void __attribute__((sysv_abi)) LoadPrototypeActionBody(void* runner, const void* data) {
    if (replace_action_resource) data = replace_action_resource(runner, data);
    if (runner == saiki_action_runner && data && data == saiki_original_action) {
        data = saiki_flight_action.data();
        JStarsLatency::Record("saiki_flight_asset", 0, 11, 18);
    }
    if (runner == momo_action_runner && data) {
        const auto* bytes = static_cast<const unsigned char*>(data);
        constexpr size_t size = 912;
        if (Field<uint32_t>(bytes, 0) == 0x4f41464c && Field<uint32_t>(bytes, 4) == 6 &&
            SaikiAssetFingerprint(bytes, size) == 0x05d68d3c96f8067dULL) {
            // Keep the authored animation sequence and give each attack
            // phase the same native hitbox reference, including on landing.
            static const auto instant = [bytes] {
                std::array<unsigned char, size> copy{};
                std::memcpy(copy.data(), bytes, copy.size());
                std::memcpy(copy.data() + 516, bytes + 516 + 12, 12);
                std::memcpy(copy.data() + 516 + 2 * 12, bytes + 516 + 12, 12);
                return copy;
            }();
            data = instant.data();
            JStarsLatency::Record("momo_instant_air_square", 0, 145, 21);
        }
    }
    if(pin_action_resource)data=pin_action_resource(runner,data);
    JStarsGuest::Cast<NativeActionResourceLoad>(guest_base + 0x89080)(static_cast<unsigned char*>(runner) + 0x10, data);
}
inline void __attribute__((sysv_abi)) LoadPrototypeAction(void* runner,const void* data) {
    if(around_action_resource_load)around_action_resource_load(runner,data,&LoadPrototypeActionBody);
    else LoadPrototypeActionBody(runner,data);
}

inline const void* __attribute__((sysv_abi)) ResolveMovementRecord(int id, int index) {
    using Lookup = const void* (__attribute__((sysv_abi)) *)(int, int);
    if (id == 0 && index == 243 && saiki_flight_allowed && saiki_flight_allowed()) {
        const auto* action = SaikiNativeDash();
        if (action) return saiki_flight_movement.data() + 16 + 243 * 28;
    }
    const auto* native = JStarsGuest::Cast<Lookup>(movement_record_hook.Original())(id, index);
    if (native && replace_movement_record &&
        reinterpret_cast<uintptr_t>(__builtin_return_address(0)) == guest_base + 0x2bd2a)
        native = replace_movement_record(id, index, native);
    if (!fast_r2_animations || !native || index != 114 ||
        reinterpret_cast<uintptr_t>(__builtin_return_address(0)) != guest_base + 0x2bd2a)
        return native;
    using Character = int (__attribute__((sysv_abi)) *)(int);
    static constexpr std::array<uint32_t, 7> prone{
        std::bit_cast<uint32_t>(1.f), 0, 0, 0, 0, std::bit_cast<uint32_t>(1.f), 0};
    if (JStarsGuest::Cast<Character>(guest_base + 0x3cd40)(id) != 30 ||
        std::memcmp(native, prone.data(), sizeof(prone)) != 0) return native;
    // 2DC67 consumes the direction and 2DC6C reads this speed. The native
    // roster references 114 only in the moving phase of actions 91 and 92.
    static constexpr auto tuned = [] {
        auto record = prone;
        record[0] = std::bit_cast<uint32_t>(3.f);
        record[5] = std::bit_cast<uint32_t>(4.f);
        return record;
    }();
    JStarsLatency::Record("ryotsu_prone_motion_record", id, index, 400);
    return tuned.data();
}

inline const void* LocalBattleInput(int id) {
    using Lookup = const void* (__attribute__((sysv_abi)) *)(int);
    const auto* input = JStarsGuest::Cast<Lookup>(guest_base + 0x3b7d0)(id);
    return input && Field<uintptr_t>(input, 0) == guest_base + 0x7b1e20 ? input : nullptr;
}

inline int LocalBattlePlayer(int id) {
    const auto* input = LocalBattleInput(id);
    if (!input || Field<int>(input, 0x20c) != id || Field<int>(input, 0x214) != 1)
        return -1;
    const int player = Field<int>(input, 0x208);
    return static_cast<unsigned>(player) < extra_jump_pads.size() ? player : -1;
}

inline const void* NativeActionRow(int id, int action) {
    using Lookup = const void* (__attribute__((sysv_abi)) *)(int, int);
    const auto* row = JStarsGuest::Cast<Lookup>(guest_base + 0x3e780)(id, action);
    return row && Field<int32_t>(row, 0) == action ? row : nullptr;
}

inline void DescribeActorAction(void* descriptor, int id, int group, const void* row) {
    using Describe = void (__attribute__((sysv_abi)) *)(void*, int, int, const void*,
                                                       const void*, float, float);
    JStarsGuest::Cast<Describe>(guest_base + 0x34be0)(descriptor, id, group, row, nullptr, 1.f, 0.f);
}

inline void DispatchActorAction(int id, int group, const void* row) {
    using Event = void (__attribute__((sysv_abi)) *)(int, int, int, const void*, uintptr_t, uint64_t);
    alignas(16) std::array<unsigned char, 0xa0> descriptor{};
    DescribeActorAction(descriptor.data(), id, group, row);
    JStarsGuest::Cast<Event>(guest_base + 0x3c730)(0x17, id, id, descriptor.data(), 0, 0);
}

inline bool IsYusukeNormal(int action) {
    return (action >= 23 && action <= 42) || (action >= 44 && action <= 46) ||
           action == 131;
}

inline void __attribute__((sysv_abi)) ResolveNormalHit(void* receiver, int* damage,
        int* recoverable, const void* hit, void* context) {
    using Resolve = void (__attribute__((sysv_abi)) *)(void*, int*, int*, const void*, void*);
    const int victim = Field<int>(hit, 8);
    if(JStarsBurstTypes::ReserveUltimateContact(hit,victim) && context == FindFighterComponent(victim)){
        *damage=0;*recoverable=0;
        JStarsLatency::Record("tag_reserve_ultimate_discarded",victim,Field<int>(hit,0),Field<int>(hit,0x64));
        return;
    }
    JStarsGuest::Cast<Resolve>(normal_hit_hook.Original())(receiver, damage, recoverable, hit, context);
    if (*damage > 0 && JStarsBurstTypes::FighterDamageContact(hit, victim) &&
        context == FindFighterComponent(victim)) {
        const int attack = Field<int>(hit, 0x84);
        const auto* source = attack >= 23 && attack <= 25 ? FindFighterComponent(Field<int>(hit, 0)) : nullptr;
        JStarsBurstTypes::RecordCombatResponseHit(victim, context, hit, source ? Field<int>(source, 0x3c) : -1);
    }
    if(adjust_resolved_damage)adjust_resolved_damage(*damage,*recoverable,hit,context);
    if(resolved_hit)resolved_hit(receiver,*damage,hit,context);
    if (*damage <= 0) return;
    // Both native contact builders store the action that created the hit.
    // The source's active action can have moved on by contact resolution.
    const int outcome = Field<int>(hit, 0x14);
    if ((outcome != 1 && outcome != 2) || !IsYusukeNormal(Field<int>(hit, 0x84))) return;
    // Both native builders identify the physical attacker at +0. The +4
    // field is a credit/roster index on the ordinary-fighter branch, and may
    // name another entity after synchronized Tag control changes.
    const int source = Field<int>(hit, 0);
    if (!JStarsBurstTypes::FighterDamageContact(hit, victim) ||
        context != FindFighterComponent(victim) ||
        static_cast<unsigned>(source) >= battle_entity_slots ||
        JStarsBurstTypes::StaminaLocked(source)) return;
    const auto* fighter = FindFighterComponent(source);
    if (!fighter || fighter == context || Field<int>(fighter, 0x3c) != 10 ||
        Field<int>(fighter, 0xac) <= 0) return;
    const int before = Field<int>(fighter, 0xb8);
    const int capacity = Field<int>(fighter, 0xbc);
    using Ceiling = int (__attribute__((sysv_abi)) *)(const void*);
    const int maximum = JStarsGuest::Cast<Ceiling>(guest_base + 0x5e1b0)(fighter);
    if (before < 0 || before > capacity || capacity > maximum || before == maximum) return;
    const int after = std::min(before + 5000, maximum);
    // The blue bar shares the same pool. Grow the usable capacity only
    // when the added stamina crosses it, as the native charge path does.
    const std::array<int, 2> stamina{after, std::max(capacity, after)};
    std::memcpy(const_cast<unsigned char*>(static_cast<const unsigned char*>(fighter)) + 0xb8,
                stamina.data(), sizeof(stamina));
    JStarsLatency::Record("yusuke_normal_stamina_gain", source, after - before, after);
}

inline bool StaminaBroken(int id) {
    const auto* fighter = FindFighterComponent(id);
    return fighter && (Field<uint8_t>(fighter, 0x80) & 0x40);
}

inline int __attribute__((sysv_abi)) SelectActionWithGuardPriority(void* model, void* descriptor) {
    using Select = int (__attribute__((sysv_abi)) *)(void*, void*);
    using Entity = int (__attribute__((sysv_abi)) *)(const void*);
    using Held = int (__attribute__((sysv_abi)) *)(const void*, int);
    const auto select = JStarsGuest::Cast<Select>(action_queue_hook.Original());
    const int selected = select(model, descriptor);
    if (!selected || reinterpret_cast<uintptr_t>(__builtin_return_address(0)) != guest_base + 0x512d2 ||
        Field<uintptr_t>(model, 0) != guest_base + 0x7b1340) return selected;
    const int action = Field<int>(descriptor, 4);
    if (intercept_selected_action && intercept_selected_action(model, descriptor)) return 0;
    if (action >= 16 && action <= 19) {
        const int id = JStarsGuest::Cast<Entity>(guest_base + 0x8a3a0)(model);
        if (StaminaBroken(id)) {
            JStarsLatency::Record("sidestep_stamina_break_blocked", id, action);
            return 0;
        }
    }
    if (action != 10 && action != 11) return selected;
    const int id = JStarsGuest::Cast<Entity>(guest_base + 0x8a3a0)(model);
    const auto* input = id >= 0 ? LocalBattleInput(id) : nullptr;
    if (!input || !Field<Held>(Field<const void*>(input, 0), 0x30)(input, 8)) return selected;
    // A native no-selection result discards the pending queue. Keep an
    // existing Guard action in place instead of restarting its animation.
    const int current = Field<int>(model, 0x594);
    JStarsLatency::Record("guard_blocked_run_start", id, action, current);
    if (current == 1) return 0;
    const auto* guard = NativeActionRow(id, 1);
    if (!guard || Field<int>(guard, 4) != 2) return 0;
    DescribeActorAction(descriptor, id, 0, guard);
    return selected;
}

inline void StartSaikiFlight(void* actor) {
    if (saiki_flight_prototype.empty() || Field<int32_t>(actor, 8) != 0 ||
        !saiki_r2_pressed.exchange(false) || !saiki_r2_down.load() ||
        !saiki_flight_allowed || !saiki_flight_allowed()) return;
    const auto action = Field<int32_t>(actor, 0xb4);
    const auto phase = Field<int32_t>(actor, 0x160);
    if ((action != 8 && action != 9) || (phase != 4 && phase != 5)) return;
    if (!LocalBattleInput(0)) return;
    const auto* row = NativeActionRow(0, 11);
    if (!row) return;
    saiki_original_action = SaikiNativeDash(&saiki_action_runner);
    if (!saiki_original_action) return;
    JStarsLatency::Record("saiki_flight_dispatch", 0, action, phase);
    DispatchActorAction(0, 18, row);
    saiki_original_action = nullptr;
    saiki_action_runner = nullptr;
}

inline int DashSkidGroup(int id) {
    using Component = const void* (__attribute__((sysv_abi)) *)(const void*, int, int);
    using Asset = const void* (__attribute__((sysv_abi)) *)(const void*, int);
    using Parse = void (__attribute__((sysv_abi)) *)(void*, const void*);
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(guest_base + 0x7e5bb8), 0);
    if (!manager || id < 0 || static_cast<uint32_t>(id) >= (Field<uint32_t>(manager, 0x98) >> 1))
        return -1;
    const auto* model = JStarsGuest::Cast<Component>(guest_base + 0x8b0e0)(manager, id, 3);
    if (!model || Field<uintptr_t>(model, 0) != guest_base + 0x7b1340) return -1;
    const auto* asset = Field<Asset>(Field<const void*>(model, 0), 0x50)(model, 0);
    if (!asset || Field<uint32_t>(asset, 0) != 0x4f41464c) return -1;
    alignas(16) std::array<unsigned char, 0xc0> resource{};
    JStarsGuest::Cast<Parse>(guest_base + 0x89090)(resource.data(), asset);
    const auto* groups = Field<const unsigned char*>(resource.data(), 0x10);
    const auto* records = Field<const unsigned char*>(resource.data(), 0x60);
    const auto count = Field<uint32_t>(resource.data(), 0x18) / 2;
    const auto record_count = Field<uint32_t>(resource.data(), 0x68) / 2;
    if (!groups || !records || count > 255) return -1;
    for (uint32_t index = 1; index < count; ++index) {
        const auto* group = groups + index * 8;
        const auto row = Field<uint16_t>(group, 2);
        if (Field<uint16_t>(group, 0) != 2 || row >= record_count) continue;
        const auto* record = records + row * 60;
        if (Field<int16_t>(record, 0) == 43 && Field<int16_t>(record, 4) == 0 &&
            Field<int16_t>(record, 10) == 18) return static_cast<int>(index);
    }
    return -1;
}

inline void CancelRunOnInput(void* actor) {
    if (!fast_r2_animations) return;
    const int action = Field<int>(actor, 0xb4);
    const int animation = Field<int>(actor, 0x158);
    const int phase = Field<int>(actor, 0x160);
    const bool run = action == 10 && phase == 2 && (animation == 38 || animation == 39);
    const bool dash = action == 11 && ((phase == 1 && animation == 41) ||
        (phase == 2 && (animation == 38 || animation == 39 || animation == 42)));
    const bool skid = action == 0 && phase == 0 && (animation == 40 || animation == 43);
    if (!run && !dash && !skid) return;
    using Held = int (__attribute__((sysv_abi)) *)(const void*, int);
    const int id = Field<int>(actor, 8);
    const auto* input = LocalBattleInput(id);
    if (!input) return;
    const auto held = Field<Held>(Field<const void*>(input, 0), 0x30);
    const bool guard = held(input, 8);
    if (!guard && (!dash || held(input, 9))) return;
    const int destination = guard ? 1 : 0;
    // Branch selectors are relative to the active action. Resolve the guard
    // row directly and use the same event that starts native model actions.
    const auto* row = NativeActionRow(id, destination);
    if (!row || Field<int>(row, 4) != (guard ? 2 : 0)) return;
    const int group = guard ? 0 : DashSkidGroup(id);
    if (group < 0) return;
    DispatchActorAction(id, group, row);
    JStarsLatency::Record(guard ? "run_guard_native_action" : "run_release_skid",
                          id, action, animation);
}

inline constexpr uint32_t LandingAttackPresses(uint32_t buttons, uint32_t prior) {
    // Read physical PS4 face buttons before the battle command mapper.
    return buttons & ~prior & 0x9000;
}

// Each delivery records the latest physical edge for both face buttons.
struct LandingPad {
    std::atomic<uint32_t> held{};
    std::array<std::atomic<uint64_t>, 2> presses{};
};
inline std::array<LandingPad, 2> landing_pads;

inline void ObserveLandingPad(int player, uint32_t buttons) {
    if (static_cast<unsigned>(player) >= landing_pads.size()) return;
    auto& pad = landing_pads[player];
    const auto pressed = LandingAttackPresses(buttons, pad.held.exchange(buttons));
    if (pressed & 0x8000) ++pad.presses[0];
    if (pressed & 0x1000) ++pad.presses[1];
}

struct LandingInputSample {
    const void* actor{};
    const void* input{};
    int device{-1};
    std::array<uint64_t, 2> presses{};
};

inline uint32_t SampleLandingPad(LandingInputSample& state, const void* actor, int id,
                                 const void* input, bool network) {
    const auto role=input?JStarsGalleryReplayInput::EffectiveRole(id,Field<int>(input,0x214),Field<int>(input,0x208)):
        JStarsGalleryReplayInput::Role{};
    if (network) {
        if (!input || Field<int>(input, 0x20c) != id ||
            !JStarsNetworkInput::Human(role.route)) {
            state = {};
            return 0;
        }
        const auto held=Field<uint32_t>(input,0x21c);
        const auto fresh=state.actor==actor && state.input==input?held&~uint32_t(state.presses[0]):0u;
        state={actor,input,-2,{held,0}};
        return ((fresh&(1u<<4))?0x8000u:0u)|((fresh&(1u<<5))?0x1000u:0u);
    }
    const int device=role.device;
    if (!input || Field<int>(input, 0x20c) != id || role.route != 1 ||
        static_cast<unsigned>(device) >= landing_pads.size()) {
        state = {};
        return 0;
    }
    const auto pressed=JStarsGalleryReplayInput::Sample(id,JStarsGalleryReplayInput::Signal::LandingFace,0,[&] {
        const auto& pad=landing_pads[device];
        const std::array presses{pad.presses[0].load(),pad.presses[1].load()};
        uint8_t buttons=0;
        if(state.actor==actor && state.input==input && state.device==device){
            if(presses[0]!=state.presses[0])buttons|=1;
            if(presses[1]!=state.presses[1])buttons|=2;
        }
        state={actor,input,device,presses};
        return buttons;
    });
    if(JStarsGalleryReplayInput::Playing())state={actor,input,device,{}};
    return ((pressed&1)?0x8000u:0u)|((pressed&2)?0x1000u:0u);
}

inline bool IsLandingCancelRoute(int character, int action, int clip, int movement) {
    struct Landing { int fighter, action, clip, movement; };
    constexpr Landing routes[]{
        {0,44,34,0},{1,44,34,0},{1,45,150,118},{2,44,147,104},{3,44,147,104},
        {4,45,150,-1},{5,44,34,0},{5,45,150,0},{5,45,34,0},{6,44,147,73},{7,44,147,88},{7,46,34,0},
        {7,41,138,-1},{8,41,138,65},{9,41,34,-1},{9,44,147,82},
        {10,44,34,0},{11,44,147,104},{12,44,34,0},{12,45,34,0},{13,44,147,68},
        {14,44,150,-1},{14,45,147,70},{15,44,34,0},{15,45,34,0},{16,44,34,0},
        {17,44,34,0},{18,44,34,0},{22,44,147,104},{23,44,147,-1},{23,45,34,0},
        {24,45,34,0},{25,44,34,0},{25,45,150,-1},{26,44,34,0},{26,45,150,-1},
        {27,44,34,0},{27,45,34,0},{28,44,147,104},{28,44,34,0},{29,44,34,0},{29,45,34,0},{30,44,147,-1},
        {30,44,34,0},{32,44,34,0},{33,44,147,-1},{34,44,34,0},{34,44,147,104},
        {35,44,34,0},{35,45,150,104},
        {36,44,34,0},{36,45,34,0},{37,44,147,104},{37,44,150,104},{37,44,34,0},
        {38,44,147,104},{39,44,147,104},{39,44,34,0},{40,44,147,104},
        {40,44,34,0},{41,44,147,104}};
    return std::any_of(std::begin(routes), std::end(routes), [&](const Landing& route) {
        return route.fighter == character && route.action == action &&
               route.clip == clip && route.movement == movement;
    });
}

inline const void* LandingComponent(int id, int index, uintptr_t vtable) {
    using Component = const void* (__attribute__((sysv_abi)) *)(const void*, int, int);
    const auto* manager = Field<const void*>(reinterpret_cast<const void*>(guest_base + 0x7e5bb8), 0);
    if (!manager || id < 0 || static_cast<uint32_t>(id) >= (Field<uint32_t>(manager, 0x98) >> 1))
        return nullptr;
    const auto* component = JStarsGuest::Cast<Component>(guest_base + 0x8b0e0)(manager, id, index);
    return component && Field<uintptr_t>(component, 0) == guest_base + vtable ? component : nullptr;
}

inline bool Grounded(int id) {
    const auto* physics = LandingComponent(id, 9, 0x7b1780);
    using ReadFlag = int (__attribute__((sysv_abi)) *)(const void*, int);
    return physics && JStarsGuest::Cast<ReadFlag>(guest_base + 0x608d0)(physics, 2) == 1;
}

inline bool Guarding(int id) {
    const auto* model = LandingComponent(id, 3, 0x7b1340);
    if (!model) return false;
    const int action = Field<int>(model, 0x594);
    if (action == 2) return true;
    if (action != 1 && action != 21) return false;
    const auto* context = Field<const void*>(model, 0x890);
    if (!context || Field<uintptr_t>(context, 0) != guest_base + 0x7aef10) return false;
    const auto* pose = Field<const void*>(context, 0x50);
    return pose && Field<int16_t>(pose, 0) == 1;
}

inline bool StartLandingGroundChain(int id, int character, int action, int destination) {
    using ActionRow = const void* (__attribute__((sysv_abi)) *)(const void*, int);
    using Transition = void (__attribute__((sysv_abi)) *)(void*, const void*);
    auto* model = static_cast<unsigned char*>(const_cast<void*>(LandingComponent(id, 3, 0x7b1340)));
    if (!model) return false;
    const int model_action = Field<int>(model, 0x594);
    if (model_action != action && model_action != 0) return false;
    auto* runner = model + 0x6d0;
    const auto* context = Field<const void*>(runner, 0xd0);
    const auto* resource = runner + 0x10;
    if (Field<uintptr_t>(runner, 0) != guest_base + 0x7aedd0 || !context ||
        Field<uintptr_t>(context, 0) != guest_base + 0x7aee40 ||
        Field<int>(context, 8) != id || Field<const void*>(context, 0x30) != resource)
        return false;
    const auto row = JStarsGuest::Cast<ActionRow>(guest_base + 0x89340);
    const auto* active = row(resource, Field<int>(runner, 0xe0));
    // Oga's command bank does not expose action 44. The current model
    // action and the caller's exact grounded pose still identify his Air Square.
    if (!active || (Field<int>(active, 0) != action && Field<int>(active, 0) != 0 &&
                    !(character == 27 && action == 44)))
        return false;
    // Use an authored command edge so the destination retains its ordinary
    // follow-up inputs and character-specific entry metadata.
    const auto* groups = Field<const unsigned char*>(resource, 0x10);
    const auto* branches = Field<const unsigned char*>(resource, 0x20);
    const auto group_count = Field<uint32_t>(resource, 0x18) / 2;
    const auto branch_count = Field<uint32_t>(resource, 0x28) / 2;
    if (!groups || !branches || group_count < 2 || group_count > 255 ||
        !branch_count || branch_count > 4096) return false;
    const auto find_edge = [&](unsigned group, int wanted, uint8_t entry_selector = 0) -> const unsigned char* {
        if (group >= group_count) return nullptr;
        const auto* source = groups + group * 8;
        const auto first = Field<uint16_t>(source, 4);
        const auto count = Field<uint16_t>(source, 6);
        if (Field<uint16_t>(source, 0) != 1 || first + count > branch_count) return nullptr;
        for (unsigned i = 0; i < count; ++i) {
            const auto* edge = branches + (first + i) * 8;
            const int target = Field<uint8_t>(edge, 0);
            if (target >= group_count || Field<uint8_t>(edge, 1) != entry_selector ||
                Field<uint16_t>(edge, 2) != 0xffff || Field<uint16_t>(edge, 6) != 0) continue;
            const auto* entry = row(resource, target);
            if (entry && Field<int>(entry, 0) == wanted) return edge;
        }
        return nullptr;
    };
    // Some banks route their standing input to a different native row.
    const auto* edge = find_edge(1, destination);
    if (!edge && destination == 23) edge = find_edge(1, 24);
    if (!edge && destination == 35 && character == 7) {
        // Goku's standing Triangle uses entry 1 of action 35.
        edge = find_edge(1, 35, 1);
    }
    if (!edge) {
        // Ryotsu has a native heavy animation but no command edge for it.
        const auto* heavy = character == 30 && destination == 35 ? NativeActionRow(id, 35) : nullptr;
        if (!heavy) return false;
        DispatchActorAction(id, 0, heavy);
        return true;
    }
    JStarsGuest::Cast<Transition>(guest_base + 0x89ac0)(runner, edge);
    return true;
}

struct LandingWindow {
    const void* actor{};
    const void* input{};
    int character{}, action{}, clip{};
    float remaining{};
    uint32_t buffered{};
    bool committed{};
};
struct LandingHistory {
    LandingWindow window;
    LandingInputSample pad;
    uint64_t attempts{};
};
inline thread_local std::array<LandingHistory, battle_entity_slots> offline_landings;
inline std::array<LandingHistory, battle_entity_slots> online_landings;
inline std::array<std::mutex, battle_entity_slots> landing_mutexes;

inline void ResetOnlineLandings() {
    for (size_t id = 0; id < online_landings.size(); ++id) {
        std::lock_guard lock(landing_mutexes[id]);
        auto& history = online_landings[id];
        history.window = {};
        history.pad = {};
        ++history.attempts;
    }
}

inline void CancelAerialGroundChain(void* actor) {
    const auto id = static_cast<unsigned>(Field<int>(actor, 8));
    if (!fast_r2_animations || id >= battle_entity_slots) return;
    const bool network = JStarsGalleryReplayInput::SimulatedOnline();
    auto& history = network ? online_landings[id] : offline_landings[id];
    auto& pad = history.pad;
    auto& window = history.window;
    const auto* input = LocalBattleInput(id);
    const int action = Field<int>(actor, 0xb4);
    const int clip = Field<int>(actor, 0x158);
    const int movement = Field<int>(actor, 0x16c);
    const bool aerial = action == 41 || action == 44 || action == 45 || action == 46;
    // Stand frames can continue a one-tick landing pose. Avoid native physics
    // and character lookups on ordinary neutral or unrelated actions.
    std::unique_lock lock(landing_mutexes[id], std::defer_lock);
    if (!aerial) {
        if (network) lock.lock();
        if (action != 0 || window.actor != actor || !input || window.input != input) {
            SampleLandingPad(pad, actor, id, input, network);
            window = {};
            return;
        }
        if (network) lock.unlock();
    }
    using Character = int (__attribute__((sysv_abi)) *)(int);
    const int character = input ? JStarsGuest::Cast<Character>(guest_base + 0x3cd40)(id) : -1;
    const bool contact = aerial && IsLandingCancelRoute(character, action, clip, movement);
    const float step = Field<float>(actor, 0xbe4);
    const bool live_step = step > 0.f && std::isfinite(step);
    const auto* physics = input && live_step && (contact || !aerial)
        ? LandingComponent(id, 9, 0x7b1780) : nullptr;
    using ReadFlag = int (__attribute__((sysv_abi)) *)(const void*, int);
    const bool grounded = physics && JStarsGuest::Cast<ReadFlag>(guest_base + 0x608d0)(physics, 2) == 1;

    if (network) lock.lock();
    const auto pressed = SampleLandingPad(pad, actor, id, input, network);
    if (!pad.input || window.actor != actor || window.input != pad.input)
        window = {};
    if (!pad.input || (!aerial && !window.actor)) return;
    if ((aerial && !contact) || (window.actor && window.character != character)) {
        window = {};
        return;
    }
    if (!live_step) return;
    if (!grounded) {
        window = {};
        return;
    }
    if (contact && (!window.actor || window.action != action)) {
        // Keep the first native grounded update for impact before dispatching.
        window = {actor, pad.input, character, action, clip, 5.f / 30.f, pressed};
        return;
    }
    if (!window.actor || window.committed) return;
    window.remaining -= step;
    if (window.remaining <= 0.f) return;
    window.buffered |= pressed;
    if (!window.buffered) return;
    const int destination = (window.buffered & 0x8000) ? 23 : 35;
    const int source_action = window.action, source_clip = window.clip;
    const uint64_t attempt = ++history.attempts;
    if (network) {
        window.committed = true;
        lock.unlock();
    }
    const bool started = StartLandingGroundChain(id, character, source_action, destination);
    if (network) {
        lock.lock();
        if (!started && history.attempts == attempt && window.actor == actor && window.input == input)
            window.committed = false;
        lock.unlock();
    } else if (started) {
        window.committed = true;
    }
    if (started) JStarsLatency::Record("aerial_ground_cancel", id, source_clip, destination);
    else if (pressed) JStarsLatency::Record("aerial_ground_route_pending", id, source_clip, destination);
}

inline void __attribute__((sysv_abi)) MotionUpdate(void* actor) {
    const auto original = JStarsGuest::Cast<Update>(update_hook.Original());
    if (motion_override) motion_override(actor, original);
    else original(actor);
    CancelRunOnInput(actor);
    if (after_motion) after_motion(actor);
    CancelAerialGroundChain(actor);
    StartSaikiFlight(actor);
    CaptureClonePlayerStep(actor);
    CorrectSecondClonePlacement(actor);
    if (!enabled) return;
    if (const auto when = JStarsLatency::Stamp()) {
        const auto id = Field<int32_t>(actor, 8);
        if (Field<int32_t>(actor, 0xb4) == 89 && Field<int32_t>(actor, 0x158) == 346)
            TraceSummonStamina(actor, "summon_stamina_tick", when);
        JStarsLatency::Record("motion_descriptor", id, Field<int32_t>(actor, 0x16c),
                              Field<uint8_t>(actor, 0xb38), when);
        // Float bits allow the existing integer CSV writer to remain unchanged.
        JStarsLatency::Record("motion_xz_f32", id, Field<uint32_t>(actor, 0xa90),
                              Field<uint32_t>(actor, 0xa98), when);
        JStarsLatency::Record("motion_y_dt_f32", id, Field<uint32_t>(actor, 0xa94),
                              Field<uint32_t>(actor, 0xbe4), when);
        JStarsLatency::Record("descriptor_xz_f32", id, Field<uint32_t>(actor, 0xa70),
                              Field<uint32_t>(actor, 0xa78), when);
    }
}

inline void __attribute__((sysv_abi)) TraceProjectileStart(void* object, int effect,
    const void* spawn, const void* record, int flags, int variant) {
    using Start = void (__attribute__((sysv_abi)) *)(void*, int, const void*, const void*, int, int);
    if(record && replace_projectile_record)record=replace_projectile_record(object,record);
    JStarsGuest::Cast<Start>(projectile_start_hook.Original())(object, effect, spawn, record, flags, variant);
    if (record && observe_projectile_start) observe_projectile_start(object, record);
    if (!enabled || !record) return;
    const int id = Field<int>(object, 8);
    using Character = int (__attribute__((sysv_abi)) *)(int);
    if (id >= 0 && JStarsGuest::Cast<Character>(guest_base + 0x3cd40)(id) == 8)
        JStarsLatency::Record("frieza_projectile_start", id, Field<int16_t>(record, 2),
                              Field<int16_t>(record, 6));
}

inline void __attribute__((sysv_abi)) TraceAttackRecord(void* component, int record) {
    using Start = void (__attribute__((sysv_abi)) *)(void*, int);
    using Entity = int (__attribute__((sysv_abi)) *)(const void*);
    using Lookup = const void* (__attribute__((sysv_abi)) *)(int);
    const auto original = JStarsGuest::Cast<Start>(attack_record_hook.Original());
    if (skip_attack_bundle && skip_attack_bundle(component, record)) return;
    const auto previous = attack_trace;
    attack_trace = {};
    if (const auto when = JStarsLatency::Stamp()) {
        const int id = JStarsGuest::Cast<Entity>(guest_base + 0x8a3a0)(component);
        if (id >= 0) {
            const int character = JStarsGuest::Cast<int (__attribute__((sysv_abi)) *)(int)>(
                guest_base + 0x3cd40)(id);
            if (character == 4 || character == 8 || character == 32 || character == 34) {
                const auto* controller = JStarsGuest::Cast<Lookup>(guest_base + 0x3bce0)(id);
                const auto* actor = controller && Field<uintptr_t>(controller, 0) == guest_base + 0x7b13c0
                    ? Field<const void*>(controller, 0x28) : nullptr;
                if (actor) {
                    const int action = Field<int>(actor, 0xb4);
                    if ((character == 32 && action == 131) ||
                        (character == 34 && action == 44) || (character == 8 && (action == 88 || action == 89)) ||
                        (character == 4 && action >= 23 && action <= 25)) {
                        attack_trace = {id, record, Field<int>(actor, 0x158)};
                        JStarsLatency::Record("attack_record_requested", id, action, record, when);
                        JStarsLatency::Record("attack_record_animation", id,
                                              Field<int>(actor, 0x158), character, when);
                    }
                }
            }
        }
    }
    original(component, record);
    attack_trace = previous;
}

inline const void* NarutoFirstSquareRecord(void* component, const void* record) {
    if (!fast_r2_animations || JStarsRate::mode != 60 || !component || !record ||
        Field<int16_t>(record, 0) != 1 || Field<int16_t>(record, 2) != 5 ||
        Field<int8_t>(record, 4) != 2 ||
        SaikiAssetFingerprint(static_cast<const unsigned char*>(record), 156) !=
            0x4390024665ec06f4ULL)
        return record;
    using Entity = int (__attribute__((sysv_abi)) *)(const void*);
    using Character = int (__attribute__((sysv_abi)) *)(int);
    using Lookup = const void* (__attribute__((sysv_abi)) *)(int);
    const int id = JStarsGuest::Cast<Entity>(guest_base + 0x8a3a0)(component);
    if (static_cast<unsigned>(id) >= battle_entity_slots ||
        JStarsGuest::Cast<Character>(guest_base + 0x3cd40)(id) != 4)
        return record;
    const auto* controller = JStarsGuest::Cast<Lookup>(guest_base + 0x3bce0)(id);
    const auto* actor = controller && Field<uintptr_t>(controller, 0) == guest_base + 0x7b13c0
        ? Field<const void*>(controller, 0x28) : nullptr;
    if (!actor || Field<int>(actor, 0xb4) != 23) return record;
    const auto* appearance = JStarsGuest::Cast<Lookup>(guest_base + 0x3cd90)(id);
    if (!appearance || Field<uintptr_t>(appearance, 0) != guest_base + 0x7ad860) return record;
    // Base and Sage use the same native action-23 opener. The reworked
    // Cloak opener borrows that branch, so all three share the same record.
    const int form = Field<int>(appearance, 0x3f0);
    const bool cloak = form == 2 && Field<int>(appearance, 0x3f4) == 100;
    if (form != 0 && form != 1 && !cloak) return record;

    // Keep the native fist anchors, offset magnitude and capsule radius.
    // The battle frame's forward axis keeps the offset clear of wrist rotation.
    // Native windows retain this pointer through the active lifetime.
    alignas(16) static const auto corrected = [record] {
        std::array<unsigned char, 156> bytes;
        std::memcpy(bytes.data(), record, bytes.size());
        // A three-tick delay opened on input frame 9. Eight ticks open on
        // frame 14, and two active ticks make frame 16 the first inactive one.
        // The native timer converts the authored 30 Hz values at either rate.
        const int16_t delay = 4;
        const int8_t duration = 1;
        const int16_t fighter_basis = 0;
        const float lateral = 0.f;
        const float forward = Field<float>(record, 0xc);
        std::memcpy(bytes.data() + 2, &delay, sizeof(delay));
        std::memcpy(bytes.data() + 4, &duration, sizeof(duration));
        std::memcpy(bytes.data() + 0xa, &fighter_basis, sizeof(fighter_basis));
        std::memcpy(bytes.data() + 0xc, &lateral, sizeof(lateral));
        std::memcpy(bytes.data() + 0x14, &forward, sizeof(forward));
        return bytes;
    }();
    return corrected.data();
}

inline void __attribute__((sysv_abi)) TraceAttackWindow(void* component, void* timer,
                                                        const void* record) {
    using Initialize = void (__attribute__((sysv_abi)) *)(void*, void*, const void*);
    if (record && replace_attack_record) record = replace_attack_record(component, record);
    const auto* authored = record;
    if (timer) record = NarutoFirstSquareRecord(component, record);
    if (attack_trace.actor >= 0 && record) {
        JStarsLatency::Record("attack_window_created", attack_trace.actor,
                              Field<int16_t>(record, 2), Field<int8_t>(record, 4));
    }
    JStarsGuest::Cast<Initialize>(attack_window_hook.Original())(component, timer, record);
    if (record != authored && !naruto_jab_reported.exchange(true, std::memory_order_relaxed))
        std::fputs("JSTARS_NARUTO_JAB first_square delay_ticks=8 active_ticks=2 basis=fighter fps=60\n", stderr);
    if (momo_instant_air_square && attack_trace.actor >= 0 && attack_trace.record == 21 &&
        attack_trace.animation >= 145 && attack_trace.animation <= 147 &&
        record && Field<int16_t>(record, 2) == 6 && Field<int8_t>(record, 4) == -1 &&
        JStarsGuest::Cast<int (__attribute__((sysv_abi)) *)(int)>(guest_base + 0x3cd40)(
            attack_trace.actor) == 34) {
        using SetTime = void (__attribute__((sysv_abi)) *)(void*, float);
        // Keep the original record and its action-owned lifetime. A zero
        // threshold makes the native collision update eligible immediately.
        JStarsGuest::Cast<SetTime>(guest_base + 0x2f2dd0)(timer, 0.f);
        JStarsLatency::Record("momo_instant_attack_window", attack_trace.actor, 0, -1);
    }
}

inline void Prepare(uintptr_t base, size_t size) {
    if (!enabled && !motion_override && !fast_r2_animations && !persistent_clone_hooks && !battle_lifecycle_hooks &&
        !observe_battle_destroy && !observe_battle_actor && !around_action_resource_load && !pin_action_resource) return;
    auto add = [&](JStarsTraining::EntryHook& hook, size_t rva, const char* prefix,
                   uintptr_t callback) {
        auto patch = hook.Prepare(base, size, rva, JStarsMods::Hex(prefix), callback);
        patch.owner = "replus-motion-probe:observational-hook";
        JStarsMods::plan.patches.push_back(std::move(patch));
    };
    guest_base = base;
    if (fast_r2_animations) {
        JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&ResetOnlineDashAnimations),
                            "online dash animation battle lifecycle");
        JStarsMods::Require(JStarsNetworkInput::RegisterBattleReset(&ResetOnlineLandings),
                            "online landing cancel battle lifecycle");
    }
    if (enabled || persistent_clone_hooks) {
        add(model_event_hook, 0x50d50, "554889e5415741564154534883ec10",
            JStarsGuest::Address(&ModelEvent));
    }
    if (enabled || persistent_clone_hooks || after_model_start || before_model_start || dispatch_model_start) {
        add(model_action_hook, 0x51c40, "554889e54157415653504989f64989ff",
            JStarsGuest::Address(&StartModelAction));
    }
    if ((enabled && probe_clone_model) || persistent_clone_hooks || battle_lifecycle_hooks || observe_battle_destroy)
        add(battle_destroy_hook, 0x8a9d0, "554889e5415741564155415453504989ff",
            JStarsGuest::Address(&DestroyBattleComponents));
    if (!saiki_flight_prototype.empty()) {
        LoadSaikiAsset("saiki-dash-prototype.oam", saiki_flight_action, 0xfc256db3ed9118ae);
        LoadSaikiAsset("saiki-movement-prototype.dat", saiki_flight_movement, 0x5b31563dab3a40b2);
    }
    if (fast_r2_animations || !saiki_flight_prototype.empty())
        add(movement_record_hook, 0x3f360, "554889e54156534189f689f931c04585f6",
            JStarsGuest::Address(&ResolveMovementRecord));
    if (!saiki_flight_prototype.empty() || momo_instant_air_square || replace_action_resource ||
        around_action_resource_load || pin_action_resource) {
        auto replacement = JStarsMods::Hex("ff250000000000000000000000009090");
        const auto callback = JStarsGuest::Address(&LoadPrototypeAction);
        std::memcpy(replacement.data() + 6, &callback, sizeof(callback));
        JStarsMods::plan.patches.push_back({"replus:prototype-action-source", 0x89c80,
            JStarsMods::Hex("4883c710e9f7f3ffff0f1f8000000000"), std::move(replacement)});
    }
    if (fast_r2_animations)
        add(animation_advance_hook, 0x325ca0, "89f1488b4720486bd168488b0c10",
            JStarsGuest::Address(&AdvanceDashAnimation));
    if (fast_r2_animations)
        add(action_queue_hook, 0x51d30, "554889e54157415641554154534883ec18",
            JStarsGuest::Address(&SelectActionWithGuardPriority));
    if (fast_r2_animations)
        add(normal_hit_hook, 0x58220, "554889e54157415641554154534883ec28",
            JStarsGuest::Address(&ResolveNormalHit));
    if (enabled || fast_r2_animations)
        add(runner_hook, 0x89a60, "554889e54157415653504889fbf6430801",
            JStarsGuest::Address(&ModelRunnerUpdate));
    // The jab correction is a production hook; it must not depend on the
    // optional movement trace (whose actor context is absent in normal play).
    if (enabled || replace_attack_record || (fast_r2_animations && JStarsRate::mode == 60)) {
        add(attack_window_hook, 0x65780, "554889e5415741564154534883ec10",
            JStarsGuest::Address(&TraceAttackWindow));
        JStarsMods::plan.patches.back().owner = "replus:first-jab-activation-and-optional-trace";
    }
    if ((enabled && probe_clone_model) || independent_clone_resources)
        add(model_binding_hook, 0x247960, "554889e54156534881ec10040000",
            JStarsGuest::Address(&PublishModelBinding));
    if (enabled || skip_attack_bundle)
        add(attack_record_hook, 0x654e0, "554889e54157415641554154534881ece8010000",
            JStarsGuest::Address(&TraceAttackRecord));
    if (enabled || replace_projectile_record || observe_projectile_start)
        add(projectile_start_hook, 0x7e690, "554889e541574156415541545350",
            JStarsGuest::Address(&TraceProjectileStart));
    if (enabled || observe_battle_actor)
        add(battle_actor_hook, 0x381e0, "554889e54157415653504889f34989ff",
            JStarsGuest::Address(&RegisterBattleActor));
    if (enabled) {
        add(playback_mask_hook, 0x622a0, "b8010000004088f1d3e08b8f80000000",
            JStarsGuest::Address(&PlaybackMask));
        add(action_hook, 0x2b6f0, "554889e54157415653504889fb488dbb50010000",
            JStarsGuest::Address(&ActionParams));
        add(action_reset_hook, 0x2b790, "554889e54157415653504889fb486383b4000000",
            JStarsGuest::Address(&ActionReset));
    }
    if (enabled || motion_override || fast_r2_animations || persistent_clone_hooks)
        add(update_hook, 0x2dc20, "554889e541574156534883ec284889fb",
            JStarsGuest::Address(&MotionUpdate));
    auto& patches = JStarsMods::plan.patches;
    std::sort(patches.begin(), patches.end(),
              [](const auto& a, const auto& b) { return a.rva < b.rva; });
}
}
