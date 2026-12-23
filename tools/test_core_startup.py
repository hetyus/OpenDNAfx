"""Small synthetic ARM ELF32 fixture. No factory firmware or ARM execution."""
import struct
import unittest

from check_core_startup import audit


def fixture():
    # Build an ET_REL structure from an independent slot policy.
    section_names = ["", ".vectors.core_m1_hold", ".text.core_m1_hold",
                     ".rel.vectors.core_m1_hold", ".symtab", ".strtab", ".shstrtab"]
    labels = ["__core_m1_unapproved_stack_top", "core_m1_hold_vectors",
              "core_m1_hold_reset", "core_m1_hold_fault", "core_m1_hold_default",
              "core_m1_hold_uart5", "core_m1_hold_sai1", "core_m1_hold_sai2"]
    shstr = b"\0"
    shnames = [0]
    for name in section_names[1:]:
        shnames.append(len(shstr))
        shstr += name.encode() + b"\0"
    strings = b"\0"
    symbols = bytes(16)
    for i, label in enumerate(labels):
        offset = len(strings)
        strings += label.encode() + b"\0"
        value, size, info, section = ((0, 0, 16, 0) if i == 0 else
                                     (0, 672, 17, 1) if i == 1 else
                                     ((i-2)*4+1, 4, 18, 2))
        symbols += struct.pack("<IIIBBH", offset, value, size, info, 0, section)
    slots = [5]*168  # default symbol index
    slots[:7] = [1, 3, 4, 4, 4, 4, 4]
    for i in (7, 8, 9, 10, 13):
        slots[i] = 0
    slots[40], slots[72], slots[73] = 6, 7, 8
    reloc = b"".join(struct.pack("<II", 4*i, idx*256+2)
                     for i, idx in enumerate(slots) if idx)
    data = bytearray(52)
    table = [bytes(40)]
    positions = {}
    payloads = [bytes(672), b"\x72\xb6\xfe\xe7"*6, reloc, symbols, strings, shstr]
    specs = [(1, 2, 0, 0, 1024, 0), (1, 6, 0, 0, 2, 0),
             (9, 0, 4, 1, 4, 8), (2, 0, 5, 1, 4, 16),
             (3, 0, 0, 0, 1, 0), (3, 0, 0, 0, 1, 0)]
    for i, (payload, spec) in enumerate(zip(payloads, specs), 1):
        kind, flags, link, info, align, entsize = spec
        data.extend(bytes((-len(data)) % align))
        pos = len(data)
        positions[section_names[i]] = pos
        data.extend(payload)
        table.append(struct.pack("<10I", shnames[i], kind, flags, 0, pos,
                                 len(payload), link, info, align, entsize))
    data.extend(bytes((-len(data)) % 4))
    shoff = len(data)
    data.extend(b"".join(table))
    data[:16] = b"\x7fELF\x01\x01\x01" + bytes(9)
    struct.pack_into("<HHIIIIIHHHHHH",data,16,1,40,1,0,0,shoff,0,52,0,0,40,7,6)
    return data, positions, shoff


class TestStartup(unittest.TestCase):
    def test_valid(self):
        d, _, _ = fixture()
        result = audit(d)
        self.assertEqual(result["vector_words"], 168)
        self.assertEqual(result["external_slots"], 152)
        self.assertEqual(result["vector_bytes"], 672)
        self.assertEqual(result["hold_code_bytes"], 24)
        self.assertTrue(result["stack_unresolved"])
        self.assertFalse(result["ready_to_execute"])
        self.assertFalse(result["flash_authorized"])

    def test_executable(self):
        d, _, _ = fixture()
        struct.pack_into("<H", d, 16, 2)
        with self.assertRaisesRegex(ValueError, "ET_REL"):
            audit(d)

    def test_bad_geometry(self):
        for field, raw in ((5, 704), (8, 512), (2, 3), (3, 0x60002000)):
            with self.subTest(field=field):
                d, _, sh = fixture()
                struct.pack_into("<I", d, sh+40+4*field, raw)
                with self.assertRaises(ValueError):
                    audit(d)

    def test_vector_addend(self):
        d, p, _ = fixture()
        struct.pack_into("<I", d, p[".vectors.core_m1_hold"], 0x20050000)
        with self.assertRaisesRegex(ValueError, "zero addends"):
            audit(d)

    def test_no_live_handler(self):
        d, p, _ = fixture()
        d[p[".text.core_m1_hold"]+2] = 0  # change self-branch
        with self.assertRaisesRegex(ValueError, "terminal sequence"):
            audit(d)

    def test_stack_symbol_unresolved(self):
        d, p, _ = fixture()
        struct.pack_into("<I", d, p[".symtab"]+16+4, 0x20050000)
        with self.assertRaisesRegex(ValueError, "stack must"):
            audit(d)

    def test_thumb_bit(self):
        d, p, _ = fixture()
        struct.pack_into("<I", d, p[".symtab"]+48+4, 0)
        with self.assertRaisesRegex(ValueError, "Thumb"):
            audit(d)

    def test_wrong_vector_target(self):
        d, p, sh = fixture()
        r = p[".rel.vectors.core_m1_hold"]
        length = struct.unpack_from("<I", d, sh+3*40+20)[0]
        for pos in range(r, r+length, 8):
            if struct.unpack_from("<I", d, pos)[0] == 72*4:
                struct.pack_into("<I", d, pos+4, 5*256+2)
                break
        else:
            self.fail("no SAI1 slot")
        with self.assertRaisesRegex(ValueError, "slot targets"):
            audit(d)

    def test_reserved_slot_relocation(self):
        d, p, _ = fixture()
        # Replace first vector relocation by one into the reserved slot.
        struct.pack_into("<I", d, p[".rel.vectors.core_m1_hold"], 7*4)
        with self.assertRaisesRegex(ValueError, "slot targets"):
            audit(d)

    def test_extra_allocated_section(self):
        d, _, sh = fixture()
        struct.pack_into("<I", d, sh+5*40+8, 2)
        with self.assertRaisesRegex(ValueError, "isolated vector"):
            audit(d)

    def test_truncation(self):
        d, _, _ = fixture()
        with self.assertRaises(ValueError):
            audit(d[:-1])


if __name__ == "__main__":
    unittest.main()
