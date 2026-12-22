"""Synthetic fixture only; no factory bytes are required or stored."""
import struct
import unittest
from inspect_core_header import inspect, BASE, HEADER_SIZE


def fixture():
    d = bytearray(HEADER_SIZE)
    d[:4] = b"FCFB"
    struct.pack_into("<I", d, 0x50, 4 * 1024 * 1024)
    d[0x1000:0x1004] = b"\xd1\x00\x20\x41"
    struct.pack_into("<7I", d, 0x1004, BASE + 0x2000, 0,
                     BASE + 0x1030, BASE + 0x1020, BASE + 0x1000, 0, 0)
    struct.pack_into("<3I", d, 0x1020, BASE, 5 * 1024 * 1024, 0)
    d[0x1030:0x1034] = b"\xd2\x00\x10\x41"
    d[0x1034:0x1038] = b"\xcc\x00\x0c\x04"
    struct.pack_into(">II", d, 0x1038, 0x402f0010, 0x8000001b)
    return d


class TestHeader(unittest.TestCase):
    def test_metadata(self):
        r = inspect(fixture())
        self.assertEqual(r["flash_a1_bytes"], 4 << 20)
        self.assertEqual(r["semc_br0_window"]["bytes"], 32 << 20)
        self.assertTrue(r["boot_data_length_exceeds_flash_a1"])
        self.assertEqual(r["dcd_commands"]["write"], 1)

    def test_reject_truncated(self):
        with self.assertRaises(ValueError):
            inspect(fixture()[:-1])

    def test_reject_invalid_dcd(self):
        d = fixture()
        d[0x1036] = 0xff
        with self.assertRaises(ValueError):
            inspect(d)

    def test_reject_invalid_pointer(self):
        d = fixture()
        struct.pack_into("<I", d, 0x100c, BASE + 0x9000)
        with self.assertRaises(ValueError):
            inspect(d)


if __name__ == "__main__":
    unittest.main()
