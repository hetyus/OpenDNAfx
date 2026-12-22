#!/usr/bin/env python3
"""Read-only i.MX RT Core boot-header inspection; no extraction or flashing."""
import argparse
import json
import struct

BASE = 0x60000000
HEADER_SIZE = 0x2000


def inspect(data):
    if len(data) != HEADER_SIZE or data[:4] != b"FCFB":
        raise ValueError("expected an 8 KiB FlexSPI header at the selected offset")
    if data[0x1000:0x1004] != b"\xd1\x00\x20\x41":
        raise ValueError("unsupported IVT tag/length/version")
    _, entry, reserved, dcd, boot, self_addr, csf, reserved2 = struct.unpack_from(
        "<8I", data, 0x1000
    )
    if self_addr != BASE + 0x1000 or reserved or reserved2:
        raise ValueError("unexpected IVT placement or reserved fields")

    def relative(address, count):
        pos = address - BASE
        if pos < 0 or pos + count > len(data):
            raise ValueError("header pointer outside inspected window")
        return pos

    pos = relative(boot, 12)
    start, size, plugin = struct.unpack_from("<3I", data, pos)
    flash_size = struct.unpack_from("<I", data, 0x50)[0]
    if not flash_size or start != BASE or not BASE <= entry < BASE + flash_size:
        raise ValueError("unexpected flash geometry or entry address")

    p = relative(dcd, 4)
    if data[p] != 0xd2 or data[p + 3] != 0x41:
        raise ValueError("unsupported DCD tag/version")
    length = int.from_bytes(data[p + 1:p + 3], "big")
    if length < 4:
        raise ValueError("invalid DCD length")
    end = relative(dcd, length) + length
    counts = {"write": 0, "check": 0}
    br0 = None
    q = p + 4
    while q < end:
        if q + 4 > end:
            raise ValueError("truncated DCD command")
        tag = data[q]
        n = int.from_bytes(data[q + 1:q + 3], "big")
        if n < 4 or q + n > end:
            raise ValueError("invalid DCD command length")
        if tag == 0xcc:
            if data[q + 3] != 4 or n < 12 or (n - 4) % 8:
                raise ValueError("unsupported DCD write format")
            counts["write"] += 1
            for addr, value in struct.iter_unpack(">II", data[q + 4:q + n]):
                if addr == 0x402f0010:
                    br0 = value
        elif tag == 0xcf:
            if n not in (12, 16):
                raise ValueError("unsupported DCD check command")
            counts["check"] += 1
        else:
            raise ValueError("unsupported DCD command")
        q += n
    sdram = None
    if br0 is not None and br0 & 1:
        code = (br0 >> 1) & 31
        if code <= 19:
            sdram = {"base": hex(br0 & 0xfffff000), "bytes": 4096 << code}

    return {
        "flash_a1_bytes": flash_size,
        "ivt_entry": hex(entry),
        "ivt_csf_pointer_present": bool(csf),
        "boot_data_start": hex(start),
        "boot_data_length_field": hex(size),
        "boot_data_length_exceeds_flash_a1": size > flash_size,
        "boot_data_plugin": plugin,
        "dcd_length_bytes": length,
        "dcd_commands": counts,
        "semc_br0_window": sdram,
        "note": "Metadata only; not a validation of bootability or physical flash size.",
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", help="private image file")
    parser.add_argument("--offset", type=lambda s: int(s, 0), default=0,
                        help="DSP image offset, default zero")
    args = parser.parse_args()
    if args.offset < 0:
        parser.error("negative offset")
    try:
        with open(args.input, "rb") as file:
            file.seek(args.offset)
            result = inspect(file.read(HEADER_SIZE))
    except (OSError, ValueError, struct.error) as error:
        parser.error(str(error))
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
