# Core M1 reset and interrupt groundwork — non-runnable

Prior revision 93358fcdca13709c8b0369fd9aea87b6d58a71fe passed
[CI #21](https://github.com/hetyus/OpenDNAfx/actions/runs/51349985891).
See [M1 engineering log](DNAFX_CORE_M1.md) and [recovery gate](DNAFX_CORE_RECOVERY.md).

## Cross-check: silicon versus firmware

The [NXP MIMXRT1052 device header in the RTEMS SDK mirror](https://ftp.rtems.org/pub/rtems/releases/6/6.1/docs/html/doxygen/MIMXRT1052_8h_source.html)
defines 168 total exception/vector entries, with 152 external IRQ slots
(0–151), not the GE source's 176 entries. LPUART5 is IRQ24, SAI1 IRQ56,
SAI2 IRQ57. With 168 32-bit entries (672 bytes), use 1024-byte alignment
per the [Arm Cortex-M7 generic user guide](https://documentation-service.arm.com/static/61efd8352dd99944d05142d1?token=#page=36)
VTOR alignment rule.

Read-only reinspection of the private, extracted Core v1.0.0 DSP image:

| Vector | Index | Initial XIP at 0x60002000 | Relocated table (ITCM 0) |
| --- | ---: | --- | --- |
| LPUART5 | 40 | zero | 0x00009089 |
| SAI1 | 72 | zero | 0x00010131 |
| SAI2 | 73 | zero | 0x00010FA9 |

All three relocated vectors have the Thumb bit set. The initial 168-word
window has only two nonzero words (MSP and reset). The relocated window
is examined at private image offset 0x2760, consistent with the previously
verified ITCM copy and VTOR assignment. This is corroborating static evidence,
not a trace of a physical boot. Do not copy the stock vector table or jump to
stock handler addresses in a replacement image.

The GE startup directly includes a stock header, programs FlexRAM registers,
disables watchdogs, enables I-cache, finally unmasks interrupts and enters
main. It is not acceptable unchanged for the Core M1 diagnostic.
Stock Core additionally uses D-cache and a much larger SDRAM scatter load.
The first diagnostic should not depend on SDRAM initialization, stock data,
or manual alteration of the watchdog until the recovery and reset contracts
are verified.

## Isolated candidate and exact object audit

New core_m1_startup_hold.S declares exactly 168 entries and 1024-byte
alignment, with separate Thumb hold labels for reset, faults, generic
exceptions, IRQ24, IRQ56 and IRQ57. Reserved architectural exception
entries 7–10 and 13 are zero; every external entry (even reserved slots)
has a terminal hold target. All hold routines mask configurable interrupts
and branch to themselves. There is no call, explicit stack access,
peripheral access or interrupt enable. An exception can still cause
automatic hardware stacking before the hold routine. PRIMASK does not
block NMI or HardFault and does not ensure physical silence. These are
diagnostic placeholders, not ISR implementations or a hardware test.

The initial stack pointer is intentionally left as undefined
__core_m1_unapproved_stack_top; no absolute stack value is assigned.
There is no linker entry, no section placement, FCB/IVT/DCD, no
self-contained boot image, nor any real execution. The code is compiled
only under both explicit Core/compile-only preprocessor macros.
The existing M1 layout still rejects vector, boot and external RAM
sections; it is deliberately not changed to accept this object.

The separate ARM object audit requires little-endian ARM ELF32 ET_REL
(without program headers or entry), exactly two nonempty allocated sections,
168 zero-addend vector words, 1024 alignment, 163 R_ARM_ABS32 relocations
to exact slot targets, six distinct Thumb functions and exact 24-byte
stackless hold code. It rejects a resolved stack, non-hold instructions,
wrong Thumb bit, live handler bindings or unexpected allocated sections.
The Makefile also intentionally tests that ordinary assembly fails and
inserting the vector object into the current partial-link layout fails
with the intended error. No executable linking even for test.

```text
make -C firmware core-m1-startup-check
```

Eleven additional Python synthetic fixtures cover the valid object and
unsafe mutations (no stock bytes). The actual ARM assembly and disallowed
integration checks run in CI.

## Remaining reset contract (not implemented)

A separate reviewed target startup needs all the items below. This list
records dependencies; it is not an executable boot or flash procedure.

1. Establish recovery and independent analog mute first. Confirm which
   boot context is actually entered (POR, ROM dispatch or debugger);
   verify privilege, vector-fetch behavior and hardware stack availability.
   The observed stock MSP 0x20050000 only becomes valid at the upper end of
   the 320 KiB DTCM profile; do not assume RAM is already partitioned.
2. Before any stack or C code, verify or establish the 128 KiB ITCM,
   320 KiB DTCM, 64 KiB OCRAM FlexRAM partition. Establish a safe exception
   strategy during this transition; the hold object does not handle
   simultaneous NMI/fault/invalid stack or external reset.
3. Review cache, MPU, FPU and watchdog policies explicitly. Do not discard
   potentially dirty cache lines or reuse stock SEMC settings. A volatile
   test may enter with inherited hardware state which differs from reset.
4. Reserve a 16 KiB provisional DTCM stack window and prove actual
   initialized-data/ramfunc source and destination ranges, nonoverlap and
   zero-fill bounds against a future runtime linker. Avoid SDRAM and
   OCRAM at first. The current relocatable application envelope has not
   included the separate startup object: allow at least 1024 bytes for
   the aligned vector reservation plus the hold code/alignment in a
   future estimate. Do not treat either layout as flash authorization.
5. Establish VTOR and coherent exception handlers while IRQs remain
   masked; verify priority, peripheral flags and pending sources before
   any selective IRQ enable. The existing SAI bridge requires exclusive
   non-reentrant IRQ ownership and independently verified clock/mute
   conditions. The MCU handshake must stay blocked until its own gates
   are met. None of the hold handlers currently connects to C code.

Current gate: compile-only; no runnable image, no hardware action, no
stock bytes, and no flash. The first actual bench activity should be
read-only identification/backup or a separately proven volatile route,
not loading this hold object.
