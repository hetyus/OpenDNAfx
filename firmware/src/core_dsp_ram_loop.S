/* Standalone diagnostic payload; no stack, peripherals, or flash access.
 * Not linked into M1. The OpenOCD run-control script owns placement.
 */
.syntax unified
.cpu cortex-m7
.thumb
.section .text.core_dsp_ram_loop,"ax",%progbits
.balign 2
.global core_dsp_ram_loop
.type core_dsp_ram_loop,%function
.thumb_func
core_dsp_ram_loop:
    cpsid i
    movs r0, #0
    movs r1, #32
1:  adds r0, #3
    subs r1, #1
    bne.n 1b
    movs r2, #0xa5
2:  b.n 2b
.size core_dsp_ram_loop, .-core_dsp_ram_loop
