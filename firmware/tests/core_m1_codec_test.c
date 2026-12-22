#include <assert.h>
#include <string.h>
#include "core_m1_codec.h"

typedef struct {
    uint8_t regs[21];
    uint32_t now;
    unsigned reads,writes,fail_write;
    uint8_t bad_read,ignore_write;
} sim_t;
static int read(void *ctx,uint8_t a,uint8_t r,uint8_t *v)
{
    sim_t *s=ctx; assert(a==0x11 && r<=0x14 && r!=0x0c);
    ++s->reads;
    if(r==s->bad_read) return -1;
    *v=s->regs[r]; return 0;
}
static int write(void *ctx,uint8_t a,uint8_t r,uint8_t v)
{
    sim_t *s=ctx; assert(a==0x11);
    assert((r==0x14 && v==0x3a)||(r==0 && v==0x31));
    ++s->writes;
    if(s->fail_write==s->writes) return -1;
    if(!s->ignore_write) s->regs[r]=v;
    return 0;
}
static uint32_t now(void *ctx) {return ((sim_t*)ctx)->now;}
static void init(sim_t *s,core_codec_diag_t *d,core_codec_conditions_t *c)
{
    memset(s,0,sizeof *s);
    const uint8_t def[]={0,12,12,0,34,34,48,48,48,48,0,0,0,0,24,24,24,24,4,5,10};
    memcpy(s->regs,def,sizeof def);
    s->bad_read=0xff;
    *d=(core_codec_diag_t){read,write,now,s,CORE_CODEC_DIAG_RESET,CORE_CODEC_DIAG_NONE,0xff,0};
    *c=(core_codec_conditions_t){1,1,1,0,0,100};
}
int main(void)
{
    sim_t s; core_codec_diag_t d; core_codec_conditions_t c;
    init(&s,&d,&c);
    c.physical_identity_verified=0;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_RESET && !s.reads && !s.writes);
    c.physical_identity_verified=1; c.pdn_high_ms=99;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_RESET && !s.reads);
    c.pdn_high_ms=100;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_WAIT_CLOCK);
    assert(s.writes==1 && s.regs[0x14]==0x3a && s.regs[0]==0);
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_WAIT_CLOCK && s.writes==1);
    c.audio_clocks_verified=1;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_WAIT_CLOCK && s.writes==1);
    c.zero_tx_verified=1; s.now=0xfffffff0u;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_SETTLE);
    assert(s.writes==2 && s.regs[0]==0x31);
    s.now=13;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_SETTLE);
    s.now=14;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_ACTIVE && s.writes==2);
    c.audio_clocks_verified=0;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_FAILED);
    assert(d.error==CORE_CODEC_DIAG_PRECONDITION && s.writes==2);
    c.audio_clocks_verified=1;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_FAILED && s.writes==2);
    init(&s,&d,&c); s.regs[2]=0;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_FAILED && !s.writes);
    assert(d.failed_reg==2 && d.error==CORE_CODEC_DIAG_READBACK);
    init(&s,&d,&c); s.bad_read=5;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_FAILED && !s.writes);
    assert(d.failed_reg==5 && d.error==CORE_CODEC_DIAG_IO);
    init(&s,&d,&c); s.ignore_write=1;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_FAILED && s.writes==1);
    assert(d.failed_reg==0x14 && d.error==CORE_CODEC_DIAG_READBACK);
    init(&s,&d,&c);
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_WAIT_CLOCK);
    c.external_mute_verified=0;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_FAILED && s.writes==1);
    init(&s,&d,&c); s.fail_write=2;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_WAIT_CLOCK);
    c.audio_clocks_verified=c.zero_tx_verified=1;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_FAILED && d.failed_reg==0);
    init(&s,&d,&c);
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_WAIT_CLOCK);
    c.audio_clocks_verified=c.zero_tx_verified=1; s.now=1000;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_SETTLE);
    s.now=999;
    assert(core_codec_diag_step(&d,&c)==CORE_CODEC_DIAG_FAILED && d.error==CORE_CODEC_DIAG_TIME);
    return 0;
}
