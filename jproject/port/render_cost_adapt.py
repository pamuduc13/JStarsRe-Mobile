# SPDX-License-Identifier: GPL-2.0-or-later
"""Profile pinned renderer CPU work without changing command order or waiting."""
from pathlib import Path
import hashlib
import re

def replace_once(text, before, after):
    if text.count(before) != 1:
        raise RuntimeError('Renderer cost profiling anchor changed: ' + before[:100])
    return text.replace(before, after, 1)

def rasterizer(text):
    for name, end in [('Draw', 'DrawIndirect'), ('DrawIndirect', 'DispatchDirect')]:
        start = text.index('void Rasterizer::' + name + '(')
        stop = text.index('void Rasterizer::' + end + '(', start)
        part = text[start:stop]
        part = replace_once(part, '    RENDERER_TRACE;', '    RENDERER_TRACE;\n    JStarsRenderCost::Scope render_cost{JStarsRenderCost::Draw};')
        part = replace_once(part, '    scheduler.PopPendingOperations();', '    scheduler.PopPendingOperations();\n    render_cost.Mark(0);')
        part = replace_once(part, '    PrepareRenderState(pipeline);', '    render_cost.Mark(1);\n    PrepareRenderState(pipeline);')
        part = replace_once(part, '    BindVertexBuffers(pipeline);', '    render_cost.Mark(2);\n    BindVertexBuffers(pipeline);')
        part = replace_once(part, '    if (needs_barrier) {', '    render_cost.Mark(3);\n    if (needs_barrier) {')
        part = replace_once(part,
            '    cmdbuf.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline->Handle());',
            """    const auto handle = pipeline->Handle();
    const bool bind = JStarsGraphicsPipeline::binding<vk::CommandBuffer, vk::Pipeline>
                          .NeedsBind(&scheduler, cmdbuf, handle);
    if (bind) {
        cmdbuf.bindPipeline(vk::PipelineBindPoint::eGraphics, handle);
    }
    render_cost.pipeline_bound = bind;""")
        counter = '    render_cost.issued=1;\n'
        if name == 'Draw':
            counter += '    render_cost.indices=uint64_t(liverpool->regs.num_indices)*liverpool->regs.num_instances.NumInstances();\n'
        part = replace_once(part, '    ResetBindings(false);', counter + '    ResetBindings(false);')
        text = text[:start] + part + text[stop:]
    for name in ['DispatchDirect', 'DispatchIndirect']:
        start = text.index('void Rasterizer::' + name + '(')
        trace = text.index('    RENDERER_TRACE;', start)
        text = text[:trace] + text[trace:].replace('    RENDERER_TRACE;', '    RENDERER_TRACE;\n    JStarsRenderCost::Scope render_cost{JStarsRenderCost::Compute};', 1)
    return replace_once(text, '        cmdbuf.setVertexInputEXT(bindings, attributes);',
        """        // Only repeat dynamic layout commands when the complete state changes.
        static thread_local JStarsGraphicsPipeline::VertexInputBinding<
            vk::CommandBuffer, vk::Pipeline, vk::VertexInputAttributeDescription2EXT,
            vk::VertexInputBindingDescription2EXT, MaxVertexBufferCount> vertex_input;
        if (vertex_input.NeedsSet(&scheduler, cmdbuf, pipeline->Handle(),
                                  {attributes.data(), attributes.size()},
                                  {bindings.data(), bindings.size()})) {
            cmdbuf.setVertexInputEXT(bindings, attributes);
        }""")

def scheduler(text):
    for signature in ('void Scheduler::EndRendering() {',
                      'void Scheduler::BeginSession() {',
                      'Scheduler::~Scheduler() {'):
        text = replace_once(text, signature, signature +
            '\n    JStarsGraphicsPipeline::binding<vk::CommandBuffer, vk::Pipeline>.Invalidate(this);'
            '\n    ++JStarsGraphicsPipeline::rendering_scope;')
    for signature, kind in [('void Scheduler::Wait(u64 tick) {', 'Wait'),
                            ('void Scheduler::SubmitExecution(SubmitInfo& info) {', 'Submit')]:
        text = replace_once(text, signature, signature + '\n    JStarsRenderCost::Scope render_cost{JStarsRenderCost::' + kind + '};')
    text = replace_once(text, '''    std::unique_lock lk(pending_ops_mutex);
    work_semaphore.Refresh();
    while (!pending_ops.empty() && work_semaphore.IsFree(pending_ops.front().gpu_tick)) {
        pending_ops.front().callback();
        pending_ops.pop();
    }''', '''    std::unique_lock lk(pending_ops_mutex);
    bool refreshed = false;
    while (!pending_ops.empty()) {
        const auto tick = pending_ops.front().gpu_tick;
        if (!work_semaphore.IsFree(tick)) {
            // A tick in the current recording cannot have completed on the GPU.
            if (refreshed || tick >= work_semaphore.CurrentTick()) {
                break;
            }
            work_semaphore.Refresh();
            refreshed = true;
            if (!work_semaphore.IsFree(tick)) {
                break;
            }
        }
        pending_ops.front().callback();
        pending_ops.pop();
    }''')
    from render_gpu_timing_adapt import scheduler as gpu_scheduler
    return gpu_scheduler(text)

def resource_pool(text):
    return replace_once(text, 'const auto search = [this, gpu_tick]',
                        'const auto search = [this, &gpu_tick]')

def verify_pipeline_bind_inputs(src):
    # Both texture blits end the native dynamic-rendering scope before
    # returning. The presenter closes it before recording its host pass.
    # Guest graphics commands and non-EOP flips run on the Liverpool queue
    # processor. Its synchronous graphics-flip IRQ owns the EOP path too.
    audited = {
        'core/libraries/videoout/driver.cpp': 'ca11ca9879f765793c4c15ea5db6f4fa85bb7897e009182201b9917b1e45fdf1',
        'core/libraries/videoout/video_out.cpp': '23daf5ef3440419e3290fcdce1500a7452a5f86241e5de8acb9150fa33aa6d63',
        'core/platform.h': 'c098adc0f58c86d78ab64dcaecc278cbafb36071a9432d00876fd1c4395605f3',
        'video_core/renderer_vulkan/vk_pipeline_cache.cpp': 'b009200724395c6325f911da2c540de69a7620c71d334b09aa241ed09a2ad572',
        'video_core/renderer_vulkan/vk_rasterizer.cpp': 'fe5cc47c1624a427e8bbd3ed34f2ca7d323773caf33f30332e91c522fd29e935',
        'video_core/renderer_vulkan/vk_scheduler.h': '9cd4966e4ddf110c33c0ef6bf67e1f2c416bd4ae85840ac761adf91a4ed49279',
        'video_core/renderer_vulkan/vk_scheduler.cpp': 'c3658281c244774e253d23661dba143db97af53051c97ea7a8912fb7c8ca7e3b',
        'video_core/renderer_vulkan/vk_presenter.cpp': 'bb5a5e2942430f2350c4851a1dddbc2884037b0037e77004703a30c40982fc4b',
        'video_core/renderer_vulkan/vk_pipeline_common.cpp': '07ddd7c816c6657901c16219f3a886c79308a7c5c5f159a462945ee33c9bca28',
        'video_core/renderer_vulkan/host_passes/pp_pass.cpp': 'd8d754986a550762f6c8ead4a57372a9964cd6c20d4756627665025e392dd7c6',
        'video_core/texture_cache/blit_helper.cpp': 'cac5cbb017f3863978d8e5fbf475cc1a2b951a7f432a0ce7398058b0899981b9',
        'video_core/amdgpu/liverpool.cpp': 'a6ec89c63680b4933ddff4c6b59cc795475bdf32323d5c4f7db317449f500390',
        'imgui/renderer/imgui_impl_vulkan.cpp': '91a2b65511cf6ffb756d7ef7c9e465c183bedb4175b8e986081c813cd617459d',
    }
    code = src / 'src'
    for name, digest in audited.items():
        if hashlib.sha256((code / name).read_bytes()).hexdigest() != digest:
            raise RuntimeError('Re-audit graphics pipeline binding scope after changing ' + name)
    expected = {
        'video_core/renderer_vulkan/vk_rasterizer.cpp': 2,
        'video_core/renderer_vulkan/host_passes/pp_pass.cpp': 1,
        'video_core/texture_cache/blit_helper.cpp': 2,
        'imgui/renderer/imgui_impl_vulkan.cpp': 1,
    }
    graphics_bind = re.compile(r'\bbindPipeline\(\s*vk::PipelineBindPoint::eGraphics|\bvkCmdBindPipeline\s*\(')
    actual = {}
    for name in ('video_core', 'imgui'):
        for path in (code / name).rglob('*'):
            if path.suffix not in ('.cpp', '.h', '.hpp'):
                continue
            count = len(graphics_bind.findall(path.read_text(encoding='utf-8')))
            if count:
                actual[path.relative_to(code).as_posix()] = count
    if actual != expected:
        raise RuntimeError('Re-audit alternate graphics pipeline bind sites: ' + repr(actual))
    vertex_input = re.compile(r'\bsetVertexInputEXT\s*\(|\bvkCmdSetVertexInputEXT\s*\(')
    sites = {
        path.relative_to(code).as_posix(): len(matches)
        for path in code.rglob('*')
        if path.suffix in ('.cpp', '.h', '.hpp') and
        (matches := vertex_input.findall(path.read_text(encoding='utf-8')))
    }
    if sites != {'video_core/renderer_vulkan/vk_rasterizer.cpp': 1}:
        raise RuntimeError('Re-audit alternate dynamic vertex input sites: ' + repr(sites))
    return {'source_sha256': audited, 'native_graphics_bind_sites': expected,
            'native_vertex_input_sites': sites}


def adapt_render_cost(src, out):
    evidence = {'graphics_pipeline_binding_scope': verify_pipeline_bind_inputs(src)}
    from render_gpu_timing_adapt import verify_lifetime
    evidence['gpu_timing_lifetime']=verify_lifetime(src)
    for name, transform in [('vk_rasterizer.cpp', rasterizer), ('vk_scheduler.cpp', scheduler),
                            ('vk_resource_pool.cpp', resource_pool)]:
        relative = 'src/video_core/renderer_vulkan/' + name
        original = (src/relative).read_text(encoding='utf-8')
        result = transform(original)
        if name != 'vk_resource_pool.cpp':
            result = '#include "' + (Path(__file__).parent/'render_cost.hpp').as_posix() + '"\n' + result
        if name == 'vk_rasterizer.cpp':
            from render_cache_adapt import rasterizer as cache_rasterizer, verify_layout_inputs
            evidence['layout_cache_inputs']=verify_layout_inputs(src)
            result=cache_rasterizer(result)
        dest = out/name
        if not dest.exists() or dest.read_text(encoding='utf-8') != result:
            dest.write_text(result, encoding='utf-8')
        evidence[name] = {'source':relative, 'original_sha256':hashlib.sha256(original.encode()).hexdigest(),
                          'adapted_sha256':hashlib.sha256(result.encode()).hexdigest()}
    return evidence
