// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "jstars_guest.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace JStarsCloneRelations {
template<class T> inline T Read(const void* object, size_t offset) {
    T value{};
    std::memcpy(&value, static_cast<const unsigned char*>(object) + offset, sizeof(value));
    return value;
}
template<class T> inline void Write(void* object, size_t offset, T value) {
    std::memcpy(static_cast<unsigned char*>(object) + offset, &value, sizeof(value));
}
inline int Actor(const void* participant) {
    const auto* descriptor = participant ? Read<const void*>(participant, 0x38) : nullptr;
    return descriptor ? Read<int>(descriptor, 0) : -1;
}
inline void* Relation(const void* ai, int actor) {
    auto* link = ai ? Read<void*>(ai, 0x60) : nullptr;
    // Native battle actors are bounded at 24. Leave headroom for native list
    // sentinels, but do not follow a corrupt or cyclic list indefinitely.
    for (unsigned n = 0; link && n < 64; ++n) {
        auto* record = Read<void*>(link, 0x10);
        if (!record) return nullptr;
        if (Actor(Read<const void*>(record, 0x18)) == actor) return record;
        link = Read<void*>(record, 8);
    }
    return nullptr;
}
inline bool Ensure(uintptr_t base, void* ai, void* other_ai) {
    const int actor = Actor(other_ai);
    if (!base || !ai || actor < 0 || actor >= 24) return false;
    if (auto* existing = Relation(ai, actor))
        return Read<const void*>(existing, 0x18) == other_ai;
    if (Read<unsigned>(ai, 0x70) >= 64) return false;
    // Use the game's allocator, record constructor, and intrusive-list producer.
    // The consumer at 0x9f60 must receive a real record; skipping its hit event
    // would conceal the crash and lose combat state.
    using Add = void(__attribute__((sysv_abi)) *)(void*, void*);
    JStarsGuest::Cast<Add>(base + 0xb500)(ai, other_ai);
    auto* record = Relation(ai, actor);
    return record && Read<const void*>(record, 0x18) == other_ai;
}
inline bool Remove(uintptr_t base, void* ai, void* other_ai) {
    if (!base || !ai || !other_ai) return false;
    auto* record = Relation(ai, Actor(other_ai));
    if (!record || Read<const void*>(record, 0x18) != other_ai) return false;
    // Native registry removal invalidates these caches before another think.
    // Our unregistered passive participant needs the same invalidation before
    // the native destructor releases the corresponding list record.
    for (size_t offset : {size_t{0x78}, size_t{0x80}, size_t{0x88}})
        if (Read<const void*>(ai, offset) == record) Write(ai, offset, static_cast<void*>(nullptr));
    using Erase = int(__attribute__((sysv_abi)) *)(void*, void*);
    return JStarsGuest::Cast<Erase>(base + 0xb570)(ai, other_ai) != 0;
}
inline void Destroy(uintptr_t base, void* participant) {
    if (!participant) return;
    using Destruct = void(__attribute__((sysv_abi)) *)(void*);
    JStarsGuest::Cast<Destruct>(base + 0x9c90)(participant);
    JStarsGuest::Cast<Destruct>(base + 0x3e91d0)(participant);
}
inline void* Create(uintptr_t base, void* registry, const void* owner_ai, int actor, int team) {
    if (!base || !registry || !owner_ai || actor < 0 || actor >= 24) return nullptr;
    using Lookup = void*(__attribute__((sysv_abi)) *)(int);
    constexpr uintptr_t lookups[]{0x3ccb0, 0x3fcb0, 0x3b980, 0x3bb30, 0x3bc50,
                                  0x3b8f0, 0x3bd70, 0x3bbc0, 0x3c160, 0x3c1f0};
    void* parts[10]{};
    for (size_t i = 0; i < 10; ++i)
        parts[i] = JStarsGuest::Cast<Lookup>(base + lookups[i])(actor);
    // These are dereferenced by the native relationship/event consumers.
    // Optional helper components remain null, exactly as actor lookup reports.
    if (!parts[0] || !parts[2] || !parts[4] || !parts[5] || !parts[6] || !parts[7]) return nullptr;
    using Allocate = void*(__attribute__((sysv_abi)) *)(size_t);
    using Construct = void(__attribute__((sysv_abi)) *)(void*, int);
    using Configure = void(__attribute__((sysv_abi)) *)(void*);
    auto allocate = JStarsGuest::Cast<Allocate>(base + 0x3e8fb0);
    auto* participant = allocate(0x1d0);
    if (!participant) return nullptr;
    const int identity = Read<int>(registry, 0x18);
    Write(registry, 0x18, identity + 1);
    // Complete native construction gives the participant its own mutable action
    // table and behavior engines. Other AIs inspect those tables even when this
    // participant never thinks; a small ID-only proxy is insufficient.
    JStarsGuest::Cast<Construct>(base + 0x99a0)(participant, identity);
    auto* descriptor = allocate(0x58);
    if (!descriptor) { Destroy(base, participant); return nullptr; }
    std::memset(descriptor, 0, 0x58);
    Write(descriptor, 0, actor);
    for (size_t i = 0; i < 10; ++i) Write(descriptor, 8 + i * 8, parts[i]);
    Write(participant, 0x38, descriptor);
    Write(participant, 0x28, Read<int>(owner_ai, 0x28));
    Write(participant, 0x2c, team);
    Write(participant, 0x30, Read<int>(owner_ai, 0x30));
    Write(participant, 0x34, Read<int>(owner_ai, 0x34));
    Write(participant, 0x24, Read<unsigned>(participant, 0x24) | 1u);
    // Same initialization as afc0, with the helper's actual actor ID instead
    // of afc0's roster-slot remapping back to Prime Naruto.
    JStarsGuest::Cast<Configure>(base + 0xb150)(participant);
    return participant;
}
}
