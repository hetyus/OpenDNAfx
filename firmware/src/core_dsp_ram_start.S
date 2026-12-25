.syntax unified
.cpu cortex-m7
.thumb
.section .vectors.core_ram,"a",%progbits
.balign 1024
.global core_ram_vectors
core_ram_vectors:
.word 0x20050000
.word core_ram_start
.rept 70
.word core_ram_fault
.endr
.word core_ram_sai1_irq
.rept 183
.word core_ram_fault
.endr

.section .text.core_ram_start,"ax",%progbits
.global core_ram_start
.thumb_func
core_ram_start:
 cpsid i
 ldr r0, =0x20050000
 msr msp,r0
 movs r0,#0
 msr control,r0
 isb
 msr basepri,r0
 msr faultmask,r0
 ldr r0,=0xe000ed08
 ldr r1,=0x0001c000
 str r1,[r0]
 dsb
 isb
 b.w core_ram_main
.ltorg
