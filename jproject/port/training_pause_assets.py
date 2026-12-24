"""Read actual pause descriptors for native adapter tests; never modify archives."""
import hashlib
import json
import struct
import subprocess
from training_assets import Cpk, FormatError, decompress_chunk, pak_members


def read_descriptors(root, target, executable, fixture):
    work = target / 'pause-assets'
    work.mkdir(exist_ok=True)
    cpk = Cpk(root / 'ISO/CUSA01593/data/PS4/partition_op_battle_ps4.cpk')
    name = 'battle/resident/battle_resident_ALL_m.pak'
    packed = cpk.read(name)
    assert packed[:4] == b'$CMP'
    size = struct.unpack_from('>I', packed, 16)[0]
    assert size <= 16 * 1024 * 1024
    packets, failed = [], []
    pos = 32
    while pos + 16 <= len(packed):
        length = struct.unpack_from('>I', packed, pos + 8)[0]
        assert 16 <= length <= len(packed) - pos
        p = packed[pos:pos + length]
        pos += length
        packets.append(p)
        try:
            decompress_chunk(p)
        except FormatError:
            # One original resident chunk uses a Huffman encoding outside the
            # strict Python decoder. Run the hash-verified original CH0 routine
            # in the isolated native test process; no live-game fallback.
            h = p[16:] if p[:4] == b'$CLH' else p
            assert h[:4] == b'$CH0'
            path = work / f'h-{len(packets)-1}.bin'
            path.write_bytes(h)
            failed.append(dict(input=str(path), size=struct.unpack_from('>I', h, 4)[0], function=0x3e7250))
    if failed:
        probe = dict(fixture, decode=failed)
        path = work / 'decoder-fixture.json'
        path.write_text(json.dumps(probe))
        run = subprocess.run([executable, path, work / 'decoded-chunks'], capture_output=True, text=True, timeout=20)
        (work / 'native-decoder.log').write_text(run.stdout + run.stderr)
        if run.returncode:
            raise RuntimeError(f'Original CH0 fixture failed: {run.returncode}: {run.stderr}')
    failed_ids = {int(x['input'].rsplit('h-', 1)[1].split('.')[0]) for x in failed}
    blocks = []
    for i, p in enumerate(packets):
        if i in failed_ids:
            h = (work / 'decoded-chunks' / f'h-{i}.bin').read_bytes()
            blocks.append(decompress_chunk(h) if p[:4] == b'$CLH' else h)
        else:
            blocks.append(decompress_chunk(p))
    data = b''.join(blocks)
    assert len(data) == size
    for member in ('pause_menu_ALL_m.pak', 'parameter_pause_table_m.pak'):
        a, n = pak_members(data)[member]
        data = data[a:a+n]
    # Native code indexes this KPTS table numerically. Some names fill all 32
    # bytes without a terminator; inspect them as bounded metadata, never paths.
    assert data[:4] == b'KPTS'
    count = struct.unpack_from('<I', data, 8)[0]
    assert 0 < count <= 64 and 16 + count * 48 <= len(data)
    records = []
    for i in range(count):
        at = 16 + i * 48
        offset, n = struct.unpack_from('<II', data, at)
        assert offset >= 16 + count * 48 and 16 <= n <= len(data) - offset
        row_data = data[offset:offset+n]
        rows = struct.unpack_from('<I', row_data)[0]
        assert rows < 16 and n == 16 + rows * 76
        records.append(dict(id=i, name=data[at+16:at+48].split(b'\0')[0].decode(), bytes=row_data.hex()))
    evidence = dict(asset=name, packed_sha256=hashlib.sha256(packed).hexdigest(),
                    table_sha256=hashlib.sha256(data).hexdigest(), descriptors=len(records),
                    original_huffman_chunks=len(failed))
    (work / 'pause-descriptors.json').write_text(json.dumps(dict(evidence=evidence, records=records), indent=2))
    return records, evidence
