// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace JStarsRollbackParticle {

inline constexpr std::array<uint32_t, 3> Strides{0x170, 0x130, 0x80};
inline constexpr uint32_t ProducerStrideSlots = 1600;

struct Range {
    uintptr_t begin{}, end{};
};

struct AllocationBinding {
    uint64_t generation{};
    std::array<Range, 3> arrays;
};

struct Job {
    uint64_t generation{};
    std::array<uintptr_t, 3> starts;
    uint32_t slots{};
};

struct Footprint {
    uint64_t first_slot{};
    Range inputs;
    std::array<Range, 2> writable;
};

inline bool Intersects(Range a, Range b) noexcept {
    return a.begin < b.end && b.begin < a.end;
}

// The caller owns the three extents and supplies a validated allocation
// generation. Matching raw addresses alone cannot establish that ownership.
// No array bytes are read here. The returned write ranges are conservative.
inline std::optional<Footprint> Resolve(const AllocationBinding& binding, const Job& job) noexcept {
    if (!binding.generation || binding.generation != job.generation || !job.slots)
        return std::nullopt;

    std::array<Range, 3> slices;
    uint64_t first_slot{};
    for (size_t index = 0; index < slices.size(); ++index) {
        const auto array = binding.arrays[index];
        const auto start = job.starts[index];
        const auto stride = Strides[index];
        if (!array.begin || array.end <= array.begin || (array.begin & 0xf) ||
            (array.end - array.begin) % stride || start < array.begin || start >= array.end)
            return std::nullopt;
        const auto offset = start - array.begin;
        if (offset % stride || job.slots > (array.end - start) / stride)
            return std::nullopt;
        const auto bytes = static_cast<uintptr_t>(job.slots) * stride;
        const auto slot = offset / stride;
        if (!index) first_slot = slot;
        else if (slot != first_slot) return std::nullopt;
        for (size_t earlier = 0; earlier < index; ++earlier)
            if (Intersects(array, binding.arrays[earlier])) return std::nullopt;
        slices[index] = {start, start + bytes};
    }
    return Footprint{first_slot, slices[0], {slices[1], slices[2]}};
}

}
