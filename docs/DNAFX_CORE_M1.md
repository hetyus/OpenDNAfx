# DNAfx GiT Core M1 — static evidence and build gate

Status: **offline / compile-only; NOT a flashable release**. No factory image or extracted boot header is included. This is the Core C052_V05 target, not a GE150 image. Findings are static; actual board wiring and electrical behavior remain untested.

## Input and boot layout

Private input: DNAfx_GiT_Core_V1.0.0.hb, 1,226,880 bytes, SHA-256 `cd964884ee2b007c2282bf9720f24814df475abcc90e8f275e195f63469a5f3f`. DSP region offset 0x6CA80, length 0xBEE00, SHA-256 `db9a438313c06d3fcced3c0aa95f40502ce281253a793b3657a9a376ebaf4bd4`. GD32 region offset 0x280, length 0x6C600, load 0x08008000 (GE150 app 0x08004000); reset 0x08008149. The preceding 32 KiB bootloader is not supplied as part of this app region. Keep GD32 untouched. Photos/user identification: RT1052DVL6B, GD32F303RET6, Winbond W9825G6KH-6 32 MiB SDRAM, C052_V05. GE150 module is C052_V02 with Nanya SDRAM.

DSP addresses below are XIP addresses (base 0x60000000). LLVM ARM Thumb disassembly was used. Scatter table at 0x60002710 copies 0x1DB40 bytes from 0x60002760 to ITCM address 0 (so an ITCM literal must be resolved at 0x60002760 + its address, not at the same raw flash offset). DTCM 0x20000000 is initialized by decompression. FCB specifies 4 MiB QSPI; IVT at 0x1000, entry 0x60002000; SP 0x20050000, reset 0x600024D1; DCD at 0x1030. Reset writes GPR14=0x00AA0000, GPR16=0x00200007, GPR17=0x5FFAAAAA (0x600024D0–0x600024F4): same values as startup.c. Core firmware occupies flash through 0xBEE00; GE150 custom profile area starting at 0x80000 overlaps it. Never use GE150 OTA layout or image on Core. Core DCD timing and recovery/backup still need validation; update package is not a full flash backup.

## GPIO / clock / peripheral evidence

| Item | Core evidence | Comparison |
|---|---|---|
| B1_14 GPIO2_IO30 | ALT5, pad 0x10B0 at 0x6000556E–0x6000557A; GPIO init at 0x60009C64; toggled at 0x60009E48–0x60009E58 | Matches heartbeat GPIO. Physical LED not proved. |
| B1_15 GPIO2_IO31 | ALT5 pad 0x10B0 at 0x60009C9E; boot pulse at 0x6001C92C–0x6001C95A: high / low / high, delays 100 / 100 / 200 tick units | Same output as GE; final wait differs (GE 100 ms). Tick period inferred from timer, not measured. |
| AD_B1_09 GPIO1_IO25 | ALT5 pad 0x10B0 and set high at 0x60009C78–0x60009C9A | Same. |
| AD_B1_04 GPIO1_IO20 | ALT5, pad 0xF0B0, input (0x60009CB4–0x60009CCA; direction handler 0x60009D3A–0x60009D58); read and change notification at 0x6001CF48–0x6001CF5C, sends AA 66 state 00 at 0x600140A8 | Missing in GE main.c. Do not assign switch semantics until board test. |
| Initial GPIO output latch | ITCM data at 0x1D608 (XIP 0x6001FD68) initializes output, low; GPIO25 subsequently high | GE initializes all three high. Core M1 candidate uses stock initial levels. |
| CPU root | 0x60005238 calls ARM PLL setup with ITCM 0x1D60C=100; CACRR=1; IPG divider=4, pre_periph=ARM. | 600 MHz nominal for 24 MHz oscillator; matches GE. |
| Additional control bus | 0x6001D070 configures AD_B1_00/01 ALT3 + SION (pads 0xD8B0), LPI2C1 (0x403F0000), nominal 200 kHz; 0x6001D274 writes register/data pairs to I2C write address byte 0x22 (7-bit address 0x11) | Not implemented in GE main.c. Strong AK4619VN register-map match; physical identity unverified; no blind register replay. Blocking audio bring-up. |

## SAI

Pinmux writes at 0x6000557C–0x60005606 match main.c: ALT3+SION (0x13), pad 0x10B0, selectors identical. SAI1 MCLK SD_B1_03, RX AD_B1_12, TX AD_B1_13, BCLK AD_B1_14, SYNC AD_B1_15. SAI2 MCLK AD_B0_10, RX AD_B0_08, TX AD_B0_09, BCLK AD_B0_05, SYNC AD_B0_04.

Stock boot calls SAI2 init with argument 0 at 0x6001C964–0x6001C966 (GPR1 bit20 clear, slave), then SAI1 init at 0x6001C972 (GPR1 bit19 set, master). Both configure 44100 Hz and 32-bit words. SAI2 init 0x60013E20–0x60013F42 programs PLL4 from ITCM 0x1D5FC: div=28, post=1, numerator=28, denominator=125 (677.376 MHz); root /60. SAI1 init 0x6001D100–0x6001D232 programs PLL4 from ITCM 0x1D7B4: div=30, post=1, numerator=66, denominator=625 (722.5344 MHz); root /64 = 11.2896 MHz, nominal BCLK 2.8224 MHz. Note *shared PLL*: SAI2 slave external clock, not a simultaneous separate PLL. GE passthrough PLL/routing matches final startup settings; GE NAM mode changes to 48 kHz, not an M1 stock-compatible default.

**Important:** E0 83 invokes SAI1 reconfiguration (0x60019DF4–0x60019E40 -> 0x60013CD4): last byte zero selects master; nonzero slave. It sets PLL4 to 677.376 MHz and SAI1 root /60, modifies MCLK direction and reinitializes SAI. ACK-only in bridge.c is NOT equivalent. Clock switching and actual I2S register details must be validated before runtime use.

## MCU–DSP protocol

LPUART5 base 0x40194000. Init at 0x6000B82C–0x6000B918 clears CCM UART mux and divider (/1 PLL3/6, 80 MHz), B1_12/13 ALT1, selectors 0x54C/548=1, pad 0x10B0. Call 0x6001C976–0x6001C97A explicitly requests **115200**. Driver 0x6000BA04 searches OSR 4–32 and divisor, no parity, one stop, TX/RX enabled. Stock RX IRQ at 0x6000B7E8, reads DATA then queues byte. GE fixed OSR16/SBR43 has +0.94% error; candidate Core OSR5/SBR139 with BOTHEDGE (115107.9 baud, -0.08%).

DSP parser 0x60019728–0x60019EAC consumes 5 bytes, checks bit7 in first and second byte; calculates 16-bit value from ((d2 & 3)<<14) | (d3<<7) | d4. Dispatch accepts E0/E2/E3/E4/F0/F1/F3–FB, ignores E1/E5–EF/F2. Parameter semantics remain To Do: F3 and F4 have 0x81..0x87, but equivalence to GE amp/cab control mapping is not proved.

* Boot ready AA AA 00 00: exactly constructed at 0x60013FEC–0x60014000 and called after UART init at 0x6001C980.
* FB 86: dispatch at 0x60019DAE (case 0x86 -> 0x60019DF0) stores decoded value to state; not a direct ready reply. Core GD32 explicitly polls FB 86 00 00 01 (see below). Whether stock DSP later repeats ready is still unproved.
* E0 83: four-byte E0 84 00 00 sent at 0x60019E28–0x60019E40, after SAI change (above).
* FE EF bulk: flag 0 = header; flag 1 type 1 = 2048 payload bytes, type 2 = 1536 (0x600197F0–0x60019896); slots 0..10. Type 2 uses 512 signed 24-bit values in three 512-byte planes (0x600199CC–0x60019A06); type 1 processes four byte planes (0x60019900–0x60019976). Type-1 semantics unverified.
* Other outbound messages: AA 55 FF 00 (0x60013F8C), AA 66 state 00, E2 state 00 00, E1 98 00 00 and FA 8A/8B/9A. Do not send custom E5/E6/E7/E8 meter/version frames to stock Core without verifying GD32 expectations.

## M1 implementation gates

- `make -C firmware core-m1-check` builds **objects only**, no boot header required, no ELF/BIN/OTA production. Compile-time target forces 44.1 kHz passthrough, RTT-only diagnostics, no stock MCU replacement. The profile is not runtime-approved; no bridge/OTA linked.
- Host-side protocol tests cover decoding, bulk sizes, candidate codec readback and boot/SAI sequencing; parser is offline only (not connected to UART). E0 83 classification alone intentionally does not generate an ACK.
- Before linking runnable M1: establish I2C device identity and startup, finish MCU-side TX/RX analysis, implement safe dynamic SAI transition and verified handshake, establish Core-specific QSPI restore procedure and DCD, verify physical test points. Disable all flash writes. First target should be passive logging / muted diagnostic, then passthrough; NAM later after sample-rate handling.

## GD32-side cross-check (Core image loaded at 0x08008000)

- USART1 base 0x40013800 and 115200 baud explicitly passed at 0x08023770–0x08023790; configuration words are zero for parity/stop/word-length plus TX/RX mode 0x0C. RXNE IRQ enabled at 0x080237B8–0x080237C0. This confirms both endpoints, not just the DSP.
- RX handler at 0x08029FA0 accumulates four bytes; dispatch at 0x08029FDE. AA AA at 0x0802A0AE–0x0802A0BE sets both the initial boot flag (0x200009DA + 36) and the separate ready flag at 0x20000010. AA 66 stores its third byte (0x0802A014–0x0802A01C). AA 55 with third byte FF and E1 98, E2, E3, FA 8A/8B/9A also have handlers. No explicit E0 84 case in this RX dispatch; absence here does not prove it cannot be consumed elsewhere.
- Post-start gate 0x0802846C–0x080284A2 reads ready flag and compares a 16-bit counter at 0x200009BC against 5000. If the threshold is exceeded, writes AIRCR SYSRESETREQ. SysTick is configured from HCLK/1000 at 0x08018488–0x0801849A. Its ISR at 0x080290C4–0x080290D2 increments that counter when 0x20000002 == 1 (set at 0x08035A20); threshold >5000 corresponds to just over 5 s nominal when uninterrupted and enabled. With ready and counter in range, code clears flag/counter and sends an initial parameter sequence from 0x080284A4–0x080284F6. The table at 0x08065224 has 138 block/parameter pairs, including FB 80–84 but not FB 86. This is a distinct post-start reset path, not the initial polling loop.

## Verification performed

- Host C compile with warnings-as-errors and all 12 assertions in `make -C firmware core-m1-host-test`: PASS.
- Host GCC syntax checks of main.c in GE passthrough, GE NAM and Core M1 configurations: PASS (host syntax only, not ARM code generation).
- `make -n core-m1-check`: correct two object-only command lines. Actual ARM build blocked by missing arm-none-eabi-gcc in analysis environment (exit 127). No firmware linked or flashed.
- Source modifications are conditional on OPEN_DNAFX_CORE; normal GE targets remain unchanged. Core candidate sets RTT-only diagnostics, stock-like GPIO initial levels and input pin, 200 ms final reset wait, improved UART divider. No claim that these are sufficient for working hardware.


## M1 follow-up — I2C register identity and boot sequencing

### I2C

* The stock one-byte register read and write wrappers shift the address argument right by one at 0x6001D012 and 0x6001D04A respectively, before invoking the controller transfer routine 0x6000AACC. Thus 0x22 is the wire write byte, not the 7-bit address. Use **0x11** for a 7-bit LPI2C API (read byte 0x23).
* LPI2C1 setup at 0x6001D070 configures AD_B1_00/01 ALT3 + SION, pad 0xD8B0, input selects 0x4CC/0x4D0 = 1. CCM_CSCDR2 selects the 60 MHz PLL3 source with PODF=5 (/6): 10 MHz nominal root. The requested bus rate is 200 kHz (0x6001D0C2). Effective SCL is not measured.
* 0x6001D274–0x6001D37E programs registers in 0x00–0x14 and additionally 0x81/0x82, with one-byte subaddresses/data. The documented register sequence is consistent with the AKM AK4619VN audio codec: address 0x11, I2S format fields, power, clock and ADC/DAC routing. This is a strong register-map inference, not a chip ID or physical confirmation. References: [AKM product page](https://www.akm.com/eu/en/products/audio/audio-codec/ak4619vn/), [AK4619VN datasheet](https://www.mouser.com/datasheet/2/1431/ak4619vn_en_datasheet-3010069.pdf). Undocumented 0x81/0x82 must not be replayed. The candidate readback checks seven documented fields after initialization, not a power-on signature. No register writes are implemented.
* AK4619VN is an audio-interface slave. Stock SAI2 is initialized as slave. Consequently the SAI2 external clock cannot be assumed to come from this codec in ordinary slave mode. SAI1-to-codec routing is a hypothesis; trace/test is required to identify clock topology, data direction and power/reset/mute wiring. GPIO2_IO31 pulses before codec init but its electrical function remains unproven.

### GD32 initial boot

* At 0x080185A4–0x0801862E the MCU delays 100 ms, queues FB 86 00 00 01, delays 2 ms and retries until its initial ready flag is set. The retry counter is compared to 50 after increment; on the 51st iteration it takes the error-display path and loops at 0x08018624, even if a response arrived during the final iteration. The nominal delay budget is roughly 5.2 s, plus processing time. Successful exchange instead proceeds to a 1000 ms delay at 0x08018630.
* This is separate from the >5000 tick reset path discussed above.
* Stock DSP startup emits AA AA 00 00 once at the known direct call after UART init. FB 86 stores its decoded value; no direct response in that handler. Indirect/repeated transmission is not ruled out.
* Candidate policy (not a claim about stock behavior): emit the initial ready only after verified codec configuration and SAI clocks; reply to an exact FB 86 00 00 01 retry only while ready. Do not send periodic unsolicited ready messages. On E0 83, request SAI master for last byte zero, otherwise slave. Return E0 84 00 00 only after successful hardware transition; failure latches the candidate in FAILED state. No hardware callback is wired in.
* `core_m1_boot_*` and `core_m1_codec_check` are pure host-testable logic; verification flags must eventually come from real hardware checks. UART transport, frame assembly, clock programming, mute control and power-on codec initialization remain absent. Never call this logic on an unframed UART stream or inside a bulk payload.

### Verification

`make -C firmware core-m1-host-test`: PASS, both the original decoder tests and new boot/codec cases (readback match/mismatch/I/O failure, pre-ready suppression, ordering, retries, SAI pending/ACK/failure). `make -n -C firmware core-m1-check`: PASS as command expansion only. ARM compiler unavailable; no ARM object, ELF, BIN, OTA or hardware tests performed. No factory firmware files added.


## M1 follow-up — bounded LPI2C transport and SAI register comparison

### LPI2C1 clock/pad setup

Independent re-disassembly confirms CCM_CCGR2 bits 7:6 (clock gate table entry 0x0206 for instance 1, ITCM 0x1D65C; consumer at 0x6000A87A–0x6000A89A). The five-bit CSCDR2 PODF at bits 23:19 is set to 5; bit 18 clear selects PLL3/8, so the nominal root is 480 MHz / 8 / 6 = 10 MHz. The stock timing search at 0x6000A9AC–0x6000AA9E, evaluated at that root and requested 200000 Hz, chooses prescale=0, CLKHI=15, CLKLO=30, SETHOLD=15, DATAVD=7; MCCR0=0x070F0F1E. Its integer rate estimate is 204081 Hz, not a measured SCL frequency. The default configuration sets no digital filters or hardware timeout, so actual edges and pull-ups still need measurement. See [NXP RT1052 SDK LPI2C documentation](https://docs.mcuxpresso.nxp.com/mcuxsdk/25.03.00-pvw2/html/drivers/RT/RT1050/MIMXRT1052/index.html).

The new `core_m1_i2c.c/.h` implements a bounded polling read-only candidate for the known register map. It configures the controller/pad/clock via explicitly provided MMIO callbacks, not a direct hardware binding. For a register read at 7-bit address 0x11 it queues START+0x22, register index, repeated START+0x23, RX one byte, STOP; it checks TX/RX readiness, STOP detection, bus idle and errors. Only 0x00–0x14 are allowed; no device register write API, retry or GPIO recovery pulses. Poll budget is iteration-based, not a calibrated deadline. Exclusive master ownership, confirmed root and safe muted hardware are caller prerequisites. If a hardware fault occurs the master is disabled and the driver is latched not-ready; a subsequent explicit initialization requires safe bus conditions. No production caller is wired. Compile guard restricts this file to host tests or M1 compile-only.

### SAI comparison — not just clock rates

Static reconstruction of stock SDK helper calls, assuming peripheral reset-state register values:

| Field | Stock Core | Existing GE-derived main.c |
|---|---|---|
| TCR1/RCR1 FIFO watermark | 4 on both instances | 16 |
| TCR2 startup SAI1 | 0x07000001 (master, asynchronous, MCLK1) | same |
| RCR2 startup SAI1 | 0x47000001 (master, RX sync to TX) | same |
| TCR2/RCR2 startup SAI2 | 0x02000000 / 0x42000000 (slave) | same |
| TCR4/RCR4 | 0x00011F1B master, 0x00011F1A slave | same |
| TCR5/RCR5 | 0x1F1F1F00 | same |
| Channel enable, Tx/Rx masks | channel 0, no word mask | same |
| SAI1 boot interrupt enables | TX and RX CSR bits 9,10 (FIFO warning/error) | RX request bit 8 |
| SAI2 boot interrupt enables | TX CSR bits 9,10 only | RX request bit 8 |
| SAI1 mode change | TX warning/error enabled, PLL4 reprogrammed, interrupts masked around call | not implemented |

Evidence: format fields passed by 0x6001D1B0–0x6001D1F6, 0x60013EC0–0x60013F16 and 0x60013D7C–0x60013DD0; format helpers 0x60013A90, 0x60013794, 0x60013BE8 and 0x60013930. Watermark stores at 0x60013CB0 and 0x60013A08. Interrupt masks 0x600 at 0x6001D20A/0x6001D218, 0x60013F2A and 0x60013DE4. The reset-state reconstruction is not evidence of final live register contents, especially after repeated mode changes, which perform read-modify-write updates rather than a full reset.

Therefore the existing GE FIFO workflow cannot be called stock-compatible merely because the data format matches. Do not copy the stock interrupt mask/watermark without changing and testing FIFO service. Also, the runtime switch uses shared PLL4: a safe candidate must quiesce/mute both SAI endpoints, avoid clock contention, verify the external clock before acknowledging, and restore streams deliberately. The physical SAI2 clock source remains unresolved; no register replay or mode change was connected to main. The startup call sequence also includes 0x6001D3A4 and 0x6001D270 between SAI2 and SAI1 setup. These require additional analysis before a full startup port.

### Tests

All three host test executables pass with warnings-as-errors: decoder, boot/codec and new fake-MMIO I2C tests (correct command ordering, invalid address/undocumented register rejection, busy bus, NACK, arbitration lost, FIFO/pin-low faults, missing TX/RX/STOP readiness, empty RX and late NACK). I2C tests also passed UBSan. Compiling the driver without M1/host macro fails as intended. `make -n core-m1-check` now expands three ARM object-only compilations; actual local ARM toolchain absent. No binary/artifact is published or flashed.

### ARM CI result (2026-12-22)

[Compile-only GitHub Actions run 51191636084](https://github.com/hetyus/OpenDNAfx/actions/runs/51191636084), source commit `0c12a0e5732fd4eb08dc24261cdd0b72a9f1897a`: **PASS**. GCC 13.2.1 successfully generated Cortex-M7 hard-float Thumb objects for main.c (2269 text, 40 BSS bytes), core_m1.c (534 text bytes), and core_m1_i2c.c (972 text bytes). Host tests passed on runner; the no-ELF/BIN/HB output check passed. No artifacts uploaded by the workflow. This verifies compilation of these three units only, not linking, booting, peripheral behavior or the remaining full firmware. The CI workflow is branch-scoped and intentionally does not build GE150 targets or use a stock boot header.


## M1 follow-up — actual shared SAI interrupt topology (2026-12-23)

### Vector relocation and verified audio I/O

The initial XIP table at 0x60002000 has no SAI vectors, so inspecting it alone gives a false negative. After copying the ITCM image beginning at XIP 0x60002760 to address 0, stock sets VTOR=0 at ITCM 0x0001A1B0–0x0001A1B6. The actual SAI1/SAI2 vector words (IRQ56/57, indices 72/73) at ITCM 0x120/0x124 point to 0x00010131 and 0x00010FA9 respectively (Thumb bit set).

| Evidence (ITCM address) | Conclusion |
|---|---|
| 0x10134, 0x1013E | SAI1 handler loads both SAI1 0x40384000 and SAI2 0x40388000 |
| 0x10140–0x10184 | SAI1 TX/RX FIFO errors cause paired error-flag clearing on both interfaces |
| 0x101CA–0x101F4 | On SAI1 TX FIFO warning, writes the same two 32-bit words to both TX data registers |
| 0x101F6–0x10216 | On SAI1 RX FIFO request, reads two 32-bit words from SAI1 and two from SAI2, storing four distinct input slots |
| 0x10234–0x10244 | Normalizes a signed 32-bit primary input word by 2^-31 |
| 0x10BA0, 0x10C88 | Additional paths consume both SAI2 input slots |
| 0x10FA8–0x10FC0 | SAI2 IRQ handler only checks/clears TX FIFO error; no independent RX/TX audio service in this handler |

This supersedes the assumption that the two GE-derived independent passthrough loops are a suitable Core audio path. The stock handler has a leader (SAI1) and a secondary interface (SAI2); it broadcasts an identical output pair, not two independent effect outputs. The physical connector/channel roles, synchrony of the clocks, phase alignment of the two received pairs, and external SAI2 clock source are **not** established by these instructions. No factory effect algorithm has been copied.

### Candidate muted diagnostics

New `core_m1_sai.c/.h` implements a separate SAI1-led service using supplied MMIO callbacks, no real IRQ vector binding. Its output is exclusively stereo zero on both interfaces; it captures both complete input pairs into raw last-sample and peak statistics. It uses a bounded maximum of eight captured pairs per invocation, checks each FIFO count via six-bit pointer subtraction, avoids incomplete pairs and writes a stereo zero pair only when both TX FIFOs have room. The 32-word FIFO depth is corroborated by NXP [AN12090 (RT1050)](https://www.nxp.com.cn/docs/en/application-note/AN12090.pdf) and the RT1052 SDK feature definition. Equal FIFO count does not prove sample-time or left/right alignment.

Unlike stock, this first diagnostic candidate deliberately latches a failure on FIFO/sync faults, impossible pointers, blocked paired TX, RX full without a complete peer pair, or an unexpected enabled secondary warning/request IRQ. It masks only NVIC IRQ56/57 and retains register status; no automatic recovery, reinitialization, clock changes, effect processing, flash operations or UART ready response. It requires the caller to guarantee exclusive non-reentrant servicing, independent analog mute, verified clocks/frame configuration, calibrated timing and phase; an IRQ mask is **not** a hardware mute or clock shutdown. An eventual diagnostic configuration should enable peer error IRQ only (not its warning/request), an intentional deviation from observed factory IRQ enables to avoid a secondary IRQ storm. This policy has not been tested on hardware and must not be connected to the existing main or advertised as stock-equivalent audio. No-real-clock timeout/watchdog and hardware mute/restart must be implemented outside the service.

Host tests: FIFO wrap/full/invalid pointers, two-interface paired silence, capture and peak including INT32_MIN, skew/incomplete pair protection, bounded capture, peer role, blocked TX, RX starvation, FIFO/sync faults, late fault, and mask-only fault response. All four host executables pass with warnings-as-errors; SAI tests also passed UBSan and ordinary non-M1 compile rejected as intended. Actual ARM compilation is to be checked by the existing compile-only GitHub workflow.

### Read-only boot metadata cross-check

`tools/inspect_core_header.py` reads only the first 8 KiB at a caller-selected image offset, reports parsed metadata, never emits a header or writes any file. The four accompanying Python tests use synthetic headers only. On the private HB file at DSP offset 0x6CA80, the parser independently confirms:

- FlexSPI A1 capacity field: 4 MiB; IVT entry 0x60002000; IVT CSF pointer zero (which does not establish hardware fuse/security state).
- DCD at offset 0x1030 has 1072 bytes, five write commands and four check commands; essentially SEMC/clock/pad initialization. No command bytes are distributed.
- SEMC BR0 maps 0x80000000 through 0x81FFFFFF (32 MiB), consistent with the identified Winbond W9825G6KH-6 (4M words x 4 banks x 16 bits). See [Winbond datasheet](https://datasheet.lcsc.com/lcsc/1811101710_Winbond-Elec-W9825G6KH-6_C97572.pdf). The existing linker memory regions therefore match the nominal geometry; timings and physical bank wiring still require testing.
- BootData length field 0x1F7FFFFF is much larger than the FCB 4 MiB A1 capacity; do not interpret it as the firmware byte count, a flash programming size, or an instruction to copy/erase that range. Geometry is not a recovery procedure. No stock header is supplied; inspect your own local file only. The tool does not verify HAB fuses, bootability, memory integrity, or suitability for flash.
- Local read-only invocation: `python tools/inspect_core_header.py DNAfx_GiT_Core_V1.0.0.hb --offset 0x6ca80`. Four synthetic parser tests pass: `python tools/test_inspect_core_header.py`.

SAI object compile workflow: [run 51193327120](https://github.com/hetyus/OpenDNAfx/actions/runs/51193327120), source commit `3588d3e9097b48d2128a225a1a9cc4de1e3d2326`.


## M1 follow-up — datasheet-gated ADC-only codec bring-up (2026-12-23)

### Stock and documented power-up order

Static re-disassembly of the stock codec routine 0x6001D274–0x6001D37E confirms it writes power management first (0x00=0x37), waits about 100 nominal ms, configures the documented register map and two undocumented high addresses, then reads registers 0 and 1 and waits again. All documented configuration registers 0x01–0x14 match the AK4619 datasheet reset defaults; the reserved 0x0C is not needed. This is stronger evidence of a compatible register map, not proof of chip identity. Stock appears to configure codec power before its explicit SAI1/SAI2 initialization; whether the necessary external clocks are already present is not proved.

AKM's [AK4619VN datasheet](https://www.mouser.com/datasheet/2/1431/ak4619vn_en_datasheet-3010069.pdf), sections 9.4 and 9.14, requires power to ramp with PDN low; register access after PDN rises has a 10 ms minimum guard, and analog input charging may take up to 100 ms. Audio clocks must be supplied before release from standby. ADC initialization takes 1056/fs (about 23.95 ms at 44.1 kHz); DAC takes 516/fs (about 11.70 ms). External analog mute is required for our diagnostic regardless of digital mute. GPIO2_IO31 is not yet a physically proven PDN line. Do not copy the stock ordering or assume an I2C ACK identifies the chip.

### Candidate initialization, ADC only

New `core_m1_codec.c/.h` implements a finite-step, callback-driven sequence:

1. Wait until actual chip identity, supplies/PDN, and independent analog mute have been verified by the caller, with PDN high for at least 100 ms.
2. Check 20 documented reset registers (0x00–0x14 except reserved 0x0C). On mismatch or I/O error latch failure; do not write arbitrary values. This relies on a verified fresh physical reset; the defaults are not a silicon ID.
3. Set DAC soft-mute bits in 0x14 (0x3A, preserving other default bits), read back; keep power in standby.
4. Wait for separately measured MCLK/BCLK/LRCK and confirmed zero TX on the interfaces. Recheck standby and mute before requesting power 0x00=0x31 (ADC1/ADC2 plus RSTN; both DAC power bits remain zero). Read back immediately.
5. Wait at least 30 ms, using caller-provided monotonic time measured after activation; require clocks and zero TX continuously verified by caller. Recheck the documented profile, with ADC-only power and both DAC mutes. The resulting ACTIVE state is **ADC-only diagnostic**, not stock codec check success or MCU boot-ready. No UART ready message, DAC enable, unmute, GPIO reset, clock switching, automatic retry or rollback is implemented. An external supervisor must maintain mute and handle failure/power-down; a software flag cannot prove physical state.

This intentionally supersedes the earlier *read-only transport* description: the transport now also accepts exactly two address/register/value combinations at 0x11 (mute and ADC-only power), using START, register, value, STOP with bounded status checks. All other writes including 0x37 full power, 0x0A unmuted output, and 0x81/0x82 are rejected. No hardware callback is bound; compile guards remain in both the driver and codec module. The old stock configuration readback and boot state machine remain unchanged; do not use the diagnostic result to acknowledge factory MCU readiness. Clock preparation must precede the ADC enable, whereas the old boot state labels represent codec verification and final SAI verification, not clock startup order.

### Verification

Five host test programs passed with warnings-as-errors: decoder, boot, I2C (also write ordering, allowlist, late NACK and stop timeout), SAI and codec. Codec tests cover missing identity, PDN timing, reset mismatch/read errors, readback failure, missing clocks/zero TX, monotonic wrap and backward time, external mute loss, I/O failure and latched faults. ARM compile-only target now includes the codec object. Previous SAI CI run 51193327120 was still installing the compiler when checked; do not infer success from the earlier three-object CI run. No artifact or flash operation.

## M1 follow-up — codec/SAI diagnostic coordination

The previous codec revision (61ad1802a37ea27399fd14ba25f42b60f66f38a7) subsequently passed the full GitHub Actions compile-only job [51195190594](https://github.com/hetyus/OpenDNAfx/actions/runs/51195190594): host tests, five Cortex-M7 objects, and rejection of bootable outputs. This confirms compilation, not a linked or runnable image.

The new `core_m1_audio_diag` foreground coordinator joins the existing ADC-only codec state machine and SAI FIFO diagnostics via a read-only coherent SAI snapshot. It deliberately does not call SAI register initialization, bind an ISR, arm a peripheral, or use the stock MCU boot state machine.

| Phase | Required evidence / action |
|---|---|
| WAIT_RESET | Physical codec identity, external analog mute, verified supplies and fresh PDN reset; SAI not yet armed. Check reset fingerprint, write DAC soft mute and read back; DAC and ADC still in standby. |
| WAIT_STREAM | External supervisor prepares clocks, zero-filled TX, exclusive SAI ownership, and verified frame alignment. Observe fresh SAI snapshots and advancing TX pair counter before enabling ADC-only power. |
| SETTLE | Hold external mute, verified clocks and zero TX; require continuing TX progress and no SAI error while waiting 30 ms and checking codec profile. |
| CAPTURE_BASELINE | First fresh snapshot after successful codec readback establishes a new RX baseline; earlier captures are not counted as post-settle evidence. |
| WAIT_CAPTURE | Observe new paired RX and TX service in a subsequent sample before reporting capture. |
| CAPTURE | Continue monitoring both counters, clocks and preconditions. Raw capture data is diagnostic only; not a valid analog signal or verified channel assignment. |
| FAILED | Latch first failure, no more codec I/O or automatic recovery. External supervisor must maintain mute and decide safe shutdown. No UART ready or ACK is emitted in any phase. |

The SAI producer must provide a coherent snapshot in a short critical section and release it before the foreground I2C transaction. This is a contract, not an implemented ISR, physical verification mechanism or scheduler. Snapshots must be taken immediately before each step, using the same monotonic clock. For the host-tested candidate, observations older than 2 ms, gaps of 10 ms or more, missing counter progress for 10 ms, backward counters/time, SAI fault, lost independent evidence or codec readback failure latch failure. Counter/timestamp wrap is permitted. These values are conservative diagnostic policies, not measured hardware deadlines, underrun prevention, or proof of continuous clock/zero-TX operation. I2C latency and actual IRQ priority/scheduling remain to be measured; the external supervisor must not block SAI service while running I2C. No runtime binding to main.c exists.

The combined test uses the real codec state machine and SAI service with fake I2C registers and fake SAI MMIO, asserting the only codec writes are the two allowed mute/ADC values and every SAI data write is zero. It checks ordering, missing identity/PDN, early SAI arming, no TX progress (ADC stays powered down), settle delay, post-readback baseline, capture, mute/zero-TX loss, SAI FIFO error, codec I/O error, stale samples, TX/RX stalls, backward counts and wrap. It does not simulate actual serial timing, DMA, codec electrical behavior or the GD32 protocol.

All six host programs pass; the combined test also passes UBSan. The object-only build now includes a sixth unit. Actual ARM CI for this revision is separate from the previous successful run. No runnable build, stock bytes, or flash writes.

## M1 follow-up — SEMC, scatter loading and layout audit

Previous audio coordinator revision (8e149665f23df3d80377b754fd50f7aa39569fe1) passed [CI run 51196484257](https://github.com/hetyus/OpenDNAfx/actions/runs/51196484257), including six Cortex-M7 objects, six host C test programs and the bootable-output rejection.

### SDRAM boot configuration — static evidence

The Core package contains a 1072-byte DCD at DSP XIP 0x60001030 (five write commands, four check commands). The first group programs IOMUX, clock gates, PLL2/PFD2, SEMC and the first IP command. The DCD subsequently issues precharge-all, two auto-refresh cycles and mode-register-set for the CS0 window at 0x80000000, with IPCMDDONE status checks between commands, then enables automatic refresh. This is a description of the initialization path, not a DCD image or a replay implementation.

* SEMC BR0 configures the 32 MiB window [0x80000000, 0x82000000). BR1–BR3 also define additional controller windows; they are not evidence of additional populated chips and are not usable in the candidate.
* SDRAMCR0 decodes to 16-bit bus, burst length 8, 9 column bits and CL3. The mode value also selects burst length 8 and CL3. These match the identified Winbond W9825G6KH-6 (4 banks, 8192 rows × 512 columns × 16 bits, 256 Mbit = 32 MiB; rated 166 MHz at CL3). See [Winbond datasheet, rev A03](https://www.part-elec.com/datasheet/winbond/W9825G6KH-6.pdf), [RT1052 register masks](https://docs.rtems.org/doxygen/6.1/group__SEMC__Register__Masks.html).
* Clock selection at DCD address 0x400FC014 selects PLL2 PFD2 divided by two; PLL2 integer multiplier 22, PFD2 fraction 29. Assuming 24 MHz oscillator and zero fractional PLL numerator, the nominal SEMC rate is 528 × 18 / 29 / 2 = 163.862 MHz, period about 6.10 ns. The DCD itself does not program the PLL2 numerator/denominator; the actual rate depends on prior/reset state and later clock changes. [NXP clock tree explanation](https://community.nxp.com/t5/i-MX-RT-Crossover-MCUs-Knowledge/tkb-p/imxrt%40tkb/label-name/i.mxrt%20105x/page/3).
* SDRAMCR1 gives encoded precharge-to-active and active-to-R/W delays of 2, refresh recovery 9, active-to-precharge 6. Under the cycle-minus-one reading these are 3, 3, 10 and 7 clocks: about 18.3, 18.3, 61.0 and 42.7 ns, consistent with the identified -6 grade's minimum 15, 15, 60 and 42 ns at that nominal rate. This is a sanity check, not complete timing sign-off.
* Final refresh configuration enables a five-command burst with prescaler 10, interval field 33 and urgent threshold 80. The RT1052 SDK comments use 160 clock cycles per prescaler and 33 prescaler periods per interval; this estimates 32.2 us per burst, 6.44 us per refresh on average versus the Winbond 7.8125 us nominal requirement (8192 per 64 ms). Other RT variants document plus-one encodings, so the exact RT1052 reference-manual revision, refresh scheduling and live clock must still be checked. Do not copy timing to a different root speed.
* GE clock_init changes ARM PLL and AHB/IPG dividers but does not intentionally select a different SEMC clock root. Its PLL2 fallback still depends on the DCD having run. No GE DCD or complete flash backup was supplied for byte-level comparison; cannot claim interchangeable boot headers.

### Startup scatter loading (factory table at 0x60002710)

All ranges are half-open; lengths are uncompressed destination lengths. Disassembly confirms copy routine 0x60002498, decompression routine 0x6000243C, and zero-fill routine 0x600024B4.

| Destination | Length | Operation |
|---|---:|---|
| 0x00000000–0x0001DB40 | 0x1DB40 | ITCM copy |
| 0x20000000–0x2000D470 | 0xD470 | DTCM decompression |
| 0x80000000–0x800344B8 | 0x344B8 | SDRAM copy |
| 0x800344B8–0x81DDF8E4 | 0x1DAB42C | SDRAM decompression |
| 0x2000D470–0x20027044 | 0x19BD4 | DTCM zero fill |

Factory startup occupies 29.873 MiB of SDRAM already; the remaining ~2.127 MiB is not proven free (heap, dynamic allocations or aliases may exist). No coexistence with stock code is intended. Stock vector MSP 0x20050000, FlexRAM map 0x5FFAAAAA and TCM sizes match the GE 128/320/64 KiB ITCM/DTCM/OCRAM memory model. In contrast to GE startup.c (I-cache only), stock startup at 0x600026A4–0x600026E4 invalidates the D-cache by set/way and enables CCR.DC before scatter-loading. A future Core runtime must explicitly establish cache/MPU and DMA coherency policy; the audit does not enable caches or access external RAM.

### Layout candidate and failure gates

The GE linker permits the entire 4 MiB XIP range and 32 MiB SDRAM; that is inappropriate for a first Core diagnostic. FCB reports a 4 MiB flash, but BootData length 0x1F7FFFFF is larger than that and cannot be treated as capacity. The extracted update DSP region is 0xBEE00 bytes including 8 KiB boot area; it is not the physical flash partition table or a backup. GE profile placement at offset 0x80000 overlaps this package. GD32's preceding 32 KiB bootloader is absent from the package and remains untouched.

New `core_m1_layout.ld` is a **relocatable-only audit script**, not a startup/linker for a runnable image. It uses a provisional XIP payload budget 0x60002000–0x600BEE00 (length 0xBCE00; this is only an envelope, NOT protection or permission to write), 128 KiB ITCM and 320 KiB DTCM with a conservative 16 KiB stack reserve. It verifies code, data, BSS and estimated XIP load-storage budget. SDRAM, OCRAM, boot header and vector sections are forbidden. The separately implemented ELF parser rejects executable/program-header-bearing output, unexpected allocated sections, misalignment, overlap, and budget overruns. No actual load addresses are assigned for RAM data; XIP load-size allowance is an estimate, including a provisional 256-byte alignment margin. Unresolved symbols are expected because this is a partial link. A real Core flash map, stack high-water measurements, safe startup, cache policy and recovery/backup procedure are still required.

`make -C firmware core-m1-layout-check` builds exactly the six existing compile-only objects and performs a partial link with `ld -r` into layout.o plus a map. It does not include startup.c, GE profile/OTA/QSPI objects, or stock header. Python tests create synthetic host ELF objects and verify normal, oversize, forbidden, unknown alloc section and ET_EXEC rejection. CI now runs these and performs the ARM layout audit. Local tests: six C programs and nine Python tests pass; actual ARM audit is pending CI because the local environment has no ARM GNU toolchain. No flashable output or factory file was uploaded.

### CI #8 correction

Run 51197841369 failed in the **host layout fixtures**, not in ARM compilation: Ubuntu's host GCC default CET instrumentation emitted an allocated `.note.gnu.property` section. The layout audit correctly rejected this unexpected section; the ARM audit step was skipped. The synthetic host fixtures now explicitly disable CET, PIE and stack-protector instrumentation. This does not change ARM compiler flags, section allowlist, linker memory budgets or the bootable-output rejection. Negative link tests additionally require the intended assertion text, rather than accepting any linker failure. Locally reproduced the CET note with explicit `-fcf-protection=full` and verified its absence with the final `-fcf-protection=none` override. Nine Python tests pass locally. Corrected ARM CI result must be checked separately.

## M1 follow-up — UART stream framing (offline)

Previous revision fc6811366edc70d31effd9dfe10ec57ef4b1c798 passed CI [51198782409](https://github.com/hetyus/OpenDNAfx/actions/runs/51198782409), including the Cortex-M7 partial-link layout audit: 5640 bytes .text, 272 bytes .ramfunc and 40 bytes .bss. Those are partial-object sizes, not an actual firmware flash or RAM requirement.

### Additional private-image cross-check

- GD32 initialization at 0x08023770–0x080237CA selects USART1 (0x40013800), 115200 baud, 8N1 with receive interrupt. The DSP queueing ISR at 0x6000B7E8–0x6000B824 reads LPUART5 DATA.
- GD32 constructs five message bytes at 0x080185B8–0x080185C6, 0x080285A0–0x080285BA and 0x0800A9D0–0x0800A9F4. The adjacent sixth RAM byte is a count (5 for normal frames), not a demonstrated sixth wire byte: the transmit wrapper at 0x08030014–0x0803001C loads offset 5 as the length and calls the USART transmit function at 0x080182D4, whose 8-bit path writes each byte to the USART data register at 0x080183C0–0x080183C8. The DSP parser independently consumes a five-byte header.
- DSP parser 0x60019728–0x60019896 tests bit 7 of the first and second byte; FE EF type 1/2, slot 0..10, flag 0/1 is special. Flag 0 completes after the header (the factory handler clears slot data at 0x60019898–0x600198EC); flag 1 waits for total lengths 2053 or 1541 respectively. The opaque payload therefore occupies exactly 2048 or 1536 bytes. Do not treat flag 0 as a benign ordinary parameter or assume type 1 is a verified IR/amp format.
- This is static disassembly evidence, not a physical UART capture. No independent proof of a CRC, sequence number or unambiguous in-stream resynchronization is available.

### Candidate implementation

New `core_m1_stream.c/.h` implements a byte-wise MCU-to-DSP framer on top of the existing header decoder. It has no hardware access, transmit callback, command dispatch, stock payload, audio parameter write or flash path. Normal complete headers yield a header event (including those classified as ignored), flag-0 bulk metadata yields a separate BULK_CONTROL event, and flag-1 transfers only yield BULK_DISCARDED after the exact number of opaque bytes. No bulk bytes are retained, and header-like sequences inside the payload are not interpreted. Existing boot, audio and codec modules are unchanged.

The caller must establish the first boundary before starting a session and serialize timestamped byte arrival, timer observations and the transport-error notification. The gap limit is a caller-selected diagnostic policy (test value 50 ms), not an inferred factory UART timeout. Any partial frame that hits that gap, invalid marker/header, backward observation time, or reported byte loss/overrun/queue overflow latches a fault and cannot produce additional events. Normal idle between frames has no timeout. A fresh, independently verified session boundary is required to initialize again. This deliberately differs from the factory parser's apparent header scanning. A valid-looking header is not proof of integrity or correct alignment after undetected loss; no automatic recovery, ACK or MCU-ready signal is safe on that basis. A later real ISR/queue must report errors explicitly and preserve arrival timestamp order; there is no hardware queue or ISR integration in this revision.

Seven C host suites and nine Python tests pass locally, including the new synthetic byte-stream cases: normal/ignored/SAI frames, both bulk lengths and flag 0, embedded header patterns and byte values, packet boundary continuation, invalid type/slot/flag, truncated headers and payload, known loss, timer wrap/backward time and fault latching. The new suite passes UBSan and the compile-only guard rejects a build without the designated macro. The ARM compile/layout target now covers seven objects. CI remains the independent ARM verification. No bootable image, no hardware change and no factory bytes published.

## M1 follow-up — bounded UART receive queue candidate

Previous revision e08e2d38178dfb5bc047edc873cfcbc67f15a052 passed [CI run 51289879794](https://github.com/hetyus/OpenDNAfx/actions/runs/51289879794), including seven host C suites, nine Python tests, seven Cortex-M7 objects and nonbootable layout audit (.text 5992, .ramfunc 272, .bss 40 bytes). These are partial-object sizes only.

New `core_m1_rx.c/.h` joins the offline stream framer with a single-producer/single-consumer ring of 256 timestamped entries (each entry 8 bytes with the current ABI; ~2 KiB plus state if allocated). At nominal 115200 baud / 8N1 this can buffer ~22.2 ms of continuous bytes if empty, without timer markers. This is a capacity estimate, not guaranteed tolerable interrupt latency. One foreground call consumes at most 32 entries and produces at most one frame event. Release/acquire ordering publishes/reclaims slots; the compiler must provide lock-free 32-bit unsigned atomics. Counters may wrap. No spinning for buffer space in the producer. Overflow, UART error or parser failure latches the first error; pending bytes are no longer dispatched. A new session requires external verification of framing and a quiesced producer/consumer. An error occurring after an event is delivered cannot retroactively revoke it; a future dispatcher must recheck the session fault and coordinate the safe-state policy.

The optional LPUART5 sampling adapter has only an injected register-read callback and processes at most one byte per call. Register base 0x40194000, IRQ 24, STAT PF/FE/NF/OR and RDRF, FIFO RXFE/RXUF, WATER RXCOUNT and DATA RXEMPT/FRETSC/PARITYE/NOISY were cross-checked against the [RT1052 SDK header](https://ftp.rtems.org/pub/rtems/releases/6/6.1/docs/html/doxygen/MIMXRT1052_8h_source.html) and [NXP LPUART driver API](https://mcuxpresso.nxp.com/mcuxsdk/25.03.00/html/drivers/RT/RT1050/MIMXRT1052/index.html). It checks error flags before reading DATA, checks FIFO count when enabled (including data below watermark), and checks per-byte and global errors after DATA. It never writes registers or automatically flushes/clears errors. DATA read itself consumes a hardware byte; no live callback, IRQ vector or physical capture is supplied. The caller must exclusively own the correctly initialized hardware and provide a reliable arrival timestamp; service-time approximation and FIFO latency need actual measurement. Timer markers share the producer's ordered queue and must not precede an older pending byte. On fault a future IRQ wrapper must mask the source and preserve diagnostic state to avoid interrupt storms. No boot ready, SAI switch ACK or parameter write is emitted.

### Parameter cross-check — shape only, not effect mapping

The GD32 private image's 138-entry initialization-pair table at 0x08065224 was checked against the GE bridge's assumed parameter ranges, not copied into the repository. Among distinct non-placeholder keys, F3 contains 0x81..0x87, F4 contains 0x81..0x87 plus 0xE1, F5 contains 0x81..0x84 and F6 contains 0x81..0x8A. Thus the GE amp/cab/gate/EQ block-number candidates are plausible, but their effect meaning, value scaling and additional Core controls are not proved by matching identifiers. The GE source itself calls AMP/CAB a best guess. In particular its generic bridge has a narrower active mapping for F4 and F6, and immediately acknowledges E0 83, scans after invalid frames, and couples to profiles/OTA. It is not safe to reuse it wholesale on Core. No new parameter effects or ranges have been asserted, and the Core candidate still only classifies received messages. Physical per-knob captures or further independent analysis are required before effect changes are accepted.

### Tests

Eight C host suites and nine Python tests passed locally. New tests include 100,000 ordered bytes across two concurrently running host threads (20,000 canonical parameter frames), full ring, wraparound, tick order, parser and hardware-fault latching, simulated receive status/error and FIFO below watermark, and an opaque 2048-byte bulk payload spanning many queue drains. RX test passes UBSan. No real IRQ priority, hardware throughput or latency benchmark; thread stress is not a proof of target real-time behavior. The ARM layout check now includes an eighth object; the ring has no static global allocation in the partial image, so its future allocation is additional RAM. No bootable firmware, stock bytes or flashing.

## M1 follow-up — parameter observation (F3–F6)

Previous revision f813cf1d9055cc3bee65691f49e47afb4d4c7671 passed [CI run 51293389224](https://github.com/hetyus/OpenDNAfx/actions/runs/51293389224), including the eight-object ARM partial-link layout and bootable-output rejection.

### Independent MCU-to-DSP field correlation

Additional private-image disassembly proves more than the earlier identifier-table match. The GD32 routine at 0x0802859C selects the header key from the initialization table at 0x08065224, then its per-index cases load the preset data fields, encode and schedule transmission. The RT1052 dispatcher at 0x600197A0–0x600197C4 reconstructs the 16-bit value and branches by block, then the four handlers below independently store the corresponding fields.

| Wire group | GD32 sender case code | RT1052 receiver case code | GD32 field offsets from 0x2000124A | RT1052 state offsets from 0x2000F5FC |
|---|---|---|---|---|
| F3 (GE AMP candidate) | 0x080288E2–0x08028984; 0x08028998 | 0x60019A8E–0x60019ADE | enable/type +22/+24; 82–87 +26…+36 | enable byte +22, selector halfword +24; 82–87 +26…+36 |
| F4 (GE CAB candidate) | 0x080289AC–0x08028A32; 0x08028E66–0x08028E86 | 0x60019AE0–0x60019B14; 0x60019B48–0x60019B64 | enable/type +38/+40; 82–85 +42…+48; 86–87 read separately at 0x2000123E +2/+4 | enable byte +38, selector halfword +40; 82–87 +42…+52 |
| F5 (GE gate candidate) | 0x08028A36–0x08028A94 | 0x60019B66–0x60019BA6 | enable/type +52/+54; 82–84 +56…+60 | enable byte +54, selector halfword +56; 82–84 +58…+62 |
| F6 (GE EQ candidate) | 0x08028A98–0x08028BA6 | 0x60019BA8–0x60019C22 | enable/type +62/+64; 82–8A +66…+82 | enable byte +64, selector halfword +66; 82–8A +68…+84 |

Offsets in this table are decimal; addresses and wire keys are hexadecimal. TBB tables were resolved as byte offsets multiplied by two, not disassembled as executable instructions. The matching stores establish 28 distinct handled keys (four paired enable/selector headers and 24 individually stored parameters), not 28 verified effect controls.

* For each block the MCU reads a separate enable field and type field: sends wire value zero when disabled, otherwise type + 1. Its companion type-update case suppresses transmission while disabled. The DSP tests the **low seven bits** of the reconstructed value: zero clears its enable byte but leaves its previous selector halfword intact; nonzero sets enable and saves the full 16-bit wire value. Thus a received value such as 0x0080 is also treated as disabled by this handler; it is not evidence that such a type exists. No factory type enumeration or valid selector range established.
* All remaining supported keys store a halfword directly, independently of enable state. The F6:88–8A sender additionally fills the high value byte with the value shifted right 14; the middle byte is the low eight bits of value shifted right 7 (not forcibly limited to seven bits). Do not impose a universal MIDI 7-bit payload constraint or clamp to 0–100. The pre-existing Core decoder matches the receiver's OR-and-truncate construction.
* F4:E1 occurs in the GD32 initialization table, but its indexed path reaches the scheduling tail without a dedicated value load, and the RT1052 F4 dispatcher accepts only 81–87. It is not a verified parameter and must not mutate the observation state.
* GE's bridge currently derives AMP gain/tone/master, gate units and CAB slot selection with assumed scalings. Its EQ handling only flattens the AMP tone settings when disabled, whereas Core has nine separately stored F6 values plus type selection. The receiver evidence proves independent storage, **not** the algorithm, knob names, units, allowed ranges, transfer functions or audible behavior. Do not equate GE's simplified mappings with Core or reuse its dB, ms, percentage, modulo-slot or EQ-flattening conversions without independent evidence (e.g. isolated panel captures or further DSP consumer analysis).

### Compile-only candidate

New core_m1_params.c/.h records an allowlisted F3–F6 diagnostic shadow from the existing stream/queue events. It retains raw 16-bit values, a seen bitmask (unknown versus observed zero), observed enable, and last enabled wire selector with its own validity flag. Disable retains the selector; an initial disable does not invent one. It deliberately adds no effect writes, preset activation, physical I/O, boot handshake, bulk parser, guessed scaling or initial factory defaults. Unknown keys and opaque bulk events are ignored. Contradictory header event metadata or a reported receive/framing fault invalidates the entire shadow and latches a fault. The caller must pass the receiver fault even when no event was produced, and check it before any future use; the diagnostic state is foreground-owned and is not an atomic audio-thread snapshot or a complete preset. No main/ISR integration exists.

Nine C host suites and nine Python tests pass locally. New tests exhaust the sub-ID allowlist, exercise low-seven-bit enable semantics, preserved/unknown selector, zero-vs-unseen, 16-bit EQ values, independent per-block observations, ignored keys/bulk, inconsistent event metadata, transport fault and the actual queue/framer path with header-like bytes embedded in a 1536-byte bulk transfer. Nine Cortex-M7 objects are now included in the partial link; no executable, boot header, stock binary or flash operation.

## M1 follow-up — control semantics and factory MCU validation envelope

Previous revision 87acf0ea591a15e0c18ff5c4d3def98b71508a84 passed [CI run 51298230616](https://github.com/hetyus/OpenDNAfx/actions/runs/51298230616), including all nine C host programs, nine Python tests, nine ARM objects, relocatable layout audit and bootable-output rejection.

### Range evidence from independent preset and settings validation

The GD32 routine at 0x0802C0B8–0x0802C45E validates a 144-byte preset staging area at 0x20003190, using unsigned halfword comparisons. The caller at 0x08026134–0x08026158 copies the validated record to the live preset base 0x2000124A, via the same copy routine at 0x0800818C. This connects its field offsets directly to the UART sender already analyzed. It resets values above a threshold to specific defaults, not necessarily the upper limit. We use only observed acceptance ceilings, not those defaults or the factory preset bytes. The separately stored F4:86/87 fields have independent settings validation at 0x0802FCBC–0x0802FCC8 (live base 0x2000123E). These are firmware-specific MCU validation envelopes, not proof of DSP-safe ranges for arbitrary traffic.

| Wire key(s) | Unsigned import envelope | Evidence |
|---|---|---|
| F3:81 | 0–65 (0 off; type 0–64 + 1) | 0x0802C144–0x0802C15A; DSP ITCM 0x0001A404–0x0001A45C independently checks type-1 <= 64 before selecting model |
| F3:82–87 | 0–100 each | 0x0802C15C–0x0802C1A2 |
| F4:81 | 0–36 | 0x0802C1A4–0x0802C1BA; DSP ITCM 0x000103F2–0x000103FC checks type-1 <= 35 |
| F4:82,83 | 0–4, 0–9 respectively | 0x0802C1BC–0x0802C1DC |
| F4:84,85 | 0–100 each | 0x0802C1E0–0x0802C1F6 |
| F4:86,87 | 0–1 each | 0x0802FCBC–0x0802FCC8; independent encoder wrap at 0x0802936C–0x080293B2 |
| F5:81 | 0–3 | 0x0802C204–0x0802C21A |
| F5:82–84 | 0–100 each | 0x0802C21C–0x0802C23E |
| F6:81 | 0–4 | 0x0802C240–0x0802C256 |
| F6:82–87 | 0–32 each | 0x0802C25A–0x0802C2A4; second input handler 0x0802E1EC–0x0802E21E |
| F6:88–8A | 0–18000 each (import); panel clamps to 60–18000 Hz | 0x0802C2A6–0x0802C2D6; 0x0802E222–0x0802E244; editor 0x080106D8–0x08010898 |

The panel editor's positive minimum for the three frequencies is independently proven; imported values below 60 are not rejected by the upper-bound-only validation. Do not equate these two domains or silently clamp a wire observation. A DSP-disabled selector with nonzero upper bits (e.g. 128) is outside the MCU selector envelope even though the permissive DSP wire handler clears enable. No model-index modulo mapping is justified.

### UI semantics and actual DSP consumers

**AMP:** MCU redraw handlers compare the panel label text via the string-compare routine at 0x0800822E and read the matching live halfword. The DSP ITCM sample-processing routine consumes those same fields; this confirms the AMP identity and all six parameter roles rather than borrowing names from GE assumptions.

| Wire key | UI role | GD32 label comparison / live field offset | DSP consumer |
|---|---|---|---|
| F3:82 | Gain | 0x08020208 / +26 | 0x00001E96–0x00001EBE, 0x000103A6–0x000103B4 |
| F3:83 | Bass | 0x080202AC / +28 | 0x000103CC–0x000103D4 |
| F3:84 | Mid | 0x08020350 / +30 | 0x000103C8–0x000103D4 |
| F3:85 | Treble | 0x080203FA / +32 | 0x000103C4–0x000103D4 |
| F3:86 | Presence | 0x080204A0 / +34 | 0x000103C0–0x000103D4 |
| F3:87 | Master | 0x08020578 / +36 | 0x00001E98–0x00001EC2, 0x000103A6–0x000103B4 |

DSP addresses starting 0x0000 or 0x0001 are ITCM runtime addresses; instructions are read from the private startup copy source beginning at XIP 0x60002760. At ITCM 0x00001E96–0x00001EC2, gain/master are unsigned-converted to float and multiplied by 0.01 (literal 0x3C23D70A); 0x000103A6–0x000103B4 passes these controls into the model processing function 0x00001250. That is an intermediate normalized control, NOT a measured linear audio gain, not the GE gain dB law, and not a model profile index. At 0x000103C0–0x000103D4, the four tone values are arguments to a distinct cascaded coefficient-table filter routine at 0x000010C4. The table-index calculation quantizes 0–100 to 32 positions; the GE linear dB mapping is therefore not verified as Core-equivalent. No proprietary coefficient tables or factory DSP routines are copied or reimplemented.

**CAB:** F4:84 and F4:85 label comparisons at 0x0802062A and 0x0802066C call the display functions 0x0800AFE4 and 0x0800B028 reading +46 and +48: center and distance. F4:82/83 select separate enumerations (0x0800AEC6–0x0800AF2A and 0x0800AF64–0x0800AFCA); their precise acoustic semantics are not yet established. F4:86/87 are left/right CAB routing choices (THRU/ON), not two additional IR slot indices: see GD32 0x0801D7AE–0x0801D806 and 0x08029276–0x0802932C. DSP compares these fields and their cached copies at ITCM 0x00006CDC, 0x00006DF4–0x00006E02 and 0x0001A3E4–0x0001A3FC. Routing in a replacement stereo chain is not implemented.

**Gate:** the MCU selects three types at 0x0801B942–0x0801B968 and 0x0801BA34–0x0801BB08. The display functions 0x0800C4EC, 0x0800C530 and 0x0800C574 read +56/+58/+60, respectively; the label redraw/selection paths at 0x080206C4–0x080207D2 corroborate the type-dependent mapping:

| Wire selector | F5:82 | F5:83 | F5:84 |
|---|---|---|---|
| 1 (noise killer) | Threshold | Not exposed | Not exposed |
| 2 (intelligent reducer) | Sensitivity | Not exposed | Not exposed |
| 3 (noise gate) | Attack | Release | Threshold |

These are panel roles, not proof of dB/ms scaling. GE's fixed threshold/release/depth mapping is wrong for the Core type-3 UI. The DSP sample handler at ITCM 0x0001046E onwards branches by gate type, independently corroborating separate modes. Unexposed values remain in the raw shadow because absence of a UI widget is not proof that the DSP never reads them.

**EQ:** the fourth type (wire selector 4) creates alternating gain/frequency labels at 0x0801B2BC–0x0801B2D8. The corresponding rendering path at 0x0801F4DA–0x0801F5E4 calls frequency displays 0x0800B87C/0x0800B9AC/0x0800BADC, which display the live +78/+80/+82 as integer Hz, and reads gain fields +66/+70/+74 displayed as raw minus 16. Thus custom bands 1/2/3 are F6:82/84/86 (centered UI -16..+16) paired with F6:88/89/8A (60–18000 Hz on panel). The centered number is not yet a confirmed acoustic dB transfer function. The other EQ modes use six stored gain values with different fixed-frequency labels; their full frequency assignment, filter Q and DSP coefficients are outside this revision.

### Compile-only control layer

New core_m1_controls.h/.c adds explicit domain queries for all 28 observed keys; reports missing, outside-import, below-panel-minimum and invalid retained-selector states separately; reads a typed AMP UI view with verified gain/master normalization; gives selector-dependent Gate roles; and reads a typed three-band custom EQ view with signed display gains and Hz values only when the relevant observed fields are complete and in the required ranges. No raw parameter is overwritten or clamped. Disabled groups do not invent type IDs; missing/invalid observations and transport faults prevent use of affected typed views. The AMP view may still describe a disabled group with unknown type. Custom EQ only requires its own visible fields, not the other three fixed-mode fields. These views are diagnostic data, not a transactionally coherent preset, verified audio settings or permission to write any hardware. No original effect coefficients, preset strings/table dumps, stock code or model data are included.

Ten local C host programs and nine Python tests pass. New tests exhaust all supported keys and maximum/maximum+1 values; distinguish malformed DSP-off values from the import envelope, unknown vs retained types, unchanged raw values, gate type dependence, custom EQ 60/18000 Hz and signed UI gain endpoints, missing observations, 59/18001 Hz and fault latching. UBSan and compile-only guard also checked. The ARM target now includes ten objects; the linked replacement firmware, audio chain, atomic preset publication and physical behavior remain unverified. No flash or binary publication.

## M1 follow-up — independent 44.1 kHz three-band diagnostic EQ

Previous revision 7ee7346f1aaab6c1805f3d165bc63107a824ecae passed [CI run 51300758258](https://github.com/hetyus/OpenDNAfx/actions/runs/51300758258), including ten ARM objects, ten C host suites, nine Python tests, layout audit and bootable-output rejection.

### DSP implementation decision

GE's existing chain.c assumes 48000 Hz for parameter conversion and IR resampling, and its tone filters belong to AMP; the stock Core audio initialization instead selects nominal 44100 Hz (still awaiting physical clock measurement). The verified fourth F6 EQ type exposes three centered gain controls and three frequencies. Implement a separate, original three-section peaking filter bank at 44100 Hz, without altering the GE chain or its default targets. No factory algorithm, Q, coefficients, model data or impulse responses are copied; this is a functional, testable replacement approximation, not proof of identical sound.

New core_m1_eq.c/.h:
* Explicit caller-provided experimental dB-per-UI-step and Q policy. Accept (0,1] dB/step, Q 0.5–2; these bounds are engineering choices, not factory evidence. Tests use 1 dB/step and Q=1 for the central response checks. The custom EQ typed view must be complete and valid; unknown/noncustom mode, broken framing/observation, malformed fields or out-of-panel frequencies cannot generate a new plan. A disabled known custom EQ, or zero gain for all three bands, yields exact unity before any transition. Fixed EQ types are not yet implemented.
* Independently generate ordinary normalized peaking biquads (bilinear transform) for 60–18000 Hz. Double-precision sin/cos/pow in control-context preparation only; final float coefficient stability validated against the Schur inequalities using the rounded denominator. Sample loop performs float transposed direct-form II operations with independent per-channel/band delays, no allocation, locks, coefficient calculation, register access or hardware output. It does not enforce a fixed effective block size; 1–64 interleaved stereo frames per call.
* Audio-context-owned preparation/commit split: foreground may prepare a plan, but a future owner must safely publish it and invoke request only at a block boundary. This revision supplies no cross-thread mailbox, ISR or DMA binding. Request validates coefficients and bounds, never overwrites an in-progress different transition, and ignores a repeated identical target. The two banks crossfade linearly over 512 frames (~11.61 ms at 44100 Hz) from existing state to an independent zero-initialized state, including enable/bypass changes. There is no proof that the duration eliminates all clicks or low-frequency settling artifacts; this is a local design choice. Peak transition CPU cost can approach two filter banks (six active sections per channel); not measured on target. No automatic updates on every MCU frame.
* Output stays unclipped float, with peak and count of channel samples above full scale. Input contract is finite normalized samples in [-1,1]. Out-of-contract input or nonfinite output zeroes the whole block and latches a diagnostic fault; no automatic recovery until quiesced initialization. Bad buffer/size arguments do not modify state or output. The EQ module can amplify substantially, especially overlapping boosts, and is **not safe to wire directly to a DAC**; a later chain needs explicit gain staging, output limiting, mute sequencing and validated headroom. Receiver fault must independently invalidate any previously staged plan and mute/stop the future audio path; this standalone EQ is not notified automatically by the receiver.
* Existing source chain.c, codec, SAI, main, bridge, startup and normal GE build unchanged. New object is guarded for M1 compile-only/host only. The partial link permits unresolved math dependencies; final Core executable would require explicit appropriate libm/compiler runtime linking and stack/latency measurement. Do not copy the existing GE LDFLAGS and assume they resolve the new module. No executable image produced.

### Numerical verification (local host, not hardware)

Test core_m1_eq_test.c evaluates 71,764 frequency/gain/Q corner combinations (every integer frequency 60..18000 Hz, gain +/-16 UI, Q 0.5 or 2), plus all 33 gain positions at 60/1000/18000 Hz with the test policy. Every rounded denominator passed the stability check. Actual streaming sine sample RMS results after settling, using 1 dB/step and Q=1.0:

| Center Hz | Requested -16 dB | Measured dB | Requested +16 dB | Measured dB |
|---:|---:|---:|---:|---:|
| 60 | -16 | -16.0000 | +16 | +15.9997 |
| 1000 | -16 | -16.0000 | +16 | +16.0000 |
| 18000 | -16 | -16.0000 | +16 | +16.0000 |

With +16 dB set at 1 kHz, the off-center responses at 125 and 8000 Hz were +0.4084 and +0.3264 dB respectively (regression limit 2 dB), confirming frequency selectivity. These are host measurements of the new filter, not measured stock response or target performance. Regression tolerance is +/-0.15 dB to allow floating-point differences. With three coincident +16 dB bands at 1 kHz, input peak 0.05, the output peak was 12.559 and 7650 individual channel samples exceeded full scale during the 8192-frame test. This intentionally demonstrates insufficient headroom without disguising it via sample clipping.

Other regression tests exercise exact bypass, input/end-state isolation, left-only channel independence, the actual MCU observation-to-view-to-plan path, unknown mode, invalid ranges, NaN/Inf policies and samples, rounded pole and numerator validation, whole-block fault zeroing, fault latching, independent-bank crossfade including exact endpoints, identical-target no-op, busy different-target rejection, partition invariance (1 versus 64 frames) and bypass return. Eleven C host suites and nine Python tests pass locally, and EQ suite passes UBSan. No source other than the two EQ files, test, Makefile and documentation modified; no factory files or binary outputs published, no flash. The independent ARM compile/layout CI is the next check; actual real-time cycle cost and board behavior remain unknown.

## M1 follow-up — linked Gate, Custom EQ and output peak protection

Previous revision 7824929f60975f0aec952f75c4a6f4f6167489c4 passed [CI run 51302269511](https://github.com/hetyus/OpenDNAfx/actions/runs/51302269511), including eleven Cortex-M7 objects, eleven C host suites, nine Python tests, layout audit and bootable-output rejection.

New core_m1_signal.c/.h joins the independently implemented stereo EQ to a stereo-linked gate ahead of it and a stereo-linked sample-peak limiter after it, at the nominal 44100 Hz. It is an offline audio processing candidate, not an implemented SAI/DMA/codec path or flashable firmware.

### Prepared control path and explicit replacement laws

Only F5 wire type 3 (Attack, Release, Threshold at 82/83/84) and F6 wire type 4 (Custom EQ) are accepted when active. The already-verified fields are read from a serialized raw observation and checked against import bounds, missing bits, retained selector validity and EQ panel limits. Explicitly observed zero at 81 is sufficient to bypass that group, including an initial off with unknown prior type; invisible/unseen controls of a disabled effect are not interpreted. 0x0080 is not a valid MCU off value even though the permissive stock DSP handler disables on it. Unknown/missing active controls, unsupported gate types 1/2 or EQ types 1/2/3, and a faulted observation cannot prepare a plan. The gate type-3 parameter labels are proven; the threshold/attack/release physical scaling and algorithm are **not** proven to match the factory.

All gain/time conversion is explicit caller policy. The allowed policy intervals (engineering decisions, not stock data) are threshold endpoints -100..-6 dBFS, attack endpoints 0.25..100 ms, release endpoints 1..2000 ms, detector decay 5..100 ms, hysteresis 1..12 dB, closed linear gain 0..0.1. The endpoints are ordered, and each 0..100 UI value linearly interpolates its range. Threshold converts from dBFS to linear; attack and release are one time constant, not time to fully open/close. The control path computes the sample coefficient 1-exp(-1/(time_seconds * 44100)) outside sample processing. A linked instantaneous-peak detector with exponential decay, open/close hysteresis and smooth attack/release to unity/closed gain avoids separate stereo gates and retains the gain state across live plan updates. No hold, factory detector, or factory tone behavior is claimed. On a confirmed off, gain tends toward unity with a configured attack coefficient; history is not abruptly switched out. Test policy: -60..-20 dBFS, 1..21 ms attack, 10..110 ms release, 5 ms detector decay, 3 dB hysteresis, 0.01 closed gain. These are experimental and may need calibration.

Output uses a separate linear trim 0..1, ceiling 0.1..0.95 normalized digital sample peak and release 10..1000 ms, all caller-selected. There is no interpretation of the factory global master or volume pedal. For each stereo frame, the gain immediately reduces to satisfy ceiling/max(abs(L),abs(R)) if needed; it recovers toward unity with a release time constant otherwise. Both channels receive the same gain. A final small numerical clamp keeps each channel inside the sample ceiling. No lookahead, oversampling or true-peak guarantee; transient distortion, intersample peaks and analog output voltage/acoustic level are not characterized. Output trim or ceiling changes are not smoothed by this revision; a lower ceiling must take effect immediately. The sample ceiling is not a physical hearing/analog safety guarantee.

### Runtime ownership and fault behavior

The signal instance starts digitally muted and requires both a valid prepared plan and a separate explicit arm (host/offline only). Arm fades from silence over 512 frames (~11.61 ms). It is not a hardware unmute instruction. The whole plan is validated before applying: a rejected different EQ target during an existing crossfade (or an invalid plan) leaves all other settings unchanged. There is no queue or cross-thread synchronization yet; control and processing ownership must be serialized, with future safe publication at a block boundary. Unarmed processing returns silence; normalized finite input is required when armed. Invalid data/nonfinite processing latches fault and zeroes the entire block. Explicit core_signal_fault invalidates configuration, disarms, and prevents rearm until a verified fresh session/quiesced reset. Transport loss/unknown preset must be delivered by the caller; a failed preparation alone cannot revoke an already active plan. No automatic hardware mute, acknowledgment, scheduling, preset activation or recovery is implemented.

The path is bounded to 1–64 interleaved stereo frames per call, with no allocation or register/flash access. The existing EQ may still run two filter banks during fade. Time/mapping calculations use libm in plan preparation, and ARM runtime/link cost remains unmeasured; the partial link does not resolve these dependencies for an executable. Existing GE targets and the codec/SAI/main/boot protocol code are unchanged.

### Combined numerical host verification

Using the test policy above, F5 attack/release UI 0, threshold UI 100 (-20 dBFS), output ceiling 0.8 (approximately -1.94 dBFS), release 100 ms:
* Gate opened with gain 0.634973 after 44 frames (~0.998 ms), agreeing with the 1 ms attack law from closed gain 0.01. Linked right-channel excitation opens both channels; a detector-level signal between the close/open thresholds does not toggle the existing state. In the falling step test, the detector crossed the close threshold after 41 frames; following another 441 frames (10 ms), gain was 0.373375, consistent with the chosen release law.
* Linked limiter reduced 1.0/-0.5 input to 0.8/-0.4 without changing the channel ratio. After 4410 low-level samples (100 ms), gain recovered to 0.926424, close to the expected 0.926424.
* Three coincident +16 dB EQ bands at 1 kHz, input peak 0.05, produced internal peak 12.559 FS. Output was bounded at 0.800000 on every processed frame, with 8118 limited frames and 7776 frames whose pre-limiter peaks exceeded ceiling out of 8192. Stereo ratio was preserved within numerical tolerance. This deliberately extreme test shows the output protection works numerically, not that continuous limiting sounds good or that the hardware can safely play it.
* Additional tests exercise import/panel range validation, explicit off with unseen hidden controls, unsupported type rejection, coefficient policy extrema, mute-before-arm, gradual digital arm, gate timing/hysteresis, linked gate/limiter stereo ratio, ungated bypass, actual MCU-to-plan-to-EQ path, combined block-partition invariance (1 vs 64 frames), invalid/busy update transaction, invalid buffer limits, NaN and explicit session-fault silence and no rearm.

Twelve C host programs pass locally with warnings-as-errors, as do nine Python checks and the combined signal suite under UBSan. Compile-only guard rejects a build without the designated macro. The ARM target now includes twelve objects; no stock binary, bootable image, new model assets or flashing. Hardware clock, actual cycle/stack budget and physical mute remain unverified. Next work: connect complete validated control plans and fault notification to a safe block-boundary mailbox; separate gate/EQ diagnostic chain from the actual SAI/codec runtime until hardware gates are met.

## M1 follow-up — UART observation to audio block-boundary session

Previous revision 8923cbb5cff07d3701389f334a515cf672dccdaa passed [CI run 51303745284](https://github.com/hetyus/OpenDNAfx/actions/runs/51303745284), including twelve ARM objects, twelve C host suites, nine Python tests, layout audit and bootable-output rejection.

New core_m1_session.c/.h connects the existing byte queue/framer, raw parameter observations, independent Gate/Custom EQ/limiter preparation and audio owner. It remains an offline diagnostic component, with no board startup, ISR vector, DMA, codec write, TX, or flashable image. A single foreground call polls up to the RX drain budget (32 entries), records at most one complete stream event, and propagates a parser or transport fault even when no event was emitted. UART producer accesses only the embedded RX queue; foreground alone owns raw observations and coefficient preparation; audio owner alone owns signal state. Shared state must be suitably aligned in coherent internal RAM, not copied during use.

### Explicit publication, not factory preset activation

A caller must explicitly establish a coherent observation boundary before requesting publication; neither receipt of an individual header, an empty RX queue, a completed bulk event nor an idle gap is evidence of a complete factory preset. The function additionally checks that there are no queued entries and no partial header or bulk body, before and after preparation. NOT_READY leaves state alone and requires a later retry; it is an instantaneous software check, not assurance that no byte is pending in the physical UART. No factory transaction marker, preset-load rule or snapshot lifetime was inferred. The diagnostic plan covers only the already implemented F5/F6 path (or explicit off) with a caller-provided output policy; F3/F4 and other effects are not rendered. Raw observation alone does not automatically alter audio. Caller must explicitly publish or fault a known-incompatible preset; uncommitted changes do not revoke the previous plan automatically.

A valid plan moves through one SPSC slot with a 32-bit lock-free atomic ready flag. Foreground acquires empty, writes the entire ordinary payload, then releases full; audio acquires full, copies the entire payload to local storage, then releases empty. No concurrent non-atomic read/write of the same slot, busy-wait in production, heap use, or partially visible coefficient set. Busy returns without overwrite; caller must retry if required. A failed validation at an explicitly requested boundary faults the whole session, even if an older plan is already queued. Valid updates are not applied until the start of an audio block and, if armed, until a running EQ crossfade finishes. This deliberately defers the whole new plan including a new, lower requested output ceiling until application; the current plan's ceiling still holds. For an urgent known safety fault use the independent fault path rather than waiting on a new plan. In the 64-frame test a pending plan waited for the remaining 512-frame fade (~11.61 ms), then applied at the following block; a real-time latency bound also requires measured scheduling and block size. While unarmed, a newly consumed plan replaces the muted audio-owned instance without waiting for a fade that cannot progress. No plan consumption or publication implicitly arms. Explicit audio-owner arm is rejected before the first valid consumed plan or while a slot is pending.

### Fault override and limits

Session error is latched via lock-free atomic compare/exchange, and the audio path checks the receiver's atomic error directly before consuming/processing and again after processing. UART loss/overflow therefore does not need foreground polling to digitally silence the next block. Foreground faults (unsupported active selector, incomplete or invalid controls at an explicitly asserted complete boundary, invalid policy) and audio faults (e.g. nonfinite input) likewise revoke the configuration, disarm and zero the entire valid-size block when detected. An independent external fault entry point allows clock/transport/output faults to latch without waiting for slot processing. The foreground invalidates raw observations on its next control call; it does not race with audio-owned state. A pending slot need not be drained once faulted; it cannot rearm or supersede the fault. Only quiesced initialization after a verified fresh boundary clears it. These are digital checks at function boundaries, not a physical mute guarantee: a fault after the final check or an already handed-off DMA buffer cannot be revoked by this component. Future board integration needs explicit output ownership, a hardware mute/stop mechanism, measured ISR/DMA latency, and clock/codec validation. The session introduces no automatic recovery, heartbeat rule, ACK, device write, or flash action.

### Verification

Thirteen host C programs (warnings as errors) and nine Python tests pass locally. The new session regression uses actual encoded five-byte UART headers through the queue, not fabricated control events. Covers explicit snapshot publication, queue/partial-header and 2048-byte bulk blocking, no implicit arm or publish, busy non-overwrite, muted replacement, armed EQ-fade deferral, in-order application, timeout, RX overflow and UART loss without foreground poll, invalid pending-plan override, NaN audio, external fault latching and quiesced reset. The two-thread SPSC stress run delivered 20,000 distinct plans in order with matched trim/ceiling fields, no missing or overwritten plans; separate UBSan and ThreadSanitizer runs of the suite passed on the host. This is not a proof of target ISR timing or arbitrary multi-producer safety. Compile-only guard rejects compilation outside the designated macros. New object included in the partial ARM layout check; final executable, real-time load, hardware fault response and stock sound remain unverified. No stock binary or bootable image is included. Next step: bridge this session to a synthetic block-production/consumption adapter and characterize block scheduling, buffering, output handoff and digital fault boundaries before any live hardware integration.

## M1 follow-up — simulated full-duplex block transport and deadline policy

Previous revision 2d5c145056195512952eddf92b0ccacd84139930 passed [CI run 51305146612](https://github.com/hetyus/OpenDNAfx/actions/runs/51305146612), including thirteen Cortex-M7 objects, thirteen C host suites, nine Python tests, layout audit and bootable-output rejection.

New core_m1_blocks.c/.h is a CPU-copy **simulation** of a future full-duplex audio transport, not an actual DMA implementation. In particular, the verified stock SAI1 leader handler reads four input slots and writes the same output pair to both interfaces (ITCM 0x101CA–0x10216); use of eDMA by the factory is not established by that evidence. The previous muted SAI diagnostic stays untouched. This candidate does not bind IRQs, configure DMA mux/channels/TCDs, select hardware pins, access any register, allocate external RAM, or write a codec.

### Wire model and ownership

Each synthetic frame represents two signed 32-bit slots from each of SAI1 and SAI2; 64 frames form one 1024-byte wire block. The two logical DSP input channels are selected explicitly by the caller from four slot indices (repeating a slot is intentional mono). No default mapping or physical L/R, instrument/auxiliary routing, alignment, sample timing or codec resolution is assumed. The signed Q1.31 input normalization is based on the observed primary input conversion (ITCM 0x10234–0x10244), used here uniformly as a replacement wire-model assumption. Binary32 can round the positive maximum to +1.0; the conversion supports both endpoints, with binary32 precision, not bit-exact 32-bit bypass. The processed output is converted back by truncation toward zero with explicit saturation at the signed endpoints, checking finite range before conversion. Each of the two serial interfaces receives an identical pair, reflecting the observed output topology. No physical output level or mastering quality (dither/true peaks) is claimed.

One transport owner (simulated DMA boundary) exchanges a complete aligned capture block for the previous capture's processed block. One audio owner independently processes at most one capture per call using the existing session, including explicit plan consumption and arm. Separate single-slot RX and TX mailboxes use lock-free 32-bit atomic ready flags with release/acquire ownership. RX payload is reclaimed only after the worker extracts its selected inputs; TX is reclaimed only after the transport copies the result. No production spin, lock, heap or DSP computation on the exchange owner. The 64-frame choice matches the existing processing limit and is not evidence of stock block size. At 44100 Hz the interval is 64/44100 = 1.451247 ms; a capture completed at boundary N must be ready for playback selection at N+1. Startup's first exchange returns zeros; the next exchange outputs the prior result, which may still be muted. The modeled capture-start to corresponding playback-start offset is two blocks (2.902494 ms), excluding converter/FIFO latency and future hardware buffering. These are schedule arithmetic, not measured target latency.

The transport checks strictly successive modulo-2^32 sequence IDs, including wrap, and requires the previous complete output by the next boundary (also requires prior RX reclaimed). Missing result, unconsumed input, duplicate, skipped or wrong output sequence latches a failure; the entire requested output block is zeroed and session is faulted. It never waits, repeats old audio, overwrites an owned slot or automatically restarts after fault. A detected UART/session fault suppresses a previously prepared output at handoff even if foreground has not polled. The worker and transport check faults at entry and before/after publishing data; a fault arriving after the final check or previously released output cannot be revoked. Only a quiesced new session and transport init clears the failure. No call means no deadline observation: actual missed/stalled IRQ or clock requires independent external watchdog/stop and physical mute. The audio path remains explicitly offline; automatic codec unmute is not provided.

Ordinary host ABI reports 2096 bytes for transport state (two 1024-byte payloads plus metadata, excluding existing session and caller buffers) and the worker owns a 512-byte stereo float work array; actual ARM stack high-water remains unmeasured. This is a separate CPU-coherent structure, **not** an allocated DMA memory region. Future real DMA must establish bus-accessible memory (do not assume DTCM is suitable), cache-line placement, ownership/cache maintenance and TCD transfer geometry, and validate both interfaces' clocks/alignment before integrating. The current relocatable section audit does not allocate instances or establish their eventual placement or bounded IRQ latency.

### Verification

Fourteen host C suites and nine Python tests pass locally. Simulated exchange tests cover explicit slot routing across the two interfaces, mirrored output, positive/negative Q1.31 extremes and linked digital ceiling, startup zeros, no implicit arm, sequence wrap, exactly one-block result deferral, missing worker and missing result after RX claim (injected stalled state), duplicate/skipped/wrong metadata, invalid argument, UART fault without foreground poll, external fault, no rearm after fault, and explicit mono. The active Gate/three boosted EQ sections/limiter run exercised 32 EQ transitions over 256 blocks with a synthetic 1 kHz sine, 1932 frames reaching the 0.8 digital ceiling in the delivered output; every sample remained bounded and both serial pairs matched. The separate concurrent transport/worker stress run exchanged 20,000 distinct blocks (1,280,000 stereo frames) with exact sample identity for representable bypass values, no loss, overwrite or reordered block. The test deliberately waits for the worker before advancing the synthetic transport boundary; it demonstrates ownership/order, not actual deadline performance. UBSan (including float-cast-overflow), ThreadSanitizer and the compile-only guard also pass. The new unit is included in ARM compile-only/relocatable audit; no bootable firmware, stock binary, physical test or flash. Next work: explicit timing/stack budget and actual board-side IRQ/FIFO versus eDMA feasibility, without enabling either.

## M1 follow-up — cycle instrumentation, CPU memory reservation and stack audit

Previous revision 0fc0409f2682d63d1d288a0bb5bbf12b3c853e47 passed [CI run 51308319064](https://github.com/hetyus/OpenDNAfx/actions/runs/51308319064), including fourteen ARM objects, fourteen C host suites, nine Python tests, layout audit and bootable-output rejection.

### Proposed real-time budget (not an execution measurement)

The stock CPU clock tree was statically identified above as nominal 600 MHz. Using that nominal value and the chosen 64-frame/44100 Hz processing window, floor(600000000*64/44100) = 870748 CPU cycles per block (1.451247 ms). As an explicit trial policy, assign 100 per mille to boundary exchange (87074 cycles, ~145.12 us), 650 per mille to DSP worker (565986 cycles, ~943.31 us), and leave 217688 cycles (~362.81 us) for other work/scheduling/interference. These are engineering allocations, not profiled usage or proof that the chain fits. Recompute from independently measured stable CPU clock; the meter does not derive it from a nominal PLL setting.

New core_m1_timing.c/.h computes the integer cycle budget once, and records unsigned wrap-aware elapsed cycles, count, min, max and saturating total, with an explicit limit. Zero or ambiguous >=2^31 cycle intervals fault; a single wrap of a verified advancing counter is supported. A stopped counter during a nonzero interval, rate change or multiple wraps cannot be recognized solely from two readings. The user of the meter must verify a stable, progressing CPU-cycle source; a future DWT cycle-counter adapter would need independent validation and enable sequencing. No DWT/CoreDebug, peripheral or clock register is accessed here.

Optional timing is configured only with the block transport quiescent and before its first exchange. Each owner has its own meter; reading its fields from the other owner requires quiescence. The callback must be bounded and safe across the two contexts. The transport measures the body including playback copy and new RX copy, and checks its limit **before publishing RX**; on failure it zeros even an already copied nonzero playback block, latches CORE_BLOCK_ERROR_TIMING, and faults the session. The worker measures input conversion, session processing and wire output conversion, checking **before publishing TX**; a late result cannot become a new valid handoff. Both ranges exclude some entry/final checks, the final atomic publication and meter overhead after the second observation. Waiting time before either owner runs, external IRQ work/cache effects beyond the measured interval, actual boundary cadence and physical stop latency are not established by this instrumentation. Existing sequence/deadline guards remain mandatory. No hardware unmute, watchdog or reset is implemented.

### Section and stack budget

The previous relocatable audit only counted function code and already-declared globals. New compile-only core_m1_budget.c explicitly reserves a diagnostic CPU-state model in BSS: a session, block transport including both meters, a capture and playback buffer, muted codec/SAI and I2C diagnostic state and observation storage. The nine objects are 32-byte-aligned for budgeting; their raw sizes plus conservative alignment allowance must fit 16 KiB, and the original 320 KiB DTCM envelope with separate 16 KiB stack reserve still applies. These are deliberately **unused reservation symbols in the audit**, not a runtime allocation, DMA-capable region or final placement. The ARM CI prints the actual symbol sizes. Required bus-accessible DMA buffers, stacks of future contexts, new effects and runtime libraries are not yet modeled.

The ARM-only compile path now adds -fstack-usage and clears old reports. check_core_stack.py requires fresh nonempty reports for every code-producing unit, accepts bounded static/dynamic usage only, rejects any individual reported frame above 2048 bytes, and caps the conservative sum of all emitted frames in ten relevant units (including control preparation) at 8192 bytes. This sum deliberately includes mutually exclusive functions and is only a project-code budget check; it is not a call graph, recursion proof, library/callback bound, ISR exception/context stack analysis or physical stack high-water measurement. The budget-only BSS unit has no functions. Five negative/positive parser tests exercise missing/empty reports, invalid format, unbounded and oversized frames, and aggregate overflow. Keep the 16 KiB provisional stack reserve until target tests, complete runtime linking and nested IRQ analysis justify it.

### IRQ versus DMA feasibility and next hardware gate

At 44100 frames/s and two 32-bit words per interface/direction, each FIFO transfers 88200 words/s (352800 B/s). Both SAI ports in both directions together move a nominal 1,411,200 B/s of wire data. With the verified 32-word FIFO depth, an entire empty-to-full (or full-to-empty) span is only 16 stereo frames or ~362.8 us, before watermark, service latency and synchronization margins. Consequently a 64-frame block period (~1451 us) cannot itself be used as the FIFO service interval. An interrupt-driven path needs separately bounded FIFO service (8 frames per invocation in the existing muted diagnostic, corresponding to ~181.4 us of data at this rate; actual IRQ cadence depends on watermark and occupancy), or separately validated full-duplex DMA scheduling. Stock evidence establishes a shared SAI1 leader service, not an eDMA binding. Do not copy GE's independent paths or invent DMA mux request IDs. Initial hardware-oriented work must preserve paired four-slot capture and mirrored TX, verify IRQ and FIFO alignment, then evaluate measured occupancy and cycle budget. An eDMA candidate needs per-port/per-direction request/transfer geometry, bus-visible buffers with cache-line ownership, synchronized completion and overrun/underrun stop paths. None is enabled or asserted to work; no DMA registers, TCDs, NVIC setup, analog mute or bootable image are created.

### Verification

Fifteen C host suites and fourteen Python tests pass locally. Simulated counter tests verify numerical budget, invalid clock/allocation, wrap, equality at limit, one-cycle overrun, stopped/backward counter, sticky fault and saturated statistics. Timed transport tests verify normal operation, worker overrun before TX publication, exchange overrun before RX publication and suppression of a previously nonzero output, invalid budget and stopped counter with zero output. UBSan (including float-cast-overflow) and the existing concurrent block regression under ThreadSanitizer pass. A local host-only -fstack-usage check on the fourteen available functional units (excluding main.c) reported largest frame 576 B and relevant-frame sum 2880 B; those are not ARM values. The actual ARM compiler report and relocatable reservation audit are checked in CI. No hardware execution, factory binary, flash or claim of real-time performance.

## M1 follow-up — muted paired SAI IRQ adapter to the block transport

Previous revision ec878437ddd44a2b09487611b18b02edf4c7fdb7 passed [CI run 51309774926](https://github.com/hetyus/OpenDNAfx/actions/runs/51309774926), including sixteen ARM objects and fifteen C/fourteen Python host tests. ARM GCC 13.2.1 reported estimated XIP 17160 B, BSS 7144 B (including CPU reservations), largest reported frame 544 B in core_blocks_work and audio-related frame sum 2132 B. These are compiler/relocatable figures, not an actual runtime link, stack high-water or execution measurement.

### Implementation

The proven stock topology is SAI1 leader service of both interfaces, SAI2 peer error service (see ITCM 0x101CA–0x10216 and 0x10FA8–0x10FC0). Extend the existing zero-TX SAI diagnostic with an optional batch result containing all four captured raw words per frame (up to eight complete frames); count remains zero unless the entire service passes its final FIFO/sync flag check. The original service is retained as a wrapper with no batch. No change to the register reads/writes or the one-pair, shared zero-TX behavior; no partial pair consumption. The batch is not a new claim of physical alignment; that remains an independent precondition. Peer error handling and immediate mask of IRQ56/57 on fault remain unchanged. The new owner-only abort masks both if armed, without clearing peripheral status or changing the clocks.

core_m1_sai_bridge.c/.h owns that SAI diagnostic and two CPU-side wire buffers. It explicitly requires external mute, exclusive ownership, clocks and frame alignment certified by the caller at arm and each service call. Init/arm write no registers or enable interrupts; all functions remain compile-only/host-only guarded. After a successful FIFO service, the bridge converts the raw words into signed Q1.31 with explicit two's-complement interpretation, including signed extremes, and accumulates the ordered four-slot frames. On a completed 64-frame block it calls core_blocks_exchange with the correct modulo-2^32 sequence; any remaining frames in the same eight-frame batch begin the following block. The independent worker may process it via the existing session; it is not called in the IRQ owner. Both received interfaces are retained until the worker uses its explicit slot-selection policy.

**Every SAI TX register write is still zero**, regardless of computed DSP output. The exchange's playback block is stored only in the bridge's discard buffer, not connected to either SAI. This is intentionally a muted ADC/transport diagnostic path, not passthrough or an audible firmware. The prior block transport must still meet its exchange/worker limits even though the results are discarded. No actual vector table, NVIC enable, IOMUX, clock setup, eDMA, codec enable/unmute, bootloader or flash change. No new claim of stock effect behavior.

The bridge provides a snapshot for the existing muted codec coordinator using real service counters, caller timestamp and explicitly supplied owner/alignment observations, with an error indication if either bridge/SAI or the underlying block/session has faulted. Snapshot must be serialized with the IRQ owner in a short caller-owned critical section or quiesced context; never hold that exclusion during codec I2C. It does not infer mute, physical identity or measured clocks, nor call codec I2C itself. Before arming, physical identity, supplies/PDN, mute, audio clock and SAI conditions must be established through the existing independent hardware gates. The codec supervisor still requires post-settle RX/TX progress.

### Fault and timing limits

SAI FIFO/sync/pointer/peer IRQ faults, invalidated preconditions, UART/session errors, missing worker responses or timing failures discard any partial capture and latch terminal failure. When armed, mask both IRQs exactly once (or retain an earlier mask from SAI service); never clear unrelated interrupts or automatically restart. A late SAI flag means that batch is never delivered; the bridge does not create a complete block from bad/partial data. A fault after an already published block cannot revoke it, but the block/session error prevents subsequent valid DSP result use, and hardware TX remains zero. Optional injected CPU-cycle meter can bound the entire bridge service body, including a block exchange; it is independent of the worker/exchange sub-meters and must be configured before arm with an independently verified counter and justified limit. Its check occurs after the body, so a late IRQ can already have published a capture; it then faults the session. No missed-interrupt watchdog, analog mute assertion or physical clock stop is provided. If two handlers can preempt one another, they must be serialized by the eventual platform; this code assumes single non-reentrant IRQ ownership.

This is still not a sustainable hardware timing proof. The one-pair TX fill on leader warning/request is the existing muted diagnostic policy, not a bulk fill algorithm. The IRQ service must run often enough for both TX and RX, independently of the 64-frame aggregation window. The host trace deliberately submits variable RX batches and requests one TX pair per simulated service call; it does not emulate equal continuous rates, actual FIFO thresholds, SAI clocks, NVIC priority or physical sample alignment. Before real hardware execution, verify the existing 32-word FIFO geometry/thresholds, occupancy and IRQ response against both interfaces, physical mute, counter setup, and backup/recovery. The unmeasured time for the boundary CPU copies in IRQ context may require further reduction or staged foreground transfer. The RAM audit reserves the bridge itself (which contains the prior two boundary buffers and SAI state) in place of the earlier independent reservation symbols; the stack audit now also sums the SAI/bridge units. These remain CPU-side, unused audit reservations, not DMA memory placements.

### Verification

Sixteen local C suites and fourteen Python tests pass. New SAI bridge test models 6-bit FIFO pointer wrap and actual dequeue/enqueue accounting, four independently identified raw slots, signed endpoints, partial peer pairs that are not consumed, bounded drainage of a full 32-word FIFO over two calls, no pre-arm register access, peer errors, late FIFO fault at the last frame of an incomplete block, missing worker, UART fault without foreground poll, loss of a precondition, snapshot/error propagation and optional simulated IRQ timing. The 200-block ordered trace uses 2846 uneven RX bursts, 12800 complete four-word frames (51200 raw RX words), and 11384 TX writes verified to be zero, even when the discard buffer contains nonzero computed PCM. Sequence wrap and residual frames are checked, including the independent worker's exact selected-slot output after arm fade. UBSan and compile-only guard also pass. No stock code/assets/binary, bootable image, hardware execution or flash published. Next step: combine this snapshot and muted IRQ adapter with the staged codec/hardware supervisor, then prepare a reviewed boot/recovery gate; do not activate a physical codec or issue a ready ACK without the verified prerequisites.

## M1 follow-up — unified muted codec/SAI/DSP startup supervisor

Previous revision e0fc053e88afa1f2552a8f44f3f121592582df95 passed [CI run 51312512027](https://github.com/hetyus/OpenDNAfx/actions/runs/51312512027), including seventeen ARM objects, sixteen C/fourteen Python host tests. ARM relocatable report: estimated XIP 18360 B, BSS 7208 B, biggest frame 544 B (worker), SAI bridge frame 176 B, relevant project frame sum 2460 B. These are compiler/relocatable values only, not a physical timing/stack measurement.

### Explicit startup and diagnostic capture qualification

New core_m1_supervisor.c/.h joins the existing muted codec/audio coordinator with the paired-SAI bridge and block/session fault path. It is an offline/compile-only orchestrator, not a board bring-up or firmware entry point. Foreground exclusively owns codec I2C and the supervisor, while the independent SAI IRQ owner produces capture blocks and the audio worker consumes them. Init requires an externally verified fresh reset plus quiesced initialized bridge/session/transport; it calls no callbacks, changes no hardware and cannot activate any interrupt or peripheral. An invalid init is terminal for this supervisor, not a procedure for stopping an already active unrelated bridge.

The sequence is:
1. WAIT_RESET: require independent physical identity, external mute, supplies and PDN timing; no codec I/O while these are missing. Check the existing codec reset configuration and request only the soft-mute write (0x14 = 0x3A).
2. WAIT_ARM: still no ADC power. With verified clocks, mute, supplies/PDN, SAI exclusive owner and frame alignment, allow an explicit simulated bridge arm. No NVIC enable or clock programming is done here.
3. WAIT_ZERO: allow independent verification of zero TX after arm without interpreting the arm itself as proof. Caller must obtain and supply that observation within the provisional 10 ms foreground window; otherwise latch failure. No ADC-power write in this phase.
4. TRACK: hand coherent snapshots to the existing coordinator. First zero-verified observation is only the TX counter baseline; require subsequent TX progress before ADC-only power write (0x00 = 0x31), wait the existing 30 ms settle guard and recheck the codec profile, then establish a new post-settle capture baseline. Both RX and TX must progress. The two allowed writes are the same muted diagnostic values as before; no DAC-power/unmute path or MCU READY/ACK.
5. CAPTURE: additionally require three completed capture boundaries after the post-settle baseline. The first could contain pre-baseline data, the second is a complete post-baseline block, the third successful exchange implies the previous full block was processed. This is conservative proof of the modeled complete-block path, not physical channel identity, actual sample rate or audio quality. The existing session may remain unarmed and digitally silent throughout. Continue checking both pair and full-block progress after capture qualification. Complete-block stall after baseline is independently limited to a provisional 10 ms of observed time, even if pairs trickle in.

Codec access is wrapped by a further exact allowlist (address 0x11 and only the two muted writes) and guarded against shared atomic block/session error before and after each individual callback. The foreground obtains a snapshot (including completed-block counter and timestamp), arms only in the proper phase, or stops under a short caller-provided exclusion/restore pair; no I2C callbacks inside that section. The supplied monotonic now_ms must be bounded and nonblocking. State and callbacks must not be copied/reinitialized live. The implementation uses the existing block/session error propagation even if the foreground has not consumed the UART fault. It checks I2C step elapsed time before/after each callback and after the entire step, so an observed 10 ms or larger gap prevents further writes. This is an observation after a callback, not a hardware transaction-cancellation/watchdog guarantee; an in-flight write cannot be undone. The external mute must be physically reliable independently of this software. Conditions are caller-supplied observations, not live automatic detection, and the foreground steps themselves must be scheduled. No code hardwires critical sections, clock source, IRQ vector or actual codec access.

Invalid or lost conditions after startup, zero-TX timeout, codec read/readback or I/O error, a slow codec step, failed pair/block progress, SAI fault, UART/session fault, external abort or invalid counter progression latch terminal failure. A stopped bridge masks both SAI IRQs once if armed and faults the session without overwriting existing causes; no more codec writes, restart, READY or unmute. The candidate does not clear peripheral flags, power off the codec or assert physical mute on failure; externally owned stop/reset and verified mute remain necessary. The RAM reservation replaces the standalone audio diagnostic with the supervisor containing it, and the stack audit includes supervisor/codec/audio diagnostic units.

### Verification

Seventeen host C suites and fourteen Python tests pass. The new test invokes the actual codec profile state machine, SAI bridge, block transport and unarmed session with fake codec/MMIO and interchangeable critical-section callbacks. It asserts no I2C within exclusion, no early reads/writes before the identity/PDN gates, no ADC enable until independently supplied zero-TX evidence plus subsequent TX progress, no pre-settle success, and complete post-settle block evidence. Normal trace reached muted capture qualification with 25 delivered blocks, 6512 captured raw words, 888 TX words (every one zero) and exactly two allowlisted codec writes. The synthetic time/IRQ trace is not a continuous hardware timing model. Fault tests cover early arm, zero-TX timeout, no TX progress, lost mute, I2C error, RX loss injected during a codec callback (prevents further access/ADC power), slow read before ADC power, FIFO error, block progress stall despite continued pair progress, time wrap and terminal external stop. UBSan with cast-overflow, compile-only guard and local compiler-frame audit pass. No physical device or gyári file used in the test. Actual ARM audit is in CI.

### Next milestone: initial hardware test gate

The software-only muted supervisor milestone does not authorize hardware execution. A first diagnostic image still needs a reviewed Core-specific reset/startup and interrupt configuration, tested stack/clock/codec preconditions and a demonstrable recovery path **before any flash write**. The private .hb update package is not a full external-flash backup; retain it privately, establish the exact device/module revision, read-only identify accessible debug/recovery interface, and obtain a verified complete backup or another proven non-destructive recovery route. Do not select GE150 OTA offsets or reuse GE boot headers; earlier evidence shows overlap with Core. A volatile/read-only test route, if independently available, is preferable to a first flash attempt. No boot image, flash commands, stock content, recovery-interface claim or hardware action in this change.
