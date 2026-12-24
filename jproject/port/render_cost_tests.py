# SPDX-License-Identifier: GPL-2.0-or-later
from pathlib import Path
import argparse
import os
import re
import subprocess
import sys

root=Path.cwd()
source=Path(__file__).resolve().parent
sys.path[:0]=[str(source),str(root)]
from render_cost_adapt import rasterizer,resource_pool,scheduler
from render_gpu_timing_adapt import verify_lifetime
from jstars.workbench import windows_environment,tool
upstream=root/'.workbench/windows-port/pivot-20261028/upstream/src/video_core/renderer_vulkan'
parser=argparse.ArgumentParser()
parser.add_argument('--out',type=Path,default=root/'.workbench/v0.5.0TAG/build/renderer-cost-review/checks')
out=parser.parse_args().out.resolve()
assert out.is_relative_to(root) and out!=root
out.mkdir(parents=True,exist_ok=True)

def method(text, signature):
    start=text.index(signature)
    return text[start:text.index('\n}',start)+2]

drain_signature='void Scheduler::PopPendingOperations() {'
pool_signature='std::size_t ResourcePool::CommitResource() {'
checks=0
for name,transform in [('vk_rasterizer.cpp',rasterizer),('vk_scheduler.cpp',scheduler)]:
    original=(upstream/name).read_text()
    adapted=transform(original)
    stripped=re.sub(r'^    (?:JStarsRenderCost::Scope render_cost.*|render_cost\..*)\n','',adapted,flags=re.M)
    stripped=re.sub(r'^    JStarsGpuTiming::.*\n','',stripped,flags=re.M)
    stripped=re.sub(r'^#include ".*/render_gpu_timing.hpp"\n','',stripped,flags=re.M)
    if name=='vk_scheduler.cpp':
        assert stripped.count('    ++JStarsGraphicsPipeline::rendering_scope;')==3
        stripped=re.sub(r'^    (?:JStarsGraphicsPipeline::binding.*|\+\+JStarsGraphicsPipeline::rendering_scope;)\n','',stripped,flags=re.M)
        stripped=stripped.replace(method(stripped,drain_signature),method(original,drain_signature),1)
    else:
        stripped,n=re.subn(r'^    const auto handle = pipeline->Handle\(\);\n.*?^    }\n',
                           '    cmdbuf.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline->Handle());\n',
                           stripped,flags=re.M|re.S)
        assert n==2
        stripped,n=re.subn(r'^        // Only repeat dynamic layout commands.*?^        }\n',
                           '        cmdbuf.setVertexInputEXT(bindings, attributes);\n',stripped,flags=re.M|re.S)
        assert n==1
    assert stripped==original, 'Instrumentation changed original rendering code/order'
    checks+=1
    assert adapted.count('JStarsRenderCost::Scope')==(4 if name=='vk_rasterizer.cpp' else 2)
    checks+=1
    try:transform(original.replace('    RENDERER_TRACE;', '    CHANGED_TRACE;') if name=='vk_rasterizer.cpp' else original.replace('void Scheduler::Wait(u64 tick) {','void Scheduler::Changed(u64 tick) {'))
    except (RuntimeError,ValueError):checks+=1
    else:raise AssertionError('Changed upstream must fail closed')

gpu=scheduler((upstream/'vk_scheduler.cpp').read_text())
native_pool=(upstream/'vk_resource_pool.cpp').read_text()
adapted_pool=resource_pool(native_pool)
assert adapted_pool.replace('[this, &gpu_tick]','[this, gpu_tick]',1)==native_pool
assert gpu.index('JStarsGpuTiming::Begin(')>gpu.index('Check(session.primary.begin(begin_info));')
assert '    EndRendering();\n    JStarsGpuTiming::End(this, session.primary);\n    Check(session.primary.end());' in gpu
assert 'submit(submit_info, info.fence);\n    JStarsGpuTiming::Submitted(this, signal_value, submit_result);' in gpu
assert 'JStarsGpuTiming::Destroy(this, work_semaphore.KnownGpuTick());' in gpu
contract=verify_lifetime(upstream.parents[2])
assert contract['capacity_pairs_per_scheduler']==64 and contract['waits_added']==0
checks+=5
# A changed shutdown sequence must be rejected even if the scheduler is unchanged.
import tempfile
with tempfile.TemporaryDirectory(dir=out) as temp:
    fake=Path(temp)/'src/video_core/renderer_vulkan'
    fake.mkdir(parents=True)
    for name in contract['source_sha256']:
        text=(upstream/name).read_text()
        if name=='vk_presenter.cpp':text=text.replace('    flip_scheduler.Finish();','')
        (fake/name).write_text(text)
    try:verify_lifetime(Path(temp))
    except RuntimeError:checks+=1
    else:raise AssertionError('Incomplete native shutdown must fail closed')

# Exercise the real aggregation code with deterministic clock offsets, no sleeps
# or game module. Only dependencies are stubbed, not the aggregation logic.
stub='''#include <array>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <cassert>
namespace JStarsRate { struct Snapshot{uint32_t outer_loops{};}; inline uint32_t loops=100; inline bool Sample(Snapshot& s){s.outer_loops=loops;return true;} }
namespace JStarsDualView { inline bool active=true; inline std::string output; inline bool PerformanceEnabled(){return active;} template<class...A> void PerformanceRecord(const char* f,A...a){char b[2048];std::snprintf(b,sizeof(b),f,a...);output=b;} }
'''
header=(source/'render_cost.hpp').read_text().replace('#pragma once','').replace('#include "local_dual_perf.hpp"',stub)
fixture=header+'''
struct Attribute{int location,format; bool operator==(const Attribute&) const=default;};
struct VertexBinding{int stride,divisor;bool operator==(const VertexBinding&) const=default;};
void test_vertex_input(){
    JStarsGraphicsPipeline::VertexInputBinding<int,int,Attribute,VertexBinding,2> input;
    int scheduler=0, other=0;
    std::array attributes{Attribute{0,12}, Attribute{1,20}};
    std::array bindings{VertexBinding{16,1}, VertexBinding{24,2}};
    auto set=[&](int command=10,int pipeline=1){return input.NeedsSet(&scheduler,command,pipeline,attributes,bindings);};
    assert(set() && !set());
    ++bindings[1].divisor;
    assert(set() && !set());
    std::swap(attributes[0],attributes[1]);
    assert(set() && !set());
    assert(set(10,2) && !set(10,2) && set() && !set());
    assert(set(11) && !set(11) && set() && !set());
    assert(input.NeedsSet(&other,10,1,attributes,bindings) && set());
    ++JStarsGraphicsPipeline::rendering_scope;
    assert(set() && !set());
    JStarsGraphicsPipeline::InvalidateShaders();
    assert(set() && !set());
    const std::array oversized{Attribute{0,12},Attribute{1,20},Attribute{2,24}};
    assert(input.NeedsSet(&scheduler,10,1,oversized,bindings) && set());
    assert(input.NeedsSet(&scheduler,10,1,{},{}) && !input.NeedsSet(&scheduler,10,1,{},{}));
}
int main(){using namespace JStarsRenderCost;using namespace std::chrono_literals;
test_vertex_input();
{Scope s{Draw};s.Mark(0);s.Mark(1);assert(s.next_phase==2);s.start-=2ms;s.last-=2ms;s.issued=1;s.indices=18;}
assert(totals.calls[Draw]==1&&totals.issued==1&&totals.indices==18);
assert(totals.phases[2]>=2.&&totals.sum[Draw]>=2.);
{Scope s{Wait};s.start-=3ms;}
assert(totals.sum[Wait]>=3.&&totals.calls[Draw]==1);
JStarsDualView::active=false;{Scope s{Submit};}assert(totals.calls[Submit]==0);
JStarsDualView::active=true;totals.start-=6s;JStarsRate::loops+=300;
{Scope s{Submit};}
assert(JStarsDualView::output.find("native_loops=300")!=std::string::npos);
assert(JStarsDualView::output.find("not_gpu")!=std::string::npos);
assert(totals.calls[Draw]==0&&totals.sum[Wait]==0);
std::puts("8 render aggregation checks passed");}
'''
(out/'aggregation.cpp').write_text(fixture)
env=windows_environment()
env.update(TEMP=str(out),TMP=str(out))
profile_env={**env,'JSTARS_DETAILED_PERF':'1'}
unprofiled_env={**env};unprofiled_env.pop('JSTARS_DETAILED_PERF',None)

# Exercise the generated scheduler and resource-pool bodies without Vulkan.
# The semaphore tracks both actual progress and the last queried value.
poll_fixture=r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <mutex>
#include <optional>
#include <queue>
#include <vector>
using u64=std::uint64_t;
struct Semaphore {
    u64 recorded=10, known=2, completed=2;
    unsigned queries=0;
    u64 CurrentTick() const { return recorded; }
    u64 KnownGpuTick() const { return known; }
    bool IsFree(u64 tick) const { return tick<=known; }
    void Refresh() { ++queries; known=completed; }
};
struct Scheduler {
    std::mutex pending_ops_mutex;
    Semaphore work_semaphore;
    struct Operation { u64 gpu_tick; std::function<void()> callback; };
    std::queue<Operation> pending_ops;
    void PopPendingOperations();
};
struct ResourcePool {
    Semaphore* work_semaphore;
    std::vector<u64> ticks;
    std::size_t hint_iterator=0;
    unsigned overflows=0;
    std::size_t ManageOverflow() { ++overflows; ticks.push_back(0); return ticks.size()-1; }
    std::size_t CommitResource();
};
'''+method(gpu,drain_signature)+'\n'+method(adapted_pool,pool_signature)+r'''
int main() {
    Scheduler scheduler;
    auto& sem=scheduler.work_semaphore;
    auto& queue=scheduler.pending_ops;
    std::vector<int> completed;
    auto add=[&](u64 tick,int id) { queue.push({tick,[&,id] {completed.push_back(id);}}); };
    for(int i=0;i<10000;++i) scheduler.PopPendingOperations();
    assert(sem.queries==0 && completed.empty());
    add(2,1); add(5,2); add(10,3);
    sem.completed=5;
    scheduler.PopPendingOperations();
    assert(sem.queries==1 && (completed==std::vector{1,2}) && queue.size()==1);
    for(int i=0;i<10000;++i) scheduler.PopPendingOperations();
    assert(sem.queries==1 && queue.size()==1);
    sem.recorded=11;
    scheduler.PopPendingOperations();
    assert(sem.queries==2 && queue.size()==1);
    sem.completed=10;
    scheduler.PopPendingOperations();
    assert(sem.queries==3 && (completed==std::vector{1,2,3}) && queue.empty());

    Semaphore resource_timeline{10,2,5};
    ResourcePool forward{&resource_timeline,{4,8}};
    assert(forward.CommitResource()==0 && forward.overflows==0 && forward.ticks[0]==10);
    resource_timeline={10,2,5};
    ResourcePool wrapped{&resource_timeline,{4,8},1};
    assert(wrapped.CommitResource()==0 && wrapped.overflows==0);
    ResourcePool occupied{&resource_timeline,{7,8}};
    assert(occupied.CommitResource()==2 && occupied.overflows==1);
    std::puts("RENDER_POLL_OK idle_draws=10000 idle_driver_queries=0 unsent_draws=10000 unsent_driver_queries=0 ordered_callbacks=3 refreshed_slots_reused=2");
}
'''
(out/'render-poll.cpp').write_text(poll_fixture)
r=subprocess.run([tool('clang-cl',env),'/nologo','/std:c++20','/EHsc','/O2',str(out/'render-poll.cpp'),
                  '/Fe:'+str(out/'render-poll.exe'),'/Fo:'+str(out/'render-poll.obj')],
                 cwd=out,env=env,text=True,capture_output=True)
(out/'render-poll-build.log').write_text(r.stdout+r.stderr)
assert r.returncode==0, r.stdout+r.stderr
r=subprocess.run([out/'render-poll.exe'],cwd=out,env=env,text=True,capture_output=True,timeout=10)
(out/'render-poll-checks.log').write_text(r.stdout+r.stderr)
assert r.returncode==0, (r.returncode,r.stdout,r.stderr)
print(r.stdout.strip())
# Verify ordinary-play scopes never touch the clock, even at draw frequency.
disabled_header=header.replace('using Clock = std::chrono::steady_clock;', '''inline unsigned observed_clock_reads{};
struct ProbeClock:std::chrono::steady_clock {
    static time_point now(){++observed_clock_reads;return std::chrono::steady_clock::now();}
};
using Clock = ProbeClock;''')
disabled_fixture=disabled_header+'''
int main(){using namespace JStarsRenderCost;
assert(!JStarsPerformance::DetailedEnabled());
const auto before=observed_clock_reads;
for(unsigned i=0;i<10000;++i){Scope s{Draw};s.Mark(0);s.Mark(1);s.Mark(2);s.Mark(3);}
assert(observed_clock_reads==before);
std::puts("CPU default profiling gate: 10000 draw scopes, zero clock reads passed");}
'''
(out/'disabled-scopes.cpp').write_text(disabled_fixture)
subprocess.run([tool('clang-cl',env),'/std:c++20','/EHsc','/I'+str(source),str(out/'disabled-scopes.cpp'),'/Fe:'+str(out/'disabled-scopes.exe'),'/Fo:'+str(out/'disabled-scopes.obj')],env=env,check=True,capture_output=True)
subprocess.run([str(out/'disabled-scopes.exe')],env=unprofiled_env,check=True)
subprocess.run([tool('clang-cl',env),'/std:c++20','/EHsc','/I'+str(source),str(out/'aggregation.cpp'),'/Fe:'+str(out/'aggregation.exe'),'/Fo:'+str(out/'aggregation.obj')],env=env,check=True,capture_output=True)
subprocess.run([str(out/'aggregation.exe')],env=profile_env,check=True)
subprocess.run([tool('clang-cl',env),'/std:c++20','/EHsc','/I'+str(source),str(source/'render_gpu_timing_tests.cpp'),'/Fe:'+str(out/'gpu-ring.exe'),'/Fo:'+str(out/'gpu-ring.obj')],env=env,check=True,capture_output=True)
subprocess.run([str(out/'gpu-ring.exe')],check=True)
# Compile the production glue against the pinned Vulkan headers. Only app
# logging and Instance declarations are stubbed; real Vulkan overloads/flags
# and structures are checked without a device, a game launch, or a CMake build.
gpu_header=(source/'render_gpu_timing.hpp').read_text()
api_stub='''namespace Vulkan { class Instance {public:
vk::Device GetDevice() const;
vk::PhysicalDevice GetPhysicalDevice() const;
uint32_t GetGraphicsQueueFamilyIndex() const;
}; }
'''
api_fixture='#include "video_core/renderer_vulkan/vk_common.h"\n'+gpu_header.replace('#pragma once','').replace(
    '#include "video_core/renderer_vulkan/vk_instance.h"',api_stub).replace(
    '#include "local_dual_perf.hpp"','namespace JStarsDualView {inline bool PerformanceEnabled(){return true;} template<class... A> void PerformanceRecord(const char*,A...){} }')
(out/'gpu-vulkan-api.cpp').write_text(api_fixture)
subprocess.run([tool('clang-cl',env),'/std:c++20','/EHsc','/c','/I'+str(source),
    '/I'+str(upstream.parents[1]),'/I'+str(upstream.parents[2]/'externals/vulkan-headers/include'),
    str(out/'gpu-vulkan-api.cpp'),'/Fo:'+str(out/'gpu-vulkan-api.obj')],env=env,check=True,capture_output=True)
print('Production GPU glue compiled against pinned Vulkan headers')
(out/'gpu-runtime-under-test.hpp').write_text(gpu_header.replace(
    '#include "video_core/renderer_vulkan/vk_instance.h"','').replace('#include "local_dual_perf.hpp"',''))
subprocess.run([tool('clang-cl',env),'/std:c++20','/EHsc','/I'+str(source),'/I'+str(out),
    str(source/'render_gpu_timing_runtime_tests.cpp'),'/Fe:'+str(out/'gpu-runtime.exe'),
    '/Fo:'+str(out/'gpu-runtime.obj')],env=env,check=True,capture_output=True)
subprocess.run([str(out/'gpu-runtime.exe')],env=profile_env,check=True)
subprocess.run([str(out/'gpu-runtime.exe'),'--disabled'],env=unprofiled_env,check=True)
print(f'{checks} pinned renderer adapter checks passed')
