# DNAfx GiT Core M1 — recovery gate (offline only)

The preceding muted-supervisor milestone (bcc3e7b338eb51c7d1bba7d062aee3c223854e44,
[CI #20](https://github.com/hetyus/OpenDNAfx/actions/runs/51313957960))
passed 18 ARM object builds, 17 C host suites and 14 Python tests.
See [M1 engineering log](DNAFX_CORE_M1.md). This recovery follow-up changes
no target firmware and generates no bootable output.

## Evidence from the private v1.0.0 update

| Field | Observation | Limitation |
| --- | --- | --- |
| DSP update region | 0xBEE00 bytes (781824) | Not a raw full-flash dump |
| FlexSPI A1 configured capacity | 0x400000 (4194304 bytes) | Not a physical chip identification |
| Remaining nominal address range | 0xBEE00–0x3FFFFF (3412480 bytes) | Contents unknown; must not presume erased or unused |
| IVT entry / vector table | 0x60002000 | Static package only |
| Vector MSP / reset | 0x20050000 / 0x600024D1 | Static package only |
| DCD / SEMC BR0 | 1072 bytes / 32 MiB at 0x80000000 | No physical initialization verified |
| Boot Data length | 0x1F7FFFFF | Not a safe flash length; exceeds declared capacity |
| GD32 internal boot area | Absent from the update | Not a complete MCU recovery copy |

The GE150 profile region starts inside the known Core DSP image (0x80000):
never use GE flash offsets or updater assumptions. The private stock region
passes the new metadata/vector profile check. No stock bytes are placed in
this repository.

## Offline checker

After a separately reviewed **read-only** acquisition of the full DSP flash
twice, using confirmed physical geometry and a known device connection:

```text
python tools/check_core_backup.py read_a.bin read_b.bin --reference private_core_dsp.bin
```

The reference is the user's locally extracted v1.0.0 DSP region (exactly
0xBEE00 bytes), **not the .hb file**. Neither the two raw reads nor that
reference should be uploaded to the repository or CI. The checker reads
only local files and never contacts a device or creates output files.

- Requires three distinct regular files, two of exactly 4 MiB and one of
  exactly the expected update length. Rejects aliases/hardlinks.
- Compares the entire raw pair byte for byte and reports local SHA-256;
  separately compares the known update interval with the private reference.
  On mismatch reports first and last differing offsets (not byte contents).
- Reuses the strict FCB/IVT/DCD metadata parser and adds the expected
  profile/geometry, DTCM initial stack and XIP Thumb-reset bounds checks.
  The oversized Boot Data length is retained as a warning, not treated
  as a reason to read or program a larger region.
- A uniformly filled remainder is ambiguous: a padded package may masquerade
  as a full dump, although an actually erased tail is possible too.
  Either way it blocks this conservative check pending acquisition review.
  A nonuniform tail does not prove acquisition provenance either.
- Exit 0: OFFLINE_CONSISTENT_ONLY; 1: BLOCKED (inconsistent evidence);
  2: BLOCKED (invalid input/reference or I/O error). No result grants flash
  permission, demonstrates independent reads, verifies physical capacity
  or proves successful restoration. A legitimate different device revision
  or altered update region may fail; investigate rather than forcing equality.

Ten synthetic tests cover identical data, full-range mismatch, changed update
prefix, uniform padding, wrong sizes, aliases, malformed profile/vectors,
invalid raw headers and nonregular inputs. The existing fourteen Python
tests are also run. A separate local-only trial using the private reference
and two *artificially padded* files was rejected; those files were deleted.
This does not constitute a real acquisition.

## Remaining hardware gate

1. Confirm the exact board/module revision and flash part markings; identify
   the actual accessible debug/recovery interface, pin mapping and voltage.
   Neither a USB connection nor the .hb updater proves it can read raw flash,
   re-enter recovery after failure or perform a complete restore.
2. Establish documented non-destructive access first. Do not select any
   erase/unlock, program, security/fuse operation or run an unreviewed loader.
   If a port cannot be identified safely, stop.
3. Independently acquire and verify both full raw DSP reads; preserve
   provenance (device identification, tool/version, method, range and log),
   store copies privately in separate locations. Investigate every difference
   rather than filling gaps from the update. Keep the GD32 unmodified;
   separately establish its recovery path before any contemplated MCU write.
4. Review the recovery method and its limitations before any flash operation.
   Prefer separately verified volatile diagnostic execution if available.
   Offline checks are not a restoration test.
5. The compile-only supervisor is not a runnable target image. A Core-specific
   startup/IRQ, RAM/cache policy, independently verified physical mute and
   measured clock/codec/SAI conditions still precede first execution.

Current gate: **no flash, no runnable image, no hardware action**.
