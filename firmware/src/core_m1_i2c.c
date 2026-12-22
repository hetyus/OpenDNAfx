#include "core_m1_i2c.h"
#include "core_m1.h"
#include "core_m1_codec.h"

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core I2C candidate is compile-only or host-test only"
#endif

enum {
    MCR=0x10, MSR=0x14, MIER=0x18, MDER=0x1c, MCFGR0=0x20,
    MCFGR1=0x24, MCFGR2=0x28, MCFGR3=0x2c, MCCR0=0x48,
    MFCR=0x58, MTDR=0x60, MRDR=0x70
};
enum {
    MEN=1u, RST=2u, TDF=1u, RDF=2u, SDF=1u<<9,
    NDF=1u<<10, ALF=1u<<11, FEF=1u<<12, PLTF=1u<<13,
    MBF=1u<<24, BBF=1u<<25, RXEMPTY=1u<<14,
    ERR=NDF|ALF|FEF|PLTF, CLEAR=SDF|ERR|(1u<<8)|(1u<<14)
};
static const uint32_t CCM_CSCDR2=0x400fc038u, CCM_CCGR2=0x400fc070u;
static uint32_t rd(core_i2c_t *b, uint32_t reg)
{
    return b->read(b->ctx, CORE_I2C_BASE+reg);
}
static void wr(core_i2c_t *b, uint32_t reg, uint32_t value)
{
    b->write(b->ctx, CORE_I2C_BASE+reg, value);
}
static int valid(core_i2c_t *b)
{
    return b && b->read && b->write && b->poll_limit;
}
static core_i2c_status_t status(uint32_t s)
{
    if (s & ALF) return CORE_I2C_ARBITRATION;
    if (s & NDF) return CORE_I2C_NACK;
    if (s & FEF) return CORE_I2C_FIFO;
    if (s & PLTF) return CORE_I2C_PIN_LOW;
    return CORE_I2C_OK;
}
static core_i2c_status_t fail(core_i2c_t *b, core_i2c_status_t e)
{
    /* Latch failure. Release controller ownership rather than retry or
     * generate GPIO bus-recovery pulses on an unidentified board. */
    b->initialized=0;
    b->last_error=e;
    wr(b, MCR, 0);
    return e;
}
static core_i2c_status_t wait(core_i2c_t *b, uint32_t set, uint32_t clear)
{
    for (uint32_t n=0; n<b->poll_limit; ++n) {
        uint32_t s=rd(b, MSR);
        core_i2c_status_t e=status(s);
        if (e) return e;
        if ((s & set)==set && !(s & clear)) return CORE_I2C_OK;
    }
    return CORE_I2C_TIMEOUT;
}
static core_i2c_status_t command(core_i2c_t *b, uint32_t word)
{
    core_i2c_status_t e=wait(b,TDF,0);
    if (!e) wr(b,MTDR,word);
    return e;
}
core_i2c_status_t core_i2c_init(core_i2c_t *b)
{
    if (!valid(b)) return CORE_I2C_BAD_ARG;
    if (b->initialized) return CORE_I2C_BUSY;
    /* Caller guarantees exclusive ownership; do not reset a live master. */
    uint32_t gate=b->read(b->ctx,CCM_CCGR2);
    b->write(b->ctx,CCM_CCGR2,gate|(3u<<6));
    if ((rd(b,MCR)&MEN) || (rd(b,MSR)&(MBF|BBF))) {
        b->last_error=CORE_I2C_BUSY;
        return CORE_I2C_BUSY;
    }
    uint32_t root=b->read(b->ctx,CCM_CSCDR2);
    b->write(b->ctx,CCM_CSCDR2,(root & ~((1u<<18)|(31u<<19)))|(5u<<19));
    b->write(b->ctx,0x401f80fcu,0x13);
    b->write(b->ctx,0x401f8100u,0x13);
    b->write(b->ctx,0x401f82ecu,0xd8b0);
    b->write(b->ctx,0x401f82f0u,0xd8b0);
    b->write(b->ctx,0x401f84ccu,1);
    b->write(b->ctx,0x401f84d0u,1);
    wr(b,MCR,RST);
    wr(b,MCR,0);
    wr(b,MIER,0); wr(b,MDER,0); wr(b,MCFGR0,0);
    wr(b,MCFGR1,0); wr(b,MCFGR2,0); wr(b,MCFGR3,0);
    wr(b,MCCR0,CORE_I2C_MCCR0);
    wr(b,MFCR,0); wr(b,MSR,CLEAR);
    wr(b,MCR,MEN);
    if (!(rd(b,MCR)&MEN)) return fail(b,CORE_I2C_NOT_READY);
    b->initialized=1;
    b->last_error=CORE_I2C_OK;
    return CORE_I2C_OK;
}
core_i2c_status_t core_i2c_read_reg(core_i2c_t *b, uint8_t addr7,
                                  uint8_t reg, uint8_t *value)
{
    if (!valid(b) || !value || addr7!=CORE_CODEC_ADDR7 || reg>0x14)
        return CORE_I2C_BAD_ARG;
    if (!b->initialized) return CORE_I2C_NOT_READY;
    if (rd(b,MSR)&(MBF|BBF)) {
        b->last_error=CORE_I2C_BUSY;
        return CORE_I2C_BUSY;
    }
    wr(b,MSR,CLEAR);
    core_i2c_status_t e;
    if ((e=command(b,0x400u|(addr7<<1))) ||
        (e=command(b,reg)) ||
        (e=command(b,0x401u|(addr7<<1))) ||
        (e=command(b,0x100u)) ||
        (e=wait(b,RDF,0))) return fail(b,e);
    uint32_t v=rd(b,MRDR);
    if (v&RXEMPTY) return fail(b,CORE_I2C_FIFO);
    if ((e=command(b,0x200u)) ||
        (e=wait(b,SDF,MBF|BBF))) return fail(b,e);
    wr(b,MSR,SDF);
    *value=(uint8_t)v;
    b->last_error=CORE_I2C_OK;
    return CORE_I2C_OK;
}
int core_i2c_codec_read(void *bus, uint8_t addr7, uint8_t reg, uint8_t *value)
{
    return (int)core_i2c_read_reg(bus,addr7,reg,value);
}

core_i2c_status_t core_i2c_diag_write_reg(core_i2c_t *b,uint8_t addr7,
                                        uint8_t reg,uint8_t value)
{
    if (!valid(b) || addr7!=CORE_CODEC_ADDR7 ||
        !((reg==0x14 && value==CORE_CODEC_DIAG_MUTE) ||
          (reg==0x00 && value==CORE_CODEC_DIAG_ADC))) return CORE_I2C_BAD_ARG;
    if (!b->initialized) return CORE_I2C_NOT_READY;
    if (rd(b,MSR)&(MBF|BBF)) {
        b->last_error=CORE_I2C_BUSY;
        return CORE_I2C_BUSY;
    }
    wr(b,MSR,CLEAR);
    core_i2c_status_t e;
    if ((e=command(b,0x400u|(addr7<<1))) ||
        (e=command(b,reg)) || (e=command(b,value)) ||
        (e=command(b,0x200u)) || (e=wait(b,SDF,MBF|BBF))) return fail(b,e);
    wr(b,MSR,SDF);
    b->last_error=CORE_I2C_OK;
    return CORE_I2C_OK;
}
int core_i2c_codec_diag_write(void *bus,uint8_t addr7,uint8_t reg,uint8_t value)
{
    return (int)core_i2c_diag_write_reg(bus,addr7,reg,value);
}
