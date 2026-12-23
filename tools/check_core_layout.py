#!/usr/bin/env python3
"""Reject all but explicit alloc sections of a nonbootable layout-audit object."""
import argparse
import struct
from pathlib import Path

XIP_START, XIP_END = 0x60002000, 0x600BEE00
ITCM_START, ITCM_END = 0, 0x20000
DTCM_START, DTCM_END = 0x20000000, 0x20050000
STACK_RESERVE = 0x4000
# .ramfunc and .data also consume future XIP load storage. There is no actual
# LMA arrangement in this relocatable audit. Alignment margin is provisional.
VECTOR_RESERVE = 1024
STARTUP_RESERVE = 64  # provisional hold-code/alignment, not final reset size
XIP_MARGIN = 256 + VECTOR_RESERVE + STARTUP_RESERVE
RANGES = {
    ".text": (XIP_START, XIP_END),
    ".ARM.exidx": (XIP_START, XIP_END),
    ".ramfunc": (ITCM_START, ITCM_END),
    ".data": (DTCM_START, DTCM_END - STACK_RESERVE),
    ".bss": (DTCM_START, DTCM_END - STACK_RESERVE),
}


def audit(data, *, require_arm=True):
    if data[:6] not in (b"\x7fELF\x01\x01", b"\x7fELF\x02\x01"):
        raise ValueError("expected little-endian ELF")
    is32 = data[4] == 1
    eh = struct.unpack_from("<HHIIIIIHHHHHH" if is32 else "<HHIQQQIHHHHHH",
                            data, 16)
    typ, machine, _, entry, phoff, shoff, _, _, _, phnum, shsize, shnum, names = eh
    if typ != 1 or entry or phoff or phnum:
        raise ValueError("must be ET_REL, without entry or program headers")
    if require_arm and (not is32 or machine != 40):
        raise ValueError("expected ARM ELF32")
    fmt = "<10I" if is32 else "<IIQQQQIIQQ"
    if shsize != struct.calcsize(fmt) or not 0 < names < shnum:
        raise ValueError("invalid or extended section table")
    if shoff + shsize * shnum > len(data):
        raise ValueError("truncated section table")
    sections = [struct.unpack_from(fmt, data, shoff + i*shsize)
                for i in range(shnum)]
    _, nt, _, _, noff, nsize, *_ = sections[names]
    if nt != 3 or noff + nsize > len(data):
        raise ValueError("invalid section names table")
    name_table = data[noff:noff+nsize]
    used = {}
    intervals = []
    for name_off, kind, flags, addr, off, size, _, _, align, _ in sections:
        if not (flags & 2) or not size:
            continue
        if name_off >= len(name_table) or b"\0" not in name_table[name_off:]:
            raise ValueError("invalid section name")
        name = name_table[name_off:].split(b"\0", 1)[0].decode("ascii")
        if name not in RANGES or name in used:
            raise ValueError("unexpected/duplicate allocated section: " + name)
        lo, hi = RANGES[name]
        if addr < lo or addr + size > hi or (align and addr % align):
            raise ValueError("section out of budget/alignment: " + name)
        if kind != 8 and off + size > len(data):
            raise ValueError("truncated allocated section: " + name)
        if (name == ".bss") != (kind == 8):
            raise ValueError("unexpected section type: " + name)
        used[name] = size
        intervals.append((addr, addr+size, name))
    intervals.sort()
    for a, b in zip(intervals, intervals[1:]):
        if a[1] > b[0]:
            raise ValueError("overlapping sections: " + a[2] + ", " + b[2])
    if not used.get(".text"):
        raise ValueError("missing code in audit")
    xip_end = max((end for start, end, name in intervals
                   if name in (".text", ".ARM.exidx")), default=XIP_START)
    total = xip_end - XIP_START + used.get(".ramfunc", 0) + used.get(".data", 0)
    if total + XIP_MARGIN > XIP_END - XIP_START:
        raise ValueError("future XIP load budget exceeded")
    return {"sections": used, "xip_estimated_bytes": total,
            "xip_provisional_budget_bytes": XIP_END-XIP_START,
            "xip_provisional_extra_reserve_bytes": XIP_MARGIN,
            "dtcm_stack_reserved_bytes": STACK_RESERVE}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("object", type=Path)
    p.add_argument("--host-fixture", action="store_true", help="permit host ELF in tests only")
    a = p.parse_args()
    try:
        result = audit(a.object.read_bytes(), require_arm=not a.host_fixture)
    except (OSError, ValueError, struct.error) as error:
        p.error(str(error))
    print(result)
    print("Nonbootable relocatable layout audit passed; not a runtime link.")


if __name__ == "__main__":
    main()
