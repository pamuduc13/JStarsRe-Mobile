"""Extract the local, version-pinned action-23 timing fixture.

The model clips, graph and attack records come from the installed game. The
fixture retains their authored values and does not publish any game assets.
"""
import struct

from analyze_saiki_dash import ARCHIVE, action_routes, action_tables, indexed_members
from training_assets import Cpk, decompress, decompress_chunk, need


# The canonical strict decoder does not accept Gintoki's valid single-value
# Huffman packet, which uses one zero-bit code and no bitstream. Match the
# existing Animation Studio handling locally so every fighter can be audited.
def decode_character(data):
    def chunk(packet, limit, depth=0):
        tag, size, packed, count = struct.unpack_from(">4sIII", packet)
        need(depth <= 8 and size <= limit and 16 <= packed <= len(packet), "invalid character CMP chunk")
        if tag == b"$CH0" and count == 1 and packed == 20:
            code = struct.unpack_from("<I", packet, 16)[0]
            if code & 0xffffff == 0:
                return bytes([code >> 24]) * size
        if tag == b"$CLH":
            intermediate = chunk(packet[16:packed], limit, depth+1)
            decoded = chunk(intermediate, limit, depth+1)
            need(len(decoded) == size, "invalid nested character CMP size")
            return decoded
        return decompress_chunk(packet[:packed], limit, depth)

    if not data.startswith(b"$CMP"):
        return decompress(data)
    size = struct.unpack_from(">I", data, 16)[0]
    need(size <= 16 * 1024 * 1024, "character CMP exceeds read limit")
    position = 32
    result = bytearray()
    while len(result) < size:
        need(position+16 <= len(data), "truncated character CMP header")
        packed = struct.unpack_from(">I", data, position+8)[0]
        need(16 <= packed <= len(data)-position, "character CMP outside input")
        result.extend(chunk(data[position:position+packed], size-len(result)))
        position += packed
    need(len(result) == size and len(data)-position < 16 and not any(data[position:]), "character CMP size or tail mismatch")
    return bytes(result)


def extract():
    archive = Cpk(ARCHIVE)

    def banks(character):
        prefix = f"{character:03}"
        root = dict(indexed_members(decode_character(archive.read(
            f"character/battle_character/battle_character_{prefix}_m.pak"))))
        return root, indexed_members(root[f"{prefix}_aft_act_module_m.pak"]), indexed_members(
            root[f"{prefix}_character_animation_san_m.pa"])

    def pose(record, clips):
        clip = struct.unpack_from("<H", record)[0]
        assert clips[clip][1][16:20] == b"$ANM"
        duration = struct.unpack_from("<f", clips[clip][1], 0x24)[0]
        return {"clip": clip, "model_units": duration, "record": record.hex()}

    luck, actions, animations = banks(37)
    raw_action = actions[23][1]
    graph = action_routes(raw_action)
    tables = action_tables(raw_action)
    assert graph["action_rows"] == [(23, 2)]
    # Form 1 exits hit clip 83 via recovery 84. The final branch enters the
    # extra hit 342 when the animation ends and this prior branch is false.
    branches = graph["groups"][2]["edges"]
    assert branches[2]["group"] == 3 and branches[2]["conditions"] == [(1, 6, 0), (28, 6, 2)]
    assert struct.unpack_from("<2f", tables[3], 6 * 4) == (1., 4.)
    assert branches[3]["group"] == 6 and branches[3]["conditions"] == [(1, 8, 0)]
    first_pose = pose(tables[5][60:120], animations)
    second_pose = pose(tables[5][240:300], animations)
    assert (first_pose["clip"], second_pose["clip"]) == (83, 342)
    assert struct.unpack_from("<h", tables[6], 12)[0] == 0
    assert struct.unpack_from("<h", tables[6], 48)[0] == 33
    bank = next(data for name, data in indexed_members(luck["037_operate_chara_param_m.pak"])
                if "_mp_param_attack_" in name)
    rows = [bank[16+i*156:16+(i+1)*156] for i in (0, 1, 330, 331)]
    assert [struct.unpack_from("<Hhb", row) for row in rows] == [(1, 2, 3), (0, 15, 4), (0, 4, 3), (1, 13, 4)]
    assert rows[0][0x39] == 1
    receivers = []
    special_reactions = []
    fighters = [*range(19), *range(22, 42)]
    fingerprints = {47: (736, 0x86b83b68e310e32c), 48: (400, 0x70f6d71e88071c62)}
    for character in fighters:
        root, reactions, clips = banks(character)
        prefix = f"{character:03}"
        for action in (47, 48):
            raw = reactions[action][1]
            fingerprint = 0xcbf29ce484222325
            for byte in raw:
                fingerprint = ((fingerprint ^ byte) * 0x100000001b3) & 0xffffffffffffffff
            assert (len(raw), fingerprint) == fingerprints[action]
            for group in action_routes(raw)["groups"][1:]:
                assert group["kind"] == 2 and len(group["edges"]) == 1
                assert group["edges"][0]["conditions"] == [(1, 0, 0)]
            records = action_tables(raw)[5]
            for at in range(0, len(records), 60):
                reaction = pose(records[at:at+60], clips)
                assert reaction["model_units"] == 34.0 and struct.unpack_from("<f", bytes.fromhex(reaction["record"]), 20)[0] == 1.0
                reaction.update(character=character, action=action, form=0)
                receivers.append(reaction)
        # Form banks are sparse overrides of the base index. Inspect each
        # form's action and SAN rows before accepting common recovery timing.
        for form in (1, 2, 3):
            action_override = root.get(f"{prefix}_{form}_aft_act_module_m.pak")
            animation_override = root.get(f"{prefix}_{form}_character_animation_san_m.")
            alternate_actions = indexed_members(action_override) if action_override else []
            alternate_clips = indexed_members(animation_override) if animation_override else []
            for clip in range(174, 180):
                assert clip >= len(alternate_clips) or not alternate_clips[clip][1]
            for action in (47, 48):
                if action >= len(alternate_actions) or not alternate_actions[action][1]:
                    continue
                # Bobobo form 1 has a separate predicate-driven reaction.
                # Its end signal is measured separately from the common path.
                assert character == 35 and form == 1
                records = action_tables(alternate_actions[action][1])[5]
                reaction = pose(records, clips)
                assert reaction["clip"] == 304
                reaction.update(character=character, action=action, form=form)
                special_reactions.append(reaction)
    return {"first_pose": first_pose, "second_pose": second_pose,
            "first_record": rows[0].hex(), "second_record": rows[3].hex(),
            "receiver_poses": receivers, "receiver_characters": fighters, "special_receiver_poses": special_reactions}
