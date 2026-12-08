#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests for the NS2-era archive records (xbc1 version 3 = zstd) and the index ver column.

The XC2 archive only ever used xbc1 version 1 (zlib). A newer archive generation keeps the same header and
name layout but compresses the payload with zstd, so the index has to carry the version or every later reader
would try to inflate a zstd frame as zlib.
"""
import importlib.util
import pathlib
import struct
import tempfile
import unittest
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
HEADER = 0x30

try:
    import zstandard
except ImportError:          # the unit-test interpreter may be a bare Python without the dependency
    zstandard = None


def load_module(name, relpath):
    spec = importlib.util.spec_from_file_location(name, ROOT / relpath)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def record(ver, name, payload, unc):
    """One xbc1 record: header (0x30) + payload, padded to 0x10 so the next magic is not adjacent."""
    nb = name.encode()
    assert len(nb) < 0x1c
    head = bytearray(HEADER)
    head[0:4] = b"xbc1"
    struct.pack_into("<IIII", head, 4, ver, unc, len(payload), 0)
    head[0x14:0x14 + len(nb)] = nb
    body = bytes(head) + payload
    return body + b"\x00" * ((-len(body)) % 0x10)


def v1_record(name, data):
    return record(1, name, zlib.compress(data), len(data))


def v3_record(name, data):
    if zstandard is None:
        return None
    return record(3, name, zstandard.ZstdCompressor().compress(data), len(data))


class HeaderValidationTest(unittest.TestCase):
    """The zstd frame header check has to accept real frames and reject coincidences."""

    def setUp(self):
        self.ard_index = load_module("ard_index_v3_test", "tools/shader/cache/ard_index.py")

    def test_a_minimal_single_segment_frame_with_a_content_size_is_accepted(self):
        # descriptor 0xE0: fcs_flag 3 -> eight content-size bytes, single segment, no dictionary id
        head = b"\x28\xb5\x2f\xfd" + bytes([0xE0]) + (1234).to_bytes(8, "little")
        self.assertTrue(self.ard_index._zstd_header_ok(head, 1234))

    def test_a_content_size_that_does_not_match_the_header_is_rejected(self):
        head = b"\x28\xb5\x2f\xfd" + bytes([0xE0]) + (1234).to_bytes(8, "little")
        self.assertFalse(self.ard_index._zstd_header_ok(head, 4321))

    def test_a_frame_without_a_content_size_is_accepted_on_its_magic(self):
        # descriptor 0x00: fcs_flag 0 and no single segment -> no content size, one window-descriptor byte
        head = b"\x28\xb5\x2f\xfd" + bytes([0x00, 0x00])
        self.assertTrue(self.ard_index._zstd_header_ok(head, 0))

    def test_a_wrong_magic_is_rejected(self):
        self.assertFalse(self.ard_index._zstd_header_ok(b"xbc1" + bytes([0xE0]) + (1).to_bytes(4, "little"), 1))

    def test_a_two_byte_content_size_carries_plus_256(self):
        head = b"\x28\xb5\x2f\xfd" + bytes([0x60]) + (312).to_bytes(2, "little")   # 0x60 -> fcs_flag 1
        self.assertTrue(self.ard_index._zstd_header_ok(head, 312 + 256))
        self.assertFalse(self.ard_index._zstd_header_ok(head, 312))


class ScanTest(unittest.TestCase):
    def setUp(self):
        self.ard_index = load_module("ard_index_scan_test", "tools/shader/cache/ard_index.py")
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)

    def test_v1_records_are_indexed_with_version_one(self):
        path = pathlib.Path(self.tmp.name) / "a.ard"
        blob = v1_record("alpha.zlib", b"hello" * 100) + v1_record("beta.zlib", b"world")
        path.write_bytes(blob)
        records, rejected, size = self.ard_index.scan(str(path))
        self.assertEqual([r[1] for r in records], ["alpha.zlib", "beta.zlib"])
        self.assertEqual([r[5] for r in records], [1, 1])
        self.assertEqual(rejected, 0)
        self.assertEqual(size, len(blob))

    @unittest.skipUnless(zstandard is not None, "zstandard is not installed")
    def test_v3_records_are_indexed_with_version_three(self):
        path = pathlib.Path(self.tmp.name) / "b.ard"
        path.write_bytes(v1_record("keep.zlib", b"abc") + v3_record("zstd.bin", b"xyz" * 64))
        records, _rejected, _size = self.ard_index.scan(str(path))
        self.assertEqual([(r[1], r[5]) for r in records], [("keep.zlib", 1), ("zstd.bin", 3)])

    def test_a_magic_inside_garbage_is_dropped(self):
        path = pathlib.Path(self.tmp.name) / "c.ard"
        junk = b"\x00" * 16 + b"xbc1" + b"\x00" * 40 + b"garbage-not-a-frame" + b"\x00" * 16
        path.write_bytes(junk)
        records, rejected, _size = self.ard_index.scan(str(path))
        self.assertEqual(records, [])
        self.assertGreaterEqual(rejected, 1)

    @unittest.skipUnless(zstandard is not None, "zstandard is not installed")
    def test_inflate_record_handles_both_versions(self):
        path = pathlib.Path(self.tmp.name) / "d.ard"
        blob = v1_record("one", b"x" * 40) + v3_record("two", b"y" * 40)
        path.write_bytes(blob)
        records, _rejected, _size = self.ard_index.scan(str(path))
        with open(path, "rb") as f:
            got = [self.ard_index.inflate_record(f, r[0], r[5], r[2], r[3]) for r in records]
        self.assertEqual(got, [b"x" * 40, b"y" * 40])


class LoadIndexTest(unittest.TestCase):
    def setUp(self):
        self.extract = load_module("extract_embedded_v3_test", "tools/shader/cache/extract_embedded.py")
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)

    def test_a_five_column_index_is_read_as_version_one(self):
        path = pathlib.Path(self.tmp.name) / "old.tsv"
        path.write_text("offset\tname\tunc\tcomp\tchecksum\n"
                        "4096\tmain.bin\t100\t80\t0badc0de\n", encoding="utf-8")
        self.assertEqual(self.extract.load_index(str(path)), [(4096, "main.bin", 100, 80, 1)])

    def test_a_six_column_index_keeps_its_versions(self):
        path = pathlib.Path(self.tmp.name) / "new.tsv"
        path.write_text("offset\tname\tunc\tcomp\tchecksum\tver\n"
                        "4096\ta.bin\t100\t80\t00000000\t1\n"
                        "8192\tb.bin\t200\t90\t00000000\t3\n", encoding="utf-8")
        self.assertEqual(self.extract.load_index(str(path)),
                         [(4096, "a.bin", 100, 80, 1), (8192, "b.bin", 200, 90, 3)])

    def test_an_empty_version_field_defaults_to_one(self):
        path = pathlib.Path(self.tmp.name) / "blank.tsv"
        path.write_text("offset\tname\tunc\tcomp\tchecksum\tver\n"
                        "4096\ta.bin\t100\t80\t00000000\t\n", encoding="utf-8")
        self.assertEqual(self.extract.load_index(str(path)), [(4096, "a.bin", 100, 80, 1)])


if __name__ == "__main__":
    unittest.main()
