"""Read-only startup observations using the existing hash-gated probe reader.

Same CLI as sample_motion.py. No input, hooks or process writes. Numeric fields
are not asserted to identify either copyright screen until visually correlated.
Output uses the existing motion-*.jsonl envelope with kind=startup on each sample.
"""
import struct
import sample_motion as core

def snapshot(reader, base):
    result={'kind':'startup','observations_are_atomic':False}
    # de310: singleton; 197220 reads +24 to select opening/staffroll/mainmode.
    # 29bbf0: presentation manager; 29b780 copies requested type into +e8.
    for name,global_rva,fields in (
        ('movie_selector',0x7e7078,(0x24,)),
        ('presentation_manager',0x7f2b98,(0x44,0xe8,0xec,0xf0,0xf4,0x10c)),
    ):
        try:
            pointer=reader.ptr(base+global_rva)
            if not pointer:
                result[name]=None
                continue
            result[name]={'address':hex(pointer), 'fields':{
                hex(offset):struct.unpack('<I',reader.read(pointer+offset,4))[0]
                for offset in fields}}
            if name=='presentation_manager':
                # 29b5b0 selects a child from +c8..+e0 into +f8. 29b820
                # delegates completion to 28f890, which reads child+0xc.
                child=reader.ptr(pointer+0xf8)
                if child:
                    vt=reader.ptr(child)
                    result[name]['active_child']={
                        'address':hex(child),
                        'vtable_rva':hex(vt-base) if base<=vt<base+0x830000 else None,
                        'completion':struct.unpack('<I',reader.read(child+0xc,4))[0]}
        except ValueError:
            result[name]={'unreadable':True}
    return result

if __name__=='__main__':
    core.snapshot=snapshot
    core.main()
