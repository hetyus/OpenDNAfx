#include "core_m1_codec.h"

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core codec candidate is compile-only or host-test only"
#endif

static core_codec_diag_phase_t fail(core_codec_diag_t *d,
                                    core_codec_diag_error_t why, uint8_t reg)
{
    d->phase=CORE_CODEC_DIAG_FAILED;
    d->error=why;
    d->failed_reg=reg;
    return d->phase;
}
static int check(core_codec_diag_t *d, uint8_t reg, uint8_t expected)
{
    uint8_t v=0;
    if (d->read(d->ctx,CORE_CODEC_ADDR7,reg,&v)) {
        fail(d,CORE_CODEC_DIAG_IO,reg);
        return 0;
    }
    if (v!=expected) {
        fail(d,CORE_CODEC_DIAG_READBACK,reg);
        return 0;
    }
    return 1;
}
static int put(core_codec_diag_t *d,uint8_t reg,uint8_t v)
{
    if (d->write(d->ctx,CORE_CODEC_ADDR7,reg,v)) {
        fail(d,CORE_CODEC_DIAG_IO,reg);
        return 0;
    }
    return check(d,reg,v);
}

/* Datasheet documented reset defaults; skip reserved 0x0C altogether.
 * These are a configuration fingerprint, NOT a silicon ID. */
static int profile(core_codec_diag_t *d,uint8_t power,uint8_t mute)
{
    static const uint8_t defaults[] = {
        0x00,0x0c,0x0c,0x00,0x22,0x22,0x30,0x30,
        0x30,0x30,0x00,0x00,0x00,0x00,0x18,0x18,
        0x18,0x18,0x04,0x05,0x0a
    };
    for (unsigned r=0;r<sizeof defaults;++r) {
        if (r==0x0c) continue;
        uint8_t want=r==0?power:r==0x14?mute:defaults[r];
        if (!check(d,(uint8_t)r,want)) return 0;
    }
    return 1;
}

core_codec_diag_phase_t core_codec_diag_step(core_codec_diag_t *d,
                                             const core_codec_conditions_t *c)
{
    if (!d) return CORE_CODEC_DIAG_FAILED;
    if (d->phase==CORE_CODEC_DIAG_FAILED) return d->phase;
    if (!c || !d->read || !d->write || !d->now_ms)
        return fail(d,CORE_CODEC_DIAG_PRECONDITION,0xff);
    if (!c->physical_identity_verified || !c->external_mute_verified ||
        !c->supplies_and_pdn_verified || c->pdn_high_ms<CORE_CODEC_PDN_GUARD_MS) {
        if (d->phase==CORE_CODEC_DIAG_RESET) return d->phase;
        return fail(d,CORE_CODEC_DIAG_PRECONDITION,0xff);
    }
    switch(d->phase) {
    case CORE_CODEC_DIAG_RESET:
        if (!profile(d,0,0x0a) || !put(d,0x14,CORE_CODEC_DIAG_MUTE)) return d->phase;
        d->phase=CORE_CODEC_DIAG_WAIT_CLOCK;
        d->failed_reg=0xff;
        return d->phase;
    case CORE_CODEC_DIAG_WAIT_CLOCK:
        if (!c->audio_clocks_verified || !c->zero_tx_verified) return d->phase;
        if (!check(d,0,0) || !check(d,0x14,CORE_CODEC_DIAG_MUTE) ||
            !put(d,0,CORE_CODEC_DIAG_ADC)) return d->phase;
        d->settle_started_ms=d->now_ms(d->ctx);
        d->phase=CORE_CODEC_DIAG_SETTLE;
        return d->phase;
    case CORE_CODEC_DIAG_SETTLE: {
        if (!c->audio_clocks_verified || !c->zero_tx_verified)
            return fail(d,CORE_CODEC_DIAG_PRECONDITION,0xff);
        uint32_t elapsed=d->now_ms(d->ctx)-d->settle_started_ms;
        if (elapsed>0x7fffffffu) return fail(d,CORE_CODEC_DIAG_TIME,0xff);
        if (elapsed<CORE_CODEC_ADC_GUARD_MS) return d->phase;
        if (!profile(d,CORE_CODEC_DIAG_ADC,CORE_CODEC_DIAG_MUTE)) return d->phase;
        d->phase=CORE_CODEC_DIAG_ACTIVE;
        return d->phase;
    }
    case CORE_CODEC_DIAG_ACTIVE:
        if (!c->audio_clocks_verified || !c->zero_tx_verified)
            return fail(d,CORE_CODEC_DIAG_PRECONDITION,0xff);
        return d->phase;
    default: return fail(d,CORE_CODEC_DIAG_PRECONDITION,0xff);
    }
}
