#include <assert.h>
#include <string.h>
#include "core_m1_i2c.h"
#include "core_m1.h"

typedef struct {
    uint32_t mcr, msr, root, gate, clock, rx;
    uint32_t cmd[8], ncmd, err_at, err, writes, pinwrites;
    int no_stop, no_rx, no_tx;
} fake_t;
static uint32_t read(void *ctx,uint32_t a)
{
    fake_t *f=ctx;
    switch(a) {
    case 0x400fc038: return f->root;
    case 0x400fc070: return f->gate;
    case CORE_I2C_BASE+0x10: return f->mcr;
    case CORE_I2C_BASE+0x14: return f->msr | (f->no_tx?0:1);
    case CORE_I2C_BASE+0x70: return f->rx;
    default: assert(0); return 0;
    }
}
static void write(void *ctx,uint32_t a,uint32_t v)
{
    fake_t *f=ctx; f->writes++;
    switch(a) {
    case 0x400fc038: f->root=v; break;
    case 0x400fc070: f->gate=v; break;
    case 0x401f80fc: case 0x401f8100: assert(v==0x13); f->pinwrites++; break;
    case 0x401f82ec: case 0x401f82f0: assert(v==0xd8b0); f->pinwrites++; break;
    case 0x401f84cc: case 0x401f84d0: assert(v==1); f->pinwrites++; break;
    case CORE_I2C_BASE+0x10: f->mcr=v; if(v==2) f->msr=0; break;
    case CORE_I2C_BASE+0x14: f->msr &= ~v; break;
    case CORE_I2C_BASE+0x48: f->clock=v; break;
    case CORE_I2C_BASE+0x60:
        assert(f->ncmd<8);
        f->cmd[f->ncmd++]=v;
        if (v==0x100 && !f->no_rx) f->msr|=2;
        if (v==0x200 && !f->no_stop) f->msr|=1u<<9;
        if(f->ncmd==f->err_at) f->msr|=f->err;
        break;
    default:
        assert(a>=CORE_I2C_BASE+0x18 && a<=CORE_I2C_BASE+0x58); assert(v==0);
    }
}
static void init(fake_t *f,core_i2c_t *b)
{
    memset(f,0,sizeof *f);
    f->root=0xa5ffffff; f->gate=0x1234; f->rx=0x0c;
    *b=(core_i2c_t){read,write,f,4,0,CORE_I2C_OK};
    assert(core_i2c_init(b)==CORE_I2C_OK);
    assert(b->initialized && f->pinwrites==6 && f->mcr==1);
    assert(f->root==((0xa5ffffffu & ~((1u<<18)|(31u<<19)))|(5u<<19)));
    assert(f->gate==(0x1234|0xc0) && f->clock==CORE_I2C_MCCR0);
}
int main(void)
{
    fake_t f; core_i2c_t b; uint8_t v=0x55;
    init(&f,&b);
    assert(core_i2c_read_reg(&b,0x11,2,&v)==CORE_I2C_OK && v==0x0c);
    const uint32_t seq[]={0x422,2,0x423,0x100,0x200};
    assert(f.ncmd==5 && !memcmp(f.cmd,seq,sizeof seq));
    uint32_t writes=f.writes;
    assert(core_i2c_read_reg(&b,0x22,2,&v)==CORE_I2C_BAD_ARG);
    assert(core_i2c_read_reg(&b,0x11,0x81,&v)==CORE_I2C_BAD_ARG);
    assert(f.writes==writes);
    f.msr|=1u<<25;
    assert(core_i2c_read_reg(&b,0x11,2,&v)==CORE_I2C_BUSY);
    assert(f.writes==writes);
    const core_i2c_status_t errors[]={CORE_I2C_NACK,CORE_I2C_ARBITRATION,CORE_I2C_FIFO,CORE_I2C_PIN_LOW};
    for(unsigned i=0;i<4;i++){
        init(&f,&b); f.err_at=1; f.err=1u<<(10+i); v=0x55;
        assert(core_i2c_read_reg(&b,0x11,2,&v)==errors[i]);
        assert(b.last_error==errors[i] && !b.initialized && !f.mcr && v==0x55);
        assert(core_i2c_read_reg(&b,0x11,2,&v)==CORE_I2C_NOT_READY);
    }
    init(&f,&b); f.no_tx=1;
    assert(core_i2c_read_reg(&b,0x11,2,&v)==CORE_I2C_TIMEOUT && !b.initialized);
    init(&f,&b); f.no_rx=1;
    assert(core_i2c_read_reg(&b,0x11,2,&v)==CORE_I2C_TIMEOUT && !b.initialized);
    init(&f,&b); f.no_stop=1;
    assert(core_i2c_read_reg(&b,0x11,2,&v)==CORE_I2C_TIMEOUT && !b.initialized);
    init(&f,&b); f.rx=1u<<14;
    assert(core_i2c_read_reg(&b,0x11,2,&v)==CORE_I2C_FIFO && !b.initialized);
    init(&f,&b); f.err_at=5; f.err=1u<<10;
    assert(core_i2c_read_reg(&b,0x11,2,&v)==CORE_I2C_NACK && !b.initialized);
    init(&f,&b);
    assert(core_i2c_diag_write_reg(&b,0x11,0x14,0x3a)==CORE_I2C_OK);
    const uint32_t write_seq[]={0x422,0x14,0x3a,0x200};
    assert(f.ncmd==4 && !memcmp(f.cmd,write_seq,sizeof write_seq));
    writes=f.writes;
    assert(core_i2c_diag_write_reg(&b,0x11,0x00,0x37)==CORE_I2C_BAD_ARG);
    assert(core_i2c_diag_write_reg(&b,0x11,0x14,0x0a)==CORE_I2C_BAD_ARG);
    assert(core_i2c_diag_write_reg(&b,0x11,0x81,2)==CORE_I2C_BAD_ARG);
    assert(f.writes==writes);
    init(&f,&b); f.err_at=4; f.err=1u<<10;
    assert(core_i2c_diag_write_reg(&b,0x11,0,0x31)==CORE_I2C_NACK && !b.initialized);
    init(&f,&b); f.no_stop=1;
    assert(core_i2c_diag_write_reg(&b,0x11,0,0x31)==CORE_I2C_TIMEOUT && !b.initialized);
    return 0;
}
