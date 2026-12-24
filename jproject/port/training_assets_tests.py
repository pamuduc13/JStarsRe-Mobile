"""Malformed-input and boundary tests for the read-only Training asset reader."""
import struct
import unittest
from training_assets import FormatError, utf, decompress_chunk, decompress, pak_members, srd_blocks


def chunk(tag, size, body, extra=0):
    return tag + struct.pack('>III', size, len(body)+16, extra) + body


def table():
    strings=b'Test\0Number\0Name\0hello\0'
    columns=struct.pack('>BI',0x54,5)+struct.pack('>BI',0x5a,12)
    rows=struct.pack('>II',42,17)
    rows_at=32+len(columns);strings_at=rows_at+len(rows);end=strings_at+len(strings)
    return struct.pack('>4s5I2HI',b'@UTF',end-8,rows_at-8,strings_at-8,end-8,0,2,8,1)+columns+rows+strings


class Assets(unittest.TestCase):
    def test_utf_plain_and_xor(self):
        raw=table();encoded=bytearray(raw);key=0x5f
        for i in range(len(encoded)):
            encoded[i]^=key;key=key*0x15&255
        self.assertEqual(utf(raw),utf(encoded))
        self.assertEqual(utf(raw)['rows'],[{'Number':42,'Name':'hello'}])

    def test_utf_truncation(self):
        for n in (0,15,31,len(table())-1):
            with self.subTest(n=n),self.assertRaises(FormatError):utf(table()[:n])

    def test_utf_string_bounds(self):
        b=bytearray(table());struct.pack_into('>I',b,33,0xffffffff)
        with self.assertRaises(FormatError):utf(b)

    def test_utf_duplicate_columns(self):
        b=bytearray(table());struct.pack_into('>I',b,38,5)
        with self.assertRaises(FormatError):utf(b)

    def test_utf_bad_storage_and_rows(self):
        b=bytearray(table());b[32]=0x74
        with self.assertRaises(FormatError):utf(b)
        b=bytearray(table());struct.pack_into('>I',b,28,0xffffffff)
        with self.assertRaises(FormatError):utf(b)

    def test_cl0_overlap(self):
        # A literal AB followed by a 6-byte, distance-2 overlapping copy.
        b=chunk(b'$CL0',8,b'\x04AB\x0d\x02')
        self.assertEqual(decompress_chunk(b),b'ABABABAB')

    def test_cl0_invalid_references(self):
        for body in (b'\x03\x01',b'\x02A\x03\x00',b'\x02A\x03\x02',b'\x03'):
            with self.subTest(body=body),self.assertRaises(FormatError):decompress_chunk(chunk(b'$CL0',2,body))

    def test_cl0_bad_literals(self):
        for body in (b'\x00',b'\x06AB'):
            with self.subTest(body=body),self.assertRaises(FormatError):decompress_chunk(chunk(b'$CL0',2,body))

    def test_cl0_output_limit(self):
        with self.assertRaises(FormatError):decompress_chunk(chunk(b'$CL0',1,b'\x04AB'))
        with self.assertRaises(FormatError):decompress_chunk(chunk(b'$CL0',2,b'\x04AB'),1)

    def test_huffman(self):
        codes=struct.pack('<II',(65<<24)|(1<<19),(66<<24)|(1<<19)|1)
        self.assertEqual(decompress_chunk(chunk(b'$CH0',4,codes+b'\x60',2)),b'ABBA')

    def test_huffman_invalid_and_truncated(self):
        one=struct.pack('<I',(65<<24)|(1<<19))
        for body,n in [(one+one+b'\0',2),(one+b'\x80',1),(one,1)]:
            with self.subTest(n=n),self.assertRaises(FormatError):decompress_chunk(chunk(b'$CH0',2,body,n))

    def test_huffman_prefix(self):
        codes=struct.pack('<II',(65<<24)|(1<<19),(66<<24)|(2<<19))
        with self.assertRaises(FormatError):decompress_chunk(chunk(b'$CH0',1,codes+b'\0',2))

    def test_raw_and_unknown(self):
        self.assertEqual(decompress_chunk(chunk(b'$CR0',3,b'abc')),b'abc')
        with self.assertRaises(FormatError):decompress_chunk(chunk(b'$XX0',3,b'abc'))

    def test_compression_nesting(self):
        b=chunk(b'$CR0',0,b'')
        for _ in range(10):b=chunk(b'$CLH',0,b)
        with self.assertRaisesRegex(FormatError,'nesting'):decompress_chunk(b)

    def test_cmp_sizes(self):
        c=chunk(b'$CL0',2,b'\x04AB')
        header=b'$CMP'+bytes(12)+struct.pack('>I',2)+bytes(12)
        self.assertEqual(decompress(header+c),b'AB')
        with self.assertRaises(FormatError):decompress(header+c+b'x')
        with self.assertRaises(FormatError):decompress(header+c[:-1])

    def test_pak(self):
        b=b'KPTS'+struct.pack('<III',1,1,64)+struct.pack('<IIII',64,4,0,0)+b'test\0'+bytes(27)+b'data'
        self.assertEqual(pak_members(b),{'test':(64,4)})
        with self.assertRaises(FormatError):pak_members(b[:-1])
        bad=bytearray(b);struct.pack_into('<I',bad,16,16)
        with self.assertRaises(FormatError):pak_members(bad)

    def test_srd_children(self):
        c=b'$RSI'+struct.pack('>III',1,0,0)+b'x'+bytes(15)
        b=b'$TXR'+struct.pack('>III',0,len(c),0)+c
        self.assertEqual(srd_blocks(b)[0]['children'][0]['tag'],'$RSI')
        with self.assertRaises(FormatError):srd_blocks(b[:-1])
        with self.assertRaises(FormatError):srd_blocks(b'xxxx'+b[4:])


if __name__=='__main__':unittest.main()
