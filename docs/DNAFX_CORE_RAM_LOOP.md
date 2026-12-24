# First multi-instruction Core RAM probe

The [single-instruction test](DNAFX_CORE_SINGLE_STEP.md) passed on the
physical Core. Confirm normal stock boot after fully power-cycling
before this separate test. No flash or GD32 programming.

The eight-instruction (16-byte) Thumb payload in
`firmware/src/core_dsp_ram_loop.S` disables maskable IRQs, sets R0=0,
counts down 32 iterations while adding 3, writes R2=0xa5 and stays in a
terminal self-branch. R0 must be 96, R1 zero, R2 165, PRIMASK set,
and PC must be the final branch at entry+14. Unlike the prior step,
the debugger resumes the processor at the payload and halts after a
25 ms host delay. No single-step is involved. No stack, load/store,
call, peripheral I/O or flash command in the payload. This is a
self-contained instruction sequence within the inherited stock CPU
context, not an independent firmware startup.

The separate `tools/core_dsp_ram_loop.cfg` uses current halted ITCM
PC in the previously observed copy range, checks privilege / Thumb /
IT state and map, saves eight original halfwords, writes and verifies
the payload, masks interrupts via OpenOCD `cortex_m maskisr on`, and
resumes only at the tested location. The loop terminates computation
without an exception or breakpoint. The final self-branch limits
execution to the payload while waiting for debug halt. Restore is
attempted only when halted and the expected FlexRAM mapping is present.
The check requires changed registers and the expected terminal PC,
same Thumb/exception context and original halfword readback after
restore. A result mismatch is a failure, even if restore succeeds.
No assumption of a free scratch range; this is deliberately replacing
currently executable volatile code while the stock CPU is halted.
The CPU state is intentionally not restored; never resume stock after
this operation. Power-cycle the pedal even after errors.

**Disconnect the amplifier and headphones before connecting.** An
interruption of the host or hardware can leave the processor stopped
or spinning; power-cycle to recover. IRQ masking cannot exclude all
faults, NMI or watchdog/reset. The existing successful single step
does not establish general memory ownership or coherent state. No
flash writes, MPU/clock/codec changes or audio are attempted here.

The ARM compile-only CI assembles the isolated source and compares
its exact 16 bytes with the halfwords in the script. It does not link
or produce a bootable image. The temporary raw section is removed.
A local Tcl mock checked command flow (not ARM execution); actual
OpenOCD/RAM execution remains to be tested. The pass gate is
`CORE_LOOP_PASS` after `CORE_LOOP_ORIGINAL_CODE_RESTORED`, followed by
a normal cold boot verified by the owner.

This test is not a replacement driver or sound engine. Its success
allows a move to a dedicated RAM diagnostic for Core audio bring-up.
