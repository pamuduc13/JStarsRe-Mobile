# SPDX-License-Identifier: GPL-2.0-or-later
"""Add bounded asynchronous per-session timings to the pinned local scheduler."""
from pathlib import Path
import hashlib


def replace_once(text, before, after):
    if text.count(before) != 1:
        raise RuntimeError('GPU timing anchor changed: ' + before[:100])
    return text.replace(before, after, 1)


def scheduler(text):
    header=(Path(__file__).parent/'render_gpu_timing.hpp').as_posix()
    text=replace_once(text, '#include "video_core/renderer_vulkan/vk_scheduler.h"',
        '#include "video_core/renderer_vulkan/vk_scheduler.h"\n#include "'+header+'"')
    text=replace_once(text, 'Scheduler::~Scheduler() {',
        'Scheduler::~Scheduler() {\n    JStarsGpuTiming::Destroy(this, work_semaphore.KnownGpuTick());')
    text=replace_once(text, '    Check(session.primary.begin(begin_info));',
        '    Check(session.primary.begin(begin_info));\n    JStarsGpuTiming::Begin(this, instance, session.primary, work_semaphore.KnownGpuTick());')
    text=replace_once(text, '    EndRendering();\n    Check(session.primary.end());',
        '    EndRendering();\n    JStarsGpuTiming::End(this, session.primary);\n    Check(session.primary.end());')
    text=replace_once(text,
        '    auto submit_result = instance.GetGraphicsQueue().submit(submit_info, info.fence);',
        '    auto submit_result = instance.GetGraphicsQueue().submit(submit_info, info.fence);\n    JStarsGpuTiming::Submitted(this, signal_value, submit_result);')
    return text


def verify_lifetime(src):
    renderer=src/'src/video_core/renderer_vulkan'
    files={name:(renderer/name).read_text(encoding='utf-8') for name in
        ['vk_presenter.cpp','vk_presenter.h','vk_scheduler.cpp','vk_scheduler.h']}
    contract='''    draw_scheduler.Finish();
    present_scheduler.Finish();
    flip_scheduler.Finish();
    Check(draw_scheduler.CommandBuffer().reset());
    Check(present_scheduler.CommandBuffer().reset());
    Check(flip_scheduler.CommandBuffer().reset());'''
    destructor=files['vk_presenter.cpp'].split('Presenter::~Presenter() {')
    if len(destructor)!=2 or destructor[1].split('\n}\n',1)[0].count(contract)!=1:
        raise RuntimeError('GPU timing shutdown requires native Finish/reset of all three schedulers')
    members='''    Instance instance;'''
    schedulers='''    Scheduler draw_scheduler;
    Scheduler present_scheduler;
    Scheduler flip_scheduler;'''
    header=files['vk_presenter.h']
    if header.count(members)!=1 or header.count(schedulers)!=1 or header.index(members)>header.index(schedulers):
        raise RuntimeError('GPU timing requires Presenter scheduler destruction before Vulkan Instance')
    # A Finish submits the measured work, waits for its existing timeline value,
    # then leaves a new session. The native reset above discards that last session.
    finish='''    const u64 presubmit_tick = CurrentTick();
    SubmitInfo info{};
    SubmitExecution(info);
    Wait(presubmit_tick);'''
    if files['vk_scheduler.cpp'].count(finish)!=1:
        raise RuntimeError('GPU timing native Finish timeline contract changed')
    return {'contract':'native Presenter Finish(draw,present,flip), reset all new primary command buffers, scheduler pools destroyed before Instance',
        'capacity_pairs_per_scheduler':64,'registry_capacity':8,'waits_added':0,
        'source_sha256':{name:hashlib.sha256(text.encode()).hexdigest() for name,text in files.items()}}
