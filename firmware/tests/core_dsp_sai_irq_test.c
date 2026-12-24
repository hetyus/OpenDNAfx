#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void core_dsp_sai_irq(void);
#define S1 0x40384000u
#define S2 0x40388000u
#define MB 0x200000c4u
#define ICER 0xe000e184u
#define ACTIVE 0x80000000u
#define FWF (1u<<17)
#define FEF (1u<<18)
#define SEF (1u<<19)
static uint32_t regs[2][64], mb[8], tx[2][2];
static unsigned rx_count[2], tx_count[2], writes, masks;
static uint32_t rx[2][2];
static void reset(void)
{
    memset(regs,0,sizeof(regs)); memset(mb,0,sizeof(mb));
    memset(tx,0,sizeof(tx)); memset(rx_count,0,sizeof(rx_count));
    memset(tx_count,0,sizeof(tx_count)); writes=masks=0;
    for (int p=0;p<2;p++) {
        regs[p][0x08/4]=ACTIVE|(p==0?FWF:0);
        regs[p][0x88/4]=ACTIVE;
        regs[p][0xc0/4]=2u<<16;
    }
    rx[0][0]=0xfffb6900u;rx[0][1]=42;
    rx[1][0]=43;rx[1][1]=44;
}
uint32_t core_bench_read(uint32_t a)
{
    if (a>=MB && a<MB+32u) return mb[(a-MB)/4u];
    unsigned p=(a>=S2), off=a-(p?S2:S1);
    assert(off<256u && !(off&3));
    if (off==0xa0) {assert(rx_count[p]<2);return rx[p][rx_count[p]++];}
    return regs[p][off/4];
}
void core_bench_write(uint32_t a,uint32_t v)
{
    if (a==ICER) {assert(v==0x03000000u);++masks;return;}
    if (a>=MB && a<MB+32u) {mb[(a-MB)/4u]=v;return;}
    unsigned p=(a>=S2), off=a-(p?S2:S1);
    if (off==0x20) {assert(tx_count[p]<2);tx[p][tx_count[p]++]=v;return;}
    assert(off==0x08 || off==0x88);
    /* Fake CSR W1C behaviour. FEF must be the sole W1C bit written. */
    assert((v&0x001c0000u)==FEF);
    regs[p][off/4]&=~FEF;++writes;
}
int main(void)
{
    reset();core_dsp_sai_irq();
    assert(!masks && !writes && rx_count[0]==2 && rx_count[1]==2);
    assert(mb[0]==rx[0][0] && mb[1]==42 && mb[2]==43 && mb[3]==44);
    for (unsigned i=4;i<8;i++) assert(mb[i]==0xffffeda4u);
    for (unsigned i=0;i<2;i++) for(unsigned j=0;j<2;j++)
        assert(tx[i][j]==0xffffeda4u && tx_count[i]==2);
    reset();rx[0][0]=0x7fffffffu;core_dsp_sai_irq();
    assert(mb[4]==0x01ffffffu && tx[1][1]==mb[4]);
    reset();rx[0][0]=0x80000000u;core_dsp_sai_irq();
    assert(mb[4]==0xfe000000u && tx[0][0]==mb[4]);
    reset();regs[0][2]|=FEF;regs[1][0x88/4]|=FEF;
    core_dsp_sai_irq();assert(writes==2 && !masks);
    reset();regs[1][0xc0/4]=1u<<16;core_dsp_sai_irq();
    assert(!rx_count[0] && !rx_count[1] && !masks);
    reset();regs[1][0xc0/4]=1u<<16;regs[0][0x88/4]|=FWF;
    core_dsp_sai_irq();assert(masks==1 && !rx_count[0] && !rx_count[1]);
    reset();regs[0][0x40/4]=33u<<16;
    core_dsp_sai_irq();assert(masks==1 && !tx_count[0] && !rx_count[0]);
    reset();regs[1][0x40/4]=31u<<16;
    core_dsp_sai_irq();assert(masks==1 && !tx_count[0] && !tx_count[1]);
    reset();regs[0][2]|=SEF;core_dsp_sai_irq();
    assert(masks==1 && !writes && !tx_count[0] && !rx_count[0]);
    reset();regs[1][0x88/4]=0;core_dsp_sai_irq();
    assert(masks==1 && !tx_count[0] && !rx_count[0]);
    puts("CORE_DSP_SAI_IRQ_HOST_PASS");
}
