"""Unlimited normal gameplay; optional diagnostic deadline, one portable profile."""
from pathlib import Path
import argparse, hashlib, json, os, shutil, subprocess, sys, time, msvcrt
from contextlib import contextmanager
from datetime import datetime, timezone
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from jstars.workbench import validate_game
BASE=ROOT/'.workbench/windows-port/pivot-20261028'
WORK=ROOT/'.workbench/windows-port/fps60'
HASH='d43b7b5db10b5808c06691b27ef0ce1b5d27da6b1e07d811db5bea125ceaed54'
GAME_RESOLUTIONS=('original','900p','1080p','1440p','4k','2560x1080','3440x1440')
def sha(path):
    with Path(path).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
@contextmanager
def profile_lock(profile):
    profile.mkdir(parents=True,exist_ok=True)
    with (profile/'session.lock').open('a+b') as lock:
        lock.seek(0)
        try:msvcrt.locking(lock.fileno(),msvcrt.LK_NBLCK,1)
        except OSError:raise RuntimeError('This save profile is already in use. Close its game and launcher first.')
        try:
            if os.fstat(lock.fileno()).st_size==0:lock.write(b'0');lock.flush()
            lock.seek(1)
            try:msvcrt.locking(lock.fileno(),msvcrt.LK_NBLCK,1)
            except OSError:raise RuntimeError('A surviving game still owns this save profile. Close it normally first.')
            lock.seek(1);msvcrt.locking(lock.fileno(),msvcrt.LK_UNLCK,1)
            yield
        finally:lock.seek(0);msvcrt.locking(lock.fileno(),msvcrt.LK_UNLCK,1)
def parser():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--game',type=Path,default=ROOT/'ISO/CUSA01593')
    ap.add_argument('--seconds',type=int,default=None,help='Optional diagnostic watchdog, 1-1800 seconds; normal Play has no limit')
    ap.add_argument('--frame-rate',type=int,choices=(30,60),default=30,help='Original 30 FPS (default), or experimental 60 FPS timing corrections')
    ap.add_argument('--build-dir',type=Path,default=WORK,help='Select a retained Windows runtime build')
    add_graphics_arguments(ap)
    ap.add_argument('--graphics-settings',action='store_true',help='Choose graphics settings before launching')
    ap.add_argument('--skip-startup-credits',choices=('true','false'),default='true',help='SkipStartupCredits: false restores the original logo sequence')
    mods=ap.add_mutually_exclusive_group()
    mods.add_argument('--mods',type=Path,help='Explicit schema-1 mod launch configuration')
    mods.add_argument('--no-mods',action='store_true',help='Launch clean (the default)')
    return ap

def add_graphics_arguments(parser):
    parser.add_argument('--screen-mode',choices=('windowed','borderless'),default='windowed')
    parser.add_argument('--window-size',metavar='WIDTHxHEIGHT',help='Windowed output size, e.g. 1920x1080 or 2560x1080')
    parser.add_argument('--aspect',choices=('fit','stretch'),help='Fit preserves the original proportions. Stretch fills the window.')
    parser.add_argument('--internal-resolution',choices=GAME_RESOLUTIONS,
                        help='Experimental game scene resolution. Default uses the original size.')
    parser.add_argument('--text-size',choices=('100','125','150'),
                        help='Footer and spoken caption size, as a percentage')
    parser.add_argument('--vsync',choices=('on','off'))
    parser.add_argument('--upscaling',choices=('linear','fsr'),help='Output filtering only. The original internal resolution is preserved.')
    parser.add_argument('--fsr-sharpening',choices=('off','mild','medium','strong'))
    parser.add_argument('--hdr',choices=('on','off'))

def graphics_arguments(args):
    result=['--'+args.screen_mode]
    for name in ('window_size','aspect','internal_resolution','text_size','vsync','upscaling','fsr_sharpening','hdr'):
        value=getattr(args,name)
        if value is not None:result.extend(('--'+name.replace('_','-'),value))
    return result

def choose_graphics(args):
    import tkinter as tk
    from tkinter import ttk

    root=tk.Tk()
    root.title('J-Stars Graphics Settings')
    root.resizable(False,False)
    panel=ttk.Frame(root,padding=18)
    panel.grid(sticky='nsew')
    fields=(
        ('screen_mode','Screen mode',('windowed','borderless')),
        ('window_size','Window size',('Profile','1280x720','1600x900','1720x720','1920x810','1920x1080','2560x1080','2560x1440','3440x1440','3840x2160')),
        ('internal_resolution','Game resolution',GAME_RESOLUTIONS),
        ('text_size','Footer / subtitle size',('Auto','100','125','150')),
        ('aspect','Aspect ratio',('fit','stretch')),
        ('vsync','V-Sync',('Profile','on','off')),
        ('upscaling','Output upscaling',('Profile','linear','fsr')),
    )
    selected={}
    first=None
    for row,(name,label,values) in enumerate(fields):
        defaults={'internal_resolution':'original','aspect':'fit','text_size':'Auto'}
        current=getattr(args,name) or defaults.get(name,'Profile')
        if current not in values:
            values=(*values,current)
        ttk.Label(panel,text=label).grid(row=row,column=0,sticky='w',pady=5,padx=(0,16))
        value=tk.StringVar(value=current)
        selected[name]=value
        box=ttk.Combobox(panel,textvariable=value,values=values,state='readonly',width=20)
        box.grid(row=row,column=1,sticky='ew',pady=5)
        if first is None:first=box
        def cycle(event,delta,combo=box):
            combo.current((combo.current()+delta)%len(combo['values']))
            return 'break'
        box.bind('<Left>',lambda event,move=cycle:move(event,-1))
        box.bind('<Right>',lambda event,move=cycle:move(event,1))
    ttk.Label(panel,text='Resolution overrides are experimental. Fit preserves the selected aspect ratio.',
              wraplength=330).grid(row=len(fields),columnspan=2,sticky='w',pady=(8,12))
    accepted=False
    def play():
        nonlocal accepted
        for name,value in selected.items():
            choice=value.get()
            setattr(args,name,None if choice in ('Profile','Auto') else choice)
        accepted=True
        root.destroy()
    ttk.Button(panel,text='Cancel',command=root.destroy).grid(row=len(fields)+1,column=0,sticky='e',padx=(0,8))
    ttk.Button(panel,text='Play',command=play).grid(row=len(fields)+1,column=1,sticky='e')
    root.bind('<Escape>',lambda event:root.destroy())
    root.bind('<Return>',lambda event:play())
    first.focus_set()
    root.mainloop()
    return accepted
def supervise(process,seconds):
    try:return process.wait(timeout=seconds),'normal'
    except subprocess.TimeoutExpired:
        process.terminate();return process.wait(timeout=20),'diagnostic_watchdog'
    except KeyboardInterrupt:
        process.terminate();return process.wait(timeout=20),'launcher_interrupted'
def classify(code,reason):
    if reason!='normal':return reason
    if code==0:return 'normal_exit'
    return 'process_crash' if (code&0xffffffff)>=0x80000000 else 'runtime_error'
def main():
    ap=parser();a=ap.parse_args()
    if a.seconds is not None and not 1<=a.seconds<=1800:ap.error('--seconds must be 1-1800')
    game=validate_game(a.game,True);eboot=Path(game['folder'])/'eboot.bin';digest=sha(eboot)
    if (game['title_id'],game['version'],digest)!=('CUSA01593','01.02',HASH):raise ValueError('Title/version/hash mismatch')
    build=a.build_dir.resolve()
    record=json.loads((build/'build-record.json').read_text());exe=Path(record['executable'])
    if sha(exe)!=record['sha256']:raise ValueError('Runtime changed since recorded build; rebuild or restore the matching artifact')
    if a.graphics_settings and not choose_graphics(a):return 0
    profile=BASE/'profile';user=profile/'user';user.mkdir(parents=True,exist_ok=True)
    with profile_lock(profile):
        for uid in range(1000,1004):
            for sub in ('savedata','trophy','inputs'):(user/'home'/str(uid)/sub).mkdir(parents=True,exist_ok=True)
        folder=build/'runs'/datetime.now(timezone.utc).strftime('%Y%m%d-%H%M%S-%f');folder.mkdir(parents=True)
        command=[str(exe),'--game',str(eboot.parent),'--show-fps','--session-dir',str(folder),'--frame-rate',str(a.frame_rate)]
        command+=graphics_arguments(a)
        command+=['--skip-startup-credits',a.skip_startup_credits]
        if a.mods:command+=['--mods',str(a.mods.resolve())]
        env=os.environ.copy();env['VK_LOADER_LAYERS_DISABLE']='~implicit~'
        def saves():return {str(p.relative_to(user)):sha(p) for p in (user/'home').rglob('*') if p.is_file()}
        info={'game':game,'eboot_sha256':digest,'runtime_sha256':record['sha256'],'command':command,'cwd':str(profile),
              'seconds_limit':a.seconds,'frame_rate_mode':a.frame_rate,'started_utc':datetime.now(timezone.utc).isoformat(),'save_hashes_before':saves(),
              'mods_config':str(a.mods.resolve()) if a.mods else None,'mods_config_sha256':sha(a.mods) if a.mods else None}
        start=time.monotonic()
        def receipt():(folder/'launch.json').write_text(json.dumps(info,indent=2),encoding='utf-8')
        receipt()
        with (folder/'console.log').open('w',encoding='utf-8') as output:
            process=subprocess.Popen(command,cwd=profile,env=env,stdout=output,stderr=subprocess.STDOUT,creationflags=subprocess.CREATE_NO_WINDOW)
            info['pid']=process.pid;receipt()
            print(json.dumps({'pid':process.pid,'evidence':str(folder),'deadline_seconds':a.seconds}),flush=True)
            code,reason=supervise(process,a.seconds)
        status=classify(code,reason)
        info.update(exit_code=code,exit_code_hex=f'0x{code&0xffffffff:08x}',exit_reason=status,bounded_stop=reason=='diagnostic_watchdog',elapsed_seconds=round(time.monotonic()-start,3))
        for f in (user/'log').glob('*'):
            if f.is_file():shutil.copy2(f,folder/f.name)
        for name in ('config.json','users.json'):
            if (user/name).is_file():shutil.copy2(user/name,folder/name)
        info['save_hashes_after']=saves();receipt()
        if status in ('runtime_error','process_crash'):
            (folder/'failure.json').write_text(json.dumps({'status':status,'exit_code':code,'runtime_sha256':record['sha256'],'console_tail':(folder/'console.log').read_text(encoding='utf-8',errors='replace')[-16000:]},indent=2))
        print(json.dumps({'exit_reason':status,'exit_code':code,'elapsed_seconds':info['elapsed_seconds'],'evidence':str(folder)},indent=2))
        return 0 if status=='normal_exit' else 1
if __name__=='__main__':
    try:sys.exit(main())
    except Exception as e:print('J-Stars launch failed: '+str(e),file=sys.stderr);sys.exit(1)
