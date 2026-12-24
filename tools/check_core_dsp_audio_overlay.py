"""Check the exact bench payload, its length and its final branch target."""
import re
import struct
import sys
from pathlib import Path

cfg = Path(sys.argv[1]).read_text(encoding="utf-8")
raw = Path(sys.argv[2]).read_bytes()
m = re.search(r"^set core_audio_code \{([^}]+)\}$", cfg, re.M)
if not m:
    raise SystemExit("missing audio payload")
words = [int(x, 0) for x in m.group(1).split()]
expected = struct.pack("<8H", *words)
if raw != expected or len(raw) != 16:
    raise SystemExit("assembled bytes differ: " + raw.hex())
branch = words[-1]
if branch & 0xF800 != 0xE000:
    raise SystemExit("expected unconditional Thumb branch")
offset = branch & 0x07FF
if offset & 0x400:
    offset -= 0x800
if 0x10226 + 4 + 2 * offset != 0x1032E:
    raise SystemExit("branch misses checked ISR epilogue")
print("AUDIO_OVERLAY_ASSEMBLY_MATCH", raw.hex())
