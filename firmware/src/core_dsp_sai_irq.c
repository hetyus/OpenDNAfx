/*
 * Core bench-only SAI leader IRQ. Separate from startup, GE150, and stock
 * signal processing. Only after factory clock/codec setup. No flash.
 * Do NOT connect headphones or speakers during this experiment.
 */
#include <stdint.h>

#if defined(CORE_DSP_SAI_HOST_TEST)
uint32_t core_bench_read(uint32_t address);
void core_bench_write(uint32_t address, uint32_t value);
#define RD(a) core_bench_read(a)
#define WR(a,v) core_bench_write(a,v)
#elif defined(CORE_DSP_SAI_BENCH)
#define RD(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define WR(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(v))
#else
#error "Core SAI IRQ is an isolated volatile bench or host-test object"
#endif

#define SAI1 UINT32_C(0x40384000)
#define SAI2 UINT32_C(0x40388000)
#define TCSR 0x08u
#define RCSR 0x88u
#define TDR  0x20u
#define RDR  0xa0u
#define TFR  0x40u
#define RFR  0xc0u
#define FRF (1u<<16)
#define FWF (1u<<17)
#define FEF (1u<<18)
#define SEF (1u<<19)
#define W1C ((1u<<20)|SEF|FEF)
#define ACTIVE (1u<<31)
#define MAILBOX UINT32_C(0x200000c4)
#define ICER1 UINT32_C(0xe000e184)
#define SAI_IRQS ((1u<<24)|(1u<<25))

static inline __attribute__((always_inline)) uint32_t level(uint32_t fr)
{
    return ((fr>>16)-fr)&63u;
}
static inline __attribute__((always_inline)) void clear_fef(uint32_t addr,uint32_t flags)
{
    /* W1C only FEF; do not clear unrelated latched flags, reset clocks or FIFOs. */
    if (flags&FEF) WR(addr,(flags&~W1C)|FEF);
}
static inline __attribute__((always_inline)) uint32_t attenuate(uint32_t x)
{
    /* Exact signed arithmetic shift without relying on implementation-defined
     * signed shift. Preserves the previously tested 1/64 digital gain. */
    return (x>>6)|((x&UINT32_C(0x80000000))?UINT32_C(0xfc000000):0u);
}
static inline __attribute__((always_inline)) void barrier(void)
{
#if !defined(CORE_DSP_SAI_HOST_TEST)
    __asm__ volatile ("dsb" ::: "memory");
#endif
}
static inline __attribute__((always_inline)) void fail(void)
{
    /* Disable both interrupt lines; NOT a codec/analog mute. No retry.
     * The owner disconnects every audio output and power-cycles afterwards. */
    WR(ICER1,SAI_IRQS);
    for (unsigned i=4;i<8;i++) WR(MAILBOX+4u*i,0u);
    barrier();
}

__attribute__((used,noinline,section(".text.core_dsp_sai_irq")))
void core_dsp_sai_irq(void)
{
    uint32_t t1=RD(SAI1+TCSR), t2=RD(SAI2+TCSR);
    uint32_t r1=RD(SAI1+RCSR), r2=RD(SAI2+RCSR);
    if (((t1&t2&r1&r2)&ACTIVE)==0u || ((t1|t2|r1|r2)&SEF)) {
        fail(); return;
    }
    /* A debugger halt can leave FIFO errors. Recover only the W1C FEF,
     * without writing clock configuration or resetting FIFO alignment. */
    clear_fef(SAI1+TCSR,t1); clear_fef(SAI2+TCSR,t2);
    clear_fef(SAI1+RCSR,r1); clear_fef(SAI2+RCSR,r2);
    uint32_t tx1=level(RD(SAI1+TFR)), tx2=level(RD(SAI2+TFR));
    uint32_t rx1=level(RD(SAI1+RFR)), rx2=level(RD(SAI2+RFR));
    if (tx1>32u || tx2>32u || rx1>32u || rx2>32u) {
        fail(); return;
    }
    /* At most one complete stereo pair per port and invocation. Never
     * consume the first word of an incomplete pair. This avoids unbounded
     * work and mirrors the established leader/peer wiring, not stock code. */
    uint32_t x=RD(MAILBOX);
    if (rx1>=2u && rx2>=2u) {
        x=RD(SAI1+RDR);
        WR(MAILBOX,x);
        WR(MAILBOX+4u,RD(SAI1+RDR));
        WR(MAILBOX+8u,RD(SAI2+RDR));
        WR(MAILBOX+12u,RD(SAI2+RDR));
    } else if (r1&FWF) {
        fail(); return;
    }
    if (t1&(FWF|FRF)) {
        if (tx1>30u || tx2>30u) {
            fail(); return;
        }
        uint32_t y=attenuate(x);
        WR(SAI1+TDR,y); WR(SAI1+TDR,y);
        WR(SAI2+TDR,y); WR(SAI2+TDR,y);
        /* Reuse the already identified eight-word stock observation window.
         * These are telemetry/history for this temporary IRQ, NOT an
         * allocation in a future independent image. */
        for (unsigned i=4;i<8;i++) WR(MAILBOX+4u*i,y);
    }
    barrier();
}
