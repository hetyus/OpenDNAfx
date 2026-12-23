#include <assert.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include "core_m1_session.h"

static const core_signal_policy_t policy={
    .gate={-60,-20,1,21,10,110,5,3,0.01f},
    .eq={1,1},.output={1,0.8f,100}
};

static void enqueue(core_session_t *s,uint8_t b,uint8_t sub,uint16_t v)
{
    const uint8_t h[5]={b,sub,(uint8_t)(v>>14),
        (uint8_t)((v>>7)&127),(uint8_t)(v&127)};
    for(unsigned i=0;i<5;++i) assert(core_rx_push_byte(&s->rx,h[i],0));
}
static void record(core_session_t *s,uint8_t b,uint8_t sub,uint16_t v)
{
    enqueue(s,b,sub,v);
    assert(core_session_poll(s)==CORE_STREAM_HEADER);
}
static void init_off(core_session_t *s)
{
    assert(core_session_init(s,0,50));
    record(s,0xf5,0x81,0); record(s,0xf6,0x81,0);
}
static void custom(core_session_t *s)
{
    record(s,0xf6,0x81,4);
    record(s,0xf6,0x82,22); record(s,0xf6,0x84,16); record(s,0xf6,0x86,16);
    record(s,0xf6,0x88,1000); record(s,0xf6,0x89,2000); record(s,0xf6,0x8a,3000);
}
static core_signal_result_t block(core_session_t *s,unsigned n)
{
    core_eq_frame_t f[CORE_SIGNAL_MAX_FRAMES];
    core_signal_report_t r={.output_peak=1};
    for(unsigned i=0;i<n;++i) f[i]=(core_eq_frame_t){0.25f,-0.125f};
    core_signal_result_t result=core_session_audio_process(s,f,n,&r);
    if(result==CORE_SIGNAL_OK) {
        for(unsigned i=0;i<n;++i) {
            assert(isfinite(f[i].l) && isfinite(f[i].r));
            assert(fabsf(f[i].l)<=s->signal.output.ceiling);
            assert(fabsf(f[i].l+2*f[i].r)<1e-6f);
        }
    } else {
        assert(result==CORE_SIGNAL_MUTED || result==CORE_SIGNAL_FAULT);
        for(unsigned i=0;i<n;++i) assert(f[i].l==0 && f[i].r==0);
        assert(r.output_peak==0 && r.limited_frames==0);
    }
    return result;
}
static void start(core_session_t *s)
{
    init_off(s);
    assert(core_session_publish(s,&policy)==CORE_SESSION_PUBLISHED);
    assert(!core_session_audio_arm(s));
    assert(block(s,1)==CORE_SIGNAL_MUTED);
    assert(core_session_audio_arm(s));
    for(unsigned i=0;i<CORE_SIGNAL_ARM_FRAMES;i+=64)
        assert(block(s,64)==CORE_SIGNAL_OK);
}
static void check_fault(core_session_t *s,core_session_error_t expected)
{
    assert(core_session_error(s)==expected);
    assert(block(s,64)==CORE_SIGNAL_FAULT);
    assert(!s->signal.armed && s->signal.faulted);
    assert(!core_session_audio_arm(s));
    assert(core_session_publish(s,&policy)==CORE_SESSION_PUBLISH_FAULT);
    assert(core_session_poll(s)==CORE_STREAM_FAULT && s->params.faulted);
    assert(core_session_error(s)==expected);
}
#define STRESS_PLANS 20000u
static float trim_for(unsigned i) {return (float)i/(float)STRESS_PLANS;}
static float ceiling_for(unsigned i) {return i&1u?0.4f:0.8f;}
/* No other foreground or UART producer during this test. Only the audio
 * consumer runs concurrently; all other test access follows ownership. */
static void *publisher(void *ctx)
{
    core_session_t *s=ctx;
    for(unsigned i=1;i<=STRESS_PLANS;++i) {
        core_signal_policy_t p=policy;
        p.output.trim=trim_for(i); p.output.ceiling=ceiling_for(i);
        core_session_publish_t r;
        do {
            r=core_session_publish(s,&p);
            if(r==CORE_SESSION_BUSY) sched_yield();
        } while(r==CORE_SESSION_BUSY);
        assert(r==CORE_SESSION_PUBLISHED);
    }
    return NULL;
}
static void threaded(void)
{
    core_session_t s; start(&s);
    pthread_t t;
    assert(!pthread_create(&t,NULL,publisher,&s));
    unsigned seen=0;
    float previous=s.signal.output.trim;
    do {
        assert(block(&s,1)==CORE_SIGNAL_OK);
        float trim=s.signal.output.trim;
        if(trim!=previous) {
            ++seen;
            assert(seen<=STRESS_PLANS && trim==trim_for(seen));
            assert(s.signal.output.ceiling==ceiling_for(seen));
            previous=trim;
        } else sched_yield();
    } while(seen<STRESS_PLANS);
    assert(!pthread_join(t,NULL));
    assert(!atomic_load(&s.ready) && !core_session_error(&s));
    printf("SPSC: %u ordered complete plans, no overwritten or mixed output fields\n",seen);
}

int main(void)
{
    core_session_t s;
    assert(!core_session_init(NULL,0,50));
    assert(!core_session_init(&s,0,0));
    check_fault(&s,CORE_SESSION_ERROR_ARGUMENT);
    assert(core_session_init(&s,0,50));
    assert(!core_session_audio_arm(&s));
    assert(block(&s,64)==CORE_SIGNAL_MUTED);
    assert(core_session_audio_process(&s,NULL,1,NULL)==CORE_SIGNAL_ARGUMENT);
    assert(core_session_publish(&s,&policy)==CORE_SESSION_PUBLISH_FAULT);
    check_fault(&s,CORE_SESSION_ERROR_PLAN);

    /* Valid wire bytes, not fabricated events. No automatic publication. */
    assert(core_session_init(&s,0,50));
    enqueue(&s,0xf5,0x81,0); enqueue(&s,0xf6,0x81,0);
    assert(core_session_publish(&s,&policy)==CORE_SESSION_NOT_READY);
    assert(core_session_poll(&s)==CORE_STREAM_HEADER);
    assert(core_session_publish(&s,&policy)==CORE_SESSION_NOT_READY);
    assert(core_session_poll(&s)==CORE_STREAM_HEADER);
    assert(block(&s,1)==CORE_SIGNAL_MUTED && !core_session_audio_arm(&s));
    assert(core_session_publish(&s,&policy)==CORE_SESSION_PUBLISHED);
    assert(!core_session_audio_arm(&s));
    core_signal_policy_t p=policy;
    p.output.trim=0.25f;
    assert(core_session_publish(&s,&p)==CORE_SESSION_BUSY);
    assert(block(&s,64)==CORE_SIGNAL_MUTED && s.signal.output.trim==1);
    /* Replace configuration while muted, even if a fade is pending. */
    custom(&s);
    assert(core_session_publish(&s,&p)==CORE_SESSION_PUBLISHED);
    assert(block(&s,64)==CORE_SIGNAL_MUTED && s.signal.eq.fading);
    assert(s.signal.output.trim==0.25f);
    p.output.trim=0.5f;
    record(&s,0xf6,0x82,24);
    assert(core_session_publish(&s,&p)==CORE_SESSION_PUBLISHED);
    assert(block(&s,64)==CORE_SIGNAL_MUTED && s.signal.eq.fading);
    assert(s.signal.output.trim==0.5f);
    assert(core_session_audio_arm(&s));
    /* One complete pending plan waits through the entire active fade. */
    p.output.trim=0.75f; p.output.ceiling=0.4f;
    record(&s,0xf6,0x82,16);
    assert(core_session_publish(&s,&p)==CORE_SESSION_PUBLISHED);
    for(unsigned i=0;i<CORE_EQ_FADE_FRAMES;i+=64) {
        assert(block(&s,64)==CORE_SIGNAL_OK);
        assert(s.signal.output.trim==0.5f && s.signal.output.ceiling==0.8f);
        assert(atomic_load(&s.ready));
    }
    assert(!s.signal.eq.fading);
    assert(block(&s,64)==CORE_SIGNAL_OK);
    assert(s.signal.output.trim==0.75f && s.signal.output.ceiling==0.4f);
    assert(!atomic_load(&s.ready));
    printf("Busy EQ update: atomic plan applied after %u frames at next block\n",CORE_EQ_FADE_FRAMES);

    /* A partial header or bulk body must not be a publish boundary. */
    start(&s);
    assert(core_rx_push_byte(&s.rx,0xf5,0));
    assert(core_session_poll(&s)==CORE_STREAM_MORE);
    assert(core_session_publish(&s,&policy)==CORE_SESSION_NOT_READY);
    assert(core_rx_push_tick(&s.rx,50));
    assert(core_session_poll(&s)==CORE_STREAM_FAULT);
    check_fault(&s,CORE_SESSION_ERROR_RX);
    start(&s);
    const uint8_t bulk[5]={0xfe,0xef,1,0,1};
    for(unsigned i=0;i<5;++i) assert(core_rx_push_byte(&s.rx,bulk[i],0));
    assert(core_session_poll(&s)==CORE_STREAM_MORE);
    assert(core_session_publish(&s,&policy)==CORE_SESSION_NOT_READY);
    for(unsigned i=0;i<2048;i+=32) {
        for(unsigned j=0;j<32;++j) assert(core_rx_push_byte(&s.rx,0,0));
        core_stream_result_t result=core_session_poll(&s);
        assert(result==(i+32==2048?CORE_STREAM_BULK_DISCARDED:CORE_STREAM_MORE));
    }
    assert(!atomic_load(&s.ready));
    assert(core_session_publish(&s,&policy)==CORE_SESSION_PUBLISHED);

    /* Queue overflow and UART faults mute without any foreground poll. */
    core_rx_transport_lost(&s.rx);
    assert(block(&s,64)==CORE_SIGNAL_FAULT);
    assert(!s.params.faulted); /* foreground has not run */
    check_fault(&s,CORE_SESSION_ERROR_RX);
    start(&s);
    for(unsigned i=0;i<CORE_RX_CAPACITY;++i) assert(core_rx_push_byte(&s.rx,0xf5,0));
    assert(!core_rx_push_byte(&s.rx,0xf5,0));
    assert(block(&s,64)==CORE_SIGNAL_FAULT);
    check_fault(&s,CORE_SESSION_ERROR_RX);

    /* Unsupported type at an explicit publish boundary invalidates even
     * an older queued plan. Invalid observation never lets it supersede fault. */
    start(&s);
    assert(core_session_publish(&s,&policy)==CORE_SESSION_PUBLISHED);
    record(&s,0xf5,0x81,1);
    assert(core_session_publish(&s,&policy)==CORE_SESSION_PUBLISH_FAULT);
    check_fault(&s,CORE_SESSION_ERROR_PLAN);
    start(&s);
    p=policy; p.output.ceiling=NAN;
    assert(core_session_publish(&s,&p)==CORE_SESSION_PUBLISH_FAULT);
    check_fault(&s,CORE_SESSION_ERROR_PLAN);
    start(&s);
    core_eq_frame_t f[2]={{0.25f,0.5f},{NAN,0}};
    assert(core_session_audio_process(&s,f,2,NULL)==CORE_SIGNAL_FAULT);
    assert(f[0].l==0 && f[0].r==0 && f[1].l==0 && f[1].r==0);
    check_fault(&s,CORE_SESSION_ERROR_AUDIO);
    start(&s);
    core_session_external_fault(&s);
    core_rx_transport_lost(&s.rx);
    check_fault(&s,CORE_SESSION_ERROR_EXTERNAL);
    /* Explicit quiesced new session alone resets fault, and still starts muted. */
    init_off(&s); assert(block(&s,1)==CORE_SIGNAL_MUTED && !core_session_audio_arm(&s));

    threaded();
    puts("Core session tests passed");
    return 0;
}
