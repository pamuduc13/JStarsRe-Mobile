# SPDX-License-Identifier: GPL-2.0-or-later
"""Avoid a full overlap/page scan when an existing exact image already matches."""
from pathlib import Path
import hashlib

BEFORE='''    SmallVector<ImageId, 8> image_ids;
    ForEachImageInRegion(info.guest_address, info.guest_size,
                         [&](ImageId image_id, Image& image) { image_ids.push_back(image_id); });

    ImageId image_id{};

    // Check for a perfect match first
    for (const auto& cache_id : image_ids) {
        auto& cache_image = slot_images[cache_id];
        if (cache_image.info.guest_address != info.guest_address) {
            continue;
        }
        if (cache_image.info.guest_size != info.guest_size) {
            continue;
        }
        if (cache_image.info.size != info.size) {
            continue;
        }
        if (!IsVulkanFormatCompatible(cache_image.info.pixel_format, info.pixel_format) ||
            (cache_image.info.type != info.type && info.size != Extent3D{1, 1, 1})) {
            continue;
        }
        if (exact_fmt && info.pixel_format != cache_image.info.pixel_format) {
            continue;
        }
        image_id = cache_id;
    }
'''

# Exact matches must start on the requested page. Walk that bucket backward
# to preserve the native last-match rule and stop as soon as it is satisfied.
# A miss in an eligible bucket cannot become an exact hit in the overlap walk.
AFTER='''    ++JStarsImageLookup::totals.calls;
    ImageId image_id{};
    const bool exact_bucket = info.guest_size && (info.guest_address & 0xff) == 0 &&
        info.guest_address < 0x10000000000ULL &&
        info.guest_size < 0x10000000000ULL - info.guest_address;
    if (exact_bucket) {
        const auto find_exact = [&]() -> ImageId {
            const auto bucket = page_table.find(info.guest_address >> Traits::PAGE_BITS);
            if (bucket == nullptr) {
                return {};
            }
            const u32 key = u32(info.guest_address >> 8);
            auto entry = bucket->entries.end();
            const auto first = bucket->entries.begin();
            while (entry != first) {
                --entry;
                if (entry->key != key || entry->size != info.guest_size) {
                    continue;
                }
                const auto& cached = slot_images[entry->id].info;
                if (cached.guest_address != info.guest_address || cached.guest_size != info.guest_size ||
                    cached.size != info.size ||
                    (cached.type != info.type && info.size != Extent3D{1, 1, 1}) ||
                    (exact_fmt && cached.pixel_format != info.pixel_format) ||
                    !IsVulkanFormatCompatible(cached.pixel_format, info.pixel_format)) {
                    continue;
                }
                return entry->id;
            }
            return {};
        };
        if (desc.type != BindingType::Storage) {
            const auto epoch = JStarsImageLookup::TargetEpoch(info.guest_address).load(std::memory_order_acquire);
            const JStarsImageLookup::TargetKey key{
                info.guest_address, info.guest_size, info.size.width, info.size.height,
                info.size.depth, u32(info.pixel_format), u32(info.type), exact_fmt,
            };
            auto& slot = JStarsImageLookup::TargetSlot<ImageId>(key);
            if (slot.owner == this && slot.epoch == epoch && slot.key == key) {
                image_id = slot.id;
            } else {
                image_id = find_exact();
                if (image_id) {
                    slot = {key, this, epoch, image_id};
                }
            }
        } else {
            image_id = find_exact();
        }
    }
    SmallVector<ImageId, 8> image_ids;
    if (image_id) {
        ++JStarsImageLookup::totals.hits;
    } else {
        ++JStarsImageLookup::totals.fallbacks;
        ForEachImageInRegion(info.guest_address, info.guest_size,
                             [&](ImageId id, Image& image) { image_ids.push_back(id); });
        if (!exact_bucket) {
'''
_fallback_match=BEFORE[BEFORE.index('    // Check for a perfect match first'):]
AFTER += ''.join('        '+line+'\n' for line in _fallback_match.splitlines()) + '        }\n    }\n'

STENCIL_SCAN_BEFORE = '''    ImageId stencil_id{};
    ForEachImageInRegion(
        depth_info.stencil_addr, depth_info.stencil_size, [&](ImageId image_id, Image& image) {
'''
STENCIL_SCAN_AFTER = '''    ImageId stencil_id{};
    const auto address = depth_info.stencil_addr;
    const auto size = depth_info.stencil_size;
    constexpr VAddr address_limit = VAddr{1} << Traits::ADDRESS_SPACE_BITS;
    // Only images starting at this address can supply its stencil view. The
    // native scan visits those images in the first bucket, in the same order.
    // An overlapping image at this exact start also overlaps its first byte.
    const bool exact_start = size && (address & 0xff) == 0 && address < address_limit &&
        size <= address_limit - address;
    ForEachImageInRegion(
        address, exact_start ? 1 : size, [&](ImageId image_id, Image& image) {
'''

def texture_cache(text):
    if text.count(BEFORE)!=1:
        raise RuntimeError('Texture perfect-match lookup anchor changed')
    text = text.replace(BEFORE, AFTER, 1)
    if text.count(STENCIL_SCAN_BEFORE)!=1:
        raise RuntimeError('Texture stencil association lookup anchor changed')
    text = text.replace(STENCIL_SCAN_BEFORE, STENCIL_SCAN_AFTER, 1)
    for before, after in TARGET_INVALIDATION:
        if text.count(before) != 1:
            raise RuntimeError('Texture target invalidation anchor changed: ' + before)
        text = text.replace(before, after, 1)
    for before, after in SAMPLER_CACHE_CHANGES:
        if text.count(before) != 1:
            raise RuntimeError('Texture sampler anchor changed: ' + before)
        text = text.replace(before, after, 1)
    return text


SAMPLER_CACHE_CHANGES = (
    ('''    // Compare and plain uses of one S# need separate samplers.
''', '''    static_assert(sizeof(sharp) == 2 * sizeof(u64));
    const JStarsSamplerLookup::Key key{sharp.raw0, sharp.raw1, is_depth};
    const auto generation = JStarsSamplerLookup::generation.load(std::memory_order_acquire);
    auto& recent = JStarsSamplerLookup::Slot<vk::Sampler>(key);
    // The native LRU has already touched the cached sampler for this tick.
    if (recent.Matches(key, this, generation, gc_tick)) {
        return recent.handle;
    }

    // Compare and plain uses of one S# need separate samplers.
'''),
    ('''    sampler_lru_cache.Touch(sampler, gc_tick);
    return sampler.Handle();
''', '''    sampler_lru_cache.Touch(sampler, gc_tick);
    const auto handle = sampler.Handle();
    recent = {key, this, generation, gc_tick, handle};
    return handle;
'''),
    ('''        sampler_lru_cache.Free(sampler);
        samplers.erase(sampler.hash);
''', '''        JStarsSamplerLookup::Invalidate();
        sampler_lru_cache.Free(sampler);
        samplers.erase(sampler.hash);
'''),
    ('''TextureCache::~TextureCache() { JStarsImageLookup::InvalidateTargets(); }''',
     '''TextureCache::~TextureCache() {
    JStarsSamplerLookup::Invalidate();
    JStarsImageLookup::InvalidateTargets();
}'''),
    ('''    ForEachPage(info.guest_address, info.guest_size, [this, image_id, info](u64 page) {
        page_table[page].entries.emplace_back(BucketEntry{
            .key = u32(info.guest_address >> 8),
            .size = info.guest_size,
            .id = image_id,
        });
    });
''', '''    const BucketEntry entry{
        .key = u32(info.guest_address >> 8),
        .size = info.guest_size,
        .id = image_id,
    };
    ForEachPage(info.guest_address, info.guest_size, [this, entry](u64 page) {
        page_table[page].entries.emplace_back(entry);
    });
'''),
)


TARGET_INVALIDATION = (
    ('TextureCache::~TextureCache() = default;',
     'TextureCache::~TextureCache() { JStarsImageLookup::InvalidateTargets(); }'),
    ('void TextureCache::RegisterImage(ImageId image_id) {\n    Image& image = slot_images[image_id];',
     'void TextureCache::RegisterImage(ImageId image_id) {\n    Image& image = slot_images[image_id];\n    JStarsImageLookup::InvalidateTarget(image.info.guest_address);'),
    ('void TextureCache::UnregisterImage(ImageId image_id) {\n    Image& image = slot_images[image_id];',
     'void TextureCache::UnregisterImage(ImageId image_id) {\n    Image& image = slot_images[image_id];\n    JStarsImageLookup::InvalidateTarget(image.info.guest_address);'),
)

def verify_region_inputs(src):
    # Header covers FreeImage/unmap/GC declarations and the ordered/deduplicated
    # native scan. CPP covers every page-table mutation and deferred slot erase.
    # The sampler key and same-tick fast path depend on the resource and LRU inputs.
    expected={
        'src/video_core/texture_cache/texture_cache.h':'602f9cea1a838da91dae8ed0fc769beb5aee4188dbd454d2e2505e51820f5fa2',
        'src/video_core/texture_cache/texture_cache.cpp':'049df8f40bc1692d1624ff3e4ab5fc436a29a99148994ad1de87cae9e1684a01',
        'src/common/lru_cache.h':'27b93a4d6387a5c1357e1a93af07fc03f180b2f62b7d1f68ae42561d48ea9d1f',
        'src/video_core/amdgpu/resource.h':'21fde2ef8b3456a2bca34c0af9065fb9608a3b50b1ecc92bf771b4497e99283b',
    }
    for name,digest in expected.items():
        if hashlib.sha256((src/name).read_bytes()).hexdigest()!=digest:
            raise RuntimeError('Re-audit image region invalidation before changing '+name)
    return expected

def adapt_image_lookup(src,out):
    invalidation=verify_region_inputs(src)
    relative='src/video_core/texture_cache/texture_cache.cpp'
    original=(src/relative).read_text(encoding='utf-8')
    source = Path(__file__).parent
    headers = ('render_image_lookup_stats.hpp', 'render_target_lookup.hpp',
               'render_sampler_lookup.hpp')
    result = ''.join(f'#include "{(source / header).as_posix()}"\n' for header in headers)
    result += texture_cache(original)
    out.mkdir(parents=True,exist_ok=True)
    dest=out/'texture_cache.cpp'
    if not dest.exists() or dest.read_text(encoding='utf-8')!=result:
        dest.write_text(result,encoding='utf-8')
    return {dest.name:{'source':relative,'original_sha256':hashlib.sha256(original.encode()).hexdigest(),
                       'adapted_sha256':hashlib.sha256(result.encode()).hexdigest(),
                       'region_invalidation_inputs':invalidation}}
