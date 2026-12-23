#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <string.h>
#include "core_m1_rx.h"
#include "rt1052.h"

static const uint8_t header[5]={0xfb,0x86,0,0,1};
static void send_header(core_rx_t *r,uint32_t now)
{
    for (unsigned i=0;i<5;i++) assert(core_rx_push_byte(r,header[i],now));
}
static void verify_header(const core_stream_event_t *e)
{
    assert(!memcmp(e->header,header,5));
    assert(e->frame.kind==CORE_FRAME_PARAMETER && e->frame.value==1);
}

typedef struct {
    uint32_t stat, fifo, water, data, post_error;
    unsigned reads,data_reads;
} sim_t;
static uint32_t reg_read(void *ctx,uint32_t addr)
{
    sim_t *s=ctx; ++s->reads;
    switch(addr-LPUART5_BASE) {
    case LPUART_STAT: return s->stat | (s->data_reads?s->post_error:0u);
    case LPUART_DATA: ++s->data_reads; return s->data;
    case 0x28: return s->fifo;
    case 0x2c: return s->water;
    default: assert(0); return 0;
    }
}
static void sample_tests(void)
{
    core_rx_t r;
    core_stream_event_t e;
    sim_t s={0};
    assert(core_rx_init(&r,0,50));
    assert(core_rx_sample_lpuart5(&r,reg_read,&s,0)==CORE_RX_SAMPLE_IDLE);
    assert(!s.data_reads);
    s.stat=0x200000;
    for(unsigned i=0;i<5;i++) {
        s.data=header[i];
        assert(core_rx_sample_lpuart5(&r,reg_read,&s,0)==CORE_RX_SAMPLE_BYTE);
    }
    assert(s.data_reads==5 && core_rx_next(&r,&e)==CORE_STREAM_HEADER);
    verify_header(&e);

    /* Below watermark: use RXCOUNT even if RDRF is low. */
    s=(sim_t){.fifo=8,.water=1u<<24};
    assert(core_rx_init(&r,0,50));
    for(unsigned i=0;i<5;i++) {
        s.data=header[i];
        assert(core_rx_sample_lpuart5(&r,reg_read,&s,0)==CORE_RX_SAMPLE_BYTE);
    }
    assert(core_rx_next(&r,&e)==CORE_STREAM_HEADER);
    verify_header(&e);

    for(unsigned i=16;i<20;i++) {
        assert(core_rx_init(&r,0,50));
        s=(sim_t){.stat=0x200000u|(1u<<i)};
        assert(core_rx_sample_lpuart5(&r,reg_read,&s,0)==CORE_RX_SAMPLE_FAULT);
        assert(!s.data_reads && core_rx_error(&r)==CORE_RX_ERROR_UART);
    }
    for(unsigned i=12;i<16;i++) {
        assert(core_rx_init(&r,0,50));
        s=(sim_t){.stat=0x200000,.data=0xfbu|(1u<<i)};
        assert(core_rx_sample_lpuart5(&r,reg_read,&s,0)==CORE_RX_SAMPLE_FAULT);
        assert(s.data_reads==1 && core_rx_error(&r)==CORE_RX_ERROR_UART);
    }
    assert(core_rx_init(&r,0,50));
    s=(sim_t){.stat=0x200000,.fifo=1u<<16};
    assert(core_rx_sample_lpuart5(&r,reg_read,&s,0)==CORE_RX_SAMPLE_FAULT);
    assert(!s.data_reads);
    assert(core_rx_init(&r,0,50));
    s=(sim_t){.stat=0x200000,.data=0xfb,.post_error=1u<<19};
    assert(core_rx_sample_lpuart5(&r,reg_read,&s,0)==CORE_RX_SAMPLE_FAULT);
    assert(s.data_reads==1);
    unsigned reads=s.reads;
    assert(core_rx_sample_lpuart5(&r,reg_read,&s,1)==CORE_RX_SAMPLE_FAULT);
    assert(s.reads==reads);
}

#define THREAD_FRAMES 20000u
static void *producer(void *ctx)
{
    core_rx_t *r=ctx;
    for(unsigned i=0;i<THREAD_FRAMES;i++) {
        /* Test pacing only; do not spin in a real UART interrupt. */
        while(atomic_load_explicit(&r->head,memory_order_relaxed)-
              atomic_load_explicit(&r->tail,memory_order_acquire)>CORE_RX_CAPACITY-5)
            sched_yield();
        const uint8_t h[5]={0xf3,0x82,(uint8_t)(i>>14),(uint8_t)((i>>7)&127),(uint8_t)(i&127)};
        for(unsigned j=0;j<5;j++) assert(core_rx_push_byte(r,h[j],i));
    }
    return 0;
}
static void thread_test(void)
{
    core_rx_t r;
    assert(core_rx_init(&r,0,50));
    pthread_t thread;
    assert(!pthread_create(&thread,0,producer,&r));
    unsigned i=0;
    while(i<THREAD_FRAMES) {
        core_stream_event_t e;
        core_stream_result_t st=core_rx_next(&r,&e);
        assert(st==CORE_STREAM_MORE || st==CORE_STREAM_HEADER);
        if(st==CORE_STREAM_MORE) {sched_yield(); continue;}
        assert(e.header[0]==0xf3 && e.header[1]==0x82);
        assert(e.header[2]==(uint8_t)(i>>14));
        assert(e.header[3]==(uint8_t)((i>>7)&127) && e.header[4]==(uint8_t)(i&127));
        assert(e.frame.value==i);
        ++i;
    }
    assert(!pthread_join(thread,0));
    assert(core_rx_error(&r)==CORE_RX_ERROR_NONE);
}
int main(void)
{
    core_rx_t r;
    core_stream_event_t e;
    assert(!core_rx_init(&r,0,0));
    assert(core_rx_error(&r)==CORE_RX_ERROR_ARGUMENT);
    assert(core_rx_init(&r,0,50));
    send_header(&r,0);send_header(&r,1);
    assert(core_rx_next(&r,&e)==CORE_STREAM_HEADER);verify_header(&e);
    assert(core_rx_next(&r,&e)==CORE_STREAM_HEADER);verify_header(&e);
    assert(core_rx_next(&r,&e)==CORE_STREAM_MORE);
    /* Timer markers are ordered before/after bytes, not consumer-clock ticks. */
    assert(core_rx_push_byte(&r,0xfb,1));
    assert(core_rx_push_tick(&r,50));
    assert(core_rx_next(&r,&e)==CORE_STREAM_MORE);
    assert(core_rx_push_tick(&r,51));
    assert(core_rx_next(&r,&e)==CORE_STREAM_FAULT);
    assert(core_rx_error(&r)==CORE_RX_ERROR_STREAM);
    assert(r.stream.error==CORE_STREAM_ERROR_TIMEOUT);
    assert(!core_rx_push_byte(&r,0x86,52));

    assert(core_rx_init(&r,0,50));
    /* Valid previous header is suppressed if the producer reports a loss. */
    send_header(&r,0);
    core_rx_transport_lost(&r);
    assert(core_rx_next(&r,&e)==CORE_STREAM_FAULT);
    assert(core_rx_error(&r)==CORE_RX_ERROR_UART);
    assert(core_rx_init(&r,0,50));
    for(unsigned i=0;i<CORE_RX_CAPACITY;i++) assert(core_rx_push_byte(&r,0xfb,0));
    assert(!core_rx_push_byte(&r,0xfb,0));
    assert(core_rx_error(&r)==CORE_RX_ERROR_OVERFLOW);
    core_rx_transport_lost(&r);
    assert(core_rx_error(&r)==CORE_RX_ERROR_OVERFLOW);
    assert(core_rx_next(&r,&e)==CORE_STREAM_FAULT);

    assert(core_rx_init(&r,0,50));
    atomic_store(&r.head,UINT32_MAX-2u);
    atomic_store(&r.tail,UINT32_MAX-2u);
    send_header(&r,0);
    assert(core_rx_next(&r,&e)==CORE_STREAM_HEADER);verify_header(&e);
    assert(atomic_load(&r.head)==2u && atomic_load(&r.tail)==2u);

    assert(core_rx_init(&r,0,50));
    const uint8_t bulk[5]={0xfe,0xef,1,0,1};
    for(unsigned i=0;i<5;i++) assert(core_rx_push_byte(&r,bulk[i],0));
    for(unsigned i=0;i<2048;i+=64) {
        for(unsigned j=0;j<64;j++)
            assert(core_rx_push_byte(&r,header[j%5],i/16));
        assert(core_rx_next(&r,&e)==CORE_STREAM_MORE);
        assert(core_rx_next(&r,&e)==CORE_STREAM_MORE);
    }
    assert(core_rx_next(&r,&e)==CORE_STREAM_BULK_DISCARDED);
    assert(e.frame.payload_size==2048);
    send_header(&r,129);
    assert(core_rx_next(&r,&e)==CORE_STREAM_HEADER);verify_header(&e);
    sample_tests();
    thread_test();
    return 0;
}
