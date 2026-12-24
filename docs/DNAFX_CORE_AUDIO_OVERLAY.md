# Core first audio-path experiment (not a firmware image)

The earlier physical ITCM single-instruction and multi-instruction tests
passed, and the owner confirmed normal factory operation after cold restart.
The next experiment checks a real captured input word in the Core SAI1
interrupt path. The original boot, codec setup, clocks, SAI transport and
interrupt entry/exit remain in use. The temporary, original 16-byte Thumb
payload copies the first captured input word, signed-shifted by six bits, into
the two output words and two associated sample words. The assumed first guitar
input slot and the physical analog output are not yet bench-confirmed.
This is approximately -36 dB relative to the captured word, not a guarantee of
low analog output: the overlay bypasses original effect/mix/mute processing.

## Procedure

- Core RT1052 only, existing 3.3 V SWD wiring; factory operating mode.
- Guitar input only. Disconnect headphones, amplifier and USB audio outputs.
- The script checks the CPU, RAM map, ISR vector and fingerprints of the
  expected stock RAM locations before issuing any RAM write. A mismatch blocks
  the experiment. No original firmware bytes are published.
- The code is saved and replaced in volatile ITCM only; a readback confirms
  the payload. On resuming the interrupted Thread context, play the guitar
  during the seven-second interval. The test samples the captured input and
  output words while halted outside an interrupt handler.
- DIGITAL_PASS requires nonzero expected word, all four words matching the
  signed shift, and verified restoration of the saved instructions.
  SILENT_MATCH is inconclusive; BLOCKED or RESTORE_FAILED is not a pass.
  A nonzero word could be noise rather than guitar; analog audio is not proven.
- The pedal must be power-cycled after the script, even on a failed or
  interrupted run. Never resume the partially exercised factory state.
  No flash programming, GD32 changes, or peripheral register writes.
- The assembly test checks exact transmitted instructions and branch target.
  It does not replace physical verification.

This is a bridge toward a standalone OpenGE150-derived audio runtime, not the
final port, a complete passthrough firmware, or proof of sound at the jack.
