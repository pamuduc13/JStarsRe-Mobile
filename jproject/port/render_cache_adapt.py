# SPDX-License-Identifier: GPL-2.0-or-later
from pathlib import Path
import hashlib
from render_cost_adapt import replace_once

def verify_layout_inputs(src):
    # Refuse to enable the key if pinned constructors acquire new dependencies.
    expected={
        'src/video_core/texture_cache/image_info.cpp': '7b079cbe14ce0443e1759690fac796b6fcfc5261af60887f33f682711e6a79a1',
        'src/video_core/texture_cache/image_view.cpp': 'a9db0e527c0725cf32fb0c6291fa012a7cb1332cc0f9477036bbff4dfbdc6aec',
        'src/video_core/texture_cache/texture_cache.h': '602f9cea1a838da91dae8ed0fc769beb5aee4188dbd454d2e2505e51820f5fa2',
        'src/video_core/buffer_cache/buffer_cache.cpp': 'c1e15e34fadf67158e3d76e71088f7792903c014b156590c3ffa17b3acece362',
    }
    for name,digest in expected.items():
        if hashlib.sha256((src/name).read_bytes()).hexdigest()!=digest:
            raise RuntimeError('Re-audit cached layout inputs before changing '+name)
    return expected

def rasterizer(text):
    source = Path(__file__).parent
    include = ''.join(f'#include "{(source / header).as_posix()}"\n'
                      for header in ('render_layout_cache.hpp', 'geometry_transfer_policy.hpp'))
    text=replace_once(text,'namespace Vulkan {',include+'namespace Vulkan {')
    text=replace_once(text, 'void Rasterizer::BindVertexBuffers(const GraphicsPipeline* pipeline) {',
        '''static auto ObtainGeometry(VideoCore::BufferCache& cache, Scheduler& scheduler,
                           VAddr address, u32 size) {
    if (!size || size > JStarsGeometryTransfer::MaxStreamBytes) {
        return cache.ObtainBuffer(address, size, VideoCore::ObtainBufferFlags::IgnoreStreamBuffer);
    }
    const JStarsGeometryTransfer::Request request{&cache, scheduler.CurrentTick()};
    const bool stream = JStarsGeometryTransfer::history.UseStream(address, size, request.tick);
    return cache.ObtainBuffer(address, size, stream ? VideoCore::ObtainBufferFlags::None
                                                    : VideoCore::ObtainBufferFlags::IgnoreStreamBuffer);
}

void Rasterizer::BindVertexBuffers(const GraphicsPipeline* pipeline) {''')
    text=replace_once(text,'            std::construct_at(&desc, tsharp, image_desc);',
        '            JStarsRenderCache::ConstructLayout(&desc, tsharp, image_desc);')
    text=replace_once(text,'        std::tie(range.buffer, range.offset) = buffer_cache.ObtainBuffer(range.base_address, size);',
        '''        ++JStarsRenderCache::counters.vertex_requests;
        JStarsRenderCache::counters.geometry_bytes += size;
        std::tie(range.buffer, range.offset) =
            ObtainGeometry(buffer_cache, scheduler, range.base_address, size);''')
    return replace_once(text,'        const auto [buffer, offset] = buffer_cache.ObtainBuffer(index_address, index_buffer_size);',
        '''        ++JStarsRenderCache::counters.index_requests;
        JStarsRenderCache::counters.geometry_bytes += index_buffer_size;
        const auto [buffer, offset] =
            ObtainGeometry(buffer_cache, scheduler, index_address, index_buffer_size);''')

def buffer_cache(text):
    header = (Path(__file__).parent / 'geometry_transfer_policy.hpp').as_posix()
    text = f'#include "{header}"\n' + text
    text = replace_once(text, '    const bool is_written = True(flags & ObtainBufferFlags::IsWritten);',
        '''    static_assert(STREAM_THRESHOLD == JStarsGeometryTransfer::MaxStreamBytes);
    static_assert(PageManager::GetPageSize() == JStarsGeometryTransfer::GuestPageBytes);
    const bool is_written = True(flags & ObtainBufferFlags::IsWritten);''')
    text = replace_once(text, '        stream_buffer.Commit();\n        return {&stream_buffer, offset};',
        '''        stream_buffer.Commit();
        if (JStarsGeometryTransfer::current) {
            ++JStarsGeometryTransfer::streamed;
        }
        return {&stream_buffer, offset};''')
    return replace_once(text, '        copies.emplace_back(total_size_bytes, addr, size);\n        total_size_bytes += size;',
        '''        copies.emplace_back(total_size_bytes, addr, size);
        total_size_bytes += size;
        JStarsGeometryTransfer::RecordUpload(addr, size);''')
