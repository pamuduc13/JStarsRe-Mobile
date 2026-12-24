"""Bounded, read-only CPK metadata access for the native Training UI investigation.

Format reference (not vendored code):
https://github.com/hcs64/vgm_ripping/tree/master/multi/utf_tab
Only explicitly selected, uncompressed members can be read. No archive writer,
bulk extraction, or modification of the installed game is provided.
"""
from pathlib import Path, PurePosixPath
import argparse
import json
import struct


class FormatError(ValueError):
    pass


def need(ok, message):
    if not ok:
        raise FormatError(message)


def utf(data):
    data = bytes(data)
    if not data.startswith(b'@UTF'):
        out = bytearray(data)
        key = 0x5f
        for i in range(len(out)):
            out[i] ^= key
            key = key * 0x15 & 255
        data = bytes(out)
    need(len(data) >= 32 and data[:4] == b'@UTF', 'invalid UTF signature')
    size, rows_at, strings_at, bytes_at, name, columns, row_size, count = struct.unpack_from('>5I2HI', data, 4)
    size += 8
    rows_at += 8
    strings_at += 8
    bytes_at += 8
    need(32 <= rows_at <= strings_at <= bytes_at <= size <= len(data), 'invalid UTF section bounds')
    need(columns <= 4096 and count <= 1000000, 'UTF table too large')
    need(row_size * count <= strings_at - rows_at, 'truncated UTF rows')

    def string(offset):
        at = strings_at + offset
        need(strings_at <= at < bytes_at, 'UTF string outside string table')
        end = data.find(b'\0', at, bytes_at)
        need(end >= at, 'unterminated UTF string')
        return data[at:end].decode('utf-8', errors='strict')

    formats = {0:'B', 1:'b', 2:'H', 3:'h', 4:'I', 5:'i', 6:'Q', 7:'q', 8:'f', 9:'d', 10:'I', 11:'II'}

    def value(at, kind, limit):
        need(kind in formats, 'unsupported UTF value type')
        fmt = '>' + formats[kind]
        n = struct.calcsize(fmt)
        need(at + n <= limit, 'truncated UTF value')
        vals = struct.unpack_from(fmt, data, at)
        result = vals[0]
        if kind == 10:
            result = string(result)
        elif kind == 11:
            offset, length = vals
            need(offset <= size - bytes_at and length <= size - bytes_at - offset, 'UTF binary value outside data')
            result = {'data_offset': bytes_at + offset, 'data_size': length}
        return result, at + n

    schema = []
    names = set()
    pos = 32
    for _ in range(columns):
        need(pos + 5 <= rows_at, 'truncated UTF column')
        flags, offset = struct.unpack_from('>BI', data, pos)
        pos += 5
        kind, storage = flags & 15, flags >> 4
        need(storage in (1, 3, 5) and kind in formats, 'unsupported UTF column')
        key = string(offset)
        need(key not in names, 'duplicate UTF column')
        names.add(key)
        constant = None
        if storage == 3:
            constant, pos = value(pos, kind, rows_at)
        schema.append((key, kind, storage, constant))
    rows = []
    for i in range(count):
        pos = rows_at + i * row_size
        end = pos + row_size
        row = {}
        for key, kind, storage, constant in schema:
            result = constant
            if storage == 5:
                result, pos = value(pos, kind, end)
            row[key] = result
        need(pos == end, 'UTF row size mismatch')
        rows.append(row)
    return {'name': string(name), 'rows': rows}


def decompress_chunk(data, limit=16 * 1024 * 1024, _depth=0):
    """J-Stars CL0/CH0/CLH: verified against eboot 3e7fe0/3e7250/3e6430.

    Unlike the original routines this rejects malformed sizes, invalid backward
    references, ambiguous Huffman codes, and reads beyond the packet boundary.
    """
    need(_depth <= 8, 'compression nesting limit')
    need(len(data) >= 16, 'truncated compression chunk')
    tag = data[:4]
    size, packed, symbols = struct.unpack_from('>III', data, 4)
    need(size <= limit and 16 <= packed <= len(data), 'compression chunk bounds')
    data = data[:packed]
    if tag == b'$CLH':
        intermediate = decompress_chunk(data[16:], limit, _depth+1)
        result = decompress_chunk(intermediate, limit, _depth+1)
        need(len(result) == size, 'CLH output size mismatch')
        return result
    if tag == b'$CR0':
        need(packed - 16 == size, 'raw chunk size mismatch')
        return data[16:]
    out = bytearray()
    if tag == b'$CL0':
        pos = 16
        while pos < packed:
            flag = data[pos]
            pos += 1
            if flag & 1:
                length = (flag >> 1) & 31
                need(pos < packed, 'truncated CL0 reference')
                distance = ((flag >> 6) << 8) | data[pos]
                pos += 1
                need(length > 0 and 0 < distance <= len(out), 'invalid CL0 backward reference')
                need(length <= size - len(out), 'CL0 output overflow')
                for _ in range(length):
                    out.append(out[-distance])
            else:
                length = flag >> 1
                need(length > 0 and length <= packed - pos, 'invalid CL0 literal')
                need(length <= size - len(out), 'CL0 output overflow')
                out.extend(data[pos:pos + length])
                pos += length
    elif tag == b'$CH0':
        need(0 < symbols <= 256 and 16 + 4 * symbols <= packed, 'invalid Huffman table size')
        tree = {}
        for i in range(symbols):
            code = struct.unpack_from('<I', data, 16 + i * 4)[0]
            bits, length, value = code & 0x7ffff, (code >> 19) & 31, code >> 24
            need(0 < length <= 19 and bits < (1 << length), 'invalid Huffman code')
            node = tree
            for shift in range(length - 1, -1, -1):
                need('value' not in node, 'overlapping Huffman prefix')
                node = node.setdefault((bits >> shift) & 1, {})
            need(not node, 'duplicate or overlapping Huffman code')
            node['value'] = value
        pos = (16 + 4 * symbols) * 8
        while len(out) < size:
            node = tree
            while 'value' not in node:
                need(pos < packed * 8, 'truncated Huffman bitstream')
                bit = (data[pos // 8] >> (7 - pos % 8)) & 1
                pos += 1
                need(bit in node, 'invalid Huffman bit path')
                node = node[bit]
            out.append(node['value'])
    else:
        raise FormatError('unsupported compression chunk: ' + repr(tag))
    need(len(out) == size, 'decompression size mismatch')
    return bytes(out)


def decompress(data, limit=16 * 1024 * 1024):
    if data[:4] != b'$CMP':
        need(len(data) <= limit, 'asset exceeds read limit')
        return data
    need(len(data) >= 32, 'truncated CMP header')
    size = struct.unpack_from('>I', data, 16)[0]
    need(size <= limit, 'CMP output exceeds limit')
    out = bytearray()
    pos = 32
    while len(out) < size:
        need(pos + 16 <= len(data), 'truncated CMP chunk header')
        packed = struct.unpack_from('>I', data, pos + 8)[0]
        need(16 <= packed <= len(data) - pos, 'CMP chunk outside input')
        out.extend(decompress_chunk(data[pos:pos + packed], size - len(out)))
        pos += packed
    need(len(out) == size, 'CMP output size mismatch')
    need(len(data) - pos < 16 and not any(data[pos:]), 'unexpected CMP trailing data')
    return bytes(out)


def pak_members(data):
    """Return validated KPTS member spans without following arbitrary offsets."""
    need(len(data) >= 16 and data[:4] == b'KPTS', 'invalid KPTS header')
    version, count, alignment = struct.unpack_from('<III', data, 4)
    need(version == 1 and 0 < count <= 4096, 'unsupported KPTS version/count')
    need(alignment in (16, 32, 64, 128, 256, 2048, 4096), 'unsupported KPTS alignment')
    end = 16 + count * 48
    need(end <= len(data), 'truncated KPTS directory')
    result = {}
    spans = []
    for i in range(count):
        at = 16 + i * 48
        offset, size = struct.unpack_from('<II', data, at)
        raw = data[at + 16:at + 48]
        need(b'\0' in raw, 'unterminated KPTS name')
        name = raw.split(b'\0')[0].decode('utf-8', errors='strict')
        need(name and '/' not in name and '\\' not in name and ':' not in name and name not in ('.','..'), 'invalid KPTS name')
        need(offset >= end and offset % alignment == 0 and offset <= len(data) and size <= len(data) - offset, 'invalid KPTS member span')
        need(name not in result, 'duplicate KPTS member')
        result[name] = (offset, size)
        spans.append((offset, offset + size))
    spans.sort()
    need(all(a[1] <= b[0] for a,b in zip(spans, spans[1:])), 'overlapping KPTS members')
    return result


def srd_blocks(data, depth=0):
    """Walk the bounded SRD chunk hierarchy; do not interpret unknown payloads."""
    need(depth <= 16, 'SRD nesting limit')
    pos = 0
    blocks = []
    while pos < len(data):
        need(pos + 16 <= len(data), 'truncated SRD chunk header')
        tag, body, children, flags = struct.unpack_from('>4sIII', data, pos)
        need(tag[:1] == b'$' and all(32 <= c < 127 for c in tag), 'invalid SRD tag')
        padded = (body + 15) & ~15
        end = pos + 16 + padded + children
        need(end <= len(data), 'SRD chunk outside container')
        child_at = pos + 16 + padded
        nested = srd_blocks(data[child_at:end], depth + 1) if children else []
        blocks.append({'tag':tag.decode(), 'offset':pos, 'body_size':body,
                       'children_size':children, 'flags':flags, 'children':nested})
        pos = end
    return blocks


class Cpk:
    def __init__(self, path):
        self.path = Path(path)
        self.size = self.path.stat().st_size
        self.header = self.table(0, b'CPK ')['rows']
        need(len(self.header) == 1, 'invalid CPK header row count')
        self.header = self.header[0]
        toc = self.header.get('TocOffset')
        content = self.header.get('ContentOffset')
        need(isinstance(toc, int) and isinstance(content, int), 'CPK has no named TOC')
        need(0 <= toc < self.size and 0 <= content < self.size, 'CPK content outside archive')
        base = min(toc, content)
        self.files = {}
        for row in self.table(toc, b'TOC ')['rows']:
            name = '/'.join(x for x in [row.get('DirName'), row.get('FileName')] if x)
            p = PurePosixPath(name)
            need(name and not p.is_absolute() and '..' not in p.parts and '\\' not in name and ':' not in name, 'unsafe CPK member name')
            offset, packed, unpacked = (row.get(k) for k in ('FileOffset','FileSize','ExtractSize'))
            need(all(isinstance(x, int) and x >= 0 for x in (offset, packed, unpacked)), 'invalid CPK member bounds')
            offset += base
            need(offset <= self.size and packed <= self.size - offset, 'CPK member outside archive')
            need(name not in self.files, 'duplicate CPK member')
            self.files[name] = {'offset': offset, 'size': packed, 'extract_size': unpacked}

    def table(self, offset, magic):
        need(0 <= offset <= self.size - 16, 'CPK packet outside file')
        with self.path.open('rb') as f:
            f.seek(offset)
            header = f.read(16)
            need(header[:4] == magic, 'CPK packet signature mismatch')
            size = struct.unpack_from('<Q', header, 8)[0]
            need(32 <= size <= 32 * 1024 * 1024 and size <= self.size - offset - 16, 'invalid CPK metadata size')
            return utf(f.read(size))

    def read(self, name, limit=16 * 1024 * 1024):
        member = self.files[name]
        need(member['size'] == member['extract_size'], 'compressed CPK members unsupported')
        need(member['size'] <= limit, 'CPK member exceeds read limit')
        with self.path.open('rb') as f:
            f.seek(member['offset'])
            result = f.read(member['size'])
        need(len(result) == member['size'], 'truncated CPK member read')
        need(not result.startswith(b'CRILAYLA'), 'compressed CPK payload unsupported')
        return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('archive', type=Path)
    p.add_argument('--contains', default='mainmenu')
    a = p.parse_args()
    archive = Cpk(a.archive)
    print(json.dumps({k:v for k,v in archive.files.items() if a.contains.lower() in k.lower()}, indent=2))


if __name__ == '__main__':
    main()
