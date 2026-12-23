#include "core_m1_irq_runtime.h"
#include "rt1052.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    core_session_t session;
    core_blocks_t blocks;
    core_sai_bridge_t bridge;
    core_supervisor_t supervisor;
    core_irq_runtime_t runtime;
    core_irq_conditions_t c;
    core_ram_plan_t plan;
    core_ram_observation_t observation;
    core_ram_report_t report;
    uint32_t mem[3];
    uint8_t regs[21];
    uint32_t time,iser[2],ispr[2],uart_stat,uart_data;
    unsigned depth,enters,leaves,codec_reads,codec_writes,tx_words,rx_words;
    unsigned nvic_reads,uart_enables,sai_enables,uart_masks,sai_masks,uart_reads,data_reads;
    unsigned pairs,rx_count[2],sai_reads,fail_enable,fail_mask,inject_uart_at;
    uint8_t tx_request,sai_fault;
} fixture_t;

static uintptr_t enter(void *ctx)
{
    fixture_t *f=ctx;assert(!f->depth);f->depth=1;++f->enters;return 0x1234;
}
static void leave(void *ctx,uintptr_t token)
{
    fixture_t *f=ctx;assert(f->depth==1 && token==0x1234);f->depth=0;++f->leaves;
}
static uint32_t now(void *ctx) {return ((fixture_t*)ctx)->time;}
static uint32_t nvic_read(void *ctx,uint32_t a)
{
    fixture_t *f=ctx;++f->nvic_reads;
    switch(a) {
    case CORE_IRQ_ISER0:return f->iser[0];
    case CORE_IRQ_ISER1:return f->iser[1];
    case CORE_IRQ_ISPR0:return f->ispr[0];
    case CORE_IRQ_ISPR1:return f->ispr[1];
    default:assert(0);return 0;
    }
}
static void nvic_write(void *ctx,uint32_t a,uint32_t v)
{
    fixture_t *f=ctx;
    switch(a) {
    case CORE_IRQ_ISER0:assert(f->depth && v==CORE_IRQ_UART_MASK);++f->uart_enables;
        if(f->fail_enable!=1) f->iser[0]|=v;
        return;
    case CORE_IRQ_ISER1:assert(f->depth && v==CORE_IRQ_SAI_MASK);++f->sai_enables;
        if(f->fail_enable!=2) f->iser[1]|=v;
        return;
    case CORE_IRQ_ICER0:assert(v==CORE_IRQ_UART_MASK);++f->uart_masks;
        if(!f->fail_mask) f->iser[0]&=~v;
        return;
    case CORE_IRQ_ICER1:assert(v==CORE_IRQ_SAI_MASK);++f->sai_masks;
        if(!f->fail_mask) f->iser[1]&=~v;
        return;
    default:assert(0);
    }
}
static uint32_t uart_read(void *ctx,uint32_t a)
{
    fixture_t *f=ctx;assert(!f->depth);++f->uart_reads;
    switch(a-LPUART5_BASE) {
    case LPUART_STAT:return f->uart_stat;
    case 0x28:return 0;
    case LPUART_DATA:++f->data_reads;f->uart_stat&=~0x200000u;return f->uart_data;
    default:assert(0);return 0;
    }
}
static int codec_read(void *ctx,uint8_t a,uint8_t reg,uint8_t *v)
{
    fixture_t *f=ctx;assert(!f->depth && a==0x11 && reg<=0x14 && reg!=0x0c);
    ++f->codec_reads;
    if(f->inject_uart_at==f->codec_reads) {
        f->uart_stat=1u<<19;
        assert(core_irq_dispatch(&f->runtime,CORE_IRQ_UART5,f->time,&f->c)==CORE_IRQ_FAULT);
    }
    *v=f->regs[reg];return 0;
}
static int codec_write(void *ctx,uint8_t a,uint8_t reg,uint8_t v)
{
    fixture_t *f=ctx;assert(!f->depth && a==0x11);
    assert((reg==0x14 && v==CORE_CODEC_DIAG_MUTE)||(reg==0 && v==CORE_CODEC_DIAG_ADC));
    ++f->codec_writes;f->regs[reg]=v;return 0;
}
static uint32_t sai_read(void *ctx,uint32_t a)
{
    fixture_t *f=ctx;assert(!f->depth);++f->sai_reads;
    unsigned p=a>=SAI2_BASE;
    switch(a-(p?SAI2_BASE:SAI1_BASE)) {
    case SAI_TCSR:return (p==0 && f->tx_request?1u<<17:0)|(f->sai_fault?SAI_CSR_FEF:0);
    case SAI_RCSR:return 0;
    case SAI_TFR0:return 0;
    case SAI_RFR0:return ((f->pairs*2u-f->rx_count[p])<<16);
    case SAI_RDR0:assert(f->rx_count[p]<f->pairs*2u);++f->rx_count[p];++f->rx_words;return p?456:123;
    default:assert(0);return 0;
    }
}
static void sai_write(void *ctx,uint32_t a,uint32_t v)
{
    fixture_t *f=ctx;
    if(a==CORE_IRQ_ICER1) {nvic_write(ctx,a,v);return;}
    assert(!f->depth && (a==SAI1_BASE+SAI_TDR0 || a==SAI2_BASE+SAI_TDR0) && !v);
    ++f->tx_words;
}
static unsigned mem_index(uint32_t a)
{
    if(a==0) return 0;
    if(a==CORE_RAM_DTCM_START) return 1;
    assert(a==CORE_RAM_DTCM_START+4);return 2;
}
static bool mem_rd(void *ctx,uint32_t a,uint32_t *v)
{
    fixture_t *f=ctx;
    if(a==0x60003400 || a==0x60003404) *v=a^0x12345678;
    else *v=f->mem[mem_index(a)];
    return true;
}
static bool mem_wr(void *ctx,uint32_t a,uint32_t v)
{
    ((fixture_t*)ctx)->mem[mem_index(a)]=v;return true;
}
static void setup(fixture_t *f)
{
    memset(f,0,sizeof *f);
    const uint8_t defaults[]={0,12,12,0,34,34,48,48,48,48,0,0,0,0,24,24,24,24,4,5,10};
    memcpy(f->regs,defaults,sizeof defaults);
    f->iser[0]=f->iser[1]=1u<<3; /* unrelated IRQs must survive every operation */
    f->plan=(core_ram_plan_t){.text={0x60002400,0x1000},
        .ramfunc={0x60003400,0,4},.data={0x60003404,CORE_RAM_DTCM_START,4},
        .bss={CORE_RAM_DTCM_START+4,4},.vector_base=CORE_RAM_XIP_START,
        .stack_low=CORE_RAM_STACK_LOW,.stack_top=CORE_RAM_STACK_TOP};
    f->observation=(core_ram_observation_t){.gpr17=CORE_RAM_BANK_MAP,.gpr16=4,
        .msp=CORE_RAM_STACK_TOP-128,.conditions=CORE_RAM_REQUIRED,.primask=1,
        .cpacr=15u<<20,.vtor=CORE_RAM_XIP_START};
    const core_ram_io_t ram_io={mem_rd,mem_wr,f};
    f->report=core_ram_init_model(&f->plan,&f->observation,&ram_io);
    assert(f->report.status==CORE_RAM_OK && f->report.words_written==3);
    assert(core_session_init(&f->session,0,50));
    assert(core_blocks_init(&f->blocks,&f->session,(core_block_route_t){0,1},0));
    assert(core_sai_bridge_init(&f->bridge,&f->blocks,sai_read,sai_write,f));
    const core_supervisor_io_t s_io={codec_read,codec_write,now,f,enter,leave,f};
    assert(core_supervisor_init(&f->supervisor,&f->bridge,&s_io));
    const core_irq_io_t irq_io={uart_read,nvic_read,nvic_write,f};
    assert(core_irq_init(&f->runtime,&f->supervisor,&f->plan,&f->observation,&f->report,&irq_io));
    assert(!f->nvic_reads && !f->uart_reads && !f->sai_reads && !f->codec_reads && !f->enters);
    f->c=(core_irq_conditions_t){.supervisor={.codec={1,1,1,0,0,100},
        .exclusive_owner_verified=1,.frame_alignment_verified=1},
        .startup_and_vectors_verified=1,.irq_serialization_verified=1,
        .uart_config_verified=1,.fresh_boundary_verified=1,.sai_sources_verified=1};
}
static core_supervisor_phase_t step(fixture_t *f)
{
    core_supervisor_phase_t p=core_irq_foreground_step(&f->runtime,&f->c);
    assert(!f->depth && f->enters==f->leaves);return p;
}
static void push(fixture_t *f,uint8_t b)
{
    f->uart_data=b;f->uart_stat=0x200000;
    assert(core_irq_dispatch(&f->runtime,CORE_IRQ_UART5,f->time,&f->c)==CORE_IRQ_SERVICED);
}
static void start(fixture_t *f)
{
    assert(core_irq_start_uart(&f->runtime,&f->c));
    assert(f->uart_enables==1 && !f->sai_enables && !f->codec_writes);
    assert((f->iser[0]&CORE_IRQ_UART_MASK) && !(f->iser[1]&CORE_IRQ_SAI_MASK));
}
static void arm(fixture_t *f)
{
    assert(step(f)==CORE_SUPERVISOR_WAIT_ARM && f->codec_writes==1);
    f->c.supervisor.codec.audio_clocks_verified=1;
    assert(core_irq_arm_sai(&f->runtime,&f->c));
    assert(f->sai_enables==1 && f->supervisor.phase==CORE_SUPERVISOR_WAIT_ZERO);
}
static void burst(fixture_t *f,unsigned pairs)
{
    f->pairs=pairs;f->rx_count[0]=f->rx_count[1]=0;f->tx_request=1;
    assert(core_irq_dispatch(&f->runtime,CORE_IRQ_SAI1,f->time,&f->c)==CORE_IRQ_SERVICED);
    core_block_work_t v=core_blocks_work(&f->blocks);
    assert(v==CORE_BLOCK_IDLE || v==CORE_BLOCK_PROCESSED);
}
static core_supervisor_phase_t pump(fixture_t *f)
{
    ++f->time;
    for(unsigned i=0;i<5;i++) burst(f,8);
    burst(f,4);return step(f);
}
static void capture(fixture_t *f)
{
    start(f);
    const uint8_t header[]={0xf3,0x82,0,0,42};
    for(unsigned i=0;i<5;i++) push(f,header[i]);
    arm(f);
    assert(f->session.params.group[0].raw[1]==42 && f->session.params.group[0].seen==2);
    assert(f->data_reads==5 && f->runtime.uart_irqs==5);
    f->tx_request=0;f->pairs=0;f->rx_count[0]=f->rx_count[1]=0;
    assert(core_irq_dispatch(&f->runtime,CORE_IRQ_SAI2,0,&f->c)==CORE_IRQ_SERVICED);
    assert(!f->rx_words && !f->tx_words && f->runtime.sai2_irqs==1);
    assert(pump(f)==CORE_SUPERVISOR_WAIT_ZERO && f->codec_writes==1);
    f->c.supervisor.codec.zero_tx_verified=1;
    assert(step(f)==CORE_SUPERVISOR_TRACK && f->codec_writes==1);
    assert(pump(f)==CORE_SUPERVISOR_TRACK && f->codec_writes==2);
    unsigned limit=50;
    while(f->supervisor.phase!=CORE_SUPERVISOR_CAPTURE && limit--) {
        core_supervisor_phase_t p=pump(f);
        assert(p==CORE_SUPERVISOR_TRACK || p==CORE_SUPERVISOR_CAPTURE);
    }
    assert(f->supervisor.phase==CORE_SUPERVISOR_CAPTURE && f->codec_writes==2);
    assert(f->runtime.sai1_irqs && f->bridge.blocks_delivered>=3 && !f->session.signal.armed);
}
static void terminal(fixture_t *f,core_irq_error_t why)
{
    assert(f->runtime.error==why && f->runtime.mask_verified);
    assert(!f->runtime.uart_enabled && !f->runtime.sai_enabled && !f->depth);
    assert(f->iser[0]==(1u<<3) && f->iser[1]==(1u<<3));
    assert(core_blocks_error(&f->blocks) && core_session_error(&f->session));
    unsigned reads=f->sai_reads+f->uart_reads+f->codec_reads;
    unsigned writes=f->codec_writes, masks=f->uart_masks+f->sai_masks;
    assert(step(f)==CORE_SUPERVISOR_FAILED);
    assert(!core_irq_start_uart(&f->runtime,&f->c));
    assert(!core_irq_arm_sai(&f->runtime,&f->c));
    assert(core_irq_dispatch(&f->runtime,24,0,&f->c)==CORE_IRQ_FAULT);
    assert(reads==f->sai_reads+f->uart_reads+f->codec_reads && writes==f->codec_writes);
    assert(masks==f->uart_masks+f->sai_masks);
    assert(core_blocks_work(&f->blocks)==CORE_BLOCK_WORK_FAULT);
}
int main(void)
{
    fixture_t f;
    setup(&f);capture(&f);
    printf("IRQ integration: %u UART bytes, %u blocks, %u captured words, %u zero TX words, %u codec writes\n",
           f.data_reads,f.bridge.blocks_delivered,f.rx_words,f.tx_words,f.codec_writes);
    f.uart_stat=1u<<19;
    assert(core_irq_dispatch(&f.runtime,CORE_IRQ_UART5,f.time,&f.c)==CORE_IRQ_FAULT);
    terminal(&f,CORE_IRQ_RECEIVER);
    assert(f.uart_masks==1 && f.sai_masks==1);

    setup(&f);f.c.fresh_boundary_verified=0;
    assert(!core_irq_start_uart(&f.runtime,&f.c));terminal(&f,CORE_IRQ_PRECONDITION);
    assert(!f.uart_enables && !f.sai_masks && !f.codec_reads);
    setup(&f);f.ispr[0]=CORE_IRQ_UART_MASK;
    assert(!core_irq_start_uart(&f.runtime,&f.c));terminal(&f,CORE_IRQ_NVIC);
    assert(f.ispr[0]==CORE_IRQ_UART_MASK && !f.uart_enables);
    setup(&f);f.fail_enable=1;
    assert(!core_irq_start_uart(&f.runtime,&f.c));terminal(&f,CORE_IRQ_NVIC);

    setup(&f);start(&f);
    assert(core_irq_dispatch(&f.runtime,CORE_IRQ_SAI1,0,&f.c)==CORE_IRQ_FAULT);
    terminal(&f,CORE_IRQ_UNEXPECTED);assert(!f.sai_reads && !f.sai_enables);

    setup(&f);start(&f);f.c.supervisor.codec.audio_clocks_verified=1;
    assert(!core_irq_arm_sai(&f.runtime,&f.c));terminal(&f,CORE_IRQ_PRECONDITION);
    assert(!f.codec_reads && !f.sai_enables);

    setup(&f);start(&f);assert(step(&f)==CORE_SUPERVISOR_WAIT_ARM);
    f.c.supervisor.codec.audio_clocks_verified=1;f.ispr[1]=CORE_IRQ_SAI_MASK;
    assert(!core_irq_arm_sai(&f.runtime,&f.c));terminal(&f,CORE_IRQ_NVIC);
    assert(!f.sai_enables && f.ispr[1]==CORE_IRQ_SAI_MASK);

    setup(&f);start(&f);f.fail_enable=2;assert(step(&f)==CORE_SUPERVISOR_WAIT_ARM);
    f.c.supervisor.codec.audio_clocks_verified=1;
    assert(!core_irq_arm_sai(&f.runtime,&f.c));terminal(&f,CORE_IRQ_NVIC);

    setup(&f);start(&f);arm(&f);f.sai_fault=1;
    assert(core_irq_dispatch(&f.runtime,CORE_IRQ_SAI2,0,&f.c)==CORE_IRQ_FAULT);
    terminal(&f,CORE_IRQ_AUDIO);assert(f.sai_masks==1 && f.uart_masks==1);

    setup(&f);start(&f);arm(&f);f.c.supervisor.codec.external_mute_verified=0;
    unsigned reads=f.sai_reads;
    assert(core_irq_dispatch(&f.runtime,CORE_IRQ_SAI1,0,&f.c)==CORE_IRQ_FAULT);
    terminal(&f,CORE_IRQ_PRECONDITION);assert(f.sai_reads==reads);

    setup(&f);start(&f);assert(core_irq_dispatch(&f.runtime,CORE_IRQ_UART5,0,&f.c)==CORE_IRQ_FAULT);
    terminal(&f,CORE_IRQ_RECEIVER);assert(!f.data_reads);
    setup(&f);start(&f);push(&f,0xf3);
    assert(core_irq_ordered_tick(&f.runtime,100,1,&f.c)==CORE_IRQ_SERVICED);
    assert(step(&f)==CORE_SUPERVISOR_FAILED);terminal(&f,CORE_IRQ_RECEIVER);
    assert(!f.codec_reads);
    setup(&f);start(&f);
    assert(core_irq_ordered_tick(&f.runtime,1,0,&f.c)==CORE_IRQ_FAULT);
    terminal(&f,CORE_IRQ_RECEIVER);

    setup(&f);start(&f);arm(&f);f.c.supervisor.codec.audio_clocks_verified=0;
    f.uart_stat=0x200000;
    assert(core_irq_dispatch(&f.runtime,CORE_IRQ_UART5,0,&f.c)==CORE_IRQ_FAULT);
    terminal(&f,CORE_IRQ_PRECONDITION);assert(!f.data_reads);
    setup(&f);start(&f);arm(&f);
    assert(core_irq_dispatch(&f.runtime,72,0,&f.c)==CORE_IRQ_FAULT);
    terminal(&f,CORE_IRQ_UNEXPECTED);assert(!f.sai_reads);
    setup(&f);start(&f);
    for(unsigned i=0;i<CORE_RX_CAPACITY;i++) push(&f,0xf3);
    f.uart_stat=0x200000;
    assert(core_irq_dispatch(&f.runtime,CORE_IRQ_UART5,0,&f.c)==CORE_IRQ_FAULT);
    terminal(&f,CORE_IRQ_RECEIVER);
    assert(core_rx_error(&f.session.rx)==CORE_RX_ERROR_OVERFLOW);

    setup(&f);start(&f);f.inject_uart_at=1;
    assert(step(&f)==CORE_SUPERVISOR_FAILED);terminal(&f,CORE_IRQ_RECEIVER);
    assert(f.codec_reads==1 && !f.codec_writes);

    setup(&f);start(&f);arm(&f);f.fail_mask=1;core_irq_abort(&f.runtime);
    assert(f.runtime.error==CORE_IRQ_EXTERNAL && !f.runtime.mask_verified);
    assert(!f.runtime.uart_enabled && !f.runtime.sai_enabled && core_blocks_error(&f.blocks));
    assert(core_irq_dispatch(&f.runtime,CORE_IRQ_UART5,0,&f.c)==CORE_IRQ_FAULT);

    setup(&f);++f.report.words_written;
    const core_irq_io_t io={uart_read,nvic_read,nvic_write,&f};
    assert(!core_irq_init(&f.runtime,&f.supervisor,&f.plan,&f.observation,&f.report,&io));
    assert(f.runtime.error==CORE_IRQ_RAM && !f.nvic_reads && !f.codec_reads);
    puts("Core IRQ gate and fail-closed routing PASS");
}
