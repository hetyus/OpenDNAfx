#!/usr/bin/env python3
"""Strict audit of isolated ARM ET_REL vector/hold prototype, not firmware."""
import argparse
import struct
from pathlib import Path

VECTOR_COUNT = 168
VECTOR_ALIGN = 1024
VECTOR_NAME = ".vectors.core_m1_hold"
CODE_NAME = ".text.core_m1_hold"
STACK_NAME = "__core_m1_unapproved_stack_top"
HOLD_NAMES = tuple("core_m1_hold_" + s for s in
                   ("reset", "fault", "default", "uart5", "sai1", "sai2"))
RESERVED_CORE = {7, 8, 9, 10, 13}
# Thumb CPSID i; B.n to the branch itself. Exact instruction allowlist.
HOLD_BYTES = b"\x72\xb6\xfe\xe7"


def vector_targets():
    names = [HOLD_NAMES[2]] * VECTOR_COUNT
    names[0] = STACK_NAME
    names[1] = HOLD_NAMES[0]
    for i in range(2, 7):
        names[i] = HOLD_NAMES[1]
    for i in RESERVED_CORE:
        names[i] = None
    for i, name in zip((40, 72, 73), HOLD_NAMES[3:]):
        names[i] = name
    return names


def audit(data):
    if data[:7] != b"\x7fELF\x01\x01\x01" or len(data) < 52:
        raise ValueError("expected little-endian ARM ELF32")
    typ, machine, version, entry, phoff, shoff, _, ehsize, _, phnum, shsize, shnum, shstr = struct.unpack_from(
        "<HHIIIIIHHHHHH", data, 16)
    if typ != 1 or machine != 40 or version != 1 or entry or phoff or phnum:
        raise ValueError("require ARM ET_REL without entry/program headers")
    if ehsize != 52 or shsize != 40 or not 0 < shstr < shnum or shoff + shnum * shsize > len(data):
        raise ValueError("invalid section table")
    sections = [struct.unpack_from("<10I", data, shoff+40*i) for i in range(shnum)]

    def contents(i):
        _, kind, _, _, off, size, *_ = sections[i]
        if kind == 8 or off + size > len(data):
            raise ValueError("section data missing/truncated")
        return data[off:off+size]

    def name_at(strings, offset):
        end = strings.find(b"\0", offset)
        if offset >= len(strings) or end < 0:
            raise ValueError("invalid string table reference")
        return strings[offset:end].decode("ascii")

    if sections[shstr][1] != 3:
        raise ValueError("invalid section names table")
    strings = contents(shstr)
    names = [name_at(strings, s[0]) for s in sections]
    allocated = [i for i, s in enumerate(sections) if s[2] & 2 and s[5]]
    if sorted(names[i] for i in allocated) != sorted((VECTOR_NAME, CODE_NAME)):
        raise ValueError("only isolated vector and hold code sections permitted")
    v = next(i for i in allocated if names[i] == VECTOR_NAME)
    c = next(i for i in allocated if names[i] == CODE_NAME)
    if sections[v][1:4] != (1, 2, 0) or sections[v][5] != 4*VECTOR_COUNT or sections[v][8] != VECTOR_ALIGN:
        raise ValueError("vector type/flags/address/size/alignment mismatch")
    if contents(v) != bytes(4*VECTOR_COUNT):
        raise ValueError("vector words must be unresolved with zero addends")
    if sections[c][1:4] != (1, 6, 0) or sections[c][8] != 2 or contents(c) != HOLD_BYTES * len(HOLD_NAMES):
        raise ValueError("hold code is not the exact stackless terminal sequence")
    symidx = [i for i, s in enumerate(sections) if s[1] == 2]
    if len(symidx) != 1:
        raise ValueError("require one symbol table")
    si = symidx[0]
    symsec = sections[si]
    symdata = contents(si)
    if symsec[9] != 16 or len(symdata) % 16 or not 0 < symsec[6] < shnum or sections[symsec[6]][1] != 3:
        raise ValueError("invalid symbol table")
    symstrings = contents(symsec[6])
    symbols = [struct.unpack_from("<IIIBBH", symdata, p) for p in range(0, len(symdata), 16)]
    symnames = [name_at(symstrings, s[0]) for s in symbols]

    def symbol(name):
        if symnames.count(name) != 1:
            raise ValueError("missing/duplicate symbol: " + name)
        return symbols[symnames.index(name)]

    _, val, size, info, other, ndx = symbol(STACK_NAME)
    if (val, size, info, other, ndx) != (0, 0, 0x10, 0, 0):
        raise ValueError("stack must remain an unresolved global symbol")
    _, val, size, info, other, ndx = symbol("core_m1_hold_vectors")
    if (val, size, info, other, ndx) != (0, 4*VECTOR_COUNT, 0x11, 0, v):
        raise ValueError("unexpected vector table symbol")
    for i, name in enumerate(HOLD_NAMES):
        _, val, size, info, other, ndx = symbol(name)
        if (val, size, info, other, ndx) != (4*i+1, 4, 0x12, 0, c):
            raise ValueError("invalid distinct Thumb hold symbol: " + name)

    # Debug-only relocations can exist; no other allocated section may relocate.
    rels = [i for i, s in enumerate(sections) if s[1] in (4, 9) and s[7] in allocated]
    if len(rels) != 1:
        raise ValueError("require only vector relocations")
    ri = rels[0]
    r = sections[ri]
    raw = contents(ri)
    if r[1] != 9 or r[6] != si or r[7] != v or r[9] != 8 or len(raw) % 8:
        raise ValueError("unexpected vector relocation format")
    got = {}
    for off, info in struct.iter_unpack("<II", raw):
        index, kind = info >> 8, info & 255
        if off % 4 or off >= 4*VECTOR_COUNT or off in got or kind != 2 or index >= len(symbols):
            raise ValueError("invalid/duplicate R_ARM_ABS32 vector relocation")
        got[off] = symnames[index]
    expected = {4*i: n for i, n in enumerate(vector_targets()) if n is not None}
    if got != expected:
        raise ValueError("incorrect vector slot targets")
    return {"vector_words": VECTOR_COUNT, "vector_bytes": 4*VECTOR_COUNT,
            "vector_alignment": VECTOR_ALIGN, "external_slots": VECTOR_COUNT-16,
            "hold_code_bytes": len(contents(c)), "stack_unresolved": True,
            "ready_to_execute": False, "flash_authorized": False}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("object", type=Path)
    args = parser.parse_args()
    try:
        print(audit(args.object.read_bytes()))
    except (OSError, ValueError, struct.error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
