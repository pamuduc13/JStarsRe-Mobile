// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "rollback_particle_ranges.hpp"
#include <Windows.h>
#include <bcrypt.h>
#include <cstring>

namespace JStarsRollbackParticle {

inline constexpr size_t NativeWorkerRva = 0x421760;
inline constexpr size_t NativeWorkerSize = 0x0b04;
inline constexpr std::array<unsigned char, 32> NativeWorkerDigest{
    0xc4,0xd9,0xdf,0x87,0x03,0x8c,0x39,0xea,0x32,0x37,0xe1,0x61,0x2a,0xf9,0x9a,0x0c,
    0x13,0x4d,0x19,0x54,0xff,0xc3,0x49,0xbb,0x78,0x67,0x89,0xa4,0xb1,0x4f,0x5b,0x37,
};

// Call during hook installation while the pinned native image is stable.
inline bool ValidateNativeWorker(uintptr_t module_base, size_t image_size) noexcept {
    if (!module_base || image_size > UINTPTR_MAX-module_base || NativeWorkerRva > image_size ||
        NativeWorkerSize > image_size-NativeWorkerRva) return false;
    const auto start = module_base + NativeWorkerRva;
    auto* code = reinterpret_cast<unsigned char*>(start);
    MEMORY_BASIC_INFORMATION memory{};
    if (VirtualQuery(code, &memory, sizeof(memory)) != sizeof(memory) || memory.State != MEM_COMMIT ||
        (memory.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    const auto protection = memory.Protect & 0xff;
    if (protection != PAGE_EXECUTE_READ && protection != PAGE_EXECUTE_READWRITE &&
        protection != PAGE_EXECUTE_WRITECOPY) return false;
    const auto offset = start - reinterpret_cast<uintptr_t>(memory.BaseAddress);
    if (offset >= memory.RegionSize || NativeWorkerSize > memory.RegionSize-offset) return false;
    std::array<unsigned char, 32> digest{};
    return BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, code, static_cast<ULONG>(NativeWorkerSize),
                      digest.data(), static_cast<ULONG>(digest.size())) >= 0 && digest == NativeWorkerDigest;
}

enum class Shape : uint8_t { MissingJob, Empty, Invalid, RangeMetadata };

struct JobObservation {
    std::array<uintptr_t, 3> starts{};
    uint32_t slots{};
    Shape shape{};
    Range inputs{};
    std::array<Range, 2> writable{};
};

struct WorkerObservation {
    uintptr_t descriptor{}, job{}, manager{};
    uint32_t serial{}, descriptor_index{UINT32_MAX};
    JobObservation footprint{};
};

inline void (*observe_worker)(const WorkerObservation&, bool entering) noexcept {};

// Only read fields used by the pinned callback while the worker owns its job.
// Return addresses and range arithmetic. Ownership, lifetimes and pointed-to
// data are outside this observation. Keep the result before descriptor release.
inline JobObservation ReadWorkerJob(const void* job) noexcept {
    JobObservation observation{};
    if (!job) return observation;
    const auto* bytes = static_cast<const uint8_t*>(job);
    std::memcpy(&observation.slots, bytes+0x38, sizeof(observation.slots));
    if (!observation.slots) {
        observation.shape = Shape::Empty;
        return observation;
    }

    static_assert(sizeof(uintptr_t) == 8);
    std::memcpy(observation.starts.data(), bytes+0x20, sizeof(observation.starts));
    observation.shape = Shape::Invalid;
    std::array<Range, 3> ranges{};
    for (size_t index=0; index<ranges.size(); ++index) {
        const auto begin = observation.starts[index];
        const auto stride = Strides[index];
        if (!begin || (begin & 0xf) || observation.slots > (UINTPTR_MAX-begin)/stride)
            return observation;
        ranges[index] = {begin, begin+static_cast<uintptr_t>(observation.slots)*stride};
        for (size_t prior=0; prior<index; ++prior)
            if (Intersects(ranges[prior], ranges[index])) return observation;
    }
    observation.shape = Shape::RangeMetadata;
    observation.inputs = ranges[0];
    observation.writable = {ranges[1], ranges[2]};
    return observation;
}

}
