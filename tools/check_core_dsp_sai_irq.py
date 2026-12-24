"""Audit the isolated, position-compatible bench IRQ object bytes.
The hexadecimal output is for subsequent checked volatile installation;
this check does not approve any RAM address or hardware execution.
"""
from pathlib import Path
from hashlib import sha256
import sys
import re
import struct

raw = Path(sys.argv[1]).read_bytes()
rel = Path(sys.argv[2]).read_text()
undef = Path(sys.argv[3]).read_text()
if not 0 < len(raw) <= 512 or len(raw) % 2:
    raise SystemExit(f"IRQ body outside 512-byte candidate envelope: {len(raw)}")
if "R_ARM_" in rel or undef.strip():
    raise SystemExit("bench body must have no text relocations or undefined symbols")
print(f"CORE_DSP_SAI_IRQ_BYTES={len(raw)} SHA256={sha256(raw).hexdigest()}")
print("CORE_DSP_SAI_IRQ_HEX=" + raw.hex())

if len(sys.argv) > 4:
    cfg = Path(sys.argv[4]).read_text()
    m = re.search(r"^set core_irq_code \{([^}]+)\}$", cfg, re.M)
    if not m:
        raise SystemExit("missing live IRQ payload")
    words = [int(x, 0) for x in m.group(1).split()]
    if raw != struct.pack("<" + "H" * len(words), *words):
        raise SystemExit("live IRQ payload differs from the compiled object")
    print("CORE_DSP_SAI_IRQ_LIVE_BYTES_MATCH")
