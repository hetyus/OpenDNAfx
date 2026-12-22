#include <assert.h>
#include <string.h>
#include "core_m1_audio_diag.h"
#include "rt1052.h"

typedef struct {
    uint8_t regs[21];
    uint32_t now, writes, reads;
    uint32_t sai_writes, sai_reads, sai_error;
    uint8_t io_fail;
} sim_t;
typedef struct {
    sim_t sim;
    core_audio_diag_t audio;
    core_sai_diag_t sai;
    core_codec_conditions_t c;
    core_audio_sai_snapshot_t snap;
} fixture_t;

static int rd(void *ctx,uint8_t a,uint8_t r,uint8_t *v)
{
    sim_t *s=ctx; assert(a==0x11 && r<=0x14 && r!=0x0c);
    ++s->reads;
    if(s->io_fail) return -1;
    *v=s->regs[r]; return 0;
}
static int wr(void *ctx,uint8_t a,uint8_t r,uint8_t v)
{
    sim_t *s=ctx; assert(a==0x11);
    assert((r==0x14 && v==0x3a)||(r==0 && v==0x31));
    ++s->writes; s->regs[r]=v; return 0;
}
static uint32_t now_ms(void *ctx) { return ((sim_t*)ctx)->now; }
static uint32_t mmio_read(void *ctx,uint32_t a)
{
    sim_t *s=ctx;
    unsigned p=a>=SAI2_BASE;
    switch(a-(p?SAI2_BASE:SAI1_BASE)) {
    case SAI_TCSR: return (p==0?(1u<<17):0u)|s->sai_error;
    case SAI_RCSR: return 0;
    case SAI_TFR0: return 0;
    case SAI_RFR0: return 2u<<16;
    case SAI_RDR0: ++s->sai_reads; return 123;
    default: assert(0); return 0;
    }
}
static void mmio_write(void *ctx,uint32_t a,uint32_t v)
{
    sim_t *s=ctx;
    if(a==0xe000e184u) { assert(v==0x03000000u); return; }
    assert((a==SAI1_BASE+SAI_TDR0 || a==SAI2_BASE+SAI_TDR0) && v==0);
    ++s->sai_writes;
}
static void init(fixture_t *f)
{
    memset(f,0,sizeof *f);
    const uint8_t defaults[]={0,12,12,0,34,34,48,48,48,48,0,0,0,0,24,24,24,24,4,5,10};
    memcpy(f->sim.regs,defaults,sizeof defaults);
    core_audio_diag_init(&f->audio,rd,wr,now_ms,&f->sim);
    f->sai.read=mmio_read; f->sai.write=mmio_write; f->sai.ctx=&f->sim;
    f->c=(core_codec_conditions_t){1,1,1,0,0,100};
}
static core_audio_phase_t step(fixture_t *f)
{
    f->snap.armed=f->sai.armed;
    f->snap.fault=f->sai.fault;
    f->snap.tx_pairs=f->sai.tx_pairs;
    f->snap.rx_pairs=f->sai.rx_pairs;
    f->snap.observed_ms=f->sim.now;
    return core_audio_diag_step(&f->audio,&f->c,&f->snap);
}
static void arm(fixture_t *f)
{
    f->sai.armed=1;
    f->snap.exclusive_owner_verified=f->snap.frame_alignment_verified=1;
    f->c.audio_clocks_verified=f->c.zero_tx_verified=1;
}
static core_audio_phase_t pump(fixture_t *f,unsigned elapsed)
{
    f->sim.now+=elapsed;
    assert(core_sai_service(&f->sai,0)==CORE_SAI_OK);
    return step(f);
}
static void settle(fixture_t *f)
{
    assert(step(f)==CORE_AUDIO_WAIT_STREAM);
    assert(f->sim.writes==1 && f->sim.regs[0]==0);
    assert(step(f)==CORE_AUDIO_WAIT_STREAM);
    arm(f);
    assert(step(f)==CORE_AUDIO_WAIT_STREAM);
    assert(step(f)==CORE_AUDIO_WAIT_STREAM && f->sim.writes==1);
    assert(pump(f,1)==CORE_AUDIO_SETTLE);
    assert(f->sim.writes==2 && f->sim.regs[0]==0x31);
}
static void capture(fixture_t *f)
{
    settle(f);
    for(unsigned i=0;i<5;i++) assert(pump(f,5)==CORE_AUDIO_SETTLE);
    assert(pump(f,5)==CORE_AUDIO_CAPTURE_BASELINE);
    assert(pump(f,1)==CORE_AUDIO_WAIT_CAPTURE);
    assert(step(f)==CORE_AUDIO_WAIT_CAPTURE); /* no new data */
    assert(pump(f,1)==CORE_AUDIO_CAPTURE);
    assert(f->sim.writes==2 && f->sim.sai_writes>0 && f->sim.sai_reads>0);
}
int main(void)
{
    fixture_t f;
    init(&f); f.c.physical_identity_verified=0;
    assert(step(&f)==CORE_AUDIO_WAIT_RESET && !f.sim.reads && !f.sim.writes);
    f.c.physical_identity_verified=1; f.c.pdn_high_ms=99;
    assert(step(&f)==CORE_AUDIO_WAIT_RESET && !f.sim.reads);
    f.c.pdn_high_ms=100; capture(&f);
    assert(pump(&f,1)==CORE_AUDIO_CAPTURE);
    f.c.external_mute_verified=0;
    assert(step(&f)==CORE_AUDIO_FAILED && f.audio.error==CORE_AUDIO_PRECONDITION);
    f.c.external_mute_verified=1;
    assert(step(&f)==CORE_AUDIO_FAILED && f.sim.writes==2);
    init(&f); arm(&f);
    assert(step(&f)==CORE_AUDIO_FAILED && !f.sim.writes);
    init(&f); assert(step(&f)==CORE_AUDIO_WAIT_STREAM); arm(&f);
    f.snap.frame_alignment_verified=0;
    assert(step(&f)==CORE_AUDIO_FAILED && f.sim.writes==1);
    init(&f); assert(step(&f)==CORE_AUDIO_WAIT_STREAM); arm(&f);
    assert(step(&f)==CORE_AUDIO_WAIT_STREAM); f.sim.now+=5;
    assert(step(&f)==CORE_AUDIO_WAIT_STREAM); f.sim.now+=5;
    assert(step(&f)==CORE_AUDIO_FAILED && f.audio.error==CORE_AUDIO_TX_STALL);
    assert(f.sim.writes==1 && f.sim.regs[0]==0);
    init(&f); settle(&f); f.c.zero_tx_verified=0;
    assert(step(&f)==CORE_AUDIO_FAILED && f.audio.error==CORE_AUDIO_PRECONDITION);
    init(&f); settle(&f); f.sim.sai_error=SAI_CSR_FEF;
    assert(core_sai_service(&f.sai,0)==CORE_SAI_FIFO_ERROR);
    assert(step(&f)==CORE_AUDIO_FAILED && f.audio.error==CORE_AUDIO_SAI);
    init(&f); f.sim.io_fail=1;
    assert(step(&f)==CORE_AUDIO_FAILED && f.audio.error==CORE_AUDIO_CODEC);
    assert(!f.sim.writes);
    init(&f); settle(&f); f.sim.now+=3;
    assert(core_audio_diag_step(&f.audio,&f.c,&f.snap)==CORE_AUDIO_FAILED);
    assert(f.audio.error==CORE_AUDIO_STALE);
    init(&f); settle(&f); f.sim.now+=10;
    assert(step(&f)==CORE_AUDIO_FAILED && f.audio.error==CORE_AUDIO_STALE);
    init(&f); settle(&f); f.sim.now+=5;
    assert(step(&f)==CORE_AUDIO_SETTLE); f.sim.now+=5;
    assert(step(&f)==CORE_AUDIO_FAILED && f.audio.error==CORE_AUDIO_TX_STALL);
    init(&f); capture(&f); f.sim.now+=5; ++f.sai.tx_pairs;
    assert(step(&f)==CORE_AUDIO_CAPTURE); f.sim.now+=5; ++f.sai.tx_pairs;
    assert(step(&f)==CORE_AUDIO_FAILED && f.audio.error==CORE_AUDIO_RX_STALL);
    init(&f); settle(&f); f.sai.tx_pairs--;
    assert(step(&f)==CORE_AUDIO_FAILED && f.audio.error==CORE_AUDIO_COUNTER);
    init(&f); f.sim.now=0xfffffff0u; f.sai.tx_pairs=0xffffffffu;
    capture(&f); /* elapsed and counter wrap are valid */
    return 0;
}
