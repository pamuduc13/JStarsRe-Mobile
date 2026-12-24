"""Build the isolated, pinned Windows compatibility runtime; retain all older ports."""
from pathlib import Path
import argparse, hashlib, json, os, subprocess, sys, time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from jstars.workbench import windows_environment, tool

WORK = ROOT / '.workbench/windows-port/pivot-20261028'
OUT = ROOT / '.workbench/windows-port/fps60'
REV = '91e6afa69b0a64b0afaa0281b80f8fbb0cd88136'
REPO = 'https://github.com/shadps4-emu/shadPS4.git'

def run(args, env, name, cwd=ROOT):
    start=time.monotonic()
    log=OUT/(name+'.log')
    with log.open('a',encoding='utf-8') as f:
        f.write('\nCOMMAND '+subprocess.list2cmdline([str(x) for x in args])+'\n'); f.flush()
        result=subprocess.run([str(x) for x in args],cwd=cwd,env=env,stdout=f,stderr=subprocess.STDOUT)
    row={'stage':name,'seconds':round(time.monotonic()-start,3),'exit_code':result.returncode,'log':str(log)}
    with (OUT/'build-steps.jsonl').open('a') as f:f.write(json.dumps(row)+'\n')
    print(json.dumps(row),flush=True)
    if result.returncode:raise RuntimeError('Failed: '+str(log))

def main():
    global OUT
    ap=argparse.ArgumentParser();ap.add_argument('--jobs',type=int,default=6)
    ap.add_argument('--output-dir',type=Path,help='Separate development artifacts; reuses the same compiler cache')
    ap.add_argument('--portable-paths', action='store_true',
                    help='Use portable diagnostic source paths in the runtime binary')
    a=ap.parse_args()
    if a.output_dir:OUT=a.output_dir.resolve()
    WORK.mkdir(parents=True,exist_ok=True);OUT.mkdir(parents=True,exist_ok=True);env=windows_environment();git=tool('git',env)
    src=WORK/'upstream';build=WORK/'build'
    if not (src/'.git').exists():
        if src.exists() and any(src.iterdir()):raise RuntimeError('Refusing to replace an existing non-Git source tree')
        run([git,'init',src],env,'fetch');run([git,'remote','add','origin',REPO],env,'fetch',src)
        run([git,'fetch','--depth','1','origin',REV],env,'fetch',src)
        run([git,'checkout','--detach','FETCH_HEAD'],env,'fetch',src)
    head=subprocess.check_output([git,'rev-parse','HEAD'],cwd=src,env=env,text=True).strip()
    if head!=REV:raise RuntimeError('Unexpected upstream revision; no checkout reset performed')
    paths=subprocess.check_output([git,'config','--file','.gitmodules','--get-regexp',r'^submodule\..*\.path$'],cwd=src,env=env,text=True)
    modules=[l.split(' ',1)[1] for l in paths.splitlines() if not any(x in l for x in ('externals/mesa-kosmickrisp','externals/vulkan-loader'))]
    run([git,'-c','core.longpaths=true','submodule','update','--init','--recursive','--depth','1','--jobs','6','--',*modules],env,'submodules',src)
    # Instrument GPU copying without depending on the exact copy implementation.
    # Compatible with the original and modified Liverpool command-buffer paths.
    p = src / 'src/video_core/amdgpu/liverpool.cpp'
    s = p.read_text(encoding='utf-8')

    marker = 'JSTARS_COPY_GPU_BUFFERS_EXECUTED'
    anchor = '    if (EmulatorSettings.IsCopyGpuBuffers()) {'

    if marker not in s:
        if s.count(anchor) != 1 or 'void Liverpool::SubmitGfx' not in s:
            raise RuntimeError(
                'GPU copy instrumentation anchor not found; '
                'inspect Liverpool::SubmitGfx'
            )

        instrumentation = (
            '\n'
            '        static std::once_flag jstars_copy_observed;\n'
            '        std::call_once(jstars_copy_observed, [&] {\n'
            '            LOG_INFO(Lib_GnmDriver, '
            '"JSTARS_COPY_GPU_BUFFERS_EXECUTED dcb_dw={} ccb_dw={}", '
            'dcb.size(), ccb.size());\n'
            '        });'
        )

        s = s.replace(anchor, anchor + instrumentation, 1)
        p.write_text(s, encoding='utf-8')
    (OUT/'upstream-diagnostics.patch').write_bytes(subprocess.check_output([git,'diff','--','src/video_core/amdgpu/liverpool.cpp'],cwd=src,env=env))
    (OUT/'submodules.txt').write_bytes(subprocess.check_output([git,'submodule','status','--recursive'],cwd=src,env=env))
    from adapt import prepare
    prepare(src,OUT/'adapters')
    cmake=tool('cmake',env)
    # Do not replace CMake's resolved compiler paths on reconfigure: spelling
    # changes invalidate Ninja command hashes for every dependency.
    compiler_args=[] if (build/'CMakeCache.txt').exists() else ['-DCMAKE_CXX_COMPILER=clang-cl','-DCMAKE_C_COMPILER=clang-cl']
    path_flags = ''
    if a.portable_paths:
        path_flags = f'/clang:"-ffile-prefix-map={ROOT.as_posix()}=JProject" /clang:"-ffile-prefix-map={ROOT}=JProject"'
    run([cmake,'-S',src,'-B',build,'-G','Ninja','-DCMAKE_BUILD_TYPE=Release',
         *compiler_args,
         '-DJSTARS_PORTABLE_PATH_FLAGS='+path_flags,
         '-DCMAKE_PROJECT_shadPS4_INCLUDE='+str(Path(__file__).parent/'attach.cmake'),
         '-DJSTARS_ADAPTER_DIR='+str(OUT/'adapters'),'-DJSTARS_OUTPUT_DIR='+str(OUT/'bin')],env,'configure')
    run([cmake,'--build',build,'--target','shadps4','--parallel',str(a.jobs)],env,'compile')
    exe=OUT/'bin/jstars_runtime.exe';profile=OUT/'version-profile';(profile/'user').mkdir(parents=True,exist_ok=True)
    run([exe,'--version'],env,'version',profile)
    record={'revision':REV,'executable':str(exe),'sha256':hashlib.file_digest(exe.open('rb'),'sha256').hexdigest(),
            'bytes':exe.stat().st_size,'generated_game_dll_used':False,'source_adapter':str(Path(__file__).parent),
            'source_sha256':{str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest() for p in Path(__file__).parent.glob('*') if p.is_file()},
            'reused_build_cache':str(build)}
    (OUT/'build-record.json').write_text(json.dumps(record,indent=2),encoding='utf-8')
    print(json.dumps(record,indent=2))

if __name__=='__main__':main()
