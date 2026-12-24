"""Build the local HUD import from a CUSA01593 installation."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import tempfile

from training_assets import Cpk, FormatError, decompress, decompress_chunk, pak_members


STEMS = {
    "battle_guage", "battle_map", "battle_time", "battle_voltage",
    "battle_wingauge", "battle_win_fire", "battle_down_team",
    "battle_voltage_time", "burst_voltage_gauge",
}


def split_packets(data):
    output_size = struct.unpack_from(">I", data, 16)[0]
    pos = 32
    packets = []
    while pos + 16 <= len(data):
        count = struct.unpack_from(">I", data, pos + 8)[0]
        if not 16 <= count <= len(data) - pos:
            raise FormatError("invalid CMP packet size")
        packets.append(data[pos:pos + count])
        pos += count
    return output_size, packets


def decode_packs(packed, decoder, fixture_path, work):
    outputs = {}
    deferred = []
    pending = []
    for name, data in packed.items():
        try:
            outputs[name] = decompress(data, 32 << 20)
            continue
        except FormatError:
            pass
        size, packets = split_packets(data)
        blocks = []
        for packet in packets:
            try:
                blocks.append(decompress_chunk(packet))
            except FormatError:
                source = packet[16:] if packet[:4] == b"$CLH" else packet
                if source[:4] != b"$CH0":
                    raise
                path = work / f"huff-{len(deferred)}.bin"
                path.write_bytes(source)
                deferred.append(documented_huffman_input(path, source))
                blocks.append((path.name, packet[:4] == b"$CLH"))
        pending.append((name, size, blocks))
    if deferred:
        fixture = json.loads(fixture_path.read_text())
        fixture["decode"] = deferred
        request = work / "decode.json"
        request.write_text(json.dumps(fixture))
        result_dir = work / "decoded"
        subprocess.run([str(decoder), str(request), str(result_dir)], check=True,
                       stdout=subprocess.DEVNULL, timeout=90)
        for name, size, blocks in pending:
            decoded = bytearray()
            for block in blocks:
                if isinstance(block, bytes):
                    decoded.extend(block)
                else:
                    output, nested = block
                    plain = (result_dir / output).read_bytes()
                    decoded.extend(decompress_chunk(plain) if nested else plain)
            if len(decoded) != size:
                raise FormatError(f"decoded size mismatch for {name}")
            outputs[name] = bytes(decoded)
    return outputs


def documented_huffman_input(path, source):
    expected = struct.unpack_from(">I", source, 4)[0]
    if not 0 < expected <= 1 << 20:
        raise FormatError("unexpected Huffman output size")
    return {"input": str(path), "size": expected, "function": 0x3E7250}


# LLFS uses a flag byte and three MSB-first fixed-point field groups.
MATRIX_FIELDS = ((1, 16), (2, 8), (4, 32))


def read_matrix(data):
    flags = data[0]
    if flags & ~63:
        raise FormatError("unsupported LLFS matrix flag")
    bits = "".join(f"{byte:08b}" for byte in data[1:])
    cursor = 0
    values = [65536, 65536, 0, 0, 0, 0]
    for index, group in enumerate(MATRIX_FIELDS):
        if not flags & (group[0] | group[1]):
            continue
        width = int(bits[cursor:cursor + 5], 2)
        cursor += 5
        for offset, flag in enumerate(group):
            if flags & flag:
                field = bits[cursor:cursor + width]
                if len(field) != width:
                    raise FormatError("truncated LLFS matrix")
                values[2 * index + offset] = (
                    int(field, 2) - ((1 << width) if field.startswith("1") else 0)
                    if width else 0
                )
                cursor += width
    return values, 1 + (cursor + 7) // 8


def write_matrix(values):
    flags = 0
    bits = ""
    for i, group in enumerate(MATRIX_FIELDS):
        fields = values[2 * i:2 * i + 2]
        defaults = (65536, 65536) if i == 0 else (0, 0)
        changed = [j for j, (value, default) in enumerate(zip(fields, defaults)) if value != default]
        if not changed:
            continue
        width = max(fields[j].bit_length() + 1 for j in changed)
        bits += f"{width:05b}"
        for j in changed:
            flags |= group[j]
            bits += f"{fields[j] & ((1 << width) - 1):0{width}b}"
    return bytes([flags]) + bytes(int(bits[i:i + 8].ljust(8, "0"), 2)
                                  for i in range(0, len(bits), 8))


def root_timeline(data):
    if not data.startswith(b"LLFS"):
        raise FormatError("missing LLFS signature")
    start = 16
    while struct.unpack_from("<I", data, start)[0] != 5:
        start += 16 + struct.unpack_from("<I", data, start + 4)[0]
    section_size, sprite_count = struct.unpack_from("<II", data, start + 4)
    root = start + 16
    if sprite_count != 1 or root + section_size != len(data):
        raise FormatError("unexpected LLFS root section")
    frame_count = struct.unpack_from("<H", data, root + 10)[0]
    return start, root, frame_count


def map_camera_matrix(data):
    _, root, frames = root_timeline(data)
    cursor = root + 16
    for _ in range(frames):
        length, offset, count = struct.unpack_from("<IHH", data, cursor)
        tag_start = cursor + offset
        cursor = tag_start + length
        for _ in range(count):
            kind, size = struct.unpack_from("<HH", data, tag_start)
            tag = data[tag_start + 4:tag_start + 4 + size]
            tag_start += 4 + size
            if kind == 26 and tag[0] & 6 == 6 and b"_ca_000\0" in tag:
                return read_matrix(tag[6:])[0]
    raise FormatError("missing radar camera track")


def place_in_camera(data, map_camera=None):
    # Only the root timeline is projected into the camera. Nested transforms,
    # resource IDs, frame labels and animation data come directly from 1P.
    start, root, frame_count = root_timeline(data)
    cursor = root + 16
    output = bytearray(data[:cursor])
    for _ in range(frame_count):
        length, offset, count = struct.unpack_from("<IHH", data, cursor)
        tag_start = cursor + offset
        next_frame = tag_start + length
        frame = bytearray(data[cursor:tag_start])
        tags = bytearray()
        for _ in range(count):
            kind, size = struct.unpack_from("<HH", data, tag_start)
            start_data = tag_start + 4
            tag_start = start_data + size
            tag = data[start_data:tag_start]
            if kind == 26 and tag[0] & 6:
                matrix_start = 6 if tag[0] & 2 else 3
                old, used = read_matrix(tag[matrix_start:]) if tag[0] & 4 else (
                    [65536, 65536, 0, 0, 0, 0], 0)
                # Native 1280×720 UI canvas, with a 640×360 view starting at y=135.
                moved = [round(value * .5) for value in old]
                moved[5] += 135 * 20
                if map_camera is not None and b"_ca_000\0" in tag:
                    # This layer defines the map texture's camera. The
                    # decorative layers project into the player's viewport.
                    moved = map_camera
                matrix = write_matrix(moved)
                if read_matrix(matrix) != (moved, len(matrix)):
                    raise FormatError("LLFS matrix failed round trip")
                tag = bytes([tag[0] | 4]) + tag[1:matrix_start] + matrix + tag[matrix_start + used:]
                tag += bytes((-len(tag)) % 4)
            tags.extend(struct.pack("<HH", kind, len(tag)) + tag)
        if tag_start != next_frame:
            raise FormatError("LLFS frame tags span mismatch")
        struct.pack_into("<I", frame, 0, len(tags))
        output.extend(frame + tags)
        cursor = next_frame
    if cursor != len(data):
        raise FormatError("unexpected data after LLFS root timeline")
    struct.pack_into("<I", output, start + 4, len(output) - root)
    struct.pack_into("<I", output, root + 4, len(output) - root - 16)
    return bytes(output)



def clear_voltage_transitions(data, finish=False):
    start, root, count = root_timeline(data)
    frames = []
    depths = set()
    cursor = root + 16
    for _ in range(count):
        length, offset, tags = struct.unpack_from("<IHH", data, cursor)
        end = cursor + offset + length
        head = bytearray(data[cursor:cursor + offset])
        body = data[cursor + offset:end]
        at = 0
        for _ in range(tags):
            kind, size = struct.unpack_from("<HH", body, at)
            if kind == 26:
                depths.add(struct.unpack_from("<H", body, at + 5)[0])
            at += 4 + size
        if at != len(body):
            raise FormatError("invalid voltage frame")
        frames.append((head, body, tags))
        cursor = end
    output = bytearray(data[:root + 16])
    cleanup = b"".join(struct.pack("<HHHH", 28, 4, depth, 0) for depth in sorted(depths))
    last_content = max(index for index, (_, _, tags) in enumerate(frames) if tags)
    for index, (head, body, tags) in enumerate(frames):
        # Native label jumps can bypass the outgoing timeline's removals.
        # Clear retained children before a new entry, stop, or normal-meter return.
        if any(label + bytes([0]) in head for label in (b"fl_in", b"fl_stop", b"fl_back")):
            body = cleanup + body
            tags += len(depths)
        if finish and index == last_content:
            # Down's terminal frame stops playback with the text still placed.
            # Remove it after that frame's original tags, retaining the authored
            # entrance/fade timing and allowing the next KO to replay normally.
            body += cleanup
            tags += len(depths)
        struct.pack_into("<I", head, 0, len(body))
        struct.pack_into("<H", head, 6, tags)
        output.extend(head + body)
    struct.pack_into("<I", output, start + 4, len(output) - root)
    struct.pack_into("<I", output, root + 4, len(output) - root - 16)
    return bytes(output)


def graft_pack(original, split):
    original_members = pak_members(original)
    split_members = pak_members(split)
    alignment = struct.unpack_from("<I", split, 12)[0]
    header_size = 16 + len(split_members) * 48
    output = bytearray(split[:header_size])
    imported = []
    for index, (name, (pos, size)) in enumerate(split_members.items()):
        content = split[pos:pos + size]
        stem, sep, suffix = name.partition("_2p")
        if sep and stem in STEMS and (counterpart := stem + suffix) in original_members:
            at, count = original_members[counterpart]
            content = original[at:at + count]
            if suffix == ".sfl":
                if stem in {"battle_voltage", "battle_voltage_time", "burst_voltage_gauge"}:
                    content = clear_voltage_transitions(content)
                elif stem == "battle_down_team":
                    content = clear_voltage_transitions(content, finish=True)
                camera = map_camera_matrix(split[pos:pos + size]) if stem == "battle_map" else None
                content = place_in_camera(content, camera)
            imported.append(name)
        output.extend(bytes((-len(output)) % alignment))
        struct.pack_into("<II", output, 16 + index * 48, len(output), len(content))
        output.extend(content)
    if list(pak_members(output)) != list(split_members):
        raise FormatError("grafted pack changed native member order")
    return output, split[:header_size], imported


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--decoder", required=True, type=Path)
    parser.add_argument("--fixture", required=True, type=Path)
    args = parser.parse_args()
    cpk = Cpk(args.game / "data/PS4/partition_op_battle_ps4.cpk")
    suffixes = ("_m", "_v", "_US_m", "_US_v")
    names = [mode + suffix for suffix in suffixes for mode in ("", "_2p")]
    with tempfile.TemporaryDirectory(prefix="jstars-hud-") as temp:
        contents = decode_packs(
            {key: cpk.read("battle/battle_ui/battle_ui" + key + ".pak", 32 << 20) for key in names},
            args.decoder, args.fixture, Path(temp))
    bundle = bytearray(b"JSHUD01\0")
    imports = []
    for suffix in suffixes:
        output, old_table, members = graft_pack(contents[suffix], contents["_2p" + suffix])
        imports.extend(members)
        bundle.extend(struct.pack("<II", len(output), len(old_table)))
        bundle.extend(hashlib.sha256(old_table).digest())
        bundle.extend(output)
    if not {stem + "_2p.sfl" for stem in STEMS}.issubset(imports):
        raise FormatError("missing required native HUD layouts")
    args.out.write_bytes(bundle)
    print(json.dumps({"sha256": hashlib.sha256(bundle).hexdigest(), "bytes": len(bundle),
                      "members": imports}, indent=2))


if __name__ == "__main__":
    main()
