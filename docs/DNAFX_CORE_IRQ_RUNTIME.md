# Core M1 staged IRQ routing — compile-only

The preceding RAM-initialization revision 1187d4d1839b21ce81b93250a14d4faf0cbfb598
passed [CI #23](https://github.com/hetyus/OpenDNAfx/actions/runs/51353327951).
See [startup](DNAFX_CORE_STARTUP.md), [RAM](DNAFX_CORE_RAM_INIT.md),
[M1 engineering log](DNAFX_CORE_M1.md) and [recovery gate](DNAFX_CORE_RECOVERY.md).

## Integration

New core_m1_irq_runtime.c/.h joins the completed memory initialization
model, existing UART5 RX/framer/session, codec supervisor and dual-SAI
bridge. It is an intermediate compile-only orchestration layer; the
previous isolated reset hold and vector object is still deliberately
unlinked. No actual exception-handler symbol or runnable image is added.

1. Init while quiescent: revalidate the RAM plan and its observations,
   require a successful report with the expected number of acknowledged
   words and no unfinished stage, fresh supervisor/bridge, unprimed
   transport, empty receiver/publication slots, unarmed DSP. This
   establishes model consistency, not a physical boot or backup.
2. Start UART only: require independent startup/vector, IRQ serialization,
   external analog mute, UART configuration and fresh frame boundary
   observations. Inspect the selected NVIC enable/pending bits for all
   three owned lines; reject unknown enabled or pending sources. Request
   only IRQ24 enable and read back the selected enable bits.
3. Foreground can then drain one bounded receive event via core_session_poll
   and run the actual supervisor. The codec is still subject to the existing
   reset/mute, I2C allowlist, physical identity/PDN and progress checks.
   No automatic preset publication, DSP arm, READY/ACK or UART TX.
4. Only after the supervisor is in WAIT_ARM and the explicit SAI source,
   clock, frame-alignment, mute and owner conditions are asserted, permit
   its logical arm and request the IRQ56/57 enable pair. Check pending/
   enable bits both before and after the logical arm, and read back
   selected bits after the enable. The intentionally strict quiet
   precondition may need revision if a measured valid SAI configuration
   must have a pending startup event; do not clear a flag blindly.
5. The dispatch API takes the IRQ number, not vector index. IRQ24 invokes
   exactly one bounded UART sample (supplied arrival time); an idle
   delivered interrupt is an unhandled-source fault. IRQ56 invokes the
   leader bridge, IRQ57 the peer handler. A separate producer-owned
   ordered tick is permitted only with explicit evidence that older UART
   bytes were already captured. No speculative idle detection. The
   independent worker still processes one block per call and all SAI
   TX words are zero. No new stock timing or priority claim.

NVIC interface follows the Arm Cortex-M register model (see [Arm guide](https://documentation-service.arm.com/static/61efd8352dd99944d05142d1?token=#page=36)
and [CMSIS Cortex-M7 header](https://github.com/ARM-software/CMSIS_5/blob/develop/CMSIS/Core/Include/core_cm7.h)):
logical ISER0/ICER0 bit 24, ISER1/ICER1 bits 24–25. Only these exact
write-one masks are issued to injected callbacks. No pending clear,
priority mutation, global unmask, physical peripheral configuration or
actual NVIC access implementation. Unrelated enable bits remain untouched.

## Ownership and errors

Single foreground owns supervisor and router lifecycle; the existing
short caller-owned exclusion serializes **all three IRQs and any ordered
tick** against foreground access. The producer/IRQ side must be non-
reentrant; no lock is acquired from the handler. Worker retains its
independent SPSC owner. No I2C callback occurs in exclusion. During the
supervisor's separately serialized arm, the SAI NVIC pair must still be
disabled. All condition snapshots are caller-supplied and stable for
the call. There is no hardware proof of priority, cache coherence,
latency, freshness, or exception entry.

Early/unexpected IRQ, invalid conditions, absent source readiness, pending
or mismatched enable bits, idle UART IRQ, loss/overflow/parser failure,
bad SAI flag, shared block fault or explicit abort latch the first router
fault. Fault propagation uses the existing block/session error and bridge
stop before mask readback. This suppresses the worker and guards further
I2C even when UART fault occurs inside a codec callback. Mask UART and
SAI only if still enabled; if bridge already masked the pair, no extra
SAI mask. If masking cannot be verified, keep software fault latched,
report mask_verified=0 and permit only bounded repeat mask requests on
subsequent calls, never enable again. Already-running peripheral I/O or
hardware-owned audio cannot be undone. Real mute, clock shutdown, missed-
IRQ/watchdog detection and recovery remain independent external gates.
No automatic restart or physical IRQ/vector binding.

## Verification

New C integration suite uses the actual RAM model, receiver, parser,
session, paired SAI bridge, block worker and supervisor, with fake RAM,
NVIC, UART, SAI and codec. The normal trace enters muted capture:
five UART bytes form a real encoded parameter frame and update the
foreground observation, 25 delivered blocks, 6512 captured raw words,
888 zero TX words, exactly two allowed codec writes (mute and ADC-only).
Those counts describe the synthetic trace, not continuous FIFO timing.
No DSP arm and no UART reply or DAC activation.

Tests also cover a bad RAM report (zero I/O), missing startup/fresh
boundary evidence, unexpected/early IRQ or vector-index mix-up, pending
bits retained, failed readback for both enables, early SAI arm, unrelated
NVIC bits preserved, SAI fault, lost mute or clock condition, UART idle,
overrun, queue overflow, ordered tick timeout and invalid tick,
UART error during an I2C callback (no further writes), stop without
verified mask readback and terminal non-rearm. The suite passes locally
with warnings as errors, UBSan (float-cast-overflow), ASan with leak
detection disabled in the local ptrace environment, and compile-only guard.
The runtime's CPU-owned state is added to the existing BSS reservation
and its stack frames to the compile-only audit. The isolated startup
object remains restricted. The 36 existing Python tests remain unchanged.

## Before actual hardware

The software control flow can now be exercised end-to-end to muted
capture, but deliberately does not resolve the actual reset/stack symbol,
link live handlers, program clocks/pinmux or attach physical callbacks.
First establish the read-only DSP recovery route and full backup; verify
board codec identity, mute, real clock/SAI frame alignment and exception
delivery/serialization. A placement-aware startup and non-destructive
test method are separate work. Neither this model nor the stock update
authorizes a flash write. No stock content or flashable binary is included.
