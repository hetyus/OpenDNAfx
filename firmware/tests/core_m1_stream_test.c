#include <assert.h>
#include <string.h>
#include "core_m1_stream.h"

static const uint8_t poll[5] = {0xfb,0x86,0,0,1};
static const uint8_t switch_sai[5] = {0xe0,0x83,0,0,0};
static const uint8_t bulk1[5] = {0xfe,0xef,1,0,1};
static const uint8_t bulk2[5] = {0xfe,0xef,2,10,1};
static const uint8_t clear[5] = {0xfe,0xef,2,3,0};

static core_stream_result_t header(core_stream_t *s, const uint8_t h[5],
    uint32_t now, core_stream_event_t *event)
{
    for (unsigned i=0;i<4;i++)
        assert(core_stream_feed(s,h[i],now,event)==CORE_STREAM_MORE);
    return core_stream_feed(s,h[4],now,event);
}
static void check_bulk(core_stream_t *s, const uint8_t h[5], uint16_t count,
    uint32_t *now, core_stream_event_t *event)
{
    assert(header(s,h,*now,event)==CORE_STREAM_MORE);
    assert(s->remaining==count);
    /* Payload contains real-looking header patterns and all byte values.
     * Timestamp is monotonic but may be identical during one ms. */
    for (unsigned i=0;i<count;i++) {
        uint8_t b = (uint8_t)i;
        if (i<5) b=poll[i];
        if (i>=5 && i<10) b=switch_sai[i-5];
        if (i>=10 && i<15) b=bulk1[i-10];
        if (i%10==0) ++*now;
        assert(core_stream_feed(s,b,*now,event)==
               (i+1==count?CORE_STREAM_BULK_DISCARDED:CORE_STREAM_MORE));
    }
    assert(event->frame.kind==CORE_FRAME_BULK);
    assert(event->frame.payload_size==count && !memcmp(event->header,h,5));
    assert(!s->remaining && !s->header_used);
}
int main(void)
{
    core_stream_t s;
    core_stream_event_t event = {{1,2,3,4,5},{CORE_FRAME_IGNORED,42,99}};
    assert(!core_stream_init(0,0,50));
    assert(!core_stream_init(&s,0,0));
    assert(core_stream_feed(&s,0xfb,0,&event)==CORE_STREAM_FAULT);
    assert(!core_stream_init(&s,0,0x80000000u));
    assert(core_stream_init(&s,0,50));
    assert(core_stream_tick(&s,10000)==CORE_STREAM_MORE); /* idle only */
    assert(header(&s,poll,10000,&event)==CORE_STREAM_HEADER);
    assert(event.frame.kind==CORE_FRAME_PARAMETER && event.frame.value==1);
    assert(!memcmp(event.header,poll,5));
    assert(header(&s,switch_sai,10000,&event)==CORE_STREAM_HEADER);
    assert(event.frame.kind==CORE_FRAME_SAI_CHANGE);
    const uint8_t ignored[5]={0xf2,0x81,0,0,0};
    assert(header(&s,ignored,10000,&event)==CORE_STREAM_HEADER);
    assert(event.frame.kind==CORE_FRAME_IGNORED);
    assert(header(&s,clear,10000,&event)==CORE_STREAM_BULK_CONTROL);
    assert(event.frame.payload_size==0 && !memcmp(event.header,clear,5));
    uint32_t now=10000;
    check_bulk(&s,bulk1,2048,&now,&event);
    check_bulk(&s,bulk2,1536,&now,&event);
    assert(header(&s,poll,now,&event)==CORE_STREAM_HEADER);
    /* The last full event is not changed by incomplete input. */
    core_stream_event_t saved=event;
    assert(core_stream_feed(&s,0xfb,now,&event)==CORE_STREAM_MORE);
    assert(!memcmp(saved.header,event.header,5) && saved.frame.value==event.frame.value);
    assert(core_stream_tick(&s,now+49)==CORE_STREAM_MORE);
    assert(core_stream_tick(&s,now+50)==CORE_STREAM_FAULT);
    assert(s.error==CORE_STREAM_ERROR_TIMEOUT);
    assert(core_stream_transport_lost(&s)==CORE_STREAM_FAULT);
    assert(s.error==CORE_STREAM_ERROR_TIMEOUT);
    assert(core_stream_feed(&s,0x86,now+51,&event)==CORE_STREAM_FAULT);

    assert(core_stream_init(&s,0,50));
    assert(core_stream_feed(&s,0x00,0,&event)==CORE_STREAM_FAULT);
    assert(s.error==CORE_STREAM_ERROR_HEADER);
    assert(core_stream_init(&s,0,50));
    assert(core_stream_feed(&s,0xfb,0,&event)==CORE_STREAM_MORE);
    assert(core_stream_feed(&s,0x01,0,&event)==CORE_STREAM_FAULT);
    const uint8_t invalid[][5]={{0xfe,0xef,0,0,1},{0xfe,0xef,3,0,1},
        {0xfe,0xef,2,11,1},{0xfe,0xef,1,0,2}};
    for (unsigned i=0;i<sizeof invalid/sizeof invalid[0];i++) {
        assert(core_stream_init(&s,0,50));
        assert(header(&s,invalid[i],0,&event)==CORE_STREAM_FAULT);
        assert(s.error==CORE_STREAM_ERROR_HEADER && !s.remaining);
        assert(core_stream_feed(&s,0xfb,1,&event)==CORE_STREAM_FAULT);
    }
    /* No resync on known lost byte inside payload, even a valid header. */
    assert(core_stream_init(&s,0,50));
    assert(header(&s,bulk2,0,&event)==CORE_STREAM_MORE);
    assert(core_stream_feed(&s,0xff,1,&event)==CORE_STREAM_MORE);
    assert(core_stream_transport_lost(&s)==CORE_STREAM_FAULT);
    assert(s.error==CORE_STREAM_ERROR_TRANSPORT);
    for (unsigned i=0;i<5;i++)
        assert(core_stream_feed(&s,poll[i],2,&event)==CORE_STREAM_FAULT);

    /* Truncated payload and timeout while feeding the next byte. */
    assert(core_stream_init(&s,0,50));
    assert(header(&s,bulk1,0,&event)==CORE_STREAM_MORE);
    assert(core_stream_feed(&s,0xfe,50,&event)==CORE_STREAM_FAULT);
    assert(s.error==CORE_STREAM_ERROR_TIMEOUT);

    assert(core_stream_init(&s,0xfffffff0u,50));
    assert(core_stream_feed(&s,0xfb,0xfffffff0u,&event)==CORE_STREAM_MORE);
    assert(core_stream_tick(&s,0x10u)==CORE_STREAM_MORE);
    assert(core_stream_feed(&s,0x86,0x10u,&event)==CORE_STREAM_MORE);
    assert(core_stream_tick(&s,0x42u)==CORE_STREAM_FAULT);
    assert(s.error==CORE_STREAM_ERROR_TIMEOUT);
    assert(core_stream_init(&s,10,50));
    assert(core_stream_tick(&s,9)==CORE_STREAM_FAULT);
    assert(s.error==CORE_STREAM_ERROR_TIME);
    assert(core_stream_init(&s,0,50));
    assert(core_stream_feed(&s,0xfb,0,0)==CORE_STREAM_FAULT);
    assert(s.error==CORE_STREAM_ERROR_ARGUMENT);
    return 0;
}
