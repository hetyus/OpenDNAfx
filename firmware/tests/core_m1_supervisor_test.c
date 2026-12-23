#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "core_m1_supervisor.h"
#include "rt1052.h"

typedef struct {
    core_session_t session;
    core_blocks_t blocks;
    core_sai_bridge_t bridge;
    core_supervisor_t supervisor;
    core_supervisor_conditions_t c;
    uint8_t regs[21];
    uint32_t now,reads,writes,tx_words,rx_words,mask_writes;
    unsigned depth,enters,leaves,rx_count[2],pairs;
    unsigned fail_read,inject_rx_loss,slow_read;
    uint8_t tx_request,sai_fault;
} fixture_t;

static uintptr_t enter(void *ctx)
{
    fixture_t *f=ctx;
    assert(!f->depth); f->depth=1; ++f->enters;
    return 0x1234u;
}
static void leave(void *ctx,uintptr_t token)
{
    fixture_t *f=ctx;
    assert(f->depth==1 && token==0x1234u); f->depth=0; ++f->leaves;
}
static uint32_t now_ms(void *ctx) {return ((fixture_t*)ctx)->now;}
static int rd(void *ctx,uint8_t a,uint8_t r,uint8_t *v)
{
    fixture_t *f=ctx; assert(!f->depth && a==0x11 && r<=0x14 && r!=0x0c);
    ++f->reads;
    if(f->inject_rx_loss==f->reads) core_rx_transport_lost(&f->session.rx);
    if(f->slow_read==f->reads) f->now+=10;
    if(f->fail_read==f->reads) return -1;
    *v=f->regs[r]; return 0;
}
static int wr(void *ctx,uint8_t a,uint8_t r,uint8_t v)
{
    fixture_t *f=ctx; assert(!f->depth && a==0x11);
    assert((r==0x14 && v==CORE_CODEC_DIAG_MUTE)||(r==0 && v==CORE_CODEC_DIAG_ADC));
    ++f->writes; f->regs[r]=v; return 0;
}
static uint32_t mmio_read(void *ctx,uint32_t a)
{
    fixture_t *f=ctx;
    /* This callback is the simulated IRQ owner, not foreground I2C. */
    assert(!f->depth);
    unsigned p=a>=SAI2_BASE;
    switch(a-(p?SAI2_BASE:SAI1_BASE)) {
    case SAI_TCSR: return (p==0 && f->tx_request?1u<<17:0)|
        (f->sai_fault?SAI_CSR_FEF:0);
    case SAI_RCSR: return 0;
    case SAI_TFR0: return 0;
    case SAI_RFR0: return (f->pairs*2u)<<16;
    case SAI_RDR0:
        assert(f->rx_count[p]<f->pairs*2u);
        ++f->rx_count[p]; ++f->rx_words; return p?456u:123u;
    default: assert(0); return 0;
    }
}
static void mmio_write(void *ctx,uint32_t a,uint32_t v)
{
    fixture_t *f=ctx;
    if(a==0xe000e184u) {
        assert(v==0x03000000u);++f->mask_writes;return;
    }
    assert(!f->depth);
    assert((a==SAI1_BASE+SAI_TDR0 || a==SAI2_BASE+SAI_TDR0) && v==0);
    ++f->tx_words;
}
static void setup(fixture_t *f,uint32_t time)
{
    memset(f,0,sizeof *f);
    const uint8_t defaults[]={0,12,12,0,34,34,48,48,48,48,0,0,0,0,24,24,24,24,4,5,10};
    memcpy(f->regs,defaults,sizeof defaults);
    f->now=time;
    assert(core_session_init(&f->session,time,50));
    assert(core_blocks_init(&f->blocks,&f->session,(core_block_route_t){0,1},0));
    assert(core_sai_bridge_init(&f->bridge,&f->blocks,mmio_read,mmio_write,f));
    const core_supervisor_io_t io={rd,wr,now_ms,f,enter,leave,f};
    assert(core_supervisor_init(&f->supervisor,&f->bridge,&io));
    assert(!f->reads && !f->writes && !f->enters);
    f->c.codec=(core_codec_conditions_t){1,1,1,0,0,100};
    f->c.exclusive_owner_verified=f->c.frame_alignment_verified=1;
}
static core_supervisor_phase_t step(fixture_t *f)
{
    core_supervisor_phase_t result=core_supervisor_step(&f->supervisor,&f->c);
    assert(!f->depth && f->enters==f->leaves);
    return result;
}
static void to_arm(fixture_t *f)
{
    assert(step(f)==CORE_SUPERVISOR_WAIT_ARM);
    assert(f->writes==1 && f->regs[0]==0 && f->regs[0x14]==CORE_CODEC_DIAG_MUTE);
    f->c.codec.audio_clocks_verified=1;
    assert(core_supervisor_arm(&f->supervisor,&f->c));
    assert(f->supervisor.phase==CORE_SUPERVISOR_WAIT_ZERO && f->bridge.sai.armed);
}
static void burst(fixture_t *f,unsigned pairs,int tx)
{
    core_sai_bridge_conditions_t c={f->c.codec.external_mute_verified,
        f->c.exclusive_owner_verified,f->c.codec.audio_clocks_verified,
        f->c.frame_alignment_verified};
    f->pairs=pairs;f->rx_count[0]=f->rx_count[1]=0;f->tx_request=(uint8_t)tx;
    assert(core_sai_bridge_irq(&f->bridge,0,&c)==CORE_SAI_BRIDGE_OK);
    /* Independent worker consumes muted captures outside IRQ and I2C.
     * No session plan/arm or factory READY is needed for diagnostics. */
    core_block_work_t result=core_blocks_work(&f->blocks);
    assert(result==CORE_BLOCK_IDLE || result==CORE_BLOCK_PROCESSED);
}
static core_supervisor_phase_t pump(fixture_t *f)
{
    ++f->now;
    /* Model approximately 44 captured frames per millisecond by batches.
     * TX requests are abstract, not physical continuous FIFO timing. */
    for(unsigned i=0;i<5;++i) burst(f,8,1);
    burst(f,4,1);
    return step(f);
}
static void activate(fixture_t *f)
{
    to_arm(f);
    assert(step(f)==CORE_SUPERVISOR_WAIT_ZERO);
    assert(pump(f)==CORE_SUPERVISOR_WAIT_ZERO && f->writes==1);
    f->c.codec.zero_tx_verified=1;
    assert(step(f)==CORE_SUPERVISOR_TRACK && f->writes==1);
    assert(pump(f)==CORE_SUPERVISOR_TRACK);
    assert(f->supervisor.audio.phase==CORE_AUDIO_SETTLE && f->writes==2 &&
        f->regs[0]==CORE_CODEC_DIAG_ADC);
}
static void capture(fixture_t *f)
{
    activate(f);
    for(unsigned i=0;i<CORE_CODEC_ADC_GUARD_MS-1u;++i)
        assert(pump(f)==CORE_SUPERVISOR_TRACK);
    assert(f->supervisor.audio.phase==CORE_AUDIO_SETTLE);
    assert(pump(f)==CORE_SUPERVISOR_TRACK);
    assert(f->supervisor.audio.phase==CORE_AUDIO_CAPTURE_BASELINE);
    assert(pump(f)==CORE_SUPERVISOR_TRACK);
    assert(f->supervisor.audio.phase==CORE_AUDIO_WAIT_CAPTURE && f->supervisor.baseline_valid);
    unsigned wait=0;
    while(f->supervisor.phase!=CORE_SUPERVISOR_CAPTURE) {
        uint32_t prior=f->bridge.blocks_delivered-f->supervisor.baseline_blocks;
        assert(prior<CORE_SUPERVISOR_CAPTURE_BLOCKS && ++wait<10);
        core_supervisor_phase_t p=pump(f);
        assert(p==CORE_SUPERVISOR_TRACK || p==CORE_SUPERVISOR_CAPTURE);
    }
    assert(f->supervisor.audio.phase==CORE_AUDIO_CAPTURE &&
        f->bridge.blocks_delivered-f->supervisor.baseline_blocks>=3u);
    assert(!f->session.signal.armed && f->writes==2);
}
static void failed(fixture_t *f,core_supervisor_error_t e,unsigned masks)
{
    assert(f->supervisor.phase==CORE_SUPERVISOR_FAILED && f->supervisor.error==e);
    assert(!f->bridge.sai.armed && f->mask_writes==masks && !f->depth);
    assert(core_blocks_error(&f->blocks) && core_session_error(&f->session));
    unsigned reads=f->reads,writes=f->writes,enters=f->enters;
    assert(step(f)==CORE_SUPERVISOR_FAILED);
    assert(!core_supervisor_arm(&f->supervisor,&f->c));
    assert(f->reads==reads && f->writes==writes && f->enters==enters);
    assert(f->mask_writes==masks);
    assert(core_blocks_work(&f->blocks)==CORE_BLOCK_WORK_FAULT);
}
int main(void)
{
    fixture_t f;
    setup(&f,0);f.c.codec.physical_identity_verified=0;
    assert(step(&f)==CORE_SUPERVISOR_WAIT_RESET && !f.reads);
    f.c.codec.physical_identity_verified=1;f.c.codec.pdn_high_ms=99;
    assert(step(&f)==CORE_SUPERVISOR_WAIT_RESET && !f.reads);
    f.c.codec.pdn_high_ms=100;
    capture(&f);
    printf("Muted capture: %u blocks, %u RX words, %u zero TX words, only %u codec writes\n",
        f.bridge.blocks_delivered,f.rx_words,f.tx_words,f.writes);
    assert(pump(&f)==CORE_SUPERVISOR_CAPTURE);
    f.c.codec.external_mute_verified=0;
    assert(step(&f)==CORE_SUPERVISOR_FAILED);
    failed(&f,CORE_SUPERVISOR_PRECONDITION,1);

    setup(&f,0);f.c.codec.audio_clocks_verified=1;
    assert(!core_supervisor_arm(&f.supervisor,&f.c));
    failed(&f,CORE_SUPERVISOR_PRECONDITION,0);

    setup(&f,0);to_arm(&f);
    f.now+=CORE_SUPERVISOR_ZERO_LIMIT_MS;
    assert(step(&f)==CORE_SUPERVISOR_FAILED);
    assert(f.writes==1 && f.regs[0]==0);
    failed(&f,CORE_SUPERVISOR_ZERO_TIMEOUT,1);

    setup(&f,0);to_arm(&f);f.c.codec.zero_tx_verified=1;
    assert(step(&f)==CORE_SUPERVISOR_TRACK);
    f.now+=5; assert(step(&f)==CORE_SUPERVISOR_TRACK);
    f.now+=5; assert(step(&f)==CORE_SUPERVISOR_FAILED);
    assert(f.supervisor.audio.error==CORE_AUDIO_TX_STALL && f.writes==1);
    failed(&f,CORE_SUPERVISOR_AUDIO,1);

    setup(&f,0);f.fail_read=1;
    assert(step(&f)==CORE_SUPERVISOR_FAILED);
    assert(!f.writes); failed(&f,CORE_SUPERVISOR_AUDIO,0);

    /* Failure inside a codec read must abort further I2C and stop IRQ.
     * ADC power write has not happened yet. */
    setup(&f,0);to_arm(&f);f.c.codec.zero_tx_verified=1;
    assert(step(&f)==CORE_SUPERVISOR_TRACK);
    f.inject_rx_loss=f.reads+1;
    assert(pump(&f)==CORE_SUPERVISOR_FAILED);
    assert(f.reads==f.inject_rx_loss && f.writes==1 && f.regs[0]==0);
    assert(core_session_error(&f.session)==CORE_SESSION_ERROR_RX);
    failed(&f,CORE_SUPERVISOR_BRIDGE,1);

    /* A slow I2C transaction is caught on return, never proof of continuity. */
    setup(&f,0);f.slow_read=1;
    assert(step(&f)==CORE_SUPERVISOR_FAILED);
    assert(f.reads==1 && f.writes==0);
    failed(&f,CORE_SUPERVISOR_IO_SLOW,0);

    setup(&f,0);to_arm(&f);f.c.codec.zero_tx_verified=1;
    assert(step(&f)==CORE_SUPERVISOR_TRACK);
    f.slow_read=f.reads+1;
    assert(pump(&f)==CORE_SUPERVISOR_FAILED);
    assert(f.reads==f.slow_read && f.writes==1 && f.regs[0]==0);
    failed(&f,CORE_SUPERVISOR_IO_SLOW,1);

    setup(&f,0);activate(&f);
    f.sai_fault=1;f.pairs=0;
    core_sai_bridge_conditions_t bc={1,1,1,1};
    assert(core_sai_bridge_irq(&f.bridge,0,&bc)==CORE_SAI_BRIDGE_SAI_FAULT);
    assert(step(&f)==CORE_SUPERVISOR_FAILED);
    failed(&f,CORE_SUPERVISOR_BRIDGE,1);

    /* TX/RX may trickle without delivering a full block: fail before
     * acclaiming successful capture. */
    setup(&f,0);activate(&f);
    for(unsigned i=0;i<CORE_CODEC_ADC_GUARD_MS;++i) assert(pump(&f)==CORE_SUPERVISOR_TRACK);
    assert(pump(&f)==CORE_SUPERVISOR_TRACK && f.supervisor.baseline_valid);
    /* Force a freshly empty partial block while owners quiesced to isolate
     * complete-block progress watchdog from pair progress. */
    f.bridge.used=0;
    for(unsigned i=1;i<=CORE_AUDIO_PROGRESS_LIMIT_MS;++i) {
        ++f.now;burst(&f,1,1);
        assert(step(&f)==(i==CORE_AUDIO_PROGRESS_LIMIT_MS?CORE_SUPERVISOR_FAILED:CORE_SUPERVISOR_TRACK));
    }
    failed(&f,CORE_SUPERVISOR_BLOCK_STALL,1);

    setup(&f,UINT32_MAX-10u);capture(&f);
    core_supervisor_abort(&f.supervisor);
    failed(&f,CORE_SUPERVISOR_EXTERNAL,1);
    puts("Muted codec/SAI/DSP supervisor tests passed");
    return 0;
}
