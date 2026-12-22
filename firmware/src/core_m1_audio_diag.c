#include "core_m1_audio_diag.h"

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core audio diagnostic is compile-only or host-test only"
#endif

void core_audio_diag_init(core_audio_diag_t *d, core_codec_read_t read,
    core_codec_write_t write, core_codec_now_t now, void *ctx)
{
    if (!d) return;
    *d=(core_audio_diag_t){0};
    d->codec.read=read;
    d->codec.write=write;
    d->codec.now_ms=now;
    d->codec.ctx=ctx;
    d->codec.failed_reg=0xff;
}

static core_audio_phase_t fail(core_audio_diag_t *d,core_audio_error_t error)
{
    d->phase=CORE_AUDIO_FAILED;
    d->error=error;
    return d->phase;
}
static int base_verified(const core_codec_conditions_t *c)
{
    return c->physical_identity_verified && c->external_mute_verified &&
        c->supplies_and_pdn_verified && c->pdn_high_ms>=CORE_CODEC_PDN_GUARD_MS;
}
static int stream_verified(const core_codec_conditions_t *c,
                           const core_audio_sai_snapshot_t *s)
{
    return s->armed && s->exclusive_owner_verified && s->frame_alignment_verified &&
        c->audio_clocks_verified && c->zero_tx_verified;
}

core_audio_phase_t core_audio_diag_step(core_audio_diag_t *d,
    const core_codec_conditions_t *c,const core_audio_sai_snapshot_t *s)
{
    if (!d) return CORE_AUDIO_FAILED;
    if (d->phase==CORE_AUDIO_FAILED) return d->phase;
    if (!c || !s || !d->codec.now_ms || !d->codec.read || !d->codec.write)
        return fail(d,CORE_AUDIO_ARGUMENT);
    if (s->fault!=CORE_SAI_OK) return fail(d,CORE_AUDIO_SAI);

    if (d->phase==CORE_AUDIO_WAIT_RESET) {
        /* Do not prepare codec while SAI is already armed. */
        if (s->armed) return fail(d,CORE_AUDIO_PRECONDITION);
        if (!base_verified(c)) return d->phase;
        if (core_codec_diag_step(&d->codec,c)!=CORE_CODEC_DIAG_WAIT_CLOCK)
            return fail(d,CORE_AUDIO_CODEC);
        d->phase=CORE_AUDIO_WAIT_STREAM;
        return d->phase;
    }
    if (!base_verified(c)) return fail(d,CORE_AUDIO_PRECONDITION);
    if (!s->armed && !d->tracking && d->phase==CORE_AUDIO_WAIT_STREAM)
        return d->phase;
    if (!stream_verified(c,s)) return fail(d,CORE_AUDIO_PRECONDITION);

    uint32_t now=d->codec.now_ms(d->codec.ctx);
    if (now-s->observed_ms>CORE_AUDIO_OBSERVATION_MAX_MS)
        return fail(d,CORE_AUDIO_STALE);

    if (!d->tracking) {
        d->tracking=1;
        d->last_step_ms=d->last_tx_ms=d->last_rx_ms=now;
        d->tx_pairs=s->tx_pairs;
        d->rx_pairs=s->rx_pairs;
        return d->phase; /* first observation is not evidence of progress */
    }

    /* Wrap is valid; a backward/reset counter or clock is not. */
    uint32_t dt=now-d->last_step_ms;
    uint32_t tx=s->tx_pairs-d->tx_pairs, rx=s->rx_pairs-d->rx_pairs;
    if (dt>0x7fffffffu || tx>0x7fffffffu || rx>0x7fffffffu)
        return fail(d,CORE_AUDIO_COUNTER);
    if (dt>=CORE_AUDIO_PROGRESS_LIMIT_MS)
        return fail(d,CORE_AUDIO_STALE); /* cannot infer continuity across gap */
    if (now-d->last_tx_ms>=CORE_AUDIO_PROGRESS_LIMIT_MS)
        return fail(d,CORE_AUDIO_TX_STALL);
    if ((d->phase==CORE_AUDIO_WAIT_CAPTURE || d->phase==CORE_AUDIO_CAPTURE) &&
        now-d->last_rx_ms>=CORE_AUDIO_PROGRESS_LIMIT_MS)
        return fail(d,CORE_AUDIO_RX_STALL);
    d->last_step_ms=now;
    if (tx) d->last_tx_ms=now;
    if (rx) d->last_rx_ms=now;
    d->tx_pairs=s->tx_pairs;
    d->rx_pairs=s->rx_pairs;

    if (d->phase==CORE_AUDIO_WAIT_STREAM && !tx) return d->phase;
    core_codec_diag_phase_t p=core_codec_diag_step(&d->codec,c);
    if (p==CORE_CODEC_DIAG_FAILED) return fail(d,CORE_AUDIO_CODEC);

    switch (d->phase) {
    case CORE_AUDIO_WAIT_STREAM:
        if (p!=CORE_CODEC_DIAG_SETTLE) return fail(d,CORE_AUDIO_CODEC);
        d->phase=CORE_AUDIO_SETTLE;
        break;
    case CORE_AUDIO_SETTLE:
        if (p==CORE_CODEC_DIAG_ACTIVE) {
            /* Ignore pre-profile RX evidence, require post-settle progress.
             * The next snapshot must be taken after this call returns. */
            d->phase=CORE_AUDIO_CAPTURE_BASELINE;
        } else if (p!=CORE_CODEC_DIAG_SETTLE) return fail(d,CORE_AUDIO_CODEC);
        break;
    case CORE_AUDIO_CAPTURE_BASELINE:
        if (p!=CORE_CODEC_DIAG_ACTIVE) return fail(d,CORE_AUDIO_CODEC);
        d->last_rx_ms=now;
        d->phase=CORE_AUDIO_WAIT_CAPTURE;
        break;
    case CORE_AUDIO_WAIT_CAPTURE:
        if (p!=CORE_CODEC_DIAG_ACTIVE) return fail(d,CORE_AUDIO_CODEC);
        /* Require both directions to advance in the same post-settle sample. */
        if (rx && tx) d->phase=CORE_AUDIO_CAPTURE;
        break;
    case CORE_AUDIO_CAPTURE:
        if (p!=CORE_CODEC_DIAG_ACTIVE) return fail(d,CORE_AUDIO_CODEC);
        break;
    default: return fail(d,CORE_AUDIO_ARGUMENT);
    }
    return d->phase;
}
