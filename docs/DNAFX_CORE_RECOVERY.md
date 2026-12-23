# DNAfx GiT Core M1 — recovery gate (offline only)

The preceding muted-supervisor milestone (bcc3e7b338eb51c7d1bba7d062aee3c223854e44,
[CI #20](https://github.com/hetyus/OpenDNAfx/actions/runs/51313957960))
passed 18 ARM object builds, 17 C host suites and 14 Python tests.
See [M1 engineering log](DNAFX_CORE_M1.md). This recovery follow-up changes
no target firmware and generates no bootable output.

## Evidence from the private v1.0.0 update

| Field | Observation | Limitation |
| --- | --- | --- |
| DSP update region | 0xBEE00 bytes (781824) | Not a raw full-flash dump |
| FlexSPI A1 configured capacity | 0x400000 (4194304 bytes) | Not a physical chip identification |
| Remaining nominal address range | 0xBEE00–0x3FFFFF (3412480 bytes) | Contents unknown; must not presume erased or unused |
| IVT entry / vector table | 0x60002000 | Static package only |
| Vector MSP / reset | 0x20050000 / 0x600024D1 | Static package only |
| DCD / SEMC BR0 | 1072 bytes / 32 MiB at 0x80000000 | No physical initialization verified |
| Boot Data length | 0x1F7FFFFF | Not a safe flash length; exceeds declared capacity |
| GD32 internal boot area | Absent from the update | Not a complete MCU recovery copy |

The GE150 profile region starts inside the known Core DSP image (0x80000):
never use GE flash offsets or updater assumptions. The private stock region
passes the new metadata/vector profile check. No stock bytes are placed in
this repository.

## Offline checker

After a separately reviewed **read-only** acquisition of the full DSP flash
twice, using confirmed physical geometry and a known device connection:

```text
python tools/check_core_backup.py read_a.bin read_b.bin --reference private_core_dsp.bin
```

The reference is the user's locally extracted v1.0.0 DSP region (exactly
0xBEE00 bytes), **not the .hb file**. Neither the two raw reads nor that
reference should be uploaded to the repository or CI. The checker reads
only local files and never contacts a device or creates output files.

- Requires three distinct regular files, two of exactly 4 MiB and one of
  exactly the expected update length. Rejects aliases/hardlinks.
- Compares the entire raw pair byte for byte and reports local SHA-256;
  separately compares the known update interval with the private reference.
  On mismatch reports first and last differing offsets (not byte contents).
- Reuses the strict FCB/IVT/DCD metadata parser and adds the expected
  profile/geometry, DTCM initial stack and XIP Thumb-reset bounds checks.
  The oversized Boot Data length is retained as a warning, not treated
  as a reason to read or program a larger region.
- A uniformly filled remainder is ambiguous: a padded package may masquerade
  as a full dump, although an actually erased tail is possible too.
  Either way it blocks this conservative check pending acquisition review.
  A nonuniform tail does not prove acquisition provenance either.
- Exit 0: OFFLINE_CONSISTENT_ONLY; 1: BLOCKED (inconsistent evidence);
  2: BLOCKED (invalid input/reference or I/O error). No result grants flash
  permission, demonstrates independent reads, verifies physical capacity
  or proves successful restoration. A legitimate different device revision
  or altered update region may fail; investigate rather than forcing equality.

Ten synthetic tests cover identical data, full-range mismatch, changed update
prefix, uniform padding, wrong sizes, aliases, malformed profile/vectors,
invalid raw headers and nonregular inputs. The existing fourteen Python
tests are also run. A separate local-only trial using the private reference
and two *artificially padded* files was rejected; those files were deleted.
This does not constitute a real acquisition.

## Remaining hardware gate

1. Confirm the exact board/module revision and flash part markings; identify
   the actual accessible debug/recovery interface, pin mapping and voltage.
   Neither a USB connection nor the .hb updater proves it can read raw flash,
   re-enter recovery after failure or perform a complete restore.
2. Establish documented non-destructive access first. Do not select any
   erase/unlock, program, security/fuse operation or run an unreviewed loader.
   If a port cannot be identified safely, stop.
3. Independently acquire and verify both full raw DSP reads; preserve
   provenance (device identification, tool/version, method, range and log),
   store copies privately in separate locations. Investigate every difference
   rather than filling gaps from the update. Keep the GD32 unmodified;
   separately establish its recovery path before any contemplated MCU write.
4. Review the recovery method and its limitations before any flash operation.
   Prefer separately verified volatile diagnostic execution if available.
   Offline checks are not a restoration test.
5. The compile-only supervisor is not a runnable target image. A Core-specific
   startup/IRQ, RAM/cache policy, independently verified physical mute and
   measured clock/codec/SAI conditions still precede first execution.

## Photographic evidence and next bench step (2026-12-23)

Re-examination of the owner's two existing board photographs, without electrical
access, confirms or narrows the following candidates. Photos remain private.

| Location | Photograph observation | Unresolved |
| --- | --- | --- |
| Green main PCB, near GD32F303RET6 (U8) | Four unpopulated holes labelled 3V3, GND, SWDIO, SWCLK | Continuity, voltage, access protection, and read-only attach behavior |
| C052_V05 module, dated 2022_11_30 | Seven unpopulated holes, one square pad; adjacent silkscreen appears to list 3V3, GND, TMS, TCK, RST and serial signals | Exact pin-to-label correspondence, final labels, reset function, target voltage, debug configuration and protection |
| Green PCB adjacent to DSP module | Three unpopulated holes labelled GND, RX, TX | Target, electrical level, protocol and direction |
| Module | MIMXRT1052DVL6B and W9825G6KH-6 markings visible | Physical FlexSPI NOR part and capacity still unknown |
| Main PCB near audio connectors | Several ICs visible, but their markings cannot be read reliably | Codec identity (AK4619VN remains a register-map inference), analog mute and signal routing |

NXP's [RT1050/1060 hardware development guide](https://community.nxp.com/pwmxy87654/attachments/pwmxy87654/imxrt/23845/1/MIMXRT105060HDUG.pdf)
describes the silicon's default SWD mode and serial downloader. This makes the
module's TMS/TCK labels a promising debug candidate, not proof of actual
wiring, enabled SWD access, or access through the pedal's USB connector.
Do not infer pin order from the listed labels or connect a probe yet.

Requested evidence, in priority order (device off, external power and USB
disconnected; no soldering, removing adhered material or pulling the module):
1. Sharp perpendicular close-up of the seven DSP pads and their complete
   legend, including square pad, surrounding components and module edges.
2. Wider perpendicular view of complete main PCB and DSP module, including USB
   connector; reverse side only if already safely accessible without desoldering.
3. Legible IC markings on the DSP module (especially any visible serial NOR)
   and the main PCB near audio connectors and DSP module. Do not remove the
   foam or module to expose a hidden chip.
4. If needed, a close-up of the main-board SWD and UART pads, their surrounding
   components and board reference designators, preferably as original photos.

Only after review of that evidence should a separate electrical/connection
plan be considered. A photo cannot prove continuity, voltage, security state
or backup capability. First hardware goal is identification and non-destructive
read access, not booting M1. No target code or workflow changes in this update.

## New owner photographs — confirmed component population (2026-12-23)

The subsequent nine photographs include the main PCB with the socketed
C052_V05 module removed and the module underside. The identification items
above are historical; this section supersedes the earlier uncertainty about
part identities, not the electrical/recovery gate.

| Location | Readable marking / observation | Result |
| --- | --- | --- |
| Main PCB U22 | AKM 4619VN / 303A | AK4619VN codec physically identified; confirms the register-map inference in the M1 log. |
| Module underside U3 | Winbond 25Q32JVSIQ / 2427; 8-pin SOIC | W25Q32JVSSIQ (top-side marking per Winbond ordering table), 32 Mbit = 4,194,304 bytes, 2.7–3.6 V specified supply range; matches the factory FCB A1 capacity. |
| Module underside | SGM5018 | Quad SPDT analog switch; function, select signals, and physical mute behavior remain unknown. Do not equate this switch with mute. |
| DSP module CON2 | Seven holes with adjacent 3V3, GND, TMS, TCK, RST, TX, RX legend; square end pad visible | Candidate SWD and UART/debug header; apparent legend order is not continuity-verified pin numbering. |
| Main PCB | Separate GND/RX/TX and 3V3/GND/SWDIO/SWCLK holes | Electrically unverified; separate candidates, not evidence that UARTs are connected to one another. |
| Main PCB below the socket | U10 (8-pin IC) and labelled CLK/MOSI/MISO test points; VCC3_3V, +3V3_OUT, +RST markings also visible | Possible additional SPI storage or peripheral; U10 type, net membership and contents not established. Do not confuse this IC with module U3. |
| Module/main PCB interface | Two dual-row socket connectors | Module is removable, not soldered directly to main PCB. No connector pinout or standalone power/operation model has been established. |

References: [Winbond W25Q32JV datasheet, Rev I, sections 7.1 and 10 (ordering and top-side marking)](https://media.digikey.com/pdf/Data%20Sheets/Winbond%20PDFs/W25Q32JV_RevI_5-4-21.pdf);
[AKM AK4619VN](https://www.akm.com/eu/en/products/audio/audio-codec/ak4619vn/);
[SGMICRO SGM5018](https://www.sg-micro.com/product/SGM5018);
[NXP RT1050 hardware development guide](https://community.nxp.com/pwmxy87654/attachments/pwmxy87654/imxrt/23845/1/MIMXRT105060HDUG.pdf).

**Impact on M1:** The existing 4 MiB offline backup geometry and AK4619VN
register-map profile agree with the populated parts. No code change is needed
for these two facts. The expected JEDEC ID for the photographed IQ flash
variant is EF 40 16, an *expected* value only until independently read from
the physical device. No actual JEDEC ID, physical flash bus wiring, supply
voltage, codec response, SAI routing or clock rate has been measured.
The photo evidence does not satisfy runtime codec identity/clock/mute gates.
Retain the existing two-read full-range comparison and all failure guards.
The update package still has an unknown remainder and omits the GD32 bootloader;
main-board SPI storage may also need preservation once identified.

**Bench sequence, not a connection instruction:** inventory available
multimeter/debugger, confirm module orientation and seating before any power,
review passive continuity/reference-ground identification while unpowered
and verify actual voltage before selecting a compatible probe. Establish
read-only debug access (prefer a supported RT1052 SWD path) and verify
device and flash identity without automatic flash initialization, erase,
unlock, option-byte, status-register or fuse changes. An attach/reset/halt,
even without programming, can disrupt running firmware, so review the exact
tool and method first. If the debug route is unavailable, review other
read-only acquisition methods separately; do not power the removed module
or connect a clip/programmer arbitrarily. No flash-write permission follows
from a successful probe or backup. A clearer U10/adjacent test-point photo
would be useful if the board is still open; do not reopen solely for that
photo until its need is established.

No factory bytes, owner photographs, executable image or hardware operation
are included in this documentation change.

## Main PCB reverse-side evidence (2026-12-23)

Six further owner photographs show the panel-facing PCB side and the complete
main-board silkscreen: **HB80_MAIN_V02 / 2024_02_20**. Combined with the
C052_V05 module dated 2022_11_30, this identifies the photographed hardware
revision; it does not establish that every GiT Core uses the same revision.

| Designator / legend | Photo-based identification | Relevance / limitation |
| --- | --- | --- |
| U2 and U9 | HC595 markings, two 16-pin packages | 74HC595-family eight-bit serial-to-parallel output registers. LED/control expansion is plausible; output assignment, cascade, latch/enable wiring and controlling processor are unverified. |
| U17 | CJT1117B, 5.0 | Nominal fixed 5 V linear regulator, not a measured rail. |
| U401 | JRC 2100 / E03A | Consistent with NJM2100 dual op-amp; channel routing unknown. |
| U25 | 33178 marking | Consistent with MC33178 dual low-noise op-amp; channel routing unknown. |
| GND, +3V3 | Accessible labelled round test pads | Candidate digital ground and 3.3 V rail observation points; verify ground continuity and actual voltage before referencing any probe. |
| +VAMP, -VAMP | Labelled analog supply pads | Do not assume values, symmetry, or compatibility with digital reference. |
| GTIN, LOUT, ROUT | Labelled analog candidate points | Likely guitar input and stereo output nets. No measured levels, directions, routing or confirmed link to codec channels. |
| Display footprint, switches, LEDs and encoders | Visible physical panel components | No GD32 GPIO/panel matrix assignment is inferred from proximity. |

Component references: [74HC595 family](https://assets.nexperia.com/documents/data-sheet/74HC_HCT595.pdf),
[CJT1117B regulator](https://datasheet.lcsc.com/datasheet/pdf/0c15768d2fc90dcc94c9943220733588.pdf),
[NJM2100](https://www.nisshinbo-microdevices.co.jp/en/products/operational-amplifier/spec/?product=njm2100),
[MC33178](https://www.onsemi.com/pdf/datasheet/mc33178-d.pdf).

The analogue components do not establish the external mute mechanism or
DSP GPIO2_IO31 function. The presence of HC595 registers does not justify
changing an output or running a guessed latch sequence. Keep the existing
GD32 firmware and M1 externally verified mute/clock gates unchanged. Future
panel/analogue observations must be correlated with the private firmware
and passive measurements, not inferred from component proximity alone.

The earlier unidentified U10 is on the other PCB side, underneath the
removable DSP module near the CLK/MOSI/MISO legends; these reverse-side photos
do not resolve its marking. Further invasive disassembly is not needed for
initial interface identification. Next bench step remains inventory of
available measurement/debug tools, followed by a separately reviewed
unpowered reference-ground/continuity check; no powered clip/probe
connection or programming until target orientation, levels and wiring are
verified. No change to code, CI or execution permissions.

## U10 close-up — separate main-board serial NOR candidate (2026-12-23)

The subsequent close-up (rotated for examination) shows the XinCore logo,
a partly soft `25?40A-104GIP` marking, and the U10 designator, eight-pin
package and four labelled pads **CS, CLK, MOSI, MISO** immediately adjacent.
This resolves the earlier uncertainty about the class of part: a separate
main-board serial-flash device is strongly supported by both part markings
and nearby SPI legends. The most likely type is **XinCore XC25F40A** (4 Mbit,
512 KiB). The photo does not unambiguously resolve the letter in 25?40A;
exact part number and density require electronic confirmation. No original
XinCore datasheet for this exact suffix was located. A
[programmer supported-device list](https://falcon-denshi.co.jp/wp/wp-content/uploads/ALL200G_20260213.pdf)
lists XinCore XC25F40A-xGxx, and a
[separate teardown](https://tomverbeure.github.io/2019/10/03/Pixel-Purse.html)
documents the similarly marked XinCore F40A-104GIP as 4 Mbit.
These are secondary corroboration, not authorization to substitute another
vendor's flash algorithm or voltage. No measured pin correspondence, bus
ownership, supply, JEDEC ID or actual storage usage yet. The pads are not
a validated programmer hookup.

### Ordinary nonvolatile array inventory
| Target | Expected raw array length | Status |
| --- | ---: | --- |
| DSP module U3 W25Q32JV | 0x400000 (4 MiB) | Physically identified, not read |
| GD32F303RET6 internal flash | 0x80000 (512 KiB) | Manufacturer-rated capacity; not read, 32 KiB boot area absent from update |
| Main board U10 XinCore candidate | 0x80000 (512 KiB) | Probable capacity only; not read |
| Total if U10 confirmed | 0x500000 (5 MiB) | Three independent arrays, not a combined file |

GD32 capacity reference:
[GigaDevice GD32F303xx datasheet Rev 3.1, ordering table](https://www.gd32mcu.com/data/documents/datasheet/GD32F303xx%20Datasheet%20Rev3.1.pdf).
This inventory excludes separate device security/OTP/option/configuration
areas and is not proof of a complete restorable device. No attempt to read
or modify security/fuses is called for. Do not combine files, pad the update
or presume U10 contains only user presets. It may contain settings, calibration,
assets or other data; contents and ownership need independent evidence.
Keep all three original arrays private; before considering any writes,
review independent repeated read-only acquisition and verification for
each relevant array, including the missing boot area and U10. The existing
DSP-specific 4 MiB checker is not a checker for the GD32 or U10, and its
geometry must not be changed based on U10. No firmware or workflow change,
no photographs/binaries published, no device access performed.

## First real bench observation — passive UART (2026-12-23)

Owner measurements on the HB80_MAIN_V02/C052_V05:
- FT232RL USB–TTL adapter set to 3.3 V; TXD idle to GND measured 3.27 V.
- Unpowered main PCB UART GND to main PCB SWD GND continuity confirmed;
  module CON2 second hole from square pad also has GND continuity.
  This confirms only these reference-ground points, not full CON2 pinout.
- Powered factory device main-board UART TX to GND measured 3.3 V using a
  multimeter (idle/DC, not an oscilloscope or signal-integrity measurement).
- UART holes fitted with header pins by owner; no adjacent TX/RX/GND shorts
  reported in unpowered check. FT232RL recognized by Windows as COM15,
  VID 0403/PID 6001. Only adapter GND and RXD connected to board UART GND
  and TX respectively; adapter TXD/VCC/control lines left disconnected.
- Owner ran a receive-only Windows PowerShell serial reader with nominal
  115200 baud, 8N1, before switching on the stock device. No bytes sent to
  the target. Provided output excerpt contains exactly 500 bytes, 100
  aligned five-byte headers, of which the first 13 are exact FB 86 polling
  requests; the remaining 87 are other control/parameter headers.
  All first/second bytes have bit 7 set, and all value bytes are
  seven-bit-clean. No bulk or SAI-change header appears in this excerpt.
  It is consistent with the previously analyzed GD32-to-DSP startup path;
  the electrical net endpoint and reverse response have not been independently
  demonstrated. Do not infer poll timing, absence of data outside the excerpt,
  full stream integrity, or a particular stock response from this untimestamped
  capture. No raw owner capture included here.

### Offline replay against present M1 code (local only)
The existing C decoder, stream framer, parameter observer and import-domain
reporter were compiled for the host with warnings as errors and fed this
privately held 500-byte excerpt. All 100 headers classified PARAMETER, 13
matched the poll, all 500 bytes consumed with no framing fault or incomplete
tail. The observer recorded 30 updates and intentionally ignored 70 headers
outside its four supported observation groups. Every currently supported
parameter slot was seen:

| Group | seen mask | enabled | missing | outside import | below panel minimum |
| --- | ---: | ---: | ---: | ---: | ---: |
| F3 | 0x007F | yes | 0 | 0 | 0 |
| F4 | 0x007F | yes | 0 | 0 | 0 |
| F5 | 0x000F | no | 0 | 0 | 0 |
| F6 | 0x03FF | no | 0 | 0 | 0 |

Synthetic equal timestamps were used because the capture has none. This is
a real-byte offline parser/observer check, not an IRQ timing test or real
M1 execution. Observed active groups do NOT imply amp/cab DSP effect
implementation or hardware permission; existing unsupported-selector,
mute and recovery gates remain intact. No raw trace, preset values, vendor
binary or test executable added to GitHub. No new code/CI change.

Next observation: verify the main-board RX idle voltage and then, only with
both devices unpowered during rewiring and no FTDI TX/VCC connection,
passively sample **board RX via adapter RXD** to look for reciprocal
four-byte response frames (especially AA AA). This is a separate boot
capture, not a simultaneous two-direction timing trace. Keep stock
firmware untouched and do not send UART commands. Recovery backup remains
outstanding.

## Second bench observation — main-board RX (2026-12-23)

The owner measured 3.3 V DC between the main-board RX and GND pads with
stock device powered, then disconnected power, moved only the passive
FT232RL RXD input from board TX to board RX, retained common GND, and kept
the adapter TXD and supply lines disconnected. The same 115200 baud/8N1
receive-only PowerShell method was used during a separate stock boot.

Provided excerpt, parsed by explicit prefix and then four-byte boundaries:
- 12 consecutive five-byte FB 86 polling requests at the start (60 bytes).
- Following 112 bytes form 28 four-byte messages: one AA AA ready,
  one AA 66 state=1, 25 AA 55 with FF state byte, one AA BB with state=1.
  All end in 00. This agrees with the previous static evidence for AA AA,
  AA 66 and AA 55, and adds a new observed AA BB family member.
  The excerpt is 172 bytes; no timestamp or independent total-count output
  supplied, so do not equate it with the complete 30 s capture.
- AA AA ready is physically observed as predicted, not just inferred.
  Meaning and required timing of repeated AA 55 and AA BB remain unresolved;
  do not generate or suppress them in target code by guessing.
- Startup poll frames appearing on the nominal RX pad are unexpected for an
  isolated DSP-to-MCU UART output. Possibilities include a boot-time
  shared/echoed signal path or acquisition/wiring details. The first
  observation was a different boot, and the excerpts are not synchronized.
  This is NOT proof of a half-duplex electrical bus, short, mux function,
  or response to any exact poll. Confirm probe connection and observe
  repeatability before assigning physical routing.

The next step is to confirm that the stock unit booted and operates
normally on its panel with passive capture attached. If so, later
controlled single-action captures (e.g. observed change of one existing
panel parameter) and read-only review of the private GD32/DSP dispatch
are preferable to sending speculative commands. Further investigation
should preserve separate four-/five-byte stream interpretations and
unresolved AA BB semantics. No target code change, raw trace, factory
content, newly linked firmware, flash or debug attach.

## Third bench observation — AMP Gain panel sweep (2026-12-23)

The owner confirmed normal stock panel operation and resumed receive-only
observation on the main-board TX pad using the FT232RL RXD. The owner
entered the AMP parameter screen, decreased Gain to minimum, then
increased it to maximum. No UART commands were sent.
The provided untimestamped excerpt contains 600 bytes: 120 aligned
five-byte frames, comprising three initial E4:80 zero-value frames and
117 F3:82 parameter updates. No semantics assigned here to E4:80.

The F3:82 values correlate with the panel Gain adjustment, beginning
at 74, reaching minimum 0 and ending at maximum 100. Exactly 78 distinct
Gain values occur; the excerpt after zero is strictly increasing, with
some integer values skipped. This confirms the F3:82 AMP Gain mapping and
0..100 panel endpoints against a physical device. It does NOT prove that
every intermediate value is transmitted, uninterrupted capture, timing,
electrical routing at both endpoints, or the actual audio processing
transfer function. Other AMP parameter identities remain unverified by
controlled panel changes.

Added an independent synthetic sweep to the existing host control test:
all 101 integer positions in both ascending and descending directions
(202 updates), asserting raw storage, valid domain report, typed AMP Gain,
normalized control fraction, unchanged selector and unrelated AMP fields.
The host test compiled with C11 and warnings as errors and passed.
This tests existing decode/observer behavior only, not target DSP execution.
No change to target firmware logic or boot/flash gates. No raw bench
capture, preset image or factory binary published.

Next controlled capture: change only the AMP Bass parameter, noting its
displayed before/after values, while continuing passive reception on TX.

## Fourth bench observation — AMP Bass panel sweep (2026-12-23)

Following the request to change only AMP Bass with the stock device
powered and the existing receive-only TX connection, the owner supplied
an untimestamped 445-byte excerpt. It comprises 89 aligned five-byte
headers, with three initial E4:80 zero-value frames (semantics still
unassigned) and 86 F3:83 updates. The decoded Bass values start at 49,
decrease strictly to 0, and then increase strictly to 100, ending at
100; 61 distinct values observed. This supports the previously inferred
F3:83 Bass mapping and 0..100 wire range. The displayed starting and
ending numbers were not separately reported. No inference about actual
filter frequency, gain in dB, transfer function or UART timing.
Mid, Treble, Presence and Master still require individual panel
correlation.

The synthetic host regression now exercises all six AMP parameter
fields separately through every integer 0..100 and back (1,212 sweep
updates), checking raw storage, typed control value, unchanged other
fields and selector, valid report, and both normalized control
fractions. This extension compiled under C11 with warnings as errors
and passed locally. It is not physical validation of unmeasured
parameters or audio behavior. Previous Gain-only compile-only CI
run #25 completed successfully. No target firmware logic changed;
no raw trace or factory content published, no flash.

Next controlled capture: change only Mid on the AMP panel, recording
the before/after display values and maintaining the passive hookup.

## Fifth bench observation — AMP F3:84 sweep (2026-12-23)

The subsequent receive-only excerpt contains 435 bytes, comprising 87
five-byte frames: three E4:80 zero-value frames and 84 F3:84 updates.
The values descend from 49 to 0 and ascend to 100 (59 distinct values).
Consistent with the previously requested Mid sweep and the inferred
AMP Mid mapping, but the owner did not separately label this capture
after a subsequent request for AMP model change. Confirm the panel
control before marking the Mid label physically proven. No F3:81
selector update appears. The six-field synthetic sweep compile-only
CI run #26 completed successfully. No target code changes.
Prioritize a controlled AMP model change (record both panel model
names) and selector/bypass behavior instead of collecting exhaustive
sweeps of every continuous parameter. No raw excerpt published.

## Sixth bench observation — F4 selector and parameter bursts (2026-12-23)

After requesting an AMP model change, the owner supplied another
untimestamped passive excerpt. The owner subsequently explicitly
confirmed changing AMP models, not CAB models, and reported 55 AMP
models and 36 CAB simulations available. The actual headers belong
exclusively to F4, previously identified in static analysis as the
CAB block. This is a genuine discrepancy between panel action and
observed traffic, not direct physical confirmation of a CAB change.
An automatically coupled CAB selection, delayed or preview-only
updates, incomplete observation, or incorrect static interpretation
must be distinguished; none is established. The 55/36 panel counts
are owner-reported, not measured selector limits. The existing
F3:81 import envelope of 65 and F4:81 envelope of 36 are distinct
from panel inventory. Individual model names were not captured.

Manual grouping of the excerpt gives 1,920 bytes, 384 aligned five-byte
frames in 64 consecutive six-header bursts. Every burst has two
identical F4:81 selector headers followed by F4:82, :83, :84, :85 in
that order. The selectors cover every integer from 1 through 26;
the sequence includes a 1-to-26 wrap and reverse transition, but this
is NOT proof of the complete selector range, model count or menu order.
The observed value ranges of :82 through :85 are respectively 0..4,
0..9, 2..35 and 25..95, inside the existing import envelope. No :86,
:87, :E1, F3 header or zero selector in this excerpt.

Repeated selector values need not imply unchanged associated parameters:
selector 8 and selector 13 each appeared with more than one distinct
parameter tuple. Do not deduplicate all subsequent updates, cache only
one tuple per selector, or infer that the first two frames are a
request/acknowledgement pair. No timing data, reverse direction,
exact model mapping or DSP execution established. Existing observation
code remains unchanged; do not infer atomic preset commit boundaries
from this one capture. No raw excerpt, preset values or binary published.

Next: perform a single independent CAB model change, noting the
before/after CAB names and whether the AMP selection changes.
Compare resulting F3/F4 traffic with this AMP-action excerpt.
Retain existing mappings as provisional for selector behavior until
this conflict is resolved. No target commands or flash.

## Seventh bench observation — independent CAB selector (2026-12-23)

Following the request for independent CAB selection, the owner supplied
a receive-only excerpt of 175 bytes: 35 aligned five-byte F4:81
headers with consecutive values 2 through 36 inclusive. Each selector
was represented once; no accompanying parameter or F3 header appears
in the excerpt. The maximum agrees with the owner-reported 36 CAB
simulations and existing F4:81 import envelope. This independently
supports the F4:81 CAB selector identity, unlike the previous AMP
action that produced F4 bursts with two selectors and four associated
parameters. The different burst structures are significant. Coupled
CAB selection on AMP change remains a plausible hypothesis, not proof
of the menu implementation or exact AMP selector routing.
No timestamps or displayed individual names were provided; value 1
and disable value 0 were not in this excerpt. No target code change,
flash or raw excerpt publication.

Next: capture one AMP model transition, with the displayed before/after
AMP names and whether the CAB changes automatically. Allow a short
pause after the selection while still capturing, and note any confirm
action required by the stock panel. No full model sweep needed.

## Eighth bench observation — single AMP selection (2026-12-23)

On request for one AMP selection, the owner reported displayed model
number 02 and its model name. The 30-byte excerpt is exactly six
five-byte F4 headers: duplicated :81 selector value 2 and one each
:82, :83, :84, :85 in order, consistent with the earlier F4 burst
pattern. No F3:81 or other F3 message was supplied. The displayed
CAB selection before/after, prior AMP model, and whether a further
confirm action was required are not reported. This repeats the
unresolved distinction between independent CAB changes (one F4:81)
and owner-reported AMP changes (six F4 headers); it does not prove
automatic CAB linkage or that AMP routing is identical to CAB.
Do not remap F3/F4 from this excerpt alone. Next verify actual CAB
display after the single AMP selection, then compare with a known
independently selected CAB. No target code change or flash; no raw
capture or factory firmware published.

## Ninth bench observation — directional AMP/CAB coupling (2026-12-23)

The owner tested both directions on the stock panel and confirmed:
changing CAB does not change AMP, whereas an AMP model change selects
an associated CAB. This explains why F4 selector/parameter updates
can accompany AMP changes and supports the earlier independent F4:81
CAB observation. It is not proof of where the pairing table resides
or that all AMP/CAB pairs have matching numeric IDs. It does NOT
resolve the lack of F3:81 in the specific captured AMP-action bursts.

The first replacement scope is DSP firmware only, retaining the
stock GD32 firmware. Do not duplicate or override pairing behavior
in replacement DSP code unless evidence demonstrates a DSP-side
responsibility. Correctly receive and apply independent AMP and CAB
messages, including repeated selector/parameter traffic. Actual
selector routing/response timing and audio implementation still need
verification. Next useful observation is one unsaved preset change
to compare whether F3:81, F4:81 and complete parameter groups appear
together, rather than exhaustive individual panel sweeps. No target
code change or flash; no raw capture published.

## Tenth bench observation — preset selection (2026-12-23)

The owner selected factory preset P001. The untimestamped excerpt contains
325 bytes / 65 aligned five-byte headers, with counts:
E2=1, FB=1, F0=6, F1=4, F3=8, F4=7, F5=4, F6=10,
F7=8, F8=9, F9=6, E3=1. The first header is E2:80, value 1,
and the last E3:88, value 256. They are candidate preset-related
markers, not proven transaction boundaries or preset number encoding
from this single example. Both F3:81 (AMP) and F4:81 (CAB) appear
twice with the same enabled selector, followed by their parameter
updates. This is the first controlled preset-selection correlation
with both selector families, resolving their absence/presence in
this specific action rather than explaining their routing in every
individual panel edit.

Privately replayed all 325 bytes through existing C framer, decoder,
parameter observer and control views, compiled on host with C11 and
warnings as errors. All 65 classified PARAMETER, 28 recorded in
supported slots, 37 intentionally ignored by the four-group observer.
No faults, bulk events, incomplete tail or out-of-domain values.
The fixture is not published. Equal synthetic timestamps were used;
this does not verify physical IRQ handling, traffic completeness,
response timing, DSP or audio execution.

| Group | seen | missing | enabled | outside import | below panel minimum |
| --- | ---: | ---: | --- | ---: | ---: |
| F3 | 0x007F | 0 | yes | 0 | 0 |
| F4 | 0x001F | 0x0060 | yes | 0 | 0 |
| F5 | 0x000F | 0 | no | 0 | 0 |
| F6 | 0x03FF | 0 | no | 0 | 0 |

An initially fresh observer has no F4:86/:87 system values from this
excerpt (both were seen on earlier boot), so do not equate every
preset change with a complete transport session reset or automatically
invent zero values for those slots. Existing typed AMP view succeeds.
The observer intentionally excludes other parameter families from its
state and is not an implemented audio dispatcher. No new firmware logic,
raw trace, factory binary, executable, or flash.

Recommendation: stop exhaustive parameter sweeps. This is sufficient
evidence for offline framing/observer compatibility for the tested
actions, not permission to load firmware. Prioritize a verified recovery
path, read-only backup and gated hardware bring-up plan. If more protocol
evidence is necessary, use narrowly chosen observations, not exhaustive
model sweeps.

Current gate at this historical UART-only milestone: **no flash, no runnable image**. The later bench work below establishes a separately reviewed SWD read-only acquisition path; it does not authorize programming.

## Eleventh bench observation — DSP SWD recovery acquisition (2026-12-23)

The owner used a Raspberry Pi **3 Model B** (not B+), running Raspberry Pi OS
Lite 32-bit / Raspbian 13 Trixie from a USB drive, and OpenOCD
`0.12.0+dev-snapshot (2026-02-16-16:07)`. The original update and the two
physical reads remain private. All observations refer to the photographed
HB80_MAIN_V02 / C052_V05 unit, not every Core revision.

- The owner measured 3.3 V at the module reference supply, fitted the
  header, and confirmed common ground and no signal shorts with power off.
  Both units retained their own power supplies. No power or reset wire was
  connected to the probe; the stock panel booted normally.
- The installed `interface/raspberrypi-native.cfg` sources
  `raspberrypi-gpio-connector.cfg`. Its SWD configuration uses BCM11
  (physical pin 23) for SWCLK/TCK and **BCM8 (physical pin 24)** for
  SWDIO/TMS, not the deprecated BCM25/pin 22 mapping. Physical pin 6
  supplied common GND to module CON2. This mapping was confirmed by
  successful communications; do not apply it to a different adapter
  configuration without checking that configuration first.
- At 100 kHz, with `transport select swd`, `reset_config none`, and no
  flash driver, first DAP-only examination returned DPIDR 0x0BD11477.
  A subsequent generic Cortex-M target on ADIv5 AP 0 examined successfully:
  Cortex-M7 r1p1, 8 breakpoints and 4 watchpoints, CPUID 0x411FC271.
  The observed VTOR was 0x00000000, **not** the XIP vector location.
  Static startup scatter evidence includes an ITCM copy to address zero;
  the observed VTOR alone does not establish the running vector contents
  or prove this is its explanation.
- Non-destructive XIP reads returned the expected FlexSPI configuration
  header and the MSP/reset vector at 0x60002000, consistent with the
  private v1.0.0 analysis. No flash bank, target reset, halt, erase, unlock,
  security/fuse operation, RAM loader or program command was issued.
  Debug initialization itself is not a guarantee of zero runtime effects.
- Two separately invoked `dump_image` operations each read exactly
  0x400000 bytes beginning at XIP address 0x60000000 at 100 kHz.
  Both completed; the owner reported exact sizes of 4,194,304 bytes,
  equal SHA-256 digests, and successful whole-file `cmp`.
  Both files were transferred privately to a separate Windows machine;
  SHA-256 of each transferred file matched its source digest.
- The Windows SHA-256 calculated over exactly the first 0xBEE00 bytes
  of the first acquisition equals the previously recorded private v1.0.0
  DSP region digest in [M1 engineering log](DNAFX_CORE_M1.md).
  This authenticates the known update interval against our prior static
  reference; the remaining 3,412,480-byte range is not authenticated by that
  package. The full-array equality establishes repeatability of reads
  over the mapped address range, not a physical JEDEC ID or independent
  direct SPI read. The full private dump digest and images are not published.

Current status: **DSP XIP acquisition and private off-device copy verified
by reported full-file equality and update-prefix SHA-256 match. Restoration
not tested.** The offline checker's full structural and tail check remains
to be run with the actual private extracted reference. GD32 internal and
main-board U10 acquisition remain outstanding. Keep all original backups
private and retain them off the target. No permission to flash or to execute
M1 follows from this result. No target code, CI or binary changes.



## Twelfth bench observation — erased-looking DSP tail and protected GD32 (2026-12-24)

The owner tested the first private full DSP acquisition locally:
all bytes in the half-open interval [0xBEE00, 0x400000) are identical, with
value 0xFF. This is consistent with the erased state of NOR flash. In
combination with the independent repeated XIP acquisitions, matching
known update prefix, physical part marking and off-device copies, this
is stronger acquisition evidence than an offline artificially padded
file. However the uniform-tail condition still triggers the existing
conservative offline checker; do not disable its guard or claim a
verified complete physical restoration. No direct SPI JEDEC ID or
separately verified direct-array acquisition has been obtained.

The owner measured 3.3 V at the main-board four-pin MCU SWD header,
powered off before moving the three probe connections from DSP CON2 to the
main-board GND/SWDIO/SWCLK pads, and retained independent supplies and
the same Pi BCM8/BCM11 SWD mapping at 100 kHz. No VCC or reset connection.

DAP-only access returned DPIDR 0x2BA01477. The generic Cortex-M target
examined successfully: Cortex-M4 r0p1, 6 breakpoints, 4 watchpoints,
CPUID 0x410FC241. The attempted two-word read at 0x08000000 failed with
a memory access error at 0x08000004. No valid MCU flash dump was obtained.
A separate read-only query of the documented FMC_OBSTAT status register
(0x4002201C), reporting only its SPC bit (bit 1), returned **SPC=1**.

Per GigaDevice [GD32F30x user manual Rev 3.0, section 2.3.11](https://www.gd32mcu.com/data/documents/userManual/GD32F30x_User_Manual_Rev3.0.pdf)
and [Rev 3.4, section 2.4.7](https://www.gd32mcu.com/data/documents/userManual/GD32F30x_User_Manual_Rev3.4.pdf),
the result confirms active flash read protection and explains the debug
read failure. Removing the protection would mass erase main flash,
including the bootloader absent from the update package. **Stop MCU
acquisition here.** No unlock, bypass attempt, option-byte change,
erase, write, reset or experimental loader was issued or is authorized.
The GD32 is to remain stock; there is no verified complete MCU recovery
copy. No further attempt to read protected contents is part of M1.

Current overall gate: DSP-only non-destructive work may continue;
no flash write or target execution is authorized. Main-board U10
electrical identity, bus ownership and safe preservation method remain
unresolved. Do not attach an external SPI controller to an active bus
or assume powering one component in isolation is safe. The ability to
read the DSP over SWD does not prove a restoration method or the safety of
changes to the stock MCU. No image, owner data, private dump or target
code change has been published.

### Stock operation after protected MCU examination

The owner reported that the stock unit froze after the GD32 debug access
attempt. After the probe was disconnected with both devices powered off and
the pedal was power-cycled on its own, the owner confirmed normal stock
operation again. This establishes that the observed freeze was temporary,
not that the debug access was side-effect-free. The precise freeze mechanism
was not measured. No flash write or unlock command was issued, and no
continued GD32 SWD access is planned. Keep the protected MCU untouched.
