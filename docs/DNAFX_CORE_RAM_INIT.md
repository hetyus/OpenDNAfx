# Core M1 internal-memory initialization groundwork

Preceding revision 8d819426cd443fbdd3bc345d33a95e63c73b19e2 passed
[CI #22](https://github.com/hetyus/OpenDNAfx/actions/runs/51351563972).
See [startup](DNAFX_CORE_STARTUP.md), [M1 engineering log](DNAFX_CORE_M1.md)
and [recovery gate](DNAFX_CORE_RECOVERY.md). The startup hold vector object
is unchanged and deliberately unlinked. No physical access is added.

## Geometry and a critical distinction

The earlier static disassembly identified the factory FlexRAM bank map
0x5FFAAAAA and initial MSP 0x20050000. Independently decoding this map using
[NXP AN12077, Using the i.MX RT FlexRAM](https://www.nxp.com/docs/en/application-note/AN12077.pdf)
(16 banks of 32 KiB and 2 bits per bank) yields:

| Banks (zero-based) | Type | Assigned physical bytes | Address interval (end-exclusive) |
| --- | --- | ---: | --- |
| 0–9 | DTCM | 327680 | 0x20000000–0x20050000 |
| 10–13 | ITCM | 131072 | 0x00000000–0x00020000 |
| 14–15 | OCRAM | 65536 | 0x20200000–0x20210000 |

The 320 KiB DTCM is **not a power of two**. AN12077 also distinguishes the
actual bank assignment from the Cortex-M7 TCM size configuration. An
advertised larger TCM address window does not grant backing memory. Never
infer usable capacity from a TCM size code alone; do not program GPR14,
GPR16 or GPR17 from GE literals on an unknown boot context. GPR16 bit 2
selects the GPR17 configuration (see
[NXP MIMXRT1052 device header mirror](https://ftp.rtems.org/pub/rtems/releases/6/6.1/docs/html/doxygen/MIMXRT1052_8h_source.html)).
This candidate only compares supplied values. No runtime bank mapping
or stack availability is proved.

## Conservative post-stack memory model

The new core_m1_ram_init.c/.h validates a proposed future layout and
implements word copy/zero/readback through injected synthetic memory
callbacks. It cannot be the initial reset C entry: its own frames and
callbacks need an already-valid, exclusive stack and known execution
context.

- XIP is bounded by the previously examined update envelope, not a
  confirmed flash partition. Reserve 0x60002000–0x60002400 for the aligned
  vector table. Text and load data must lie after the reservation.
- Copy ramfunc into ITCM (logical address zero permitted), initialized
  data to DTCM, and zero-fill BSS in DTCM. All addresses and sizes must
  be 4-byte aligned. Empty optional spans have canonical zero descriptors.
  Source ranges cannot overlap each other or the XIP text interval;
  data and BSS destinations cannot overlap. Bound arithmetic checks the
  range before addition and rejects overflow. OCRAM, SDRAM, device
  registers and stack destinations are excluded.
- Stack is fixed at 0x2004C000–0x20050000 (16 KiB reserved), leaving
  304 KiB for non-stack DTCM. MSP must be 8-byte aligned inside this
  reservation with at least a provisional 4 KiB headroom. The headroom
  is a conservative planning choice, not a measured high-water limit.
- Require the exact examined GPR17 map, selected by GPR16 bit 2. Require
  independent observations of quiescence, external mute, map verification,
  IRQ masking and cache policy. Do not equate bank count alone with a
  verified hardware mapping.
- The intentionally conservative first C-stage snapshot requires
  privileged Thread mode on MSP (CONTROL.nPRIV/SPSEL/FPCA clear, IPSR zero),
  PRIMASK set, VTOR at the candidate XIP table, both caches off
  (CCR.DC/IC clear) and CP10/CP11 full access (CPACR) before hard-float C.
  See [Arm Cortex-M7 generic user guide](https://documentation-service.arm.com/static/61efd8352dd99944d05142d1?token=#page=36)
  and [CMSIS Cortex-M7 core header](https://github.com/ARM-software/CMSIS_5/blob/develop/CMSIS/Core/Include/core_cm7.h).
  These are explicit model preconditions, **not** a procedure for
  disabling caches or enabling FPU. A cache-off bit is not proof of
  clean/coherent memory; any inherited dirty cache must be considered
  separately. PRIMASK does not block NMI/HardFault. No watchdog, cache,
  FPU, FlexRAM, MPU, VTOR or NVIC register is accessed.
- Validate and snapshot all descriptors before callbacks. Each successful
  word store is read back immediately. Stop at the first read/write or
  verification failure and report stage, logical address and acknowledged
  writes. There is no rollback or automatic retry; a failed write may
  have had side effects, and a partial initialization must not be used.
  Readback is a model check, not a proof of physical RAM reliability,
  lack of aliasing, or cache coherence. There is no transfer of control
  to copied code or IRQ handlers.

The single owner must keep code, stack, callback/context and descriptor
lifetime independent of the destinations, and prevent any other memory
owner from running. All conditions and register values are supplied
observations, not measured by this function. Do not connect real MMIO
callbacks, and do not call this from the currently isolated hold entry.

## Verification and layout budget

The new C suite uses private synthetic arrays, zero-based logical ITCM,
distinct deterministic XIP words and sentinel-filled DTCM. It checks bank
geometry, correct copy/zero, unaffected stack, exact upper endpoints,
optional empty spans, address overflow/misalignment, source/destination
overlap, access to excluded ranges, stack/headroom and register/context
rejection with no I/O, and immediate stop on synthetic read, write and
readback failures. The full-boundary case initializes 110592 words
(432 KiB = 128 KiB ITCM + 304 KiB non-stack DTCM). All writes are
simulated. The new suite passes locally with warnings as errors,
UndefinedBehaviorSanitizer and AddressSanitizer (leak detection disabled
because local ptrace prevents LeakSanitizer). Ordinary non-Core compile
is rejected by the source guard.

The application object is included in the partial-link/stack audit.
The provisional XIP margin now reserves 1024 B for vectors, 64 B for
the current hold/startup allowance and the previous 256 B for alignment
(1344 B total). The linker and Python audit enforce the same budget,
with an added negative synthetic test. The actual current startup
24-byte hold code is not part of this layout; 64 B is not an estimate
of the completed reset path. A future placement-aware link needs the
actual sizes and source/load layout; this change does not set them.
All 36 Python tests pass locally. Actual ARM object and host suites
are checked in CI.

## Next gate

A real reset path still needs validated pre-RAM entry and exception
handling, a reviewed safe FlexRAM transition, cache/MPU/FPU/watchdog
policy, placement-aware linker and then actual interrupt/clock/codec
conditions. A read-only recovery/backup route must be proven on the
physical unit before a flash write. The software model is not a
runnable firmware or authorization to flash. No vendor binary or
hardware operation is included in this change.
