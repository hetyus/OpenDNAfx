# Core M1 first volatile instruction test

## Physical gate

The owner verified successful DSP halt/resume at 100 kHz on 2026-12-24:
BEFORE=running, HALT=halted, AFTER=running. During the halt, the core was
in external IRQ56 (SAI1), xPSR 0x81000048, PC 0x0000f8a2 and MSP
0x2004fef8. The earlier halt request with unknown target state had not
shown the required transitions; this retry explicitly polled the target.
This is debug control evidence, not proof of audio operation after the
test, successful RAM execution or exclusive ownership of an unused RAM
range. Confirm normal stock operation again before the next test.

## One instruction, no flash

This deliberately changes **volatile ITCM code and CPU state** on the
verified RT1052 only. It must not be used on GD32 or on other revisions.
Disconnect the amp/audio outputs. Keep prior verified SWD wiring; the
owner must accept a temporary stock freeze and the mandatory full
power cycle afterward. No flash bank is configured; no flash, fuse,
security, reset or peripheral command is issued.

Rather than guessing that an unused-looking gap is free, the script
halts the CPU and uses its **current executing instruction address**
only if the live PC is aligned inside the known stock ITCM copy
(0x400–0x1db3e), outside the vector reservation. It checks the observed
core and mapping values, a valid Thumb state and absence of an IT
block or system exception. It saves the existing halfword locally,
writes one distinct Thumb MOVS r0,#imm8, verifies it, and performs a
single step with configurable interrupts masked via
`cortex_m maskisr steponly`. The current PC is explicitly supplied to
the step. Success requires a freshly read changed R0 matching the
marker, PC advancing exactly two bytes, matching exception/Thumb state,
a confirmed halt and readback after restoring the original halfword.
The original halfword is not logged or distributed.

ITCM CPU access bypasses the L1 cache (NXP AN12042). No cache
maintenance, stack use, peripheral access, execution from an unverified
scratch address or stock resume is requested by the injected
instruction. NMI, faults, watchdog/reset, other bus masters, debugger
limitations and the Cortex-M7 erratum remain relevant. This is not a
general RAM ownership or coherency guarantee. If a check fails after
the halt, or a read is inconsistent, stop; no automatic retry. Restore
is attempted only while confirmed halted, and failures are explicit.
The script does not restore all CPU state; even after a pass,
**do not resume stock**. Power-cycle the pedal immediately and confirm
normal stock operation before any further debug action. No permanent
firmware change is authorized.

```sh
sudo openocd -f tools/core_dsp_single_step.cfg
```

Expected successful output includes CORE_STEP_EXPECT_R0 matching
CORE_STEP_ACTUAL_R0, CORE_STEP_NEXT_PC exactly CORE_STEP_PC + 2,
CORE_STEP_ORIGINAL_HALFWORD_RESTORED, CORE_STEP_PASS and
POWER_CYCLE_PEDAL_NOW. An incomplete report, restore failure or
unexpected restart is not a pass. Physical operation after power cycle
is a separate required result.

The command flow was syntax-tested with a local Tcl mock of the
documented OpenOCD commands; actual Jim Tcl, SWD memory writes and
single-stepping are not yet tested on the physical hardware. This
one-shot command is intentionally separate from the existing
compile-only firmware CI. It is not a passthrough image.

References:
[OpenOCD CPU commands](https://openocd.org/doc/html/General-Commands.html),
[Cortex-M maskisr](https://openocd.org/doc/html/Architecture-and-Core-Commands.html),
[NXP AN12042 cache application note](https://www.nxp.com/docs/en/application-note/AN12042.pdf).

## First physical attempt

Owner verified the downloaded file SHA-256 and SWD halt in IRQ56, but
OpenOCD rejected the mixed-case register name `xPSR` in `get_reg`.
The script stopped before reading/saving or writing the ITCM halfword.
Corrected the name/key to `xpsr`, as declared by upstream OpenOCD's
`src/target/armv7m.c`. The local Tcl mock now requires the exact register
list including its case. The first attempt did not execute an instruction. See the successful
subsequent attempt below.

## Physical first execution — PASS (2026-12-24)

After the register-name correction in 410246aaa9bb8584fa4eb8613eea187c6a8bb889,
the owner downloaded the pinned script and verified its SHA-256. The
Raspberry Pi native SWD session halted the RT1052 in SAI1 IRQ56. These
are observed results, not mock data:

- Initial PC = 0x00000740, xPSR = 0x21000048, MSP = 0x2004fee4.
- CORE_STEP_EXPECT_R0 = 0x000000a5.
- OpenOCD reported a halt due to single-step in the same IRQ56.
- CORE_STEP_ACTUAL_R0 = 0x000000a5; CORE_STEP_NEXT_PC = 0x00000742.
- CORE_STEP_ORIGINAL_HALFWORD_RESTORED, CORE_STEP_PASS.
- POWER_CYCLE_PEDAL_NOW; DO_NOT_RESUME_STOCK; shutdown command invoked.

This is the first verified execution of our own instruction from volatile
ITCM on the owner's Core. It proves the guarded instruction-write,
readback, single-step and register-result path, not a standalone boot,
reliable multi-instruction execution, or audio. The code halfword was
restored and verified; CPU state was intentionally not restored.
The owner must fully power-cycle the unit and verify normal operation.
No flash or GD32 programming has been performed. The next development
milestone is a bounded standalone volatile DSP probe and then audio
passthrough; no unused RAM region is inferred from this result.
