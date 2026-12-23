#include "core_m1_ram_init.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define XIP_WORDS ((CORE_RAM_XIP_END-CORE_RAM_XIP_START)/4)
#define ITCM_WORDS (CORE_RAM_ITCM_END/4)
#define DTCM_WORDS ((CORE_RAM_STACK_TOP-CORE_RAM_DTCM_START)/4)
static uint32_t xip[XIP_WORDS], itcm[ITCM_WORDS], dtcm[DTCM_WORDS];

typedef struct {
    unsigned reads, writes;
    unsigned fail_read, fail_write, corrupt_write;
} sim_t;

static uint32_t *cell(uint32_t a, bool writable)
{
    assert(!(a & 3));
    if (!writable && a >= CORE_RAM_XIP_START && a < CORE_RAM_XIP_END)
        return &xip[(a-CORE_RAM_XIP_START)/4];
    if (a < CORE_RAM_ITCM_END) return &itcm[a/4];
    /* Stack is never accessible through the mock I/O boundary. */
    assert(a >= CORE_RAM_DTCM_START && a < CORE_RAM_STACK_LOW);
    return &dtcm[(a-CORE_RAM_DTCM_START)/4];
}
static bool rd(void *ctx,uint32_t a,uint32_t *v)
{
    sim_t *s=ctx;
    if (++s->reads == s->fail_read) return false;
    *v=*cell(a,false);return true;
}
static bool wr(void *ctx,uint32_t a,uint32_t v)
{
    sim_t *s=ctx;
    if (++s->writes == s->fail_write) return false;
    *cell(a,true)=v^(s->writes==s->corrupt_write ? 1u:0u);
    return true;
}
static core_ram_plan_t plan(void)
{
    return (core_ram_plan_t){
        .text={0x60002400,0x1000},
        .ramfunc={0x60003400,0,16},
        .data={0x60003410,0x20000000,12},
        .bss={0x2000000C,20},
        .vector_base=CORE_RAM_XIP_START,
        .stack_low=CORE_RAM_STACK_LOW,.stack_top=CORE_RAM_STACK_TOP};
}
static core_ram_observation_t observed(void)
{
    return (core_ram_observation_t){
        .gpr17=CORE_RAM_BANK_MAP,.gpr16=4,.msp=CORE_RAM_STACK_TOP-128,
        .conditions=CORE_RAM_REQUIRED,.primask=1,.cpacr=15u<<20,.vtor=CORE_RAM_XIP_START};
}
static core_ram_report_t run(core_ram_plan_t p,core_ram_observation_t o,sim_t *s)
{
    const core_ram_io_t io={rd,wr,s};
    return core_ram_init_model(&p,&o,&io);
}
static void reject(core_ram_plan_t p,core_ram_observation_t o,core_ram_status_t why)
{
    sim_t s={0};
    core_ram_report_t r=run(p,o,&s);
    assert(r.status==why && r.stage==CORE_RAM_NONE && !r.words_written);
    assert(!s.reads && !s.writes);
}

int main(void)
{
    const core_ram_banks_t b=core_ram_decode_banks(CORE_RAM_BANK_MAP);
    assert(b.itcm==128*1024 && b.dtcm==320*1024 && b.ocram==64*1024 && !b.disabled);
    assert(core_ram_decode_banks(0).disabled==512*1024);
    assert(core_ram_decode_banks(UINT32_MAX).itcm==512*1024);

    core_ram_plan_t p=plan();core_ram_observation_t o=observed();
    memset(itcm,0xA5,sizeof itcm);memset(dtcm,0xA5,sizeof dtcm);
    for (unsigned i=0;i<XIP_WORDS;++i) xip[i]=(i*17u)^0x12345678u;
    sim_t s={0};core_ram_report_t r=run(p,o,&s);
    assert(r.status==CORE_RAM_OK && r.stage==CORE_RAM_NONE && r.words_written==12);
    assert(s.writes==12 && s.reads==19);
    for (unsigned i=0;i<4;i++) assert(itcm[i]==*cell(p.ramfunc.load+4*i,false));
    assert(itcm[4]==0xA5A5A5A5);
    for (unsigned i=0;i<3;i++) assert(dtcm[i]==*cell(p.data.load+4*i,false));
    for (unsigned i=3;i<8;i++) assert(dtcm[i]==0);
    for (unsigned i=8;i<DTCM_WORDS;i++) assert(dtcm[i]==0xA5A5A5A5);

    #define BAD_PLAN(field, value) do { p=plan(); p.field=(value); reject(p,o,CORE_RAM_BAD_PLAN); } while(0)
    BAD_PLAN(vector_base,0x60000000);BAD_PLAN(stack_low,CORE_RAM_STACK_LOW+4);
    BAD_PLAN(stack_top,CORE_RAM_STACK_TOP+8);
    BAD_PLAN(text.address,CORE_RAM_XIP_START);BAD_PLAN(text.bytes,0);
    BAD_PLAN(text.bytes,UINT32_MAX-3);BAD_PLAN(text.address,0x60002401);
    BAD_PLAN(ramfunc.load,CORE_RAM_XIP_START);
    BAD_PLAN(ramfunc.load,0x60002400);BAD_PLAN(ramfunc.load,CORE_RAM_XIP_END-4);
    BAD_PLAN(ramfunc.run,CORE_RAM_ITCM_END-4);
    BAD_PLAN(ramfunc.run,UINT32_MAX-3);BAD_PLAN(ramfunc.bytes,0);
    BAD_PLAN(data.load,0x60003404);BAD_PLAN(data.run,CORE_RAM_STACK_LOW-4);
    BAD_PLAN(data.run,0x20200000);BAD_PLAN(data.run,0x80000000);
    BAD_PLAN(data.run,0x40000000);BAD_PLAN(bss.address,CORE_RAM_DTCM_START+4);
    BAD_PLAN(bss.address,CORE_RAM_STACK_LOW-4);BAD_PLAN(bss.bytes,0);
    BAD_PLAN(bss.bytes,UINT32_MAX-3);BAD_PLAN(bss.bytes,19);
    p=plan();p.ramfunc=(core_ram_copy_t){0};p.data=(core_ram_copy_t){0};
    p.bss=(core_ram_span_t){0};s=(sim_t){0};r=run(p,o,&s);
    assert(r.status==CORE_RAM_OK && !s.reads && !s.writes);

    /* Exact upper endpoints, adjacent loads, full ITCM including address zero. */
    p=plan();p.ramfunc=(core_ram_copy_t){0x60004000,0,CORE_RAM_ITCM_END};
    p.data=(core_ram_copy_t){CORE_RAM_XIP_END-4,CORE_RAM_STACK_LOW-4,4};
    p.bss=(core_ram_span_t){CORE_RAM_DTCM_START,CORE_RAM_STACK_LOW-CORE_RAM_DTCM_START-4};
    s=(sim_t){0};r=run(p,o,&s);
    assert(r.status==CORE_RAM_OK && r.words_written==(CORE_RAM_ITCM_END+CORE_RAM_STACK_LOW-CORE_RAM_DTCM_START)/4);
    assert(dtcm[DTCM_WORDS-1]==0xA5A5A5A5);
    assert(dtcm[(CORE_RAM_STACK_LOW-CORE_RAM_DTCM_START)/4-1]==xip[XIP_WORDS-1]);

    p=plan();for (unsigned bit=1;bit<=16;bit*=2) {
        o=observed();o.conditions^=bit;reject(p,o,CORE_RAM_BAD_OBSERVATION);
    }
    o=observed();o.gpr17^=1;reject(p,o,CORE_RAM_BAD_OBSERVATION);
    /* Exchange bank 0 and 14: identical capacities, incorrect bank map. */
    o=observed();o.gpr17^=3u|(3u<<28);
    core_ram_banks_t swapped=core_ram_decode_banks(o.gpr17);
    assert(swapped.dtcm==b.dtcm && swapped.itcm==b.itcm && swapped.ocram==b.ocram);
    reject(p,o,CORE_RAM_BAD_OBSERVATION);
    o=observed();o.gpr16=0;reject(p,o,CORE_RAM_BAD_OBSERVATION);
    o=observed();o.msp=CORE_RAM_STACK_LOW;reject(p,o,CORE_RAM_BAD_OBSERVATION);
    o=observed();o.msp=CORE_RAM_STACK_TOP+8;reject(p,o,CORE_RAM_BAD_OBSERVATION);
    o=observed();o.msp-=4;reject(p,o,CORE_RAM_BAD_OBSERVATION);
    o=observed();o.msp=CORE_RAM_STACK_LOW+CORE_RAM_MIN_STACK_HEADROOM-8;reject(p,o,CORE_RAM_BAD_OBSERVATION);
    #define BAD_OBS(field, value) do { o=observed(); o.field=(value); reject(p,o,CORE_RAM_BAD_OBSERVATION); } while(0)
    BAD_OBS(primask,0);BAD_OBS(control,1);BAD_OBS(control,2);BAD_OBS(control,4);
    BAD_OBS(ipsr,3);BAD_OBS(ccr,1u<<16);BAD_OBS(ccr,1u<<17);
    BAD_OBS(cpacr,0);BAD_OBS(cpacr,3u<<20);BAD_OBS(vtor,0);
    o=observed();
    assert(core_ram_init_model(&p,&o,0).status==CORE_RAM_BAD_IO);
    assert(core_ram_init_model(0,&o,0).status==CORE_RAM_BAD_PLAN);
    assert(core_ram_init_model(&p,0,0).status==CORE_RAM_BAD_OBSERVATION);

    assert(core_ram_validate(&p,&o)==CORE_RAM_OK);
    s=(sim_t){.fail_read=1};r=run(p,o,&s);
    assert(r.status==CORE_RAM_READ_FAILED && r.stage==CORE_RAM_RAMFUNC && r.address==p.ramfunc.load && !r.words_written && !s.writes);
    s=(sim_t){.fail_write=5};r=run(p,o,&s);
    assert(r.status==CORE_RAM_WRITE_FAILED && r.stage==CORE_RAM_DATA && r.address==p.data.run && r.words_written==4 && s.writes==5);
    s=(sim_t){.fail_read=2};r=run(p,o,&s);
    assert(r.status==CORE_RAM_READ_FAILED && r.stage==CORE_RAM_RAMFUNC && r.address==0 && r.words_written==1 && s.writes==1);
    s=(sim_t){.corrupt_write=8};r=run(p,o,&s);
    assert(r.status==CORE_RAM_VERIFY_FAILED && r.stage==CORE_RAM_BSS && r.address==p.bss.address && r.words_written==8 && s.writes==8);
    puts("Core RAM initialization model: geometry, boundaries, exact copy/zero, stack protection, fault gates PASS");
}
