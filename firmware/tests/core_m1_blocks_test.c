#include <assert.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include "core_m1_blocks.h"

static const core_signal_policy_t policy={
    .gate={-60,-20,1,21,10,110,5,3,0.01f},
    .eq={1,1},.output={1,0.8f,100}
};
static void record(core_session_t *s,uint8_t b,uint8_t sub,uint16_t v)
{
    const uint8_t h[5]={b,sub,(uint8_t)(v>>14),
        (uint8_t)((v>>7)&127),(uint8_t)(v&127)};
    for(unsigned i=0;i<5;++i) assert(core_rx_push_byte(&s->rx,h[i],0));
    assert(core_session_poll(s)==CORE_STREAM_HEADER);
}
static void setup(core_session_t *s,core_blocks_t *b,core_block_route_t route,
    uint32_t seq)
{
    assert(core_session_init(s,0,50));
    record(s,0xf5,0x81,0); record(s,0xf6,0x81,0);
    assert(core_session_publish(s,&policy)==CORE_SESSION_PUBLISHED);
    assert(core_blocks_init(b,s,route,seq));
}
static void fill(core_block_wire_t *p,int32_t a,int32_t b,int32_t c,int32_t d)
{
    for(unsigned i=0;i<CORE_BLOCK_FRAMES;++i)
        p->frame[i]=(core_block_wire_frame_t){.sai={{a,b},{c,d}}};
}
static void check(const core_block_wire_t *p,int32_t left,int32_t right)
{
    for(unsigned i=0;i<CORE_BLOCK_FRAMES;++i)
        for(unsigned j=0;j<2;++j) {
            assert(p->frame[i].sai[j][0]==left);
            assert(p->frame[i].sai[j][1]==right);
        }
}
static void silence(const core_block_wire_t *p) {check(p,0,0);}

/* Process the first explicitly muted input, arm only audio owner, then run
 * eight 64-frame fade blocks. First audible block is handed off one interval
 * after its capture boundary, never on the same exchange. */
static uint32_t warm(core_session_t *s,core_blocks_t *b,uint32_t seq,
    const core_block_wire_t *in,core_block_wire_t *out)
{
    assert(core_blocks_work(b)==CORE_BLOCK_IDLE);
    assert(!core_session_audio_arm(s));
    assert(core_blocks_exchange(b,seq++,in,out)==CORE_BLOCK_PRIME);
    silence(out);
    assert(core_blocks_work(b)==CORE_BLOCK_PROCESSED);
    assert(core_blocks_work(b)==CORE_BLOCK_IDLE);
    assert(core_session_audio_arm(s));
    assert(core_blocks_exchange(b,seq++,in,out)==CORE_BLOCK_MUTED);
    silence(out);
    assert(core_blocks_work(b)==CORE_BLOCK_PROCESSED);
    for(unsigned i=64;i<CORE_SIGNAL_ARM_FRAMES;i+=64) {
        assert(core_blocks_exchange(b,seq++,in,out)==CORE_BLOCK_OUTPUT);
        assert(core_blocks_work(b)==CORE_BLOCK_PROCESSED);
    }
    assert(s->signal.arm_pos==CORE_SIGNAL_ARM_FRAMES);
    return seq;
}

static void verify_fault(core_session_t *s,core_blocks_t *b,
    core_block_error_t expected,uint32_t seq,core_block_wire_t *in,
    core_block_wire_t *out)
{
    assert(core_blocks_error(b)==expected);
    fill(out,1,2,3,4);
    assert(core_blocks_exchange(b,seq,in,out)==CORE_BLOCK_FAULT);
    silence(out);
    assert(core_blocks_work(b)==CORE_BLOCK_WORK_FAULT);
    assert(core_session_error(s)!=CORE_SESSION_ERROR_NONE);
    assert(!core_session_audio_arm(s));
    assert(core_blocks_error(b)==expected);
}

#define STRESS_BLOCKS 20000u
typedef struct {core_blocks_t *b; atomic_uint stop; } worker_ctx_t;
static void *worker(void *opaque)
{
    worker_ctx_t *c=opaque;
    while(!atomic_load_explicit(&c->stop,memory_order_acquire)) {
        core_block_work_t r=core_blocks_work(c->b);
        assert(r!=CORE_BLOCK_WORK_FAULT);
        if(r==CORE_BLOCK_IDLE) sched_yield();
    }
    return NULL;
}
static void threaded(void)
{
    core_session_t s; core_blocks_t b; core_block_wire_t in,out;
    setup(&s,&b,(core_block_route_t){2,1},0);
    fill(&in,0x10000000,-0x08000000,0x04000000,-0x02000000);
    uint32_t seq=warm(&s,&b,0,&in,&out);
    /* Finish fade and deliberate pipeline priming. */
    assert(core_blocks_exchange(&b,seq++,&in,&out)==CORE_BLOCK_OUTPUT);
    assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);
    pthread_t t; worker_ctx_t ctx={.b=&b}; atomic_init(&ctx.stop,0);
    assert(!pthread_create(&t,NULL,worker,&ctx));
    int32_t previous=0x04000000;
    for(unsigned i=1;i<=STRESS_BLOCKS;++i) {
        /* Test pacing only; actual transport is deadline-driven, no waiting. */
        while(!atomic_load_explicit(&b.tx_ready,memory_order_acquire)) {
            assert(!core_blocks_error(&b)); sched_yield();
        }
        int32_t v=(int32_t)(i*1024u);
        for(unsigned j=0;j<CORE_BLOCK_FRAMES;++j)
            in.frame[j]=(core_block_wire_frame_t){.sai={{INT32_MAX,-v},{v,INT32_MIN}}};
        assert(core_blocks_exchange(&b,seq++,&in,&out)==CORE_BLOCK_OUTPUT);
        check(&out,previous,i==1?-0x08000000:-previous);
        previous=v;
    }
    while(!atomic_load_explicit(&b.tx_ready,memory_order_acquire)) sched_yield();
    assert(core_blocks_exchange(&b,seq,&in,&out)==CORE_BLOCK_OUTPUT);
    check(&out,previous,-previous);
    atomic_store_explicit(&ctx.stop,1,memory_order_release);
    assert(!pthread_join(t,NULL));
    assert(!core_blocks_error(&b));
    printf("SPSC: %u blocks, %u frames, exact ordering and mirrored 4-slot output\n",
        STRESS_BLOCKS,STRESS_BLOCKS*CORE_BLOCK_FRAMES);
}

/* Exercise the full Gate + three-band EQ + limiter path, including repeated
 * transitions between two active EQ banks, through wire blocks rather than
 * directly calling the signal processor. No target timing claim. */
static void active_chain(void)
{
    core_session_t s; core_blocks_t b; core_block_wire_t in,out;
    setup(&s,&b,(core_block_route_t){0,3},0);
    fill(&in,0,0,0,0);
    uint32_t seq=warm(&s,&b,0,&in,&out);
    record(&s,0xf5,0x81,3); record(&s,0xf5,0x82,0);
    record(&s,0xf5,0x83,0); record(&s,0xf5,0x84,0);
    record(&s,0xf6,0x81,4);
    record(&s,0xf6,0x82,32); record(&s,0xf6,0x84,32); record(&s,0xf6,0x86,32);
    record(&s,0xf6,0x88,1000); record(&s,0xf6,0x89,1000); record(&s,0xf6,0x8a,1000);
    assert(core_session_publish(&s,&policy)==CORE_SESSION_PUBLISHED);
    const int32_t cap=(int32_t)(0.8f*0x1p31f);
    unsigned peak_frames=0,transitions=0;
    for(unsigned block=0;block<256;++block) {
        if(block && block%8u==0u) {
            record(&s,0xf6,0x82,(block/8u)&1u?31u:32u);
            assert(core_session_publish(&s,&policy)==CORE_SESSION_PUBLISHED);
        }
        for(unsigned j=0;j<CORE_BLOCK_FRAMES;++j) {
            const unsigned i=block*CORE_BLOCK_FRAMES+j;
            int32_t v=(int32_t)(0.05*2147483648.0*sin(2.0*3.141592653589793*1000.0*i/44100.0));
            in.frame[j]=(core_block_wire_frame_t){.sai={{v,INT32_MIN},{INT32_MAX,-v}}};
        }
        assert(core_blocks_exchange(&b,seq++,&in,&out)==CORE_BLOCK_OUTPUT);
        for(unsigned j=0;j<CORE_BLOCK_FRAMES;++j) {
            const int32_t l=out.frame[j].sai[0][0],r=out.frame[j].sai[0][1];
            assert(l>=-cap && l<=cap && r>=-cap && r<=cap && l==-r);
            assert(out.frame[j].sai[1][0]==l && out.frame[j].sai[1][1]==r);
            peak_frames+=(l==cap || l==-cap);
        }
        assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);
        if(block%8u==0u) {
            assert(s.signal.gate.enabled && s.signal.eq.fading);
            ++transitions;
        }
    }
    assert(transitions==32u && peak_frames>1000);
    printf("Active chain: %u EQ transitions; %u frames reached bounded digital ceiling\n",
        transitions,peak_frames);
}

int main(void)
{
    core_session_t s; core_blocks_t b; core_block_wire_t in,out;
    assert(core_session_init(&s,0,50));
    assert(!core_blocks_init(&b,&s,(core_block_route_t){4,0},0));
    fill(&in,0,0,0,0);
    verify_fault(&s,&b,CORE_BLOCK_ERROR_ARGUMENT,0,&in,&out);
    assert(!core_blocks_init(&b,NULL,(core_block_route_t){0,1},0));
    assert(core_blocks_error(&b)==CORE_BLOCK_ERROR_ARGUMENT);

    setup(&s,&b,(core_block_route_t){2,1},UINT32_MAX-3u);
    fill(&in,0x10000000,-0x08000000,0x04000000,-0x02000000);
    uint32_t seq=warm(&s,&b,UINT32_MAX-3u,&in,&out);
    assert(seq==5u); /* wrap occurred through actual exchange calls */
    assert(core_blocks_exchange(&b,seq++,&in,&out)==CORE_BLOCK_OUTPUT);
    assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);
    /* Full arm now: selected SAI2 slot0 and SAI1 slot1, mirrored output. */
    fill(&in,INT32_MIN,0x20000000,-0x40000000,INT32_MAX);
    assert(core_blocks_exchange(&b,seq++,&in,&out)==CORE_BLOCK_OUTPUT);
    check(&out,0x04000000,-0x08000000);
    assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);
    assert(core_blocks_exchange(&b,seq++,&in,&out)==CORE_BLOCK_OUTPUT);
    check(&out,-0x40000000,0x20000000);
    assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);
    /* Opposite full-scale extremes round to +/-1, limiter linked at 0.8. */
    fill(&in,0,INT32_MAX,INT32_MIN,0);
    assert(core_blocks_exchange(&b,seq++,&in,&out)==CORE_BLOCK_OUTPUT);
    assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);
    assert(core_blocks_exchange(&b,seq++,&in,&out)==CORE_BLOCK_OUTPUT);
    const int32_t cap=(int32_t)(0.8f*0x1p31f);
    check(&out,-cap,cap);
    assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);

    /* A queued valid result is suppressed immediately on RX fault, even
     * before foreground poll; preserve original UART session reason. */
    core_rx_transport_lost(&s.rx);
    assert(core_blocks_exchange(&b,seq,&in,&out)==CORE_BLOCK_FAULT);
    silence(&out);
    assert(core_session_error(&s)==CORE_SESSION_ERROR_RX);
    verify_fault(&s,&b,CORE_BLOCK_ERROR_SESSION,seq,&in,&out);

    /* No worker call by the next boundary: no replay/late recovery. */
    setup(&s,&b,(core_block_route_t){0,1},10);
    assert(core_blocks_exchange(&b,10,&in,&out)==CORE_BLOCK_PRIME);
    assert(core_blocks_exchange(&b,11,&in,&out)==CORE_BLOCK_FAULT);
    silence(&out);
    verify_fault(&s,&b,CORE_BLOCK_ERROR_DEADLINE,11,&in,&out);
    assert(core_session_error(&s)==CORE_SESSION_ERROR_EXTERNAL);

    /* Worker claimed RX but missed TX deadline (inject that precise state
     * while both owners quiesced, no concurrent mutation). */
    setup(&s,&b,(core_block_route_t){0,1},0);
    assert(core_blocks_exchange(&b,0,&in,&out)==CORE_BLOCK_PRIME);
    atomic_store_explicit(&b.rx_ready,0u,memory_order_release);
    assert(core_blocks_exchange(&b,1,&in,&out)==CORE_BLOCK_FAULT);
    verify_fault(&s,&b,CORE_BLOCK_ERROR_DEADLINE,1,&in,&out);

    /* Dropped/duplicate boundary or incorrect output sequence. */
    setup(&s,&b,(core_block_route_t){0,1},100);
    assert(core_blocks_exchange(&b,100,&in,&out)==CORE_BLOCK_PRIME);
    assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);
    assert(core_blocks_exchange(&b,102,&in,&out)==CORE_BLOCK_FAULT);
    verify_fault(&s,&b,CORE_BLOCK_ERROR_SEQUENCE,102,&in,&out);
    setup(&s,&b,(core_block_route_t){0,1},100);
    assert(core_blocks_exchange(&b,100,&in,&out)==CORE_BLOCK_PRIME);
    assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);
    assert(core_blocks_exchange(&b,100,&in,&out)==CORE_BLOCK_FAULT);
    verify_fault(&s,&b,CORE_BLOCK_ERROR_SEQUENCE,100,&in,&out);
    setup(&s,&b,(core_block_route_t){0,1},1);
    assert(core_blocks_exchange(&b,1,&in,&out)==CORE_BLOCK_PRIME);
    assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);
    b.tx_seq=0; /* inject corrupt metadata with owners quiesced */
    assert(core_blocks_exchange(&b,2,&in,&out)==CORE_BLOCK_FAULT);
    verify_fault(&s,&b,CORE_BLOCK_ERROR_SEQUENCE,2,&in,&out);

    /* Independent transport fault before handoff; invalid pointer also
     * latches session and zeros any valid playback object. */
    setup(&s,&b,(core_block_route_t){0,0},0);
    assert(core_blocks_exchange(&b,0,&in,&out)==CORE_BLOCK_PRIME);
    core_blocks_external_fault(&b);
    verify_fault(&s,&b,CORE_BLOCK_ERROR_EXTERNAL,1,&in,&out);
    setup(&s,&b,(core_block_route_t){0,1},0);
    fill(&out,1,2,3,4);
    assert(core_blocks_exchange(&b,0,NULL,&out)==CORE_BLOCK_FAULT);
    silence(&out);
    verify_fault(&s,&b,CORE_BLOCK_ERROR_ARGUMENT,0,&in,&out);

    /* Unarmed processing continues to hand off silent blocks forever;
     * mono selection is explicit. No arbitrary timeout while no arm. */
    setup(&s,&b,(core_block_route_t){3,3},0);
    fill(&in,0,0,0,0x10000000);
    assert(core_blocks_exchange(&b,0,&in,&out)==CORE_BLOCK_PRIME);
    for(unsigned i=1;i<=20;++i) {
        assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);
        assert(core_blocks_exchange(&b,i,&in,&out)==CORE_BLOCK_MUTED);
        silence(&out);
    }
    assert(!s.signal.armed);
    assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);
    assert(core_session_audio_arm(&s));
    for(unsigned i=21;i<=30;++i) {
        assert(core_blocks_exchange(&b,i,&in,&out)==(i==21?CORE_BLOCK_MUTED:CORE_BLOCK_OUTPUT));
        assert(core_blocks_work(&b)==CORE_BLOCK_PROCESSED);
    }
    check(&out,0x10000000,0x10000000);

    active_chain();
    threaded();
    printf("Core block transport tests passed; state %zu B, wire block %zu B\n",
        sizeof(b),sizeof(in));
    return 0;
}
