/* Volatile takeover only, after factory clocks/codec setup.
 * All analogue and USB audio outputs must be physically disconnected.
 * Cold power cycle required on every exit. Never resume factory code. */
#include <stdint.h>
#ifndef CORE_DSP_RAM_RUNTIME
#error "Core RAM runtime is bench-only"
#endif
#define REG(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define T(n) REG(0x20000000u+4u*(n))
#define ISER(n) REG(0xe000e100u+4u*(n))
#define ICER(n) REG(0xe000e180u+4u*(n))
#define ICPR(n) REG(0xe000e280u+4u*(n))
#define LEADER (1u<<24)
extern void core_dsp_sai_irq(void);
static inline void sync(void) { __asm__ volatile ("dsb\nisb" ::: "memory"); }
static __attribute__((noreturn)) void stop(uint32_t cause)
{
    uint32_t ipsr;
    __asm__ volatile ("cpsid i\nmrs %0,ipsr" : "=r"(ipsr) :: "memory");
    T(5)=cause; T(6)=ipsr; T(2)=0xff;
    sync();
    for (;;) __asm__ volatile ("wfi");
}
__attribute__((noreturn)) void core_ram_fault(void) { stop(1); }
void core_ram_sai1_irq(void)
{
    ++T(4);
    core_dsp_sai_irq();
    if (!(ISER(1)&LEADER)) stop(2);
}
__attribute__((noreturn)) void core_ram_main(void)
{
    for (unsigned i=0;i<8;i++) T(i)=0;
    for (unsigned i=0;i<8;i++) REG(0x200000c4u+4*i)=0;
    T(0)=0x434f5245u; T(1)=1; T(2)=1;
    REG(0xe000e010u)=0;
    REG(0xe000ed04u)=0x0a000000u;
    unsigned groups=(REG(0xe000e004u)&15u)+1u;
    if (groups<2 || groups>8) stop(3);
    T(7)=groups;
    for (unsigned i=0;i<groups;i++) { ICER(i)=~0u; ICPR(i)=~0u; }
    sync();
    for (unsigned i=0;i<groups;i++) if (ISER(i)) stop(4);
    if ((REG(0xe000e438u)&255u)!=0) stop(5);
    ISER(1)=LEADER;
    sync();
    T(2)=2;
    __asm__ volatile ("cpsie i\nisb" ::: "memory");
    for (;;) {
        ++T(3);
        __asm__ volatile ("wfi" ::: "memory");
    }
}
