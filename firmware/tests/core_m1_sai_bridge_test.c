#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "core_m1_sai_bridge.h"
#include "rt1052.h"

#define FWF (1u<<17)
typedef struct {
    uint32_t tcsr[2],rcsr[2],rx[2][32];
    unsigned rp[2],wp[2],tx_rp[2],tx_wp[2];
    unsigned reads,writes,mask_writes,accesses;
    uint8_t late_error;
    uint32_t cycles,step;
} sim_t;
static unsigned level(unsigned r,unsigned w) {return (w-r)&63u;}
static uint32_t pointer(unsigned r,unsigned w) {return (w<<16)|r;}
static uint32_t read(void *ctx,uint32_t a)
{
    sim_t *s=ctx; ++s->accesses;
    unsigned p=a>=SAI2_BASE;
    switch(a-(p?SAI2_BASE:SAI1_BASE)) {
    case SAI_TCSR: return s->tcsr[p];
    case SAI_RCSR: return s->rcsr[p];
    case SAI_TFR0: return pointer(s->tx_rp[p],s->tx_wp[p]);
    case SAI_RFR0: return pointer(s->rp[p],s->wp[p]);
    case SAI_RDR0: {
        assert(level(s->rp[p],s->wp[p]));
        uint32_t v=s->rx[p][s->rp[p]&31u];
        s->rp[p]=(s->rp[p]+1u)&63u; ++s->reads;
        if(s->late_error) s->rcsr[1]|=SAI_CSR_FEF;
        return v;
    }
    default: assert(0); return 0;
    }
}
static void write(void *ctx,uint32_t a,uint32_t v)
{
    sim_t *s=ctx; ++s->accesses;
    if(a==0xe000e184u) {
        assert(v==0x03000000u); ++s->mask_writes; return;
    }
    unsigned p=a>=SAI2_BASE;
    assert(a==(p?SAI2_BASE:SAI1_BASE)+SAI_TDR0 && v==0);
    assert(level(s->tx_rp[p],s->tx_wp[p])<32);
    s->tx_wp[p]=(s->tx_wp[p]+1u)&63u;
    ++s->writes;
}
static uint32_t cycles(void *ctx)
{
    sim_t *s=ctx; uint32_t v=s->cycles;s->cycles+=s->step;return v;
}
static void push(sim_t *s,unsigned p,uint32_t v)
{
    assert(level(s->rp[p],s->wp[p])<32u);
    s->rx[p][s->wp[p]&31u]=v;s->wp[p]=(s->wp[p]+1u)&63u;
}
static int32_t value(unsigned frame,unsigned port,unsigned slot)
{
    int32_t v=(int32_t)((frame+1u)*1024u);
    if(port==0 && slot==0) return v+64;
    if(port==0 && slot==1) return -v;
    if(port==1 && slot==0) return v;
    return -v-128;
}
static void inject(sim_t *s,unsigned first,unsigned count)
{
    for(unsigned i=0;i<count;++i)
        for(unsigned p=0;p<2;++p) for(unsigned k=0;k<2;++k)
            push(s,p,(uint32_t)value(first+i,p,k));
}
static void tx_request(sim_t *s)
{
    /* Simulate consumption of previously queued pair and request another.
     * Independent from RX batch cadence; not a physical timing model. */
    for(unsigned p=0;p<2;++p) s->tx_rp[p]=s->tx_wp[p];
    s->tcsr[0]|=FWF;
}
static const core_sai_bridge_conditions_t conditions={1,1,1,1};
static const core_signal_policy_t policy={
    .gate={-60,-20,1,21,10,110,5,3,0.01f},
    .eq={1,1},.output={1,0.8f,100}
};
static void off(core_session_t *s,uint8_t b)
{
    const uint8_t h[5]={b,0x81,0,0,0};
    for(unsigned i=0;i<5;++i) assert(core_rx_push_byte(&s->rx,h[i],0));
    assert(core_session_poll(s)==CORE_STREAM_HEADER);
}
static void setup(core_session_t *s,core_blocks_t *blocks,core_sai_bridge_t *bridge,
    sim_t *f,uint32_t seq)
{
    memset(f,0,sizeof *f);
    assert(core_session_init(s,0,50));
    off(s,0xf5);off(s,0xf6);
    assert(core_session_publish(s,&policy)==CORE_SESSION_PUBLISHED);
    assert(core_blocks_init(blocks,s,(core_block_route_t){2,1},seq));
    assert(core_sai_bridge_init(bridge,blocks,read,write,f));
    assert(!f->accesses);
}
static void verify_failure(core_session_t *s,core_blocks_t *blocks,
    core_sai_bridge_t *b,sim_t *f,core_sai_bridge_result_t expected)
{
    assert(!b->sai.armed && b->error==expected && b->used==0);
    assert(f->mask_writes==1 && core_blocks_error(blocks)!=CORE_BLOCK_ERROR_NONE);
    assert(core_session_error(s)!=CORE_SESSION_ERROR_NONE);
    unsigned accesses=f->accesses;
    assert(core_sai_bridge_irq(b,0,&conditions)==expected);
    assert(core_sai_bridge_irq(b,1,&conditions)==expected);
    assert(f->accesses==accesses);
    assert(core_blocks_work(blocks)==CORE_BLOCK_WORK_FAULT);
    assert(!core_session_audio_arm(s));
}
static void streaming(void)
{
    core_session_t s;core_blocks_t blocks;core_sai_bridge_t b;sim_t f;
    const uint32_t start=UINT32_MAX-3u;
    setup(&s,&blocks,&b,&f,start);
    assert(core_sai_bridge_irq(&b,0,&conditions)==CORE_SAI_BRIDGE_NOT_ARMED);
    core_audio_sai_snapshot_t snap;
    assert(core_sai_bridge_snapshot(&b,&conditions,10,&snap));
    assert(!snap.armed && !snap.rx_pairs && !snap.tx_pairs && snap.fault==CORE_SAI_OK);
    assert(!f.accesses);
    assert(core_sai_bridge_arm(&b,&conditions));
    assert(!f.accesses);
    unsigned frame=0, bursts=0, delivered=0;
    const unsigned total=200u*CORE_BLOCK_FRAMES;
    while(frame<total) {
        unsigned n=(bursts%8u)+1u;
        if(n>total-frame) n=total-frame;
        inject(&f,frame,n);
        tx_request(&f);
        assert(core_sai_bridge_irq(&b,0,&conditions)==CORE_SAI_BRIDGE_OK);
        frame+=n; ++bursts;
        assert(b.used==frame%CORE_BLOCK_FRAMES);
        assert(b.sai.rx_pairs==frame);
        assert(level(f.rp[0],f.wp[0])==0 && level(f.rp[1],f.wp[1])==0);
        if(b.blocks_delivered!=delivered) {
            assert(b.blocks_delivered==delivered+1u);
            ++delivered;
            assert(b.seq==start+delivered);
            /* Test observes the producer-owned ready RX only with audio
             * owner quiescent; then consumes outside the IRQ. */
            assert(atomic_load(&blocks.rx_ready));
            for(unsigned j=0;j<CORE_BLOCK_FRAMES;++j)
                for(unsigned p=0;p<2;++p) for(unsigned k=0;k<2;++k)
                    assert(blocks.rx.frame[j].sai[p][k]==value((delivered-1u)*64u+j,p,k));
            if(delivered>10u) {
                /* The computed, nonzero prior block is discarded. Actual
                 * TX callback above asserts EVERY word is zero. */
                for(unsigned j=0;j<64u;++j) for(unsigned p=0;p<2;++p) {
                    const unsigned i=(delivered-2u)*64u+j;
                    assert(b.discard.frame[j].sai[p][0]==value(i,1,0));
                    assert(b.discard.frame[j].sai[p][1]==value(i,0,1));
                }
            }
            assert(core_blocks_work(&blocks)==CORE_BLOCK_PROCESSED);
            if(delivered==1u) assert(core_session_audio_arm(&s));
        } else assert(core_blocks_work(&blocks)==CORE_BLOCK_IDLE);
    }
    assert(delivered==200u && f.reads==total*4u && f.writes==bursts*4u && !f.mask_writes);
    unsigned accesses=f.accesses;
    assert(core_sai_bridge_snapshot(&b,&conditions,20,&snap));
    assert(snap.armed && snap.observed_ms==20 && snap.tx_pairs==bursts &&
           snap.rx_pairs==total && snap.fault==CORE_SAI_OK && f.accesses==accesses);
    printf("SAI bridge: %u bursts, %u blocks, %u four-slot frames, %u verified zero TX words\n",
        bursts,delivered,total,f.writes);
}

int main(void)
{
    core_session_t s;core_blocks_t blocks;core_sai_bridge_t b;sim_t f;
    setup(&s,&blocks,&b,&f,0);
    core_sai_bridge_conditions_t bad=conditions;bad.external_mute_verified=0;
    assert(!core_sai_bridge_arm(&b,&bad));
    assert(!f.accesses && !b.sai.armed && b.error==CORE_SAI_BRIDGE_PRECONDITION);

    setup(&s,&blocks,&b,&f,0);
    assert(core_sai_bridge_arm(&b,&conditions));
    /* Partial peer pair cannot be consumed, then both pairs align under
     * caller's independently established frame alignment contract. */
    push(&f,0,0x80000000u);push(&f,0,0x7fffffffu);
    push(&f,1,0xffffffffu);
    assert(core_sai_bridge_irq(&b,0,&conditions)==CORE_SAI_BRIDGE_OK);
    assert(!f.reads);
    push(&f,1,0);
    assert(core_sai_bridge_irq(&b,0,&conditions)==CORE_SAI_BRIDGE_OK);
    assert(b.used==1 && b.capture.frame[0].sai[0][0]==INT32_MIN);
    assert(b.capture.frame[0].sai[0][1]==INT32_MAX && b.capture.frame[0].sai[1][0]==-1);
    /* Peer IRQ alone must never pump audio. */
    unsigned reads=f.reads;
    assert(core_sai_bridge_irq(&b,1,&conditions)==CORE_SAI_BRIDGE_OK);
    assert(f.reads==reads && b.used==1);
    assert(core_sai_bridge_irq(&b,0,&bad)==CORE_SAI_BRIDGE_PRECONDITION);
    verify_failure(&s,&blocks,&b,&f,CORE_SAI_BRIDGE_PRECONDITION);

    /* A full FIFO drains in two bounded calls, preserving the tail. */
    setup(&s,&blocks,&b,&f,0);
    assert(core_sai_bridge_arm(&b,&conditions));
    inject(&f,0,16);
    assert(core_sai_bridge_irq(&b,0,&conditions)==CORE_SAI_BRIDGE_OK);
    assert(b.used==8 && level(f.rp[0],f.wp[0])==16 && level(f.rp[1],f.wp[1])==16);
    assert(core_sai_bridge_irq(&b,0,&conditions)==CORE_SAI_BRIDGE_OK);
    assert(b.used==16 && !level(f.rp[0],f.wp[0]) && !level(f.rp[1],f.wp[1]));
    for(unsigned i=0;i<16;++i)
        for(unsigned p=0;p<2;++p) for(unsigned k=0;k<2;++k)
            assert(b.capture.frame[i].sai[p][k]==value(i,p,k));

    /* A late FIFO error in the last frame of a block cannot publish it. */
    setup(&s,&blocks,&b,&f,0);
    assert(core_sai_bridge_arm(&b,&conditions));
    for(unsigned i=0;i<7;++i) {
        inject(&f,i*8,8);
        assert(core_sai_bridge_irq(&b,0,&conditions)==CORE_SAI_BRIDGE_OK);
    }
    inject(&f,56,7);assert(core_sai_bridge_irq(&b,0,&conditions)==CORE_SAI_BRIDGE_OK);
    assert(b.used==63u);
    inject(&f,63,1);f.late_error=1;
    assert(core_sai_bridge_irq(&b,0,&conditions)==CORE_SAI_BRIDGE_SAI_FAULT);
    assert(!atomic_load(&blocks.rx_ready) && b.sai.fault==CORE_SAI_FIFO_ERROR);
    verify_failure(&s,&blocks,&b,&f,CORE_SAI_BRIDGE_SAI_FAULT);

    setup(&s,&blocks,&b,&f,0);
    assert(core_sai_bridge_arm(&b,&conditions));
    f.tcsr[1]=FWF|(1u<<9);
    assert(core_sai_bridge_irq(&b,1,&conditions)==CORE_SAI_BRIDGE_SAI_FAULT);
    assert(b.sai.fault==CORE_SAI_PEER_IRQ);
    verify_failure(&s,&blocks,&b,&f,CORE_SAI_BRIDGE_SAI_FAULT);

    /* Missing worker at second completed capture block. */
    setup(&s,&blocks,&b,&f,0);
    assert(core_sai_bridge_arm(&b,&conditions));
    for(unsigned i=0;i<16;++i) {
        inject(&f,i*8,8);
        core_sai_bridge_result_t r=core_sai_bridge_irq(&b,0,&conditions);
        assert(r==(i==15?CORE_SAI_BRIDGE_BLOCK_FAULT:CORE_SAI_BRIDGE_OK));
    }
    assert(b.blocks_delivered==1 && core_blocks_error(&blocks)==CORE_BLOCK_ERROR_DEADLINE);
    verify_failure(&s,&blocks,&b,&f,CORE_SAI_BRIDGE_BLOCK_FAULT);

    /* A UART failure suppresses subsequent MMIO service apart from mask. */
    setup(&s,&blocks,&b,&f,0);
    assert(core_sai_bridge_arm(&b,&conditions));
    core_rx_transport_lost(&s.rx);
    core_audio_sai_snapshot_t snap;
    unsigned accesses=f.accesses;
    assert(core_sai_bridge_snapshot(&b,&conditions,50,&snap));
    assert(snap.fault==CORE_SAI_EXTERNAL && snap.armed && f.accesses==accesses);
    assert(core_sai_bridge_irq(&b,0,&conditions)==CORE_SAI_BRIDGE_BLOCK_FAULT);
    assert(f.accesses==accesses+1 && core_session_error(&s)==CORE_SESSION_ERROR_RX);
    verify_failure(&s,&blocks,&b,&f,CORE_SAI_BRIDGE_BLOCK_FAULT);

    /* Simulated IRQ timing, including the boundary exchange on the 8th
     * burst. Late publication may exist, but is invalidated before use. */
    setup(&s,&blocks,&b,&f,0);
    f.step=100; f.cycles=UINT32_MAX-10;
    assert(core_sai_bridge_enable_timing(&b,100,cycles,&f));
    assert(core_sai_bridge_arm(&b,&conditions));
    for(unsigned i=0;i<7;++i) {
        inject(&f,i*8,8);
        assert(core_sai_bridge_irq(&b,0,&conditions)==CORE_SAI_BRIDGE_OK);
    }
    assert(b.irq_meter.samples==7 && b.irq_meter.max_cycles==100);
    f.step=101;inject(&f,56,8);
    assert(core_sai_bridge_irq(&b,0,&conditions)==CORE_SAI_BRIDGE_TIMING);
    assert(b.irq_meter.fault==CORE_TIMING_OVER_BUDGET);
    verify_failure(&s,&blocks,&b,&f,CORE_SAI_BRIDGE_TIMING);
    streaming();
    puts("Muted SAI IRQ adapter tests passed");
    return 0;
}
