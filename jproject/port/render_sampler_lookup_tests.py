# SPDX-License-Identifier: GPL-2.0-or-later
"""Compare native and adapted sampler binding and garbage collection without a GPU."""
import argparse
import json
from pathlib import Path
import subprocess
import sys


root = Path.cwd()
source = Path(__file__).resolve().parent
sys.path[:0] = [str(source), str(root)]
from jstars.workbench import windows_environment, tool
from render_image_lookup_adapt import texture_cache, verify_region_inputs


parser = argparse.ArgumentParser()
parser.add_argument('--out', type=Path,
                    default=root / '.workbench/training-rule-performance/renderer-review/sampler')
out = parser.parse_args().out.resolve()
assert out.is_relative_to(root)
out.mkdir(parents=True, exist_ok=True)
upstream = root / '.workbench/windows-port/pivot-20261028/upstream'
verify_region_inputs(upstream)

original = (upstream / 'src/video_core/texture_cache/texture_cache.cpp').read_text()
adapted = texture_cache(original)


def extract_functions(text, cache_name):
    parts = []
    for start, stop in (
        ('vk::Sampler TextureCache::GetSampler', 'void TextureCache::RegisterImage'),
        ('void TextureCache::GarbageCollectSamplers', 'void TextureCache::RunGarbageCollector'),
        ('TextureCache::~TextureCache()', '\n'),
    ):
        begin = text.index(start)
        end = text.index(stop if not start.startswith('TextureCache::~') else '\n\n', begin)
        parts.append(text[begin:end].replace('TextureCache', cache_name))
    return '\n'.join(parts)


fixture = r"""
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <deque>
#include <functional>
#include <new>
#include <unordered_map>
#define XXH_INLINE_ALL
#include "xxhash.h"
#include "common/lru_cache.h"
#include "render_sampler_lookup.hpp"

namespace vk { using Sampler = u64; }
namespace AmdGpu {
struct Sampler { u64 raw0, raw1; };
using BorderColorBuffer = u64;
}
namespace JStarsImageLookup { void InvalidateTargets() {} }

u64 hash_calls{};
u64 creations{};
u64 CountedHash(const void* data, size_t size) {
    ++hash_calls;
    return XXH3_64bits(data, size);
}
u64 HashCombine(u64 a, u64 b) {
    return a ^ (b + 0x9e3779b97f4a7c15ULL + (a << 6) + (a >> 2));
}
#define XXH3_64bits CountedHash

struct Sampler : Common::LRUNode<> {
    u64 hash{};
    u64 handle{};
    bool active{true};
    vk::Sampler Handle() const { assert(active); return handle; }
};
struct Slots {
    std::deque<Sampler> data;
    size_t Insert(u64 instance, const AmdGpu::Sampler&, u64, bool) {
        data.emplace_back();
        data.back().handle = instance + ++creations;
        return data.size() - 1;
    }
    Sampler& operator[](size_t index) { return data.at(index); }
    size_t GetSlotId(const Sampler& item) const {
        for (size_t i = 0; i < data.size(); ++i) {
            if (&data[i] == &item) return i;
        }
        std::abort();
    }
    void Erase(size_t index) { data[index].active = false; }
};
struct State {
    u64 instance{};
    u64 gc_tick{};
    u64 total_used_samplers{};
    u64 trigger_gc_samplers{1024};
    u64 pressure_gc_samplers{2048};
    u64 critical_gc_samplers{4096};
    std::unordered_map<u64, size_t> samplers;
    Slots slot_samplers;
    Common::LRUCache<Sampler> sampler_lru_cache;

    explicit State(u64 id = 0) : instance{id} {}
    const Sampler& Get(vk::Sampler handle) const {
        for (const auto& sampler : slot_samplers.data) {
            if (sampler.handle == handle) return sampler;
        }
        std::abort();
    }
};
struct NativeCache : State {
    using State::State;
    ~NativeCache();
    vk::Sampler GetSampler(const AmdGpu::Sampler&, u64, bool);
    void GarbageCollectSamplers();
};
struct PatchedCache : State {
    using State::State;
    ~PatchedCache();
    vk::Sampler GetSampler(const AmdGpu::Sampler&, u64, bool);
    void GarbageCollectSamplers();
};

// NATIVE_ROUTINES
// ADAPTED_ROUTINES

template <typename Cache>
u64 RepeatedBindings() {
    Cache cache;
    const auto baseline = hash_calls;
    constexpr AmdGpu::Sampler common[]{{0x12, 0x5100000}, {0x212, 0x5d00000}};
    for (u64 tick = 1; tick <= 8; ++tick) {
        cache.gc_tick = tick;
        for (unsigned i = 0; i < 10000; ++i) {
            const auto a = cache.GetSampler(common[0], 10, false);
            const auto b = cache.GetSampler(common[0], 10, true);
            const auto c = cache.GetSampler(common[1], 10, false);
            assert(a != b && b != c && a != c);
            assert(cache.Get(a).tick == tick);
            assert(cache.Get(b).tick == tick);
            assert(cache.Get(c).tick == tick);
        }
        assert(cache.samplers.size() == 3);
    }
    return hash_calls - baseline;
}

template <typename Cache>
void CheckEviction() {
    Cache cache;
    cache.trigger_gc_samplers = 1;
    constexpr AmdGpu::Sampler sharp{1, 2};
    const auto before = cache.GetSampler(sharp, 7, false);
    cache.GarbageCollectSamplers();
    assert(!cache.Get(before).active);
    const auto after = cache.GetSampler(sharp, 7, false);
    assert(after != before && cache.Get(after).active);
}

int main() {
    const auto original_hashes = RepeatedBindings<NativeCache>();
    const auto patched_hashes = RepeatedBindings<PatchedCache>();
    assert(original_hashes == 240000 && patched_hashes == 24);
    CheckEviction<NativeCache>();
    CheckEviction<PatchedCache>();

    constexpr AmdGpu::Sampler sharp{0xa1, 0x10000005};
    PatchedCache first_owner{1000000};
    PatchedCache second_owner{2000000};
    const auto first = first_owner.GetSampler(sharp, 1, false);
    const auto second = second_owner.GetSampler(sharp, 1, false);
    assert(first != second);
    assert(first_owner.GetSampler(sharp, 2, false) == first);
    assert(second_owner.GetSampler(sharp, 0, false) == second);

    alignas(PatchedCache) char storage[sizeof(PatchedCache)];
    auto* cache = new (storage) PatchedCache{3000000};
    const auto old_handle = cache->GetSampler(sharp, 0, false);
    cache->~PatchedCache();
    cache = new (storage) PatchedCache{3000000};
    assert(cache->GetSampler(sharp, 0, false) != old_handle);
    cache->~PatchedCache();

    const auto& original_slot =
        JStarsSamplerLookup::Slot<vk::Sampler>({sharp.raw0, sharp.raw1, false});
    auto collision = sharp;
    do {
        ++collision.raw0;
    } while (&JStarsSamplerLookup::Slot<vk::Sampler>({collision.raw0, collision.raw1, false}) !=
             &original_slot);
    assert(first_owner.GetSampler(collision, 1, false) != first);
    assert(first_owner.GetSampler(sharp, 1, false) == first);
    constexpr AmdGpu::Sampler changed_high_word{sharp.raw0, sharp.raw1 ^ (1ULL << 61)};
    assert(first_owner.GetSampler(changed_high_word, 1, false) != first);

    std::printf("{\"native_sampler_hashes\":%llu,\"adapted_sampler_hashes\":%llu,"
                "\"game_launched\":false}\n",
                static_cast<unsigned long long>(original_hashes),
                static_cast<unsigned long long>(patched_hashes));
}
"""
fixture = fixture.replace('// NATIVE_ROUTINES', extract_functions(original, 'NativeCache'))
fixture = fixture.replace('// ADAPTED_ROUTINES', extract_functions(adapted, 'PatchedCache'))
cpp = out / 'sampler-tests.cpp'
exe = out / 'sampler-tests.exe'
cpp.write_text(fixture, encoding='utf-8')
env = windows_environment()
cmd = [tool('clang-cl', env), '/nologo', '/std:c++20', '/EHsc', '/O2',
       '/I' + str(source), '/I' + str(upstream / 'src'),
       '/I' + str(upstream / 'externals/xxhash'), str(cpp), '/Fe:' + str(exe),
       '/Fo:' + str(out / 'sampler-tests.obj')]
build = subprocess.run(cmd, cwd=out, env=env, text=True, capture_output=True)
(out / 'build.log').write_text(build.stdout + build.stderr, encoding='utf-8')
build.check_returncode()
result = subprocess.run([str(exe)], cwd=out, text=True, capture_output=True, timeout=30)
(out / 'test.log').write_text(result.stdout + result.stderr, encoding='utf-8')
result.check_returncode()
print(json.dumps(json.loads(result.stdout), indent=2))
