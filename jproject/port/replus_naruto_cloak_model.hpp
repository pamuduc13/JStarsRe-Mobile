// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"

#include "replus_motion_probe.hpp"

namespace JStarsNarutoCloakModel {
inline constexpr uintptr_t FighterAppearance = 0x7ad860, HelperAppearance = 0x7ad560;
inline constexpr uintptr_t FullMeshType = 0x7cbd30;
inline constexpr size_t HelperRecord = 0x2e8, ExternalRecord = 0x40;
inline constexpr size_t LoaderSlot = 0x48, LoaderCharacter = 0x4c;
inline constexpr int Naruto = 4;
inline constexpr unsigned FaceProfileRows = 144;
inline uintptr_t base{};
inline JStarsTraining::EntryHook publish_hook, release_hook;

template<class T> inline T Field(const void* object, size_t offset) {
    return object ? JStarsMotionProbe::Field<T>(object, offset) : T{};
}
template<class T> inline void Write(void* object, size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}
template<class Function> inline auto Native(size_t address) {
    return JStarsGuest::Cast<Function>(base + address);
}
inline auto* At(void* object, size_t offset) {
    return static_cast<unsigned char*>(object) + offset;
}

struct ModelSlot {
    alignas(16) std::array<unsigned char, 0x30> record{};
    void* appearance{};
    void* original_mesh{};
    int key{-1};
};
struct Provider {
    const void* loader{};
    void* external{};
    std::array<ModelSlot, 2> models{};
};
inline std::array<Provider, 4> providers{};
inline std::mutex model_mutex;

inline bool FullMesh(const void* mesh) {
    return Field<uintptr_t>(mesh, 0) == base + FullMeshType;
}

// The native form-100 switch binds these tables after constructing the mesh.
// The helper's first action can query the face table before any later pose tick.
inline void BindCloakProfiles(void* mesh, const void* external, const void* face_profile) {
    using Get = const void* (__attribute__((sysv_abi)) *)(const void*, int, int);
    using Bind = void (__attribute__((sysv_abi)) *)(void*, const void*);
    using BindChannel = void (__attribute__((sysv_abi)) *)(void*, const void*, int);
    Native<Bind>(0x1e8360)(mesh, face_profile);
    for (int channel = 0; channel < 2; ++channel) {
        if (const auto* motion = Native<Get>(0xd2af0)(external, channel, 0))
            Native<BindChannel>(0x1e80f0)(mesh, motion, channel);
    }
    const auto asset = Native<Get>(0xd2b10);
    if (const auto* lighting = asset(external, 3, 0))
        Native<Bind>(0x1e89f0)(mesh, lighting);
    for (int channel = 0; channel < 3; ++channel) {
        if (const auto* profile = asset(external, 4 + channel, 0))
            Native<BindChannel>(0x1e9010)(mesh, profile, channel);
    }
}

inline bool ReadyCloakMesh(const void* mesh) {
    if (!FullMesh(mesh)) return false;
    const auto* face = Field<const unsigned char*>(mesh, 0xb90);
    return face && Field<unsigned>(face, 0) == FaceProfileRows &&
        Field<const void*>(mesh, 0xb98) == face + 0x10;
}

inline bool CloakFighter(const void* appearance) {
    return Field<uintptr_t>(appearance, 0) == base + FighterAppearance &&
        Field<int>(appearance, 0x3f0) == 2 && Field<int>(appearance, 0x3f4) == 100;
}

inline void Bind(ModelSlot& slot, bool cloak) {
    using Link = void (__attribute__((sysv_abi)) *)(void*, void*, const void*);
    using Publish = void (__attribute__((sysv_abi)) *)(const void*, int);
    auto* helper = At(slot.appearance, HelperRecord);
    auto* external = slot.record.data();
    auto* selected = cloak ? external : helper;
    // The native form setter carries draw flags from the previous mesh.
    alignas(16) std::array<unsigned char, 0x30> previous{};
    Write(previous.data(), 0, Field<void*>(helper, 0));
    Write(helper, 0, cloak ? Field<void*>(external, 0) : slot.original_mesh);
    Native<Link>(0x11360)(At(slot.appearance, 0x328), selected, previous.data());
    Native<Publish>(0x111e0)(selected, slot.key);
}
inline void Unbind(ModelSlot& slot, bool destroying_helper = false) {
    if (!slot.appearance) return;
    auto* helper = At(slot.appearance, HelperRecord);
    if (Field<void*>(helper, 0) == Field<void*>(slot.record.data(), 0)) {
        // Native helper destruction has already removed its controllers.
        if (destroying_helper) Write(helper, 0, slot.original_mesh);
        else Bind(slot, false);
    }
    slot.appearance = nullptr;
    slot.original_mesh = nullptr;
    slot.key = -1;
}

inline bool Attach(void* appearance, const void* fighter) {
    if (Field<uintptr_t>(appearance, 0) != base + HelperAppearance ||
        !CloakFighter(fighter) ||
        Field<int>(appearance, 0x2f0) != 1) return false;
    const auto* loader = Field<const void*>(fighter, 0x10);
    if (!loader || Field<const void*>(appearance, 0x10) != loader ||
        Field<int>(loader, LoaderCharacter) != Naruto) return false;
    // Both native helper appearances inherit their owner's match resource slot.
    const int match_slot = Field<int>(loader, LoaderSlot);
    if (match_slot < 0 || Field<int>(appearance, 0x2c8) != match_slot) return false;
    const auto* external = Field<const void*>(loader, 0xd8);
    const auto* binding = Field<const void*>(appearance, 0x68);
    if (!external || !binding) return false;
    const int key = Field<int>(binding, 0x10);
    if (key < 0) return false;

    std::scoped_lock lock(model_mutex);
    for (auto& provider : providers) {
        if (provider.loader != loader || provider.external != external) continue;
        for (const auto& slot : provider.models)
            if (slot.appearance == appearance) return true;
        const auto available = std::find_if(provider.models.begin(), provider.models.end(), [](const auto& slot) {
            return !slot.appearance && ReadyCloakMesh(Field<const void*>(slot.record.data(), 0));
        });
        if (available == provider.models.end()) return false;
        auto* original = Field<void*>(appearance, HelperRecord);
        if (!FullMesh(original) || original == Field<void*>(available->record.data(), 0)) return false;
        available->appearance = appearance;
        available->original_mesh = original;
        available->key = key;
        Bind(*available, true);
        return true;
    }
    return false;
}

inline void Detach(void* appearance) {
    if (!appearance) return;
    std::scoped_lock lock(model_mutex);
    for (auto& provider : providers)
        for (auto& slot : provider.models)
            if (slot.appearance == appearance) {
                Unbind(slot);
                return;
            }
}
inline void Reset() {
    std::scoped_lock lock(model_mutex);
    for (auto& provider : providers)
        for (auto& slot : provider.models) Unbind(slot);
}

using Release = void (__attribute__((sysv_abi)) *)(void*);

inline void __attribute__((sysv_abi)) ReleaseModel(void* record) {
    const auto release = JStarsGuest::Cast<Release>(release_hook.Original());
    std::array<ModelSlot, 2> retired{};
    {
        std::scoped_lock lock(model_mutex);
        for (auto& provider : providers) {
            if (!provider.external) continue;
            if (record == At(provider.external, ExternalRecord)) {
                for (auto& slot : provider.models) Unbind(slot);
                retired = provider.models;
                provider = {};
                break;
            }
            for (auto& slot : provider.models)
                if (slot.appearance && record == At(slot.appearance, HelperRecord))
                    Unbind(slot, true);
        }
    }
    for (auto& slot : retired)
        if (Field<int>(slot.record.data(), 8)) release(slot.record.data());
    release(record);
}

inline void __attribute__((sysv_abi)) Publish(void* loader, void* external) {
    using Publish = void (__attribute__((sysv_abi)) *)(void*, void*);
    JStarsGuest::Cast<Publish>(publish_hook.Original())(loader, external);
    const auto* parameters = Field<const void*>(external, 0x10);
    if (Field<int>(loader, LoaderCharacter) != Naruto || Field<int>(external, 4) != 1 ||
        Field<uint32_t>(parameters, 0) != 0x4c505455 || Field<int16_t>(parameters, 8) != 3 ||
        Field<int16_t>(parameters, 0xa) != 7 || Field<int>(external, 0x48) != 1 ||
        !FullMesh(Field<const void*>(external, ExternalRecord))) return;
    const auto* texture = Field<const void*>(external, 0x20);
    const auto* mesh = Field<const void*>(external, 0x28);
    if (!texture || !mesh) return;
    using Get = const void* (__attribute__((sysv_abi)) *)(const void*, int, int);
    const auto* face_profile = Native<Get>(0xd2b10)(external, 2, 0);
    if (Field<unsigned>(face_profile, 0) != FaceProfileRows) return;

    std::scoped_lock lock(model_mutex);
    auto vacant = providers.end();
    for (auto it = providers.begin(); it != providers.end(); ++it) {
        if (it->external == external || it->loader == loader) return;
        if (!it->external && vacant == providers.end()) vacant = it;
    }
    if (vacant == providers.end()) return;
    vacant->loader = loader;
    vacant->external = external;
    using Create = void (__attribute__((sysv_abi)) *)(const void*, const void*, const void*,
        void*, void*, void*, int, int);
    using Style = void (__attribute__((sysv_abi)) *)(void*, const void*, int);
    const auto create = Native<Create>(0x10ea0);
    for (auto& slot : vacant->models) {
        auto* record = slot.record.data();
        // The type-three slot-zero constructor at d1fa0 creates native
        // skeletal playback buffers independent from the fighter's.
        create(texture, mesh, nullptr, record, record + 0x10, record + 0x18,
               Field<int>(external, 0x174), -1);
        Write(record, 8, 1);
        auto* instance = Field<void*>(record, 0);
        if (FullMesh(instance)) {
            Native<Style>(0x11450)(instance, Field<const void*>(loader, 0x130), -1);
            BindCloakProfiles(instance, external, face_profile);
        } else {
            JStarsGuest::Cast<Release>(release_hook.Original())(record);
            slot = {};
        }
    }
    if (JStarsMotionProbe::enabled)
        JStarsLatency::Record("naruto_cloak_models_preloaded", -1,
            Field<void*>(vacant->models[0].record.data(), 0) != nullptr,
            Field<void*>(vacant->models[1].record.data(), 0) != nullptr);
}

inline void Prepare(uintptr_t address, size_t size) {
    base = address;
    auto publish = publish_hook.Prepare(address, size, 0x93ee0,
        JStarsMods::Hex("554889e54156534989fe4989b6d8000000"), uintptr_t(&Publish));
    auto release = release_hook.Prepare(address, size, 0x11100,
        JStarsMods::Hex("554889e553504889fb837b08007433"), uintptr_t(&ReleaseModel));
    publish.owner = release.owner = "replus:naruto-cloak-model";
    JStarsMods::plan.patches.push_back(std::move(publish));
    JStarsMods::plan.patches.push_back(std::move(release));
}
}
