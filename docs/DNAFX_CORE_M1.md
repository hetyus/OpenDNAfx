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
| Additional control bus | 0x6001D070 configures AD_B1_00/01 ALT3 + SION (pads 0xD8B0), LPI2C1 (0x403F0000), nominal 200 kHz; 0x6001D274 writes register/data pairs to I2C address 0x22 | Not implemented in GE main.c. Stock device at address 0x22 not yet physically identified; no blind register replay. Blocking audio bring-up. |

## SAI

Pinmux writes at 0x6000557C–0x60005606 match main.c: ALT3+SION (0x13), pad 0x10B0, selectors identical. SAI1 MCLK SD_B1_03, RX AD_B1_12, TX AD_B1_13, BCLK AD_B1_14, SYNC AD_B1_15. SAI2 MCLK AD_B0_10, RX AD_B0_08, TX AD_B0_09, BCLK AD_B0_05, SYNC AD_B0_04.

Stock boot calls SAI2 init with argument 0 at 0x6001C964–0x6001C966 (GPR1 bit20 clear, slave), then SAI1 init at 0x6001C972 (GPR1 bit19 set, master). Both configure 44100 Hz and 32-bit words. SAI2 init 0x60013E20–0x60013F42 programs PLL4 from ITCM 0x1D5FC: div=28, post=1, numerator=28, denominator=125 (677.376 MHz); root /60. SAI1 init 0x6001D100–0x6001D232 programs PLL4 from ITCM 0x1D7B4: div=30, post=1, numerator=66, denominator=625 (722.5344 MHz); root /64 = 11.2896 MHz, nominal BCLK 2.8224 MHz. Note *shared PLL*: SAI2 slave external clock, not a simultaneous separate PLL. GE passthrough PLL/routing matches final startup settings; GE NAM mode changes to 48 kHz, not an M1 stock-compatible default.

**Important:** E0 83 invokes SAI1 reconfiguration (0x60019DF4–0x60019E40 -> 0x60013CD4): last byte zero selects master; nonzero slave. It sets PLL4 to 677.376 MHz and SAI1 root /60, modifies MCLK direction and reinitializes SAI. ACK-only in bridge.c is NOT equivalent. Clock switching and actual I2S register details must be validated before runtime use.

## MCU–DSP protocol

LPUART5 base 0x40194000. Init at 0x6000B82C–0x6000B918 clears CCM UART mux and divider (/1 PLL3/6, 80 MHz), B1_12/13 ALT1, selectors 0x54C/548=1, pad 0x10B0. Call 0x6001C976–0x6001C97A explicitly requests **115200**. Driver 0x6000BA04 searches OSR 4–32 and divisor, no parity, one stop, TX/RX enabled. Stock RX IRQ at 0x6000B7E8, reads DATA then queues byte. GE fixed OSR16/SBR43 has +0.94% error; candidate Core OSR5/SBR139 with BOTHEDGE (115107.9 baud, -0.08%).

DSP parser 0x60019728–0x60019EAC consumes 5 bytes, checks bit7 in first and second byte; calculates 16-bit value from ((d2 & 3)<<14) | (d3<<7) | d4. Dispatch accepts E0/E2/E3/E4/F0/F1/F3–FB, ignores E1/E5–EF/F2. Parameter semantics remain To Do: F3 and F4 have 0x81..0x87, but equivalence to GE amp/cab control mapping is not proved.

* Boot ready AA AA 00 00: exactly constructed at 0x60013FEC–0x60014000 and called after UART init at 0x6001C980.
* FB 86: dispatch at 0x60019DAE (case 0x86 -> 0x60019DF0) stores decoded value to state; not a direct ready reply. Whether later processing repeats ready and whether Core GD32 polls like GE150 is still open. The GD32-side timeout threshold is now independently confirmed (see below); the FB 86 polling cadence is not.
* E0 83: four-byte E0 84 00 00 sent at 0x60019E28–0x60019E40, after SAI change (above).
* FE EF bulk: flag 0 = header; flag 1 type 1 = 2048 payload bytes, type 2 = 1536 (0x600197F0–0x60019896); slots 0..10. Type 2 uses 512 signed 24-bit values in three 512-byte planes (0x600199CC–0x60019A06); type 1 processes four byte planes (0x60019900–0x60019976). Type-1 semantics unverified.
* Other outbound messages: AA 55 FF 00 (0x60013F8C), AA 66 state 00, E2 state 00 00, E1 98 00 00 and FA 8A/8B/9A. Do not send custom E5/E6/E7/E8 meter/version frames to stock Core without verifying GD32 expectations.

## M1 implementation gates

- `make -C firmware core-m1-check` builds **objects only**, no boot header required, no ELF/BIN/OTA production. Compile-time target forces 44.1 kHz passthrough, RTT-only diagnostics, no stock MCU replacement. The profile is not runtime-approved; no bridge/OTA linked.
- Host-side protocol tests cover decoding and bulk size checks; parser is offline only (not connected to UART). E0 83 classification intentionally does not generate an ACK.
- Before linking runnable M1: establish I2C device identity and startup, finish MCU-side TX/RX analysis, implement safe dynamic SAI transition and verified handshake, establish Core-specific QSPI restore procedure and DCD, verify physical test points. Disable all flash writes. First target should be passive logging / muted diagnostic, then passthrough; NAM later after sample-rate handling.

## GD32-side cross-check (Core image loaded at 0x08008000)

- USART1 base 0x40013800 and 115200 baud explicitly passed at 0x08023770–0x08023790; configuration words are zero for parity/stop/word-length plus TX/RX mode 0x0C. RXNE IRQ enabled at 0x080237B8–0x080237C0. This confirms both endpoints, not just the DSP.
- RX handler at 0x08029FA0 accumulates four bytes; dispatch at 0x08029FDE. AA AA at 0x0802A0AE–0x0802A0BE sets ready flag at 0x20000010. AA 66 stores its third byte (0x0802A014–0x0802A01C). AA 55 with third byte FF and E1 98, E2, E3, FA 8A/8B/9A also have handlers. No explicit E0 84 case in this RX dispatch; absence here does not prove it cannot be consumed elsewhere.
- Startup gate 0x0802846C–0x080284A2 reads ready flag and compares a 16-bit counter at 0x200009BC against 5000. If the threshold is exceeded, writes AIRCR SYSRESETREQ. Counter timebase still needs tracing; do not describe it as exactly 5 seconds until proved. With ready and counter in range, code clears flag/counter and sends an initial parameter sequence from 0x080284A4–0x080284F6. The table at 0x08065224 has 138 block/parameter pairs, including FB 80–84 but not FB 86. This is strong evidence boot ready must be delivered, not a reason to synthesize a periodic reply without further analysis.

## Verification performed

- Host C compile with warnings-as-errors and all 12 assertions in `make -C firmware core-m1-host-test`: PASS.
- Host GCC syntax checks of main.c in GE passthrough, GE NAM and Core M1 configurations: PASS (host syntax only, not ARM code generation).
- `make -n core-m1-check`: correct two object-only command lines. Actual ARM build blocked by missing arm-none-eabi-gcc in analysis environment (exit 127). No firmware linked or flashed.
- Source modifications are conditional on OPEN_DNAFX_CORE; normal GE targets remain unchanged. Core candidate sets RTT-only diagnostics, stock-like GPIO initial levels and input pin, 200 ms final reset wait, improved UART divider. No claim that these are sufficient for working hardware.
