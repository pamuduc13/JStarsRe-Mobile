"""Bounded, read-only observations of a probe-owned J-Stars process.

No hooks, writes, thread suspension or input. Samples are NOT atomic game states.
ELF offsets are for the hash-gated CUSA01593 executable only. Unknown component
fields retain numeric names rather than asserting walking/attack semantics.
"""
from pathlib import Path
import argparse, ctypes as C, ctypes.wintypes as W, hashlib, json, math, re, struct, time
from build import OUT, ROOT
from launch import HASH

def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()

class Reader:
    def __init__(self, pid, executable):
        self.k=C.WinDLL('kernel32',use_last_error=True)
        self.k.OpenProcess.argtypes=[W.DWORD,W.BOOL,W.DWORD];self.k.OpenProcess.restype=W.HANDLE
        self.k.CloseHandle.argtypes=[W.HANDLE]
        self.k.ReadProcessMemory.argtypes=[W.HANDLE,C.c_void_p,C.c_void_p,C.c_size_t,C.POINTER(C.c_size_t)]
        self.k.QueryFullProcessImageNameW.argtypes=[W.HANDLE,W.DWORD,W.LPWSTR,C.POINTER(W.DWORD)]
        self.k.GetExitCodeProcess.argtypes=[W.HANDLE,C.POINTER(W.DWORD)]
        self.handle=self.k.OpenProcess(0x1000|0x10,False,pid) # query + read ONLY
        if not self.handle:raise OSError(C.get_last_error(),'OpenProcess')
        try:
            buf=C.create_unicode_buffer(32768);n=W.DWORD(len(buf))
            if not self.k.QueryFullProcessImageNameW(self.handle,0,buf,C.byref(n)):
                raise OSError(C.get_last_error(),'process image query')
            if Path(buf.value).resolve()!=executable.resolve():raise ValueError('probe process image mismatch')
        except BaseException:self.close();raise
    def close(self):
        if self.handle:self.k.CloseHandle(self.handle);self.handle=None
    def read(self,address,size):
        if not 0x10000<=address<0x800000000000 or not 0<size<=65536 or address+size>0x800000000000:
            raise ValueError('invalid read span')
        buf=C.create_string_buffer(size);got=C.c_size_t()
        if not self.k.ReadProcessMemory(self.handle,address,buf,size,C.byref(got)) or got.value!=size:
            raise ValueError('unreadable span')
        return buf.raw
    def ptr(self,address):return struct.unpack('<Q',self.read(address,8))[0]
    def live(self):
        code=W.DWORD();return self.k.GetExitCodeProcess(self.handle,C.byref(code)) and code.value==259

def snapshot(reader,base):
    header=reader.read(base+0x81f370,12)
    hz=struct.unpack('<fI',reader.read(base+0x7a88c0,8))
    result={'clock':struct.unpack('<III',header),'hz':hz,'entities':[]}
    manager=reader.ptr(base+0x7e5bb8)
    if not manager:return result
    # 8b0e0 lookup, 8a500 node construction, 8a8f0 manager traversal.
    vector=reader.ptr(manager+0x90)
    capacity=struct.unpack('<I',reader.read(manager+0x98,4))[0]>>1
    if capacity>4096:raise ValueError('unverified entity capacity')
    result['capacity']=capacity
    for index in range(min(capacity,64)):
        try:
            node=reader.ptr(vector+8*index)
            if not node:continue
            raw=reader.read(node,0x28);entity,paused,scale,local,components,encoded=struct.unpack_from('<iiffQI',raw,8)
            if entity!=index or encoded>>1>128:continue
            row={'id':entity,'paused':paused,'scale':scale,'local_scale':local,'components':{}}
            for kind in range(min(encoded>>1,32)):
                obj=reader.ptr(components+kind*8)
                if not obj:continue
                vt=reader.ptr(obj)
                if not base<=vt<base+0x830000:continue
                item={'object':hex(obj),'vtable_rva':hex(vt-base),
                      'virtual40_rva':hex(reader.ptr(vt+0x40)-base)}
                if kind==0 and vt-base==0x7b1840:
                    # Constructor 61b00 / allocation 62c30 proves size 0xe0.
                    # This is a transform component, NOT the 2a6d0 actor class.
                    for offset in (0x90,0xa0,0xb0,0xc0):
                        item[hex(offset)]=struct.unpack('<4f',reader.read(obj+offset,16))
                if kind==2 and vt-base==0x7b1490 and item['virtual40_rva']=='0x548f0':
                    # 548f0 returns obj+c0; 4c680 computes [c0]-[d0].
                    item['root_current']=struct.unpack('<4f',reader.read(obj+0xc0,16))
                    item['root_previous']=struct.unpack('<4f',reader.read(obj+0xd0,16))
                if kind==6 and vt-base==0x7b1620:
                    # 52a570 writes indexed bits at +80; selector 13 is bit 5
                    # in byte +81. This is a numeric flag, not a gameplay label.
                    item['state_flags_hex']=reader.read(obj+0x80,8).hex()
                    item['flag13']=bool(reader.read(obj+0x81,1)[0]&0x20)
                row['components'][str(kind)]=item
            result['entities'].append(row)
        except ValueError:continue # scene changes may retire a node during sampling
    result['clock_after']=struct.unpack('<III',reader.read(base+0x81f370,12))
    result['same_outer_loop']=result['clock'][0]==result['clock_after'][0]
    return result

def finite_json(value):
    if isinstance(value,float) and not math.isfinite(value):return None
    if isinstance(value,dict):return {k:finite_json(v) for k,v in value.items()}
    if isinstance(value,(list,tuple)):return [finite_json(v) for v in value]
    return value

def main():
    ap=argparse.ArgumentParser();ap.add_argument('probe',type=Path);ap.add_argument('--seconds',type=int,default=30)
    ap.add_argument('--hz',type=int,default=10);a=ap.parse_args()
    if not 1<=a.seconds<=120 or not 1<=a.hz<=30:ap.error('bounded 1..120 seconds, 1..30 Hz')
    run=a.probe.resolve();run.relative_to((OUT/'probes').resolve())
    info=json.loads((run/'probe.json').read_text());exe=Path(info['command'][0])
    if info.get('exit_reason'):raise ValueError('probe already ended')
    if sha(exe)!=info['runtime_sha256'] or sha(ROOT/'ISO/CUSA01593/eboot.bin')!=HASH:
        raise ValueError('runtime/game hash mismatch')
    matches=re.findall(r'Loading module eboot\.bin to (0x[0-9a-fA-F]+)',(run/'console.log').read_text(errors='replace'))
    if len(matches)!=1:raise ValueError('ambiguous guest base')
    base=int(matches[0],16);reader=Reader(info['pid'],exe)
    try:
        # Verify actual guest bytes as well as the on-disk identity.
        from analyze_timing import Image
        if reader.read(base+0x4c680,0x18)!=Image().read(0x4c680,0x18):raise ValueError('guest image mismatch')
        start=time.perf_counter();path=run/f'motion-{time.time_ns()}.jsonl';count=0
        with path.open('x') as out:
            out.write(json.dumps({'metadata':{'pid':info['pid'],'runtime_sha256':info['runtime_sha256'],
                'base':hex(base),'schema':2,'read_only':True,'atomic':False,'requested_hz':a.hz,'max_entities':64}})+'\n')
            while reader.live() and time.perf_counter()-start<a.seconds:
                now=time.perf_counter();row={'elapsed':now-start,'utc_ns':time.time_ns()}
                try:row.update(snapshot(reader,base))
                except ValueError as e:row['unavailable']=str(e)
                out.write(json.dumps(finite_json(row),allow_nan=False)+'\n');out.flush();count+=1
                time.sleep(max(0,1/a.hz-(time.perf_counter()-now)))
        print(json.dumps({'path':str(path),'samples':count}))
    finally:reader.close()
if __name__=='__main__':main()
