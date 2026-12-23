/* Compile-only Core reset/vector prototype. No stock code, no boot header.
 * Deliberately unresolved initial stack; no real peripheral handlers.
 * The hold stubs do not use RAM, configure clocks, disable watchdogs,
 * or enable interrupts. They are NOT safe hardware mute/recovery routines.
 */
#if !defined(OPEN_DNAFX_CORE) || OPEN_DNAFX_CORE != 1 || !defined(CORE_M1_COMPILE_ONLY) || CORE_M1_COMPILE_ONLY != 1
#error "Core M1 startup hold is compile-only"
#endif

.syntax unified
.cpu cortex-m7
.thumb

.section .vectors.core_m1_hold,"a",%progbits
.balign 1024
.global core_m1_hold_vectors
.type core_m1_hold_vectors,%object
core_m1_hold_vectors:
    .word __core_m1_unapproved_stack_top
    .word core_m1_hold_reset
    /* NMI, HardFault, MemManage, BusFault, UsageFault */
    .rept 5
    .word core_m1_hold_fault
    .endr
    .rept 4
    .word 0
    .endr
    /* SVCall, DebugMonitor */
    .word core_m1_hold_default
    .word core_m1_hold_default
    .word 0
    /* PendSV, SysTick */
    .word core_m1_hold_default
    .word core_m1_hold_default
    /* External slots 0..151. Every slot holds, including reserved ones. */
    .rept 24
    .word core_m1_hold_default
    .endr
    .word core_m1_hold_uart5       /* IRQ24, index 40 */
    .rept 31
    .word core_m1_hold_default
    .endr
    .word core_m1_hold_sai1        /* IRQ56, index 72 */
    .word core_m1_hold_sai2        /* IRQ57, index 73 */
    .rept 94
    .word core_m1_hold_default
    .endr
.size core_m1_hold_vectors, . - core_m1_hold_vectors

.section .text.core_m1_hold,"ax",%progbits
.balign 2
.macro hold name
.global \name
.type \name,%function
.thumb_func
\name:
    cpsid i
1:  b.n 1b
.size \name, . - \name
.endm

/* Individual symbols aid a halted-debugger diagnosis, not live routing. */
hold core_m1_hold_reset
hold core_m1_hold_fault
hold core_m1_hold_default
hold core_m1_hold_uart5
hold core_m1_hold_sai1
hold core_m1_hold_sai2

.section .note.GNU-stack,"",%progbits
