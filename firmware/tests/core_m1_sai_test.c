#include <assert.h>
#include <string.h>
#include "core_m1_sai.h"
#include "rt1052.h"

#define FWF (1u<<17)
typedef struct {
    uint32_t tcsr[2], rcsr[2], tfr[2], rfr[2];
    uint32_t values[2][32], reads[2], writes[2], mask;
    uint8_t fail_after_write;
} sim_t;
static uint32_t read(void *ctx,uint32_t a)
{
    sim_t *f=ctx;
    unsigned p=(a>=SAI2_BASE);
    uint32_t reg=a-(p?SAI2_BASE:SAI1_BASE);
    switch(reg) {
    case SAI_TCSR: return f->tcsr[p];
    case SAI_RCSR: return f->rcsr[p];
    case SAI_TFR0: return f->tfr[p];
    case SAI_RFR0: return f->rfr[p];
    case SAI_RDR0:
        assert(f->reads[p]<32);
        return f->values[p][f->reads[p]++];
    default: assert(0); return 0;
    }
}
static void write(void *ctx,uint32_t a,uint32_t v)
{
    sim_t *f=ctx;
    if (a==0xe000e184u) {
        assert(v==0x03000000u); f->mask=v; return;
    }
    unsigned p=(a>=SAI2_BASE);
    assert(a==(p?SAI2_BASE:SAI1_BASE)+SAI_TDR0 && v==0);
    ++f->writes[p];
    if (f->fail_after_write) f->tcsr[0]|=SAI_CSR_FEF;
}
static void init(sim_t *f,core_sai_diag_t *s)
{
    memset(f,0,sizeof *f);
    memset(s,0,sizeof *s);
    s->read=read; s->write=write; s->ctx=f; s->armed=1;
}
static void fault(sim_t *f,core_sai_diag_t *s,core_sai_result_t e)
{
    assert(s->fault==e && !s->armed && f->mask==0x03000000u);
    assert(core_sai_service(s,0)==CORE_SAI_DISABLED);
}
int main(void)
{
    sim_t f; core_sai_diag_t s;
    assert(core_sai_fifo_level(0)==0);
    assert(core_sai_fifo_level(32u<<16)==32);
    assert(core_sai_fifo_level((2u<<16)|60u)==6);
    assert(core_sai_fifo_level(33u<<16)==-1);
    assert(core_sai_fifo_level((63u<<16)|63u)==0);
    init(&f,&s);
    s.armed=0; assert(core_sai_service(&s,0)==CORE_SAI_DISABLED);
    assert(core_sai_service(&s,2)==CORE_SAI_BAD_ARG);
    assert(!f.writes[0] && !f.reads[0]);
    init(&f,&s);
    f.tcsr[0]=FWF; f.rfr[0]=4u<<16; f.rfr[1]=4u<<16;
    f.values[0][0]=0x80000000u; f.values[0][3]=123; f.values[1][2]=0xfffffff0u;
    assert(core_sai_service(&s,0)==CORE_SAI_OK);
    assert(s.leader_irqs==1 && s.tx_pairs==1 && s.rx_pairs==2);
    assert(f.writes[0]==2 && f.writes[1]==2 && f.reads[0]==4 && f.reads[1]==4);
    assert(s.peak[0][0]==0x80000000u && s.raw_last[0][1]==123 && s.peak[1][0]==16);
    init(&f,&s);
    f.rfr[0]=3u<<16; f.rfr[1]=1u<<16;
    assert(core_sai_service(&s,0)==CORE_SAI_OK && s.rx_skew==1);
    assert(!f.reads[0] && !f.reads[1] && !f.writes[0]);
    init(&f,&s);
    f.rfr[0]=32u<<16; f.rfr[1]=32u<<16;
    assert(core_sai_service(&s,0)==CORE_SAI_OK && s.rx_pairs==8);
    assert(f.reads[0]==16 && f.reads[1]==16);
    init(&f,&s);
    f.tcsr[0]=FWF; f.tfr[1]=31u<<16;
    assert(core_sai_service(&s,0)==CORE_SAI_TX_STARVED);
    assert(!f.writes[0] && !f.writes[1]); fault(&f,&s,CORE_SAI_TX_STARVED);
    init(&f,&s);
    f.rcsr[0]=FWF; f.rfr[0]=32u<<16;
    assert(core_sai_service(&s,0)==CORE_SAI_RX_STARVED);
    assert(!f.reads[0]); fault(&f,&s,CORE_SAI_RX_STARVED);
    init(&f,&s);
    f.tcsr[1]=SAI_CSR_FEF;
    assert(core_sai_service(&s,1)==CORE_SAI_FIFO_ERROR);
    assert(!f.writes[0] && !f.writes[1]); fault(&f,&s,CORE_SAI_FIFO_ERROR);
    init(&f,&s);
    f.rcsr[1]=SAI_CSR_SEF;
    assert(core_sai_service(&s,0)==CORE_SAI_SYNC_ERROR);
    fault(&f,&s,CORE_SAI_SYNC_ERROR);
    init(&f,&s);
    f.rfr[1]=40u<<16;
    assert(core_sai_service(&s,0)==CORE_SAI_POINTER_ERROR);
    fault(&f,&s,CORE_SAI_POINTER_ERROR);
    init(&f,&s);
    f.tcsr[1]=FWF; /* no warning IRQ enable, harmless peer invocation */
    assert(core_sai_service(&s,1)==CORE_SAI_OK && s.peer_irqs==1);
    assert(!f.writes[0] && !f.writes[1] && !f.reads[0]);
    f.tcsr[1]|=1u<<9;
    assert(core_sai_service(&s,1)==CORE_SAI_PEER_IRQ);
    fault(&f,&s,CORE_SAI_PEER_IRQ);
    init(&f,&s); f.tcsr[0]=FWF; f.fail_after_write=1;
    assert(core_sai_service(&s,0)==CORE_SAI_FIFO_ERROR);
    fault(&f,&s,CORE_SAI_FIFO_ERROR);
    return 0;
}
