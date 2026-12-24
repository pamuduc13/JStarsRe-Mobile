# SPDX-License-Identifier: GPL-2.0-or-later
from pathlib import Path
import subprocess,sys
root=Path.cwd();source=Path(__file__).resolve().parent
sys.path[:0]=[str(source),str(root)]
from jstars.workbench import windows_environment,tool
from render_cache_adapt import buffer_cache,rasterizer,verify_layout_inputs
upstream=root/'.workbench/windows-port/pivot-20261028/upstream'
assert len(verify_layout_inputs(upstream))==4
original=(upstream/'src/video_core/renderer_vulkan/vk_rasterizer.cpp').read_text()
adapted=rasterizer(original)
include=''.join(f'#include "{(source/header).as_posix()}"\n'
                for header in ('render_layout_cache.hpp','geometry_transfer_policy.hpp'))
geometry=adapted[adapted.index('static auto ObtainGeometry('):
                 adapted.index('void Rasterizer::BindVertexBuffers(')]
restored=adapted.replace(include,'').replace(geometry,'').replace('JStarsRenderCache::ConstructLayout(&desc, tsharp, image_desc);','std::construct_at(&desc, tsharp, image_desc);')
restored=restored.replace('''        ++JStarsRenderCache::counters.vertex_requests;
        JStarsRenderCache::counters.geometry_bytes += size;
        std::tie(range.buffer, range.offset) =
            ObtainGeometry(buffer_cache, scheduler, range.base_address, size);''',
    '        std::tie(range.buffer, range.offset) = buffer_cache.ObtainBuffer(range.base_address, size);')
restored=restored.replace('''        ++JStarsRenderCache::counters.index_requests;
        JStarsRenderCache::counters.geometry_bytes += index_buffer_size;
        const auto [buffer, offset] =
            ObtainGeometry(buffer_cache, scheduler, index_address, index_buffer_size);''',
    '        const auto [buffer, offset] = buffer_cache.ObtainBuffer(index_address, index_buffer_size);')
assert restored==original
binding=adapted[adapted.index('void Rasterizer::BindTextures('):]
assert binding.index('JStarsRenderCache::ConstructLayout')<binding.index('image_id = texture_cache.FindImage(desc);')
assert adapted.count('texture_cache.FindImage(desc);')==original.count('texture_cache.FindImage(desc);')
assert adapted.count('texture_cache.FindTexture(image_id, desc);')==original.count('texture_cache.FindTexture(image_id, desc);')
native_buffer=(upstream/'src/video_core/buffer_cache/buffer_cache.cpp').read_text()
adapted_buffer=buffer_cache(native_buffer)
assert adapted.count('ObtainGeometry(')==3
assert '!IsRegionGpuModified(device_addr, size)' in adapted_buffer
assert 'EnsureResident(arena, first_block, last_block);' in adapted_buffer
assert 'SynchronizeMemory(arena, device_addr, size, is_written, is_texel_buffer);' in adapted_buffer
out=root/'.workbench/v0.5.0TAG/build/render-cache-review';out.mkdir(parents=True,exist_ok=True)
fixture=r'''
#include "render_cache_core.hpp"
#include "geometry_transfer_policy.hpp"
#include <cassert>
#include <cstdio>
using namespace JStarsRenderCache;
struct Plain {uint64_t size,address;std::array<unsigned,16> mips;};
int main(){unsigned checks=0;auto check=[&](bool b){++checks;assert(b);};
MetadataCache<Plain,1,2> cache;
Key a{1,2,3,4,5},b=a,c=a;b[0]=9;c[0]=10;
Plain input{123,456,{}},out{};
check(!cache.Load(a,&out));cache.Store(a,input);check(cache.Load(a,&out));
check(out.size==123&&out.address==456);
out.size=999;cache.Load(a,&out);check(out.size==123);
for(size_t i=0;i<5;++i){auto changed=a;changed[i]^=0x100000000ULL;check(!cache.Load(changed,&out));}
cache.Store(b,Plain{789,1,{}});check(cache.Load(a,&out));check(cache.Load(b,&out)&&out.size==789);
cache.Store(c,input);check(!cache.Load(a,&out));check(cache.Load(b,&out));check(cache.Load(c,&out));
cache.Clear();check(!cache.Load(b,&out)&&!cache.Load(c,&out));
namespace Geometry=JStarsGeometryTransfer;
Geometry::History upload_history;
upload_history.RecordUpload(0x1000,10);
check(!upload_history.UseStream(0x1000,16,10));
upload_history.RecordUpload(0x1000,20);
check(!upload_history.UseStream(0x1000,16,20));
upload_history.RecordUpload(0x1000,21);
check(upload_history.UseStream(0x1030,16,21));
check(upload_history.UseStream(0x0ff0,32,21));
check(!upload_history.UseStream(0x2000,16,21));
check(!upload_history.UseStream(0x1000,Geometry::MaxStreamBytes+1,21));
check(!upload_history.UseStream(0x1000,0,21));
check(upload_history.UseStream(0x1000,16,53));
check(!upload_history.UseStream(0x1000,16,54));
upload_history.RecordUpload(0x1000,54);
check(upload_history.UseStream(0x1000,16,54));
upload_history.RecordUpload(0x1000,95);
check(!upload_history.UseStream(0x1000,16,95));
int first_cache{}, second_cache{};
Geometry::RecordUpload(0x1000,16);
{
    const Geometry::Request request{&first_cache,21};
    check(Geometry::current==&request && Geometry::arena_uploads==0);
    Geometry::RecordUpload(0x1ff0,32);
    Geometry::RecordUpload(0x1ff0,32);
    check(Geometry::history.UseStream(0x2100,16,21));
}
check(!Geometry::current);
{
    const Geometry::Request request{&second_cache,22};
    check(!Geometry::history.UseStream(0x2100,16,22));
}
std::printf("%u metadata cache checks passed\n",checks);}
'''
(out/'cache.cpp').write_text(fixture)
env=windows_environment()
subprocess.run([tool('clang-cl',env),'/std:c++20','/EHsc','/I'+str(source),str(out/'cache.cpp'),'/Fe:'+str(out/'cache.exe'),'/Fo:'+str(out/'cache.obj')],env=env,check=True,capture_output=True)
subprocess.run([str(out/'cache.exe')],check=True)
print('8 adapter/resource-preservation checks and 4 source hash gates passed')
