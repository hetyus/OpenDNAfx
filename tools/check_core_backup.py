#!/usr/bin/env python3
"""Offline consistency check of two private raw Core DSP flash reads.

Only reads local regular files. Never controls a device or authorizes flashing.
"""
import argparse
import hashlib
import json
import os
import stat
import struct
from contextlib import ExitStack

from inspect_core_header import BASE, HEADER_SIZE, inspect

FLASH_SIZE = 4 << 20
UPDATE_SIZE = 0xBEE00
DTCM_END = 0x20050000


def _read(file, expected):
    info = os.fstat(file.fileno())
    if not stat.S_ISREG(info.st_mode) or info.st_size != expected:
        raise ValueError(f"expected regular file of exactly {expected} bytes")
    data = file.read(expected + 1)
    after = os.fstat(file.fileno())
    if (len(data) != expected or info.st_size != after.st_size
            or info.st_mtime_ns != after.st_mtime_ns
            or info.st_ctime_ns != after.st_ctime_ns):
        raise ValueError("file changed while reading")
    return data


def _profile(data):
    header = inspect(data[:HEADER_SIZE])
    if (header["flash_a1_bytes"] != FLASH_SIZE
            or header["ivt_entry"] != hex(BASE + HEADER_SIZE)
            or header["boot_data_plugin"] != 0
            or header["ivt_csf_pointer_present"]
            or header["semc_br0_window"] != {"base": "0x80000000", "bytes": 32 << 20}):
        raise ValueError("not the examined Core v1.0.0 boot profile")
    msp, reset = struct.unpack_from("<2I", data, HEADER_SIZE)
    if not (0x20000000 < msp <= DTCM_END and msp % 8 == 0):
        raise ValueError("initial stack outside the examined DTCM profile")
    pos = (reset & ~1) - BASE
    if not (reset & 1 and HEADER_SIZE + 8 <= pos <= UPDATE_SIZE - 2):
        raise ValueError("invalid reset vector for examined XIP envelope")
    if data[pos:pos + 2] in (b"\x00\x00", b"\xff\xff"):
        raise ValueError("blank reset entry")
    return {"header": header, "initial_msp": hex(msp), "reset_vector": hex(reset)}


def _difference(a, b):
    # Only called with same-size buffers. Never expose differing byte values.
    if a == b:
        return None
    first = next(i for i, (x, y) in enumerate(zip(a, b)) if x != y)
    last = len(a) - 1 - next(i for i, (x, y) in enumerate(zip(reversed(a), reversed(b))) if x != y)
    return {"first_offset": hex(first), "last_offset": hex(last)}


def check(first_path, second_path, reference_path):
    """Reference is the privately extracted v1.0.0 DSP region, not the .hb."""
    paths = (first_path, second_path, reference_path)
    with ExitStack() as stack:
        # Nonblocking open prevents blocking on a FIFO masquerading as a file.
        flags = os.O_RDONLY | getattr(os, "O_NONBLOCK", 0) | getattr(os, "O_BINARY", 0)
        files = [stack.enter_context(open(p, "rb", opener=lambda path, _: os.open(path, flags)))
                 for p in paths]
        if any(os.path.samestat(os.fstat(a.fileno()), os.fstat(b.fileno()))
               for i, a in enumerate(files) for b in files[i + 1:]):
            raise ValueError("inputs must be distinct files, not aliases/hardlinks")
        first, second, reference = [_read(f, n) for f, n in zip(
            files, (FLASH_SIZE, FLASH_SIZE, UPDATE_SIZE))]
    factory_profile = _profile(reference)
    result = {
        "status": "BLOCKED",
        "flash_authorized": False,
        "physical_recovery_proven": False,
        "physical_capacity_verified": False,
        "independent_acquisition_verified": False,
        "raw_read_bytes": FLASH_SIZE,
        "reference_bytes": UPDATE_SIZE,
        "sha256_read_a": hashlib.sha256(first).hexdigest(),
        "sha256_read_b": hashlib.sha256(second).hexdigest(),
        "read_difference": _difference(first, second),
        "reference_difference_a": _difference(first[:UPDATE_SIZE], reference),
        "reference_difference_b": _difference(second[:UPDATE_SIZE], reference),
        "reference_boot_profile": factory_profile,
        "issues": [],
    }
    issues = result["issues"]
    if result["read_difference"] is not None:
        issues.append("full raw reads differ")
    if result["reference_difference_a"] is not None or result["reference_difference_b"] is not None:
        issues.append("examined v1.0.0 update region differs; investigate version or layout")
    for label, data in (("A", first), ("B", second)):
        try:
            result[f"boot_profile_{label.lower()}"] = _profile(data)
        except (ValueError, struct.error) as error:
            issues.append(f"read {label}: {error}")
        tail = data[UPDATE_SIZE:]
        # Blank or repeated padding is ambiguous, not proof of corruption.
        # A legitimately erased tail still requires independent acquisition evidence.
        if len(set(tail)) == 1:
            issues.append(f"read {label}: uniform tail; cannot distinguish padding from flash")
    if not issues:
        result["status"] = "OFFLINE_CONSISTENT_ONLY"
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("read_a", help="first separately acquired complete raw DSP read")
    parser.add_argument("read_b", help="second separately acquired complete raw DSP read")
    parser.add_argument("--reference", required=True, help="private extracted Core v1.0.0 DSP region")
    args = parser.parse_args()
    try:
        result = check(args.read_a, args.read_b, args.reference)
    except (OSError, ValueError, struct.error) as error:
        print(json.dumps({"status": "BLOCKED", "flash_authorized": False,
                          "physical_recovery_proven": False, "error": str(error)}, indent=2))
        return 2
    print(json.dumps(result, indent=2))
    return 0 if result["status"] == "OFFLINE_CONSISTENT_ONLY" else 1


if __name__ == "__main__":
    raise SystemExit(main())
