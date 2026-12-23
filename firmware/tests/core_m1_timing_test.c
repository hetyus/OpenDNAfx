#include <assert.h>
#include <stdio.h>
#include "core_m1_blocks.h"

static const core_signal_policy_t policy={
    .gate={-60,-20,1,21,10,110,5,3,0.01f},
    .eq={1,1},.output={1,0.8f,100}
};

typedef struct {uint32_t value,step;} fake_counter_t;
static uint32_t read_cycles(void *ctx)
{
    fake_counter_t *c=ctx;
    uint32_t value=c->value;
    c->value+=c->step;
    return value;
}
static void off(core_session_t *s,uint8_t b)
{
    const uint8_t h[5]={b,0x81,0,0,0};
    for(unsigned i=0;i<5;++i) assert(core_rx_push_byte(&s->rx,h[i],0));
    assert(core_session_poll(s)==CORE_STREAM_HEADER);
}
static void setup(core_session_t *s,core_blocks_t *b,const core_timing_budget_t *budget,
    fake_counter_t *counter)
{
    assert(core_session_init(s,0,50));
    off(s,0xf5);off(s,0xf6);
    assert(core_session_publish(s,&policy)==CORE_SESSION_PUBLISHED);
    assert(core_blocks_init(b,s,(core_block_route_t){0,1},0));
    assert(core_blocks_enable_timing(b,budget,read_cycles,counter));
}
static void check_zero(const core_block_wire_t *b)
{
    for(unsigned i=0;i<CORE_BLOCK_FRAMES;++i)
        for(unsigned j=0;j<2;++j) for(unsigned k=0;k<2;++k)
            assert(b->frame[i].sai[j][k]==0);
}

int main(void)
{
    core_timing_budget_t b;
    assert(core_timing_budget(600000000u,100,650,&b));
    assert(b.period_cycles==870748u && b.exchange_cycles==87074u &&
        b.work_cycles==565986u);
    printf("600 MHz nominal: period %u, exchange %u, work %u, remainder %u cycles\n",
        b.period_cycles,b.exchange_cycles,b.work_cycles,
        b.period_cycles-b.exchange_cycles-b.work_cycles);
    assert(!core_timing_budget(0,100,650,&b));
    assert(!core_timing_budget(600000000,0,650,&b));
    assert(!core_timing_budget(600000000,351,650,&b));
    assert(!core_timing_budget(600000000,UINT32_MAX,1,&b));
    assert(!core_timing_budget(600000000,1,1,NULL));
    assert(b.period_cycles==870748u);

    core_timing_meter_t m;
    assert(!core_timing_meter_init(&m,0));
    assert(core_timing_record(&m,0,1)==CORE_TIMING_INVALID);
    assert(core_timing_meter_init(&m,100));
    assert(core_timing_record(&m,UINT32_MAX-49,50)==CORE_TIMING_OK);
    assert(core_timing_record(&m,50,100)==CORE_TIMING_OK);
    assert(m.samples==2 && m.min_cycles==50 && m.max_cycles==100 && m.total_cycles==150);
    assert(core_timing_record(&m,100,201)==CORE_TIMING_OVER_BUDGET);
    assert(m.samples==3 && m.max_cycles==101);
    assert(core_timing_record(&m,0,1)==CORE_TIMING_OVER_BUDGET && m.samples==3);
    assert(core_timing_meter_init(&m,100));
    assert(core_timing_record(&m,0,0)==CORE_TIMING_INVALID);
    assert(core_timing_meter_init(&m,100));
    assert(core_timing_record(&m,100,99)==CORE_TIMING_INVALID);
    assert(core_timing_meter_init(&m,100));
    m.samples=UINT32_MAX;m.min_cycles=1;m.max_cycles=99;m.total_cycles=UINT64_MAX-8;
    assert(core_timing_record(&m,1,11)==CORE_TIMING_OK);
    assert(m.samples==UINT32_MAX && m.total_cycles==UINT64_MAX);

    core_session_t s;core_blocks_t blocks;core_block_wire_t in={0},out;
    fake_counter_t c={UINT32_MAX-50,100};
    setup(&s,&blocks,&b,&c);
    assert(core_blocks_work(&blocks)==CORE_BLOCK_IDLE && !blocks.work_meter.samples);
    assert(core_blocks_exchange(&blocks,0,&in,&out)==CORE_BLOCK_PRIME);
    assert(blocks.exchange_meter.samples==1 && blocks.exchange_meter.max_cycles==100);
    assert(core_blocks_work(&blocks)==CORE_BLOCK_PROCESSED);
    assert(blocks.work_meter.samples==1 && blocks.work_meter.max_cycles==100);
    assert(core_session_audio_arm(&s));
    for(unsigned seq=1;seq<=9;++seq) {
        assert(core_blocks_exchange(&blocks,seq,&in,&out)==(seq==1?CORE_BLOCK_MUTED:CORE_BLOCK_OUTPUT));
        assert(core_blocks_work(&blocks)==CORE_BLOCK_PROCESSED);
    }
    assert(blocks.work_meter.samples==10 && blocks.exchange_meter.samples==10);
    /* Late worker must fault BEFORE release of its would-be TX result. */
    assert(core_blocks_exchange(&blocks,10,&in,&out)==CORE_BLOCK_OUTPUT);
    c.step=b.work_cycles+1u;
    assert(core_blocks_work(&blocks)==CORE_BLOCK_WORK_FAULT);
    assert(!atomic_load(&blocks.tx_ready));
    assert(blocks.work_meter.fault==CORE_TIMING_OVER_BUDGET);
    assert(core_blocks_error(&blocks)==CORE_BLOCK_ERROR_TIMING);
    assert(core_blocks_exchange(&blocks,11,&in,&out)==CORE_BLOCK_FAULT);
    check_zero(&out);
    assert(!core_session_audio_arm(&s));

    /* Late exchange must zero copied result and never publish new RX. */
    c.step=100;
    setup(&s,&blocks,&b,&c);
    assert(core_blocks_exchange(&blocks,0,&in,&out)==CORE_BLOCK_PRIME);
    assert(core_blocks_work(&blocks)==CORE_BLOCK_PROCESSED);
    assert(core_session_audio_arm(&s));
    for(unsigned i=0;i<CORE_BLOCK_FRAMES;++i)
        in.frame[i]=(core_block_wire_frame_t){.sai={{0x10000000,-0x08000000},{0,0}}};
    for(unsigned seq=1;seq<=9;++seq) {
        assert(core_blocks_exchange(&blocks,seq,&in,&out)==(seq==1?CORE_BLOCK_MUTED:CORE_BLOCK_OUTPUT));
        assert(core_blocks_work(&blocks)==CORE_BLOCK_PROCESSED);
    }
    assert(blocks.tx.frame[0].sai[0][0]==0x10000000); /* quiesced test owners */
    c.step=b.exchange_cycles+1u;
    assert(core_blocks_exchange(&blocks,10,&in,&out)==CORE_BLOCK_FAULT);
    check_zero(&out);
    assert(!atomic_load(&blocks.rx_ready) && blocks.exchange_meter.fault==CORE_TIMING_OVER_BUDGET);
    assert(core_blocks_error(&blocks)==CORE_BLOCK_ERROR_TIMING);

    c.step=0;
    setup(&s,&blocks,&b,&c);
    assert(core_blocks_exchange(&blocks,0,&in,&out)==CORE_BLOCK_FAULT);
    check_zero(&out);
    assert(blocks.exchange_meter.fault==CORE_TIMING_INVALID && !atomic_load(&blocks.rx_ready));

    assert(core_session_init(&s,0,50));
    assert(core_blocks_init(&blocks,&s,(core_block_route_t){0,1},0));
    core_timing_budget_t invalid=b; invalid.period_cycles++;
    assert(!core_blocks_enable_timing(&blocks,&invalid,read_cycles,&c));
    assert(core_blocks_error(&blocks)==CORE_BLOCK_ERROR_TIMING);
    puts("Core timing tests passed; simulated cycles only");
    return 0;
}
