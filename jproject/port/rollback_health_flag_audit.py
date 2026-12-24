"""Audit fighter flag gaps and execute the pinned native HP gates in a private fixture."""
import argparse
from collections import Counter
from hashlib import file_digest
import json
from pathlib import Path
import subprocess
import sys

from check_rollback_health_replay import parse_capture
from check_rollback_health_writers import writer_fixture

HP_GATE = 0x10

# The direct stores and fixed-bit calls below are routes in the fighter update.
# Their actuation in the live capture is not known.
DIRECT_SITES = {
    2: (0x5b829, "mov", "byte ptr [r12 + 0x80], cl"),
    3: (0x5ba66, "mov", "byte ptr [r12 + 0x80], al"),
    9: (0x5b883, "mov", "byte ptr [r12 + 0x81], cl"),
    11: (0x5b8a2, "mov", "byte ptr [r12 + 0x81], cl"),
}
VIRTUAL_SITES = {
    0: (0x5b3cf, bytes.fromhex("31f64c89e7ff5038")),
    11: (0x5b0bd, bytes.fromhex("be0b00000031d24c89e7ff5038")),
    15: (0x5b403, bytes.fromhex("be0f0000004c89e78b5dd489daff5038")),
    22: (0x5babe, bytes.fromhex("be160000004c89e789daff5038")),
}


def capture_flags(path):
    capture, summary = parse_capture(path)
    previous = {}
    set_counts = Counter()
    clear_counts = Counter()
    transitions = Counter()
    flags_seen = set()
    gaps = gate_gaps = binding_changes = 0
    for row in capture['steps']:
        before, after = row['before'][0], row['after'][0]
        flags_seen.update((before, after))
        prior = previous.get(row['actor'])
        previous[row['actor']] = row
        if prior is None:
            continue
        if (row['team'], row['thread']) != (prior['team'], prior['thread']):
            binding_changes += 1
            continue
        old = prior['after'][0]
        if old == before:
            continue
        gaps += 1
        difference = old ^ before
        gate_gaps += bool(difference & HP_GATE)
        transitions[(old, before)] += 1
        for bit in range(32):
            mask = 1 << bit
            if difference & mask:
                (set_counts if before & mask else clear_counts)[bit] += 1
    with path.open('rb') as stream:
        digest = file_digest(stream, 'sha256').hexdigest()
    return dict(rate=capture['rate'], steps=summary['steps'], dropped=summary['dropped'], rejected=summary['rejected'],
                capture=path.as_posix(), capture_sha256=digest, actor_team_or_thread_changes=binding_changes,
                flag_gap_count=gaps, hp_gate_gap_count=gate_gaps,
                set_counts=dict(set_counts), clear_counts=dict(clear_counts),
                transitions=[dict(before=before, after=after, count=count)
                             for (before, after), count in sorted(transitions.items())],
                observed_words=sorted(flags_seen)), capture


def verify_sites(image):
    site = lambda rva: next(image.md.disasm(image.read(rva, 15), rva))
    direct = {}
    for bit, (rva, mnemonic, operand) in DIRECT_SITES.items():
        decoded = site(rva)
        assert (decoded.mnemonic, decoded.op_str) == (mnemonic, operand)
        direct[bit] = hex(rva)
    for rva, mnemonic, operand in (
        (0x5b826, 'and', 'cl, 0xfb'), (0x5b87b, 'or', 'cl, 2'), (0x5b880, 'and', 'cl, 0xfd'),
        (0x5b89f, 'and', 'cl, 0xf7'), (0x5ba0f, 'or', 'cl, 8'), (0x5ba12, 'mov', 'byte ptr [r12 + 0x81], cl'),
        (0x5c9f2, 'and', 'al, 0xf7'), (0x5c9f6, 'or', 'al, 8'), (0x5c9f8, 'mov', 'byte ptr [rbx + 0x80], al'),
        (0x5dff1, 'mov', 'esi, 4'), (0x5dff9, 'call', 'qword ptr [rax + 0x30]'),
        (0x5c43d, 'mov', 'esi, 4'), (0x5c442, 'call', 'qword ptr [rax + 0x30]'),
    ):
        decoded = site(rva)
        assert (decoded.mnemonic, decoded.op_str) == (mnemonic, operand), (hex(rva), decoded.op_str)
    virtual = {}
    for bit, (rva, expected) in VIRTUAL_SITES.items():
        assert image.read(rva, len(expected)) == expected, (bit, hex(rva))
        virtual[bit] = hex(rva + len(expected) - 3)
    return dict(direct_fighter_update_sites=direct, fixed_bit_fighter_update_vcalls=virtual,
                tested_independent_direct_bit3_store='0x5c9f8', native_flag_getter_rva='0x52a540',
                native_flag_setter_rva='0x52a570', hp_gate_call_sites=['0x5dff9', '0x5c442'])


def project_capture(path, observed, out):
    capture, summary = parse_capture(path)
    original = observed[capture['rate']]['steps']
    assert all(row.get('source') != 'reconcile' for row in original), 'expected unaugmented captures'
    retained = [row for row in capture['steps'] if row.get('source') != 'reconcile']
    def unnumbered(row):
        return {key: value for key, value in row.items() if key != 'sequence'}
    assert [unnumbered(row) for row in retained] == [unnumbered(row) for row in original]
    target = out / f"hp-gate-projection-{capture['rate']}.jsonl"
    with target.open('w', encoding='utf-8', newline='\n') as stream:
        def emit(row): stream.write(json.dumps(row, separators=(',', ':')) + '\n')
        emit(dict(record='header', schema='jstars.rollback.health-steps.v3', rate=capture['rate'], capacity=8192))
        for row in capture['steps']:
            emit(dict(row, before=[row['before'][0] & HP_GATE, *row['before'][1:]],
                      after=[row['after'][0] & HP_GATE, *row['after'][1:]]))
        emit(summary)
    return dict(rate=capture['rate'], projected_capture=target.as_posix(), source=path.as_posix(),
                inferred_reconciliations=len(capture['steps']) - len(original),
                source_flag_mask=HP_GATE, full_fighter_projection=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--capture', type=Path, action='append', required=True)
    parser.add_argument('--project', type=Path, action='append', default=[])
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    source = Path(__file__).resolve().parent
    root = source.parents[1]
    out = args.out.resolve()
    private = root / '.workbench/rollback'
    if not out.is_relative_to(private) or out == private:
        parser.error('fixture output must stay within the private rollback workspace')
    if any(not path.resolve().is_relative_to(private) for path in args.capture + args.project):
        parser.error('captures must stay within the private rollback workspace')
    temp = out / 'tmp'
    temp.mkdir(parents=True, exist_ok=True)
    sys.path[:0] = [str(root), str(root / '.workbench/python-deps')]
    from analyze_timing import HASH, Image
    from jstars.workbench import tool, windows_environment

    captures = {}
    reports = []
    for path in args.capture:
        report, capture = capture_flags(path)
        assert capture['rate'] not in captures, 'provide one retained capture per frame rate'
        captures[capture['rate']] = capture
        reports.append(report)
    projected = [project_capture(path, captures, out) for path in args.project]
    flags = sorted({word for report in reports for word in report['observed_words']})

    image = Image()
    sites = verify_sites(image)
    chunks, relocations = writer_fixture(root, image)
    chunks.append(dict(rva=0x5c980, bytes=image.read(0x5c980, 0x83).hex()))
    relocations.append(dict(rva=0x7b1620 + 0xb0, target=0x5dfa0))
    fixture = out / 'native-health-flag-image.json'
    fixture.write_text(json.dumps(dict(chunks=chunks, relocations=relocations, game_sha256=HASH, captured_flags=flags)),
                       encoding='utf-8')
    env = windows_environment()
    env.update(TEMP=str(temp), TMP=str(temp))
    exe = out / 'rollback_health_flag_audit.exe'
    command = [tool('clang-cl', env), '/nologo', '/EHsc', '/std:c++20', '/O2', '/MD',
               '/DNOMINMAX', '/DWIN32_LEAN_AND_MEAN', '/I' + str(source),
               '/I' + str(root / '.workbench/windows-port/pivot-20261028/upstream/externals/json/single_include'),
               source / 'rollback_health_flag_audit_tests.cpp', '/Fe:' + str(exe),
               '/Fo:' + str(out / 'rollback_health_flag_audit.obj'), '/link', 'bcrypt.lib']
    built = subprocess.run(command, cwd=out, env=env, capture_output=True, text=True, timeout=120)
    (out / 'compile.log').write_text(built.stdout + built.stderr)
    built.check_returncode()
    tested = subprocess.run([exe, fixture], cwd=out, env=env, capture_output=True, text=True, timeout=60)
    (out / 'tests.log').write_text(tested.stdout + tested.stderr)
    tested.check_returncode()
    native = json.loads(tested.stdout)
    assert native['native_hp_gate_mask'] == HP_GATE
    result = dict(status='native_fighter_flag_operations_and_health_gate_verified',
                  game_sha256=HASH, captures=reports, projected=projected, static_writer_routes=sites,
                  native_validation=native, complete_writer_coverage=False, observed_boundary_ownership=False,
                  full_fighter_replay=False, live_restore_admitted=False)
    (out / 'results.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    print('Native fighter flag checks', native['checks'])
    for report in reports:
        print(report['rate'], 'FPS:', report['flag_gap_count'], 'flag gaps,',
              report['hp_gate_gap_count'], 'HP gate gaps')


if __name__ == '__main__':
    main()
