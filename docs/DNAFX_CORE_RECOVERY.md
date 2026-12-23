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

## Photographic evidence and next bench step (2026-12-23)

Re-examination of the owner's two existing board photographs, without electrical
access, confirms or narrows the following candidates. Photos remain private.

| Location | Photograph observation | Unresolved |
| --- | --- | --- |
| Green main PCB, near GD32F303RET6 (U8) | Four unpopulated holes labelled 3V3, GND, SWDIO, SWCLK | Continuity, voltage, access protection, and read-only attach behavior |
| C052_V05 module, dated 2022_11_30 | Seven unpopulated holes, one square pad; adjacent silkscreen appears to list 3V3, GND, TMS, TCK, RST and serial signals | Exact pin-to-label correspondence, final labels, reset function, target voltage, debug configuration and protection |
| Green PCB adjacent to DSP module | Three unpopulated holes labelled GND, RX, TX | Target, electrical level, protocol and direction |
| Module | MIMXRT1052DVL6B and W9825G6KH-6 markings visible | Physical FlexSPI NOR part and capacity still unknown |
| Main PCB near audio connectors | Several ICs visible, but their markings cannot be read reliably | Codec identity (AK4619VN remains a register-map inference), analog mute and signal routing |

NXP's [RT1050/1060 hardware development guide](https://community.nxp.com/pwmxy87654/attachments/pwmxy87654/imxrt/23845/1/MIMXRT105060HDUG.pdf)
describes the silicon's default SWD mode and serial downloader. This makes the
module's TMS/TCK labels a promising debug candidate, not proof of actual
wiring, enabled SWD access, or access through the pedal's USB connector.
Do not infer pin order from the listed labels or connect a probe yet.

Requested evidence, in priority order (device off, external power and USB
disconnected; no soldering, removing adhered material or pulling the module):
1. Sharp perpendicular close-up of the seven DSP pads and their complete
   legend, including square pad, surrounding components and module edges.
2. Wider perpendicular view of complete main PCB and DSP module, including USB
   connector; reverse side only if already safely accessible without desoldering.
3. Legible IC markings on the DSP module (especially any visible serial NOR)
   and the main PCB near audio connectors and DSP module. Do not remove the
   foam or module to expose a hidden chip.
4. If needed, a close-up of the main-board SWD and UART pads, their surrounding
   components and board reference designators, preferably as original photos.

Only after review of that evidence should a separate electrical/connection
plan be considered. A photo cannot prove continuity, voltage, security state
or backup capability. First hardware goal is identification and non-destructive
read access, not booting M1. No target code or workflow changes in this update.

Current gate: **no flash, no runnable image, no hardware action**.
