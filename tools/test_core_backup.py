"""Synthetic full flash and reference tests, no vendor bytes."""
import os
from pathlib import Path
import struct
import tempfile
import unittest

from check_core_backup import BASE, FLASH_SIZE, UPDATE_SIZE, check
from test_inspect_core_header import fixture


def synthetic_reference():
    data = fixture()
    data.extend(bytes(UPDATE_SIZE - len(data)))
    struct.pack_into("<2I", data, 0x2000, 0x20040000, BASE + 0x2021)
    data[0x2020:0x2022] = b"\x00\xbf"
    return bytes(data)


class TestBackup(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.a, self.b, self.ref = (Path(self.temp.name) / p for p in ("a", "b", "ref"))
        self.reference = synthetic_reference()
        self.full = self.reference + bytes([0xff]) * (FLASH_SIZE - UPDATE_SIZE - 1) + b"\x42"
        self.ref.write_bytes(self.reference)
        self.a.write_bytes(self.full)
        self.b.write_bytes(self.full)

    def verify(self):
        return check(self.a, self.b, self.ref)

    def test_consistent_not_authorized(self):
        result = self.verify()
        self.assertEqual(result["status"], "OFFLINE_CONSISTENT_ONLY")
        self.assertEqual(result["sha256_read_a"], result["sha256_read_b"])
        for field in ("flash_authorized", "physical_recovery_proven",
                      "independent_acquisition_verified", "physical_capacity_verified"):
            self.assertFalse(result[field])
        self.assertTrue(result["reference_boot_profile"]["header"]["boot_data_length_exceeds_flash_a1"])

    def test_tail_difference(self):
        self.b.write_bytes(self.full[:-1] + b"\x43")
        result = self.verify()
        self.assertEqual(result["status"], "BLOCKED")
        self.assertEqual(result["read_difference"]["first_offset"], hex(FLASH_SIZE - 1))
        self.assertIsNone(result["reference_difference_b"])

    def test_same_wrong_update_prefix(self):
        changed = bytearray(self.full)
        changed[0x3000] = 123
        self.a.write_bytes(changed)
        self.b.write_bytes(changed)
        result = self.verify()
        self.assertEqual(result["status"], "BLOCKED")
        self.assertIsNone(result["read_difference"])
        self.assertEqual(result["reference_difference_a"]["first_offset"], "0x3000")

    def test_padding(self):
        for byte in (0, 0xff, 0x42):
            with self.subTest(byte=byte):
                full = self.reference + bytes([byte]) * (FLASH_SIZE - UPDATE_SIZE)
                self.a.write_bytes(full)
                self.b.write_bytes(full)
                result = self.verify()
                self.assertEqual(result["status"], "BLOCKED")
                self.assertTrue(any("uniform tail" in msg for msg in result["issues"]))

    def test_wrong_sizes(self):
        for data in (self.reference, self.full[:-1], self.full + b"\x00"):
            with self.subTest(size=len(data)):
                self.a.write_bytes(data)
                with self.assertRaisesRegex(ValueError, "exactly"):
                    self.verify()

    def test_bad_reference_length(self):
        self.ref.write_bytes(self.reference[:-1])
        with self.assertRaisesRegex(ValueError, "exactly"):
            self.verify()

    def test_alias(self):
        with self.assertRaisesRegex(ValueError, "distinct"):
            check(self.a, self.a, self.ref)
        self.b.unlink()
        os.link(self.a, self.b)
        with self.assertRaisesRegex(ValueError, "distinct"):
            self.verify()

    def test_invalid_headers_and_vectors(self):
        mutations = [(0, b"BAD!"), (0x50, struct.pack("<I", 8 << 20)),
                     (0x2000, struct.pack("<I", 0x20200000)),
                     (0x2004, struct.pack("<I", BASE + 0x2020)),
                     (0x2004, struct.pack("<I", BASE + UPDATE_SIZE + 1)),
                     (0x2020, b"\xff\xff")]
        for offset, raw in mutations:
            with self.subTest(offset=offset, raw=raw):
                ref = bytearray(self.reference)
                ref[offset:offset + len(raw)] = raw
                self.ref.write_bytes(ref)
                with self.assertRaises(ValueError):
                    self.verify()

    def test_bad_raw_header(self):
        self.a.write_bytes(b"BAD!" + self.full[4:])
        result = self.verify()
        self.assertEqual(result["status"], "BLOCKED")
        self.assertTrue(any("read A:" in msg for msg in result["issues"]))

    def test_nonregular(self):
        if not hasattr(os, "mkfifo"):
            self.skipTest("FIFO unavailable")
        self.a.unlink()
        os.mkfifo(self.a)
        with self.assertRaisesRegex(ValueError, "regular file"):
            self.verify()


if __name__ == "__main__":
    unittest.main()
