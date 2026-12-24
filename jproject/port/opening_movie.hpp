// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include "frame_rate.hpp"
#include "training_hooks.hpp"
#include <cstdio>
#include <mutex>
#include <vector>

namespace JStarsOpeningMovie {
inline uintptr_t base{};
inline std::mutex scenes_mutex;
inline std::vector<void*> active_scenes;
inline JStarsTraining::EntryHook construct, destroy, delete_scene;
using SceneFunction = void (__attribute__((sysv_abi)) *)(void*);

inline void SetMovieRate(bool active) {
    using SetRate = void (__attribute__((sysv_abi)) *)(int);
    const int rate = active ? 30 : JStarsRate::mode;
    JStarsGuest::Cast<SetRate>(base + 0x404330)(rate);
    JStarsRate::movie_active.store(active, std::memory_order_release);
    std::fprintf(stderr, "JSTARS_MOVIE_TIMING fps=%d\n", rate);
}

inline void BeginScene(void* scene) {
    std::lock_guard lock(scenes_mutex);
    if (std::ranges::find(active_scenes, scene) != active_scenes.end()) return;
    active_scenes.push_back(scene);
    if (active_scenes.size() == 1) SetMovieRate(true);
}

inline void EndScene(void* scene) {
    std::lock_guard lock(scenes_mutex);
    if (std::erase(active_scenes, scene) && active_scenes.empty()) SetMovieRate(false);
}

inline void __attribute__((sysv_abi)) Construct(void* scene) {
    using MovieSelection = const unsigned char* (__attribute__((sysv_abi)) *)();
    const auto* selection = JStarsGuest::Cast<MovieSelection>(base + 0xde310)();
    int movie = -1;
    if (selection) std::memcpy(&movie, selection + 0x24, sizeof(movie));
    // The shared scene uses selector 0 for opening, 1 for staff roll and
    // 2 for the main-mode movie. Enter the original rate before setup.
    const bool plays_movie = movie >= 0 && movie <= 2;
    if (plays_movie) BeginScene(scene);
    JStarsGuest::Cast<SceneFunction>(construct.Original())(scene);
    if (plays_movie) {
        const void* player{};
        std::memcpy(&player, static_cast<const unsigned char*>(scene) + 0x31f0, sizeof(player));
        if (!player) EndScene(scene);
    }
}

template<JStarsTraining::EntryHook& Hook>
inline void __attribute__((sysv_abi)) Destroy(void* scene) {
    JStarsGuest::Cast<SceneFunction>(Hook.Original())(scene);
    EndScene(scene);
}

inline void Prepare(uintptr_t address, size_t size) {
    if (JStarsRate::mode != 60) return;
    base = address;
    const auto add = [&](auto& hook, size_t rva, const char* prefix, uintptr_t callback) {
        auto patch = hook.Prepare(base, size, rva, JStarsMods::Hex(prefix), callback);
        patch.owner = "builtin-fps60:movie-scene";
        JStarsMods::plan.patches.push_back(std::move(patch));
    };
    add(construct, 0x197220, "554889e54157415653504889fb31d231c9",
        JStarsGuest::Address(&Construct));
    add(destroy, 0x1973f0, "554889e553504889fb488d05f0f56200",
        reinterpret_cast<uintptr_t>(&Destroy<destroy>));
    add(delete_scene, 0x197360, "554889e553504889fb488d0580f66200",
        reinterpret_cast<uintptr_t>(&Destroy<delete_scene>));
}
}
