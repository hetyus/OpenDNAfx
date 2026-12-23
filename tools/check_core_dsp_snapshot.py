"""Inspect a captured RT1052 register snapshot, entirely offline."""
import argparse
from collections import Counter
import re
from pathlib import Path

PREFIX = "CORE_SNAPSHOT_V1"
FIELDS = (
    "CPUID", "VTOR", "CCR", "CPACR", "MPU_CTRL", "ITCMCR", "DTCMCR",
    "GPR14", "GPR16", "GPR17",
)
FIELD_RE = re.compile(r"CORE_SNAPSHOT_V1 ([A-Z0-9_]+)=0x([0-9a-fA-F]{8})")


def parse_snapshot(log):
    result = {}
    state = "before"
    for line in log.splitlines():
        line = line.strip()
        if re.search(r"\b(error|failed)\b", line, re.I) and (
            line.startswith("Error:") or line.startswith("Error :")
            or line.startswith("failed to read") or state == "inside"
        ):
            raise ValueError(f"OpenOCD reported an error: {line}")
        if line == PREFIX + "_BEGIN":
            if state != "before":
                raise ValueError("duplicate or misordered start marker")
            state = "inside"
        elif line == PREFIX + "_END":
            if state != "inside":
                raise ValueError("duplicate or misordered end marker")
            state = "after"
        elif line.startswith(PREFIX):
            match = FIELD_RE.fullmatch(line)
            if state != "inside" or not match:
                raise ValueError("malformed or misplaced snapshot field")
            name, value = match.groups()
            if name not in FIELDS or name in result:
                raise ValueError(f"unknown or duplicate field: {name}")
            result[name] = int(value, 16)
        elif state == "inside":
            raise ValueError(f"unexpected line inside snapshot: {line}")
    if state != "after":
        raise ValueError("incomplete snapshot")
    missing = set(FIELDS) - result.keys()
    if missing:
        raise ValueError("missing fields: " + ", ".join(sorted(missing)))
    return result


def bank_geometry(gpr17):
    names = ("unused", "OCRAM", "DTCM", "ITCM")
    return Counter(names[(gpr17 >> (2 * i)) & 3] for i in range(16))


def assess(values):
    """Consistency only; this deliberately never grants permission to run."""
    issues = []
    for key, expected in {
        "CPUID": 0x411FC271, "VTOR": 0, "GPR17": 0x5FFAAAAA,
        "GPR14": 0x00AA0000,
    }.items():
        if values[key] != expected:
            issues.append(f"{key}: differs from observed or static stock expectation")
    if not values["GPR16"] & 4:
        issues.append("GPR16: software bank map is not selected")
    for key in ("ITCMCR", "DTCMCR"):
        if not values[key] & 1:
            issues.append(f"{key}: TCM not enabled")
    return issues


def report(values):
    geometry = bank_geometry(values["GPR17"])
    for key in FIELDS:
        print(f"{key:8} 0x{values[key]:08x}")
    print("GPR17 bank assignment (active only if GPR16 bit 2 is set):")
    print(", ".join(f"{key}={geometry[key]*32} KiB" for key in
                    ("ITCM", "DTCM", "OCRAM", "unused")))
    print(f"I-cache={bool(values['CCR'] & (1 << 17))}; "
          f"D-cache={bool(values['CCR'] & (1 << 16))}; "
          f"MPU={bool(values['MPU_CTRL'] & 1)}; "
          f"FPU CP10/11 full access={values['CPACR'] & 0xF00000 == 0xF00000}")
    for key in ("ITCMCR", "DTCMCR"):
        print(f"{key} EN={values[key] & 1}; SZ code={(values[key] >> 3) & 15}")
    issues = assess(values)
    print("INCONSISTENT_SNAPSHOT" if issues else "CONSISTENT_READ_ONLY_SNAPSHOT")
    for issue in issues:
        print("- " + issue)
    print("NO_EXECUTION_OR_FLASH_AUTHORIZATION (RAM ownership not established)")
    return 1 if issues else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    try:
        values = parse_snapshot(args.log.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, ValueError) as exc:
        print(f"BLOCKED: {exc}")
        print("NO_EXECUTION_OR_FLASH_AUTHORIZATION")
        return 2
    return report(values)


if __name__ == "__main__":
    raise SystemExit(main())
