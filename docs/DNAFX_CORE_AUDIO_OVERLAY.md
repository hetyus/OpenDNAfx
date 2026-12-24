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

## Physical results, 2026-12-24 (Core, owner bench)

The replacement ran successfully on the RT1052 and the original 16 bytes
were restored. First two halted snapshots matched the expected signed shift:
input 0x00000900 -> 0x00000024; input 0xfffb6900 -> 0xffffeda4.
The owner confirmed stock operation after the first cold restart. An earlier
audition had no audible signal with the stock volume turned down; headphone
audition is not a suitable test arrangement for debug halt/resume.

A live, read-only eight-word peak scan clarified the physical routing. With
stock master volume at mid-position, playing the guitar yielded peak input
words (249218560, 22528, 21504, 26368) and output/associated words
(342521404, 431376490, 539996129, 502611094). With volume at zero, playing
had raised input 0 to 195449856 while all four output/associated words
remained at 256. The first captured slot is therefore confirmed responsive
to the guitar input; other slot/connector names are still provisional.
This also confirms that the identified output/associated windows respond to
the stock signal processing and master volume.

In the 1/64 RAM replacement, with outputs disconnected and volume mid,
the live playing peaks were (223169024, 25088, 32512, 30464) for inputs and
(2940124, 3097324, 2747464, 3699592) for outputs/associated words.
The windows are sequential non-coherent snapshots: peak ratios need not
be exact. The final coherent halted snapshot confirmed
input 0xfefb1200 -> 0xfffbec48 in all four words, code restoration and
CORE_AUDIO_DIGITAL_PASS. Thus guitar-dependent digital processing in the
stock SAI transport is physically demonstrated. Analog playback of the
overlay and an independent SAI IRQ driver are NOT yet proven. A previous
no-audio audition is not an analog pass.

Next: isolated direct SAI1 leader service of both ports, initially using the
factory clock/codec configuration, factory SAI2 peer vector and the observed
mailbox. No full replacement image or GD32 modification.
