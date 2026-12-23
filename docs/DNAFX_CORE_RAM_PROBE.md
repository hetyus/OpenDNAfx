# Core M1: read-only DSP runtime snapshot

The recovery gate in [DNAFX_CORE_RECOVERY.md](DNAFX_CORE_RECOVERY.md)
remains closed to writes. Both RT1052 flash dumps match; restoration has
not been demonstrated. The read-protected GD32 must remain untouched.
The bench action below gathered evidence for a future volatile-only
diagnostic, **not** loading or running an M1 image.

## Hardware precautions

Use the previously verified RT1052 (black C052_V05 module) debug pads,
not the four-pad GD32 port. Power both devices down before moving wires.
For the tested Raspberry Pi 3 Model B with current OpenOCD native config,
connect common ground, Pi physical pin 24 (BCM8) to DSP TMS/SWDIO and
physical pin 23 (BCM11) to DSP TCK/SWCLK. No power or reset wire. Confirm
matching 3.3 V levels and short leads. Disconnect audio outputs/amp before
any debugging. Boot Pi and stock pedal separately and wait for normal
operation. If a probe errors or the unit stops responding, stop, shut
down Pi, power both off, unplug all debug wires and try normal stock
operation. Do not retry blindly, reset, unlock or erase either MCU.

## Probe and validation

From a local checkout of this branch on the Pi (no factory dump belongs
in the checkout):

```sh
sudo openocd -f tools/core_dsp_snapshot.cfg
```

This uses the previously demonstrated 100 kHz Cortex-M7 attachment
and expected DPIDR 0x0bd11477. It explicitly reads ten 32-bit configuration
registers only; there are no explicit target memory writes, halt/reset,
flash commands or executable loads. Debug attachment changes debug
state and may interfere with stock operation even without halt.
The collection is sequential, not atomic. A failed read must not be
treated as a complete snapshot.

Save the complete terminal output locally (including any errors) as
snapshot.log. On any machine with Python 3 and the repository checkout:

```sh
python3 tools/check_core_dsp_snapshot.py snapshot.log
```

The parser requires one complete framed snapshot with every expected
field once, no unexpected or malformed line within that frame. A good
result indicates consistency with the previously observed CPUID/VTOR
and statically identified GPR14/GPR17 plus GPR16 bank selection and TCM
enable. It does not certify trace provenance, physical RAM, atomicity
or safety of overwriting RAM. GPR14 is compared strictly as a conservative
screen; variations must be inspected, not silently corrected. All
16 bank assignments are decoded, and cache, FPU, MPU and TCM raw
configuration is reported. The TCM size codes are not interpreted as
usable RAM capacity. Even a consistent snapshot does not approve any
RAM or flash writes.

References: [NXP RT1052 register definitions](https://ftp.rtems.org/pub/rtems/releases/6/6.1/docs/html/doxygen/MIMXRT1052_8h_source.html),
[NXP FlexRAM application note AN12077](https://www.nxp.com/docs/en/application-note/AN12077.pdf),
[CMSIS Cortex-M7 SCB/MPU definitions](https://github.com/ARM-software/CMSIS_5/blob/develop/CMSIS/Core/Include/core_cm7.h),
[OpenOCD read_memory](https://openocd.org/doc/html/General-Commands.html).
Prior geometry and caveats are in [RAM initialization groundwork](DNAFX_CORE_RAM_INIT.md).

## Verification status

Synthetic Python and Tcl mock tests exercise strict framing, register
whitelist, incomplete read, geometry and conservative discrepancy
checks. The Tcl mock is not Jim Tcl/OpenOCD or a physical SWD transport
test. The first physical ten-register read completed successfully through
the equivalent inline OpenOCD command (not the framed cfg output).
No explicit flash or RAM write was requested.

## Physical observation (2026-12-24, local date)

The user reported a successful 100 kHz native GPIO SWD attachment,
DPIDR 0x0bd11477, Cortex-M7 r1p1 and examination success, followed by
these values and `shutdown command invoked`:

| Register | Observed value |
| --- | --- |
| CPUID | 0x411fc271 |
| VTOR | 0x00000000 |
| CCR | 0x00070200 |
| CPACR | 0x00f00000 |
| MPU_CTRL | 0x00000005 |
| ITCMCR | 0x00000051 |
| DTCMCR | 0x00000051 |
| GPR14 | 0x00aa0000 |
| GPR16 | 0x00200007 |
| GPR17 | 0x5ffaaaaa |

The ten transcribed values pass the offline `assess` consistency checks;
the inline log is not the framed parser format and was not passed off
as a framed capture. The actual configured bank assignment confirms
128 KiB ITCM, 320 KiB DTCM and 64 KiB OCRAM (GPR16 bit 2 selects GPR17).
Both TCM enable bits are set, I-cache and D-cache are enabled, CP10/11
have full access, and MPU is enabled. The TCM size codes are both 10;
these are not evidence of additional backed RAM. VTOR remains zero.
No free scratch range, cache coherence or safe execution context is
proved. The owner confirmed normal stock operation after the probe. A separate
short halt/register inspection/resume test is the next proposed gate;
it may temporarily interrupt the DSP and does not establish RAM ownership.
Keep audio disconnected, request no reset, flash write or RAM upload,
and stop on any unexpected failure. No free RAM is inferred from the
stock image's copied ranges.
