# Volatile runtime takeover
After the direct SAI1 leader IRQ hardware pass, the next milestone uses an independent
vector table, startup, foreground loop and exception handling. It inherits factory
clock and codec initialization; it is not yet a cold bootable image, nor a NAM port.
Only IRQ56 is enabled; IRQ57 no longer executes factory code. Whether both SAI
ports remain synchronized in this configuration must be checked on the actual unit.
The linked image temporarily reuses already initialized ITCM at 0x1c000, not a
claim of unused memory. DTCM telemetry at 0x20000000 and sample words at
0x200000c4 also replace factory state. Stack starts at 0x20050000.
The vector table is 1024-byte aligned; handler body must match the previously tested
356-byte implementation. No flash, boot header, watchdog configuration or GD32
changes. A watchdog reset or a FIFO fault is a failed/inconclusive test, not a pass.
Every audio output (including headphones and USB audio) must be disconnected.
After any takeover, restore saved ITCM bytes if possible and power-cycle. Never
resume the old program after its stack, interrupt state and data have been replaced.
