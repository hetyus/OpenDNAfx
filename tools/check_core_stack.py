#!/usr/bin/env python3
"""Audit GCC .su files from the compile-only ARM build; not a WCET analysis."""
import argparse
from pathlib import Path

UNITS = (
    "main", "core_m1", "core_m1_i2c", "core_m1_sai", "core_m1_codec",
    "core_m1_audio_diag", "core_m1_stream", "core_m1_rx", "core_m1_params",
    "core_m1_controls", "core_m1_eq", "core_m1_signal", "core_m1_session",
    "core_m1_blocks", "core_m1_timing", "core_m1_sai_bridge", "core_m1_supervisor", "core_m1_ram_init", "core_m1_irq_runtime",
)
# Include every emitted frame in these units (including control preparation,
# not just the hot path). In the absence of recursion this overcounts
# project-code call chains, but does NOT account for unresolved callees,
# callback code, runtime interrupt frames or future integration.
AUDIO_UNITS = frozenset((
    "core_m1", "core_m1_stream", "core_m1_rx", "core_m1_params",
    "core_m1_controls", "core_m1_eq", "core_m1_signal", "core_m1_session",
    "core_m1_blocks", "core_m1_timing", "core_m1_sai", "core_m1_sai_bridge",
    "core_m1_supervisor", "core_m1_audio_diag", "core_m1_codec", "core_m1_irq_runtime",
))
FRAME_LIMIT = 2048
AUDIO_SUM_LIMIT = 8192


def parse(path):
    result = []
    for line in path.read_text().splitlines():
        if not line.strip():
            continue
        fields = line.split("\t")
        if len(fields) != 3:
            raise ValueError(f"{path}: malformed stack-usage row")
        name, size, kind = fields
        if not name or not size.isdecimal() or kind not in ("static", "dynamic,bounded"):
            raise ValueError(f"{path}: unbounded/invalid stack usage: {line}")
        size = int(size)
        if size > FRAME_LIMIT:
            raise ValueError(f"{path}: frame {name} has {size} bytes (limit {FRAME_LIMIT})")
        result.append((name, size, kind))
    if not result:
        raise ValueError(f"{path}: empty stack-usage report")
    return result


def audit(directory, units=UNITS, audio_units=AUDIO_UNITS):
    rows = []
    sums = {}
    for unit in units:
        frames = parse(directory / (unit + ".su"))
        sums[unit] = sum(size for _, size, _ in frames)
        rows.extend((size, name, kind, unit) for name, size, kind in frames)
    audio_sum = sum(value for unit, value in sums.items() if unit in audio_units)
    if audio_sum > AUDIO_SUM_LIMIT:
        raise ValueError(f"audio-related frame sum {audio_sum} exceeds {AUDIO_SUM_LIMIT}")
    return {"functions": len(rows), "audio_frame_sum": audio_sum,
            "frame_limit": FRAME_LIMIT, "audio_sum_limit": AUDIO_SUM_LIMIT,
            "top_frames": sorted(rows, reverse=True)[:8]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    p = parser.parse_args()
    try:
        result = audit(p.directory)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print("Core stack audit:", result)
    print("Compiler report only; no library/callback/ISR/recursion or hardware high-water proof.")


if __name__ == "__main__":
    main()
