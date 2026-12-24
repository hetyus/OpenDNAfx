"""Compare the explicitly transmitted halfwords with assembled code."""
import re
import struct
import sys
from pathlib import Path

cfg = Path(sys.argv[1]).read_text(encoding="utf-8")
raw = Path(sys.argv[2]).read_bytes()
m = re.search(r"^set core_loop_code \{([^}]+)\}$", cfg, re.M)
if not m:
    raise SystemExit("missing payload")
words = [int(x, 0) for x in m.group(1).split()]
expected = struct.pack("<" + "H" * len(words), *words)
if len(raw) != 16 or raw != expected:
    raise SystemExit("assembled bytes differ: " + raw.hex())
print("RAM_LOOP_ASSEMBLY_MATCH", raw.hex())
