# Direct Core SAI transport: isolated IRQ candidate

The previous ITCM overlay has now processed a real guitar-dependent input;
see [audio-overlay bench results](DNAFX_CORE_AUDIO_OVERLAY.md). The new
`core_dsp_sai_irq.c` is an original minimal replacement for the **leader
interrupt's FIFO service**, not merely a patch of the effect computation.
It reads both complete stereo input pairs and mirrors the signed 1/64
mono output into both SAI TX FIFOs. The existing eight-word data window
is reused for observation, not allocated in a future independent image.
Neither a new vector binding nor any installer is added at this stage.

The prototype keeps the factory startup, codec/clock configuration and
SAI2 peer IRQ. Its bounded one-pair service checks the FIFO levels, avoids
incomplete reads and only pushes a pair if both TX FIFOs have room.
It acknowledges the FEF W1C flag (debug halt can cause FIFO errors),
without resetting FIFOs or altering clock configuration.
Sync error, invalid FIFO pointer, disabled port or blocked paired service
masks both NVIC lines: this is NOT analog mute. All audio outputs must
remain physically disconnected; power-cycle after any future live test.

`core_dsp_sai_irq_test.c` exercises paired reads/writes, signed extrema,
FEF acknowledgement, incomplete/blocked peer, invalid pointer, inactive
port and sync fault on a fake MMIO backend. Host and UBSan passed.
The isolated ARM object is compiled without floating point, checks no
unresolved symbols/text relocations and a 512-byte maximum candidate
envelope. CI prints a byte/hash result but deletes the temporary raw bytes.
No bootable image, runtime link, flash write or actual ISR substitution.
A later installer must validate the exact observed ITCM contents and
context, live SAI configuration, exception ABI/placement, and prove
readback/restoration. No free RAM is assumed.

`tools/core_dsp_sai_snapshot.cfg` reads both active devices' CSR/CR1..5,
FIFO pointers, masks, the vector words, and the NVIC enables/priorities
while running. It never reads RDR (which would consume data), writes MMIO,
or halts. FIFO observations are sequential and potentially changing.

## Physical configuration and guarded live candidate

Two read-only captures on the owner device agreed on VTOR=0, CCR=0x70200,
SAI vectors 0x10131 and 0x10fa9, NVIC_ISER1=0x03000008 and IRQ56/57
priority zero. Both TX/RX ports are enabled, watermarks 4, TCR2/RCR2
0x07000001/0x47000001 and 0x02000000/0x42000000, lane selection 0x10000,
32-bit word format 0x1f1f1f00, and zero slot masks. FIFO pointer values
changed between snapshots as expected for active clocks. This is
configuration evidence, not proof of precise frame alignment.

The ARM compilation passed in CI run 51561796856. The 356-byte
position-compatible body has no text relocations or external references,
and its literal pool is within the body. The compiler-generated handler
preserves the used callee-saved registers and LR. A linear scan of the
private original ITCM image finds no direct branches or aligned
pointer-like words to the overwritten interval from outside the original
leader handler except its vector entry. This scan is supportive evidence,
not a formal proof of every possible indirect control-flow path.

The new `tools/core_dsp_sai_irq_live.cfg` installs exactly that checked
object at the original 0x10130 leader entry after a Thread-mode halt.
It checks the observed live SAI and NVIC setup, verifies original-span
fingerprints and the untouched peer ISR, saves and replaces exactly 356
bytes of ITCM and verifies the readback. The original vector itself is
unchanged. All audio outputs must be physically disconnected. No flash
write, new startup, external RAM allocation or GD32 change. The
temporary handler may mask both SAI NVIC lines on fault; the script
does not re-enable those IRQs or resume stock after restoration.

On `QUIET`, keep guitar silent; on `PLAY_NOW`, strum continuously.
The test records input and output telemetry peaks during the new
handler's execution. It also checks NVIC enables throughout the
measurement, final mirrored output words, live code fingerprint and exact
restoration. A conservative signal threshold and peak envelope distinguish
a guitar-dependent digital TX result from silence; sequential snapshots
do not establish exact frame alignment. At initial publication hardware execution was unverified.
Analog audio is not a pass criterion. Cold power-cycle
after any result, including a failed transport or interrupted script.

A local Tcl mock exercised a successful path and injected IRQ-mask fault
with exact original code restoration in both. The new CI check also
compares the embedded halfwords byte-for-byte against the compiled
object. Neither a Tcl mock nor CI is a physical OpenOCD test.


## Physical direct-IRQ pass (2026-12-25)

The owner ran the guarded 356-byte handler on the Core. Both the original
SAI configuration and live code readback checks passed. The log reported:

| Eight-word mailbox peak window | Quiet | Playing |
|---|---:|---:|
| Input slot 0 | 3949568 | 500301568 |
| Input slot 1 | 4036096 | 24320 |
| Input slot 2 | 3971840 | 27392 |
| Input slot 3 | 4004864 | 33536 |
| Output/associated word 0 | 66756 | 12452344 |
| Output/associated word 1 | 67808 | 7395540 |
| Output/associated word 2 | 68308 | 7176244 |
| Output/associated word 3 | 68728 | 5874852 |

The halted snapshot contained input 0xec3e4100 (signed -331464448) and
identical output words 0xffb0f904 (signed -5179132): the exact arithmetic
shift by six bits. The sequential running peak windows need not have
identical peaks. The test did not report an IRQ mask or FIFO/sync failure,
and printed `CORE_SAI_IRQ_ORIGINAL_CODE_RESTORED` and
`CORE_SAI_IRQ_DIGITAL_PASS`, then requested a cold restart. Thus direct
SAI FIFO handling and guitar-dependent signed transfer by the original
replacement code are demonstrated on the hardware. This is not a proof
of jitter, error-free operation indefinitely, analog playback, complete
standalone startup, or a full firmware image. The factory clocks, codec,
peer IRQ and foreground were still in use.

CI run 51601560129 passed the embedded byte comparison. The next
development milestone is a RAM-only independent runtime, with its own
foreground, vector table and SAI leader IRQ, initially inheriting the
already running clock/codec setup. The flash and GD32 stay untouched.
