/* Volatile Core bench probe. Never link into an executable firmware image. */
.syntax unified
.cpu cortex-m7
.thumb
.section .text.core_dsp_audio_overlay,"ax",%progbits
.global core_dsp_audio_overlay
.thumb_func
core_dsp_audio_overlay:
    ldr  r0, [r4, #108]    /* already captured first input word */
    asrs r0, r0, #6        /* 1/64 gain, about -36 dB */
    adds r4, #124
    str  r0, [r4, #0]
    str  r0, [r4, #4]
    str  r0, [r4, #8]
    str  r0, [r4, #12]
    /* At 0x10226: PC+4+260 = 0x1032e, tested ISR epilogue. */
    .inst.n 0xe082
.size core_dsp_audio_overlay, .-core_dsp_audio_overlay
