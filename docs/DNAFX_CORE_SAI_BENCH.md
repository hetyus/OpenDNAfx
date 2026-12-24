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
