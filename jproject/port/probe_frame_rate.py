"""A timing probe in a copied save/config profile; never player saves.

This script injects no menu/control input. A separate user or agent may operate
the window; the receipt records that choice, not a claim of correct gameplay.
Manual user sessions may run until normal exit; unattended probes stay bounded.
"""
from pathlib import Path
from datetime import datetime,timezone
import argparse,csv,hashlib,json,os,shutil,statistics,subprocess,time
from build import OUT,ROOT
from launch import BASE,HASH,sha,profile_lock,classify,supervise,add_graphics_arguments,graphics_arguments

PLAYTEST_KEYS = """# Offline playtest keyboard controller
cross = z
circle = x
square = c
triangle = v
options = enter
touchpad_center = space
pad_up = up
pad_down = down
pad_left = left
pad_right = right
# Some Windows input injectors emit keypad scancodes for arrows.
pad_up = kp8
pad_down = kp2
pad_left = kp4
pad_right = kp6
axis_left_x_minus = a
axis_left_x_plus = d
axis_left_y_minus = w
axis_left_y_plus = s
axis_right_x_minus = j
axis_right_x_plus = l
axis_right_y_minus = i
axis_right_y_plus = k
l1 = q
r1 = e
l2 = r
r2 = f
l3 = g
r3 = h
"""

def main():
    global OUT
    ap=argparse.ArgumentParser();ap.add_argument('--frame-rate',type=int,choices=(30,60),default=60)
    ap.add_argument('--skip-startup-credits',choices=('true','false'),default='true')
    ap.add_argument('--training',action='store_true',help='Enable the development Training menu and scoped battle rules')
    ap.add_argument('--replus',action='store_true',help='Use the offline Re:+ ruleset')
    ap.add_argument('--trace-online',action='store_true',help='Trace selected original networking API calls without enabling networking')
    ap.add_argument('--trace-latency',action='store_true',help='Record local-clock pad and network timings in the probe directory')
    ap.add_argument('--trace-movement',action='store_true',help='Capture read-only movement events in an offline diagnostic session')
    ap.add_argument('--momo-instant-air-square',action='store_true',help='Test Momotaro Air Square with immediate impact and native lingering hitbox')
    ap.add_argument('--saiki-flight-prototype',type=Path,help='Enable Saiki flight using locally generated prototype assets')
    ap.add_argument('--probe-clone-model',action='store_true',help='Enable the experimental second clone in Re:+ Training')
    ap.add_argument('--online-users',type=Path,help='Use an isolated test users.json with a private shadNet server')
    ap.add_argument('--local-friendly-duel',action='store_true',help='Apply the experimental two-human roster on loopback')
    ap.add_argument('--private-server-ipv4',help='Private shadNet address; defaults to loopback with --online-users')
    limits=ap.add_mutually_exclusive_group();limits.add_argument('--seconds',type=int,default=60);limits.add_argument('--until-exit',action='store_true',help='Manual user test only: close the game normally when finished')
    ap.add_argument('--operator',choices=('none','user','agent'),default='none')
    ap.add_argument('--playtest-keyboard',action='store_true',
                    help='Use dedicated keyboard-to-pad bindings in the copied offline profile')
    ap.add_argument('--build-dir',type=Path,help='Use a separately retained development build')
    add_graphics_arguments(ap)
    a=ap.parse_args()
    if a.local_friendly_duel and (not a.online_users or a.private_server_ipv4):
        ap.error('--local-friendly-duel requires loopback --online-users')
    if a.momo_instant_air_square and not (a.trace_movement and a.training and a.replus and not a.online_users):
        ap.error('--momo-instant-air-square requires offline Re:+ Training with movement tracing')
    if a.saiki_flight_prototype and not (a.trace_movement and a.training and a.replus and not a.online_users):
        ap.error('--saiki-flight-prototype requires offline Re:+ Training with movement tracing')
    if a.probe_clone_model and not (a.trace_movement and a.training and a.replus and not a.online_users):
        ap.error('--probe-clone-model requires offline Re:+ Training with movement tracing')
    if a.private_server_ipv4 and not a.online_users:
        ap.error('--private-server-ipv4 requires --online-users')
    if (a.trace_movement or a.replus) and a.online_users:
        ap.error('--trace-movement and --replus require offline play')
    if a.playtest_keyboard and a.online_users:
        ap.error('--playtest-keyboard requires offline play')
    if a.online_users and (a.frame_rate!=30 or a.training):
        ap.error('--online-users requires --frame-rate 30 without Training')
    if a.online_users:
        try:
            account_rows=json.loads(a.online_users.read_text(encoding='utf-8'))['Users']['user']
            if not isinstance(account_rows,list) or len(account_rows)!=1:
                raise ValueError('test profile must contain one user')
            account=account_rows[0]
            if (account['user_id']!=1000 or account['player_index']!=1 or
                account['shadnet_enabled'] is not True or
                not all(isinstance(account[key],str) and account[key]
                        for key in ('shadnet_npid','shadnet_password'))):
                raise ValueError('invalid enabled player-1 test account')
        except (OSError,ValueError,KeyError,TypeError):
            ap.error('--online-users requires one enabled player-1 test account in Users.user')
    if a.build_dir:OUT=a.build_dir.resolve()
    if a.until_exit:
        if a.operator!='user':ap.error('--until-exit requires --operator user')
        a.seconds=None
    elif not 5<=a.seconds<=600:ap.error('probe duration must be 5..600 seconds')
    record=json.loads((OUT/'build-record.json').read_text());exe=Path(record['executable']);eboot=ROOT/'ISO/CUSA01593/eboot.bin'
    if sha(exe)!=record['sha256'] or sha(eboot)!=HASH:raise ValueError('build/game identity mismatch')
    run=OUT/'probes'/datetime.now(timezone.utc).strftime('%Y%m%d-%H%M%S-%f');profile=run/'profile';user=profile/'user';user.mkdir(parents=True)
    source=BASE/'profile/user'
    def saves():return {str(p.relative_to(source)):sha(p) for p in (source/'home').rglob('*') if p.is_file()}
    with profile_lock(BASE/'profile'):
        before=saves()
        for name in ('config.json','users.json','keys.json','controller-selection.json'):
            if a.online_users and name in ('users.json','keys.json'):continue
            if (source/name).exists():shutil.copy2(source/name,user/name)
        for name in ('input_config','home'):
            if (source/name).exists():shutil.copytree(source/name,user/name)
    if a.playtest_keyboard:
        bindings=user/'input_config'
        bindings.mkdir(exist_ok=True)
        for filename in ('default.ini', 'CUSA01593.ini'):
            (bindings/filename).write_text(PLAYTEST_KEYS, encoding='utf-8')
    if a.online_users:
        shutil.copyfile(a.online_users,user/'users.json')
    command=[str(exe),'--game',str(eboot.parent),'--show-fps','--frame-rate',str(a.frame_rate),'--session-dir',str(run),'--firmware',str(source/'sys_modules')]
    command+=graphics_arguments(a)
    command+=['--skip-startup-credits',a.skip_startup_credits]
    if a.training:command+=['--training']
    if a.replus:command+=['--distribution-ruleset','replus']
    if a.trace_online:command+=['--trace-online']
    if a.trace_latency:command+=['--trace-latency']
    if a.local_friendly_duel:command+=['--local-friendly-duel']
    if a.trace_movement:command+=['--trace-movement']
    if a.momo_instant_air_square:command+=['--momo-instant-air-square']
    if a.saiki_flight_prototype:command+=['--saiki-flight-prototype',str(a.saiki_flight_prototype.resolve())]
    if a.probe_clone_model:command+=['--probe-clone-model']
    if a.online_users:
        command+=['--private-server-ipv4',a.private_server_ipv4] if a.private_server_ipv4 else ['--online-loopback']
    env=os.environ.copy();env['VK_LOADER_LAYERS_DISABLE']='~implicit~'
    if a.playtest_keyboard:
        env['JSTARS_PLAYTEST_KEYBOARD']='1'
    info={'runtime_sha256':record['sha256'],'eboot_sha256':HASH,'frame_rate_mode':a.frame_rate,'command':command,'profile':str(profile),'seconds_limit':a.seconds,'original_save_hashes_before':before,'gameplay_input_automated':a.operator=='agent','operator':a.operator}
    info['playtest_keyboard']=a.playtest_keyboard
    def receipt():(run/'probe.json').write_text(json.dumps(info,indent=2))
    start=time.monotonic()
    with (run/'console.log').open('w',encoding='utf-8') as log:
        p=subprocess.Popen(command,cwd=profile,env=env,stdout=log,stderr=subprocess.STDOUT,creationflags=subprocess.CREATE_NO_WINDOW)
        info['pid']=p.pid;receipt();print(json.dumps({'pid':p.pid,'run':str(run)}),flush=True)
        code,reason=supervise(p,a.seconds)
    info.update(exit_code=code,exit_reason=classify(code,reason),elapsed_seconds=round(time.monotonic()-start,3),original_save_hashes_after=saves())
    for f in (user/'log').glob('*'):
        if f.is_file():shutil.copy2(f,run/f.name)
    csv_file=run/'host-present-intervals.csv'
    if csv_file.exists():
        rows=list(csv.DictReader(csv_file.open()));valid=[r for r in rows if r.get('host_present_interval_ms')]
        # Discard only first five seconds for steady-startup stats; preserve raw CSV.
        settled=[r for r in valid if int(r['steady_ns'])-int(rows[0]['steady_ns'])>=5_000_000_000] if rows else []
        if settled:
            dt=sorted(float(r['host_present_interval_ms']) for r in settled);first,last=settled[0],settled[-1];secs=(int(last['steady_ns'])-int(first['steady_ns']))/1e9
            info['steady_startup']={'samples':len(dt),'median_ms':statistics.median(dt),'p95_ms':dt[int((len(dt)-1)*.95)],'p99_ms':dt[int((len(dt)-1)*.99)],'max_ms':max(dt),'presentations_per_second':(len(settled)-1)/secs,'observed_engine_hz':sorted(set(r['engine_hz'] for r in settled)),'observed_flip_intervals':sorted(set(r['last_interval'] for r in settled))}
            if first['outer_loop_count'] and last['outer_loop_count']:info['steady_startup']['outer_loops_per_second']=(int(last['outer_loop_count'])-int(first['outer_loop_count']))/secs
        info['presentations_recorded']=len(rows)
    info['original_saves_unchanged']=before==info['original_save_hashes_after'];info['original_eboot_unchanged']=sha(eboot)==HASH;receipt()
    print(json.dumps({k:v for k,v in info.items() if k not in ('command','original_save_hashes_before','original_save_hashes_after')},indent=2))
    if code!=0 and reason=='normal':raise RuntimeError('Runtime failed: '+str(run))
if __name__=='__main__':main()
