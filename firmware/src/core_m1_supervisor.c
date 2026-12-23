#include "core_m1_supervisor.h"

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core muted supervisor is compile-only or host-test only"
#endif

typedef struct {
    core_audio_sai_snapshot_t sai;
    uint32_t blocks;
} observation_t;

static int base_verified(const core_supervisor_conditions_t *c)
{
    return c && c->codec.physical_identity_verified && c->codec.external_mute_verified &&
        c->codec.supplies_and_pdn_verified &&
        c->codec.pdn_high_ms>=CORE_CODEC_PDN_GUARD_MS;
}
static int stream_verified(const core_supervisor_conditions_t *c)
{
    return base_verified(c) && c->codec.audio_clocks_verified &&
        c->exclusive_owner_verified && c->frame_alignment_verified;
}
static core_sai_bridge_conditions_t bridge_conditions(const core_supervisor_conditions_t *c)
{
    return (core_sai_bridge_conditions_t){c->codec.external_mute_verified,
        c->exclusive_owner_verified,c->codec.audio_clocks_verified,c->frame_alignment_verified};
}

static core_supervisor_phase_t fail(core_supervisor_t *s,core_supervisor_error_t e)
{
    if (!s || s->phase==CORE_SUPERVISOR_FAILED) return CORE_SUPERVISOR_FAILED;
    s->error=e;
    s->phase=CORE_SUPERVISOR_FAILED;
    if (s->bridge && s->io.enter && s->io.leave) {
        uintptr_t token=s->io.enter(s->io.irq_ctx);
        core_sai_bridge_abort(s->bridge);
        s->io.leave(s->io.irq_ctx,token);
    }
    return s->phase;
}
static int block_healthy(const core_supervisor_t *s)
{
    /* IRQ fault path propagates into atomic block/session state; never
     * read IRQ-owned bridge fields without exclusion here. */
    return s->phase!=CORE_SUPERVISOR_FAILED && s->bridge &&
        !core_blocks_error(s->bridge->blocks);
}
static uint32_t now(void *ctx)
{
    core_supervisor_t *s=ctx;
    return s->io.now_ms(s->io.codec_ctx);
}
static int io_healthy(core_supervisor_t *s)
{
    if (!block_healthy(s)) return 0;
    if (now(s)-s->io_started_ms>=CORE_AUDIO_PROGRESS_LIMIT_MS) s->io_slow=1;
    return !s->io_slow;
}
static int read_guarded(void *ctx,uint8_t a,uint8_t r,uint8_t *v)
{
    core_supervisor_t *s=ctx;
    if (!io_healthy(s)) return -1;
    int result=s->io.read(s->io.codec_ctx,a,r,v);
    return io_healthy(s)?result:-1;
}
static int write_guarded(void *ctx,uint8_t a,uint8_t r,uint8_t v)
{
    core_supervisor_t *s=ctx;
    if (!io_healthy(s)) return -1;
    /* Defense in depth: no future codec-state extension can turn this
     * muted supervisor into a full codec power/unmute path accidentally. */
    if (a!=CORE_CODEC_ADDR7 ||
        !((r==0x14 && v==CORE_CODEC_DIAG_MUTE) ||
          (r==0 && v==CORE_CODEC_DIAG_ADC))) return -1;
    int result=s->io.write(s->io.codec_ctx,a,r,v);
    return io_healthy(s)?result:-1;
}
static int observe(core_supervisor_t *s,const core_supervisor_conditions_t *c,
    observation_t *out)
{
    core_sai_bridge_conditions_t bc=bridge_conditions(c);
    uintptr_t token=s->io.enter(s->io.irq_ctx);
    uint32_t t=now(s);
    int ok=core_sai_bridge_snapshot(s->bridge,&bc,t,&out->sai);
    out->blocks=s->bridge->blocks_delivered;
    s->io.leave(s->io.irq_ctx,token);
    return ok;
}

int core_supervisor_init(core_supervisor_t *s,core_sai_bridge_t *bridge,
    const core_supervisor_io_t *io)
{
    if (!s) return 0;
    *s=(core_supervisor_t){0};
    if (!io || !io->read || !io->write || !io->now_ms || !io->enter ||
        !io->leave || !bridge || !bridge->blocks) {
        s->phase=CORE_SUPERVISOR_FAILED;
        s->error=CORE_SUPERVISOR_ARGUMENT;
        return 0;
    }
    s->bridge=bridge;
    s->io=*io;
    if (bridge->error || !bridge->sai.read || !bridge->sai.write ||
        bridge->sai.armed || bridge->blocks->primed ||
        core_blocks_error(bridge->blocks)) {
        s->phase=CORE_SUPERVISOR_FAILED;
        s->error=CORE_SUPERVISOR_PRECONDITION;
        return 0; /* no hardware action at init */
    }
    core_audio_diag_init(&s->audio,read_guarded,write_guarded,now,s);
    return 1;
}

int core_supervisor_arm(core_supervisor_t *s,const core_supervisor_conditions_t *c)
{
    if (!s || s->phase==CORE_SUPERVISOR_FAILED) return 0;
    if (s->phase!=CORE_SUPERVISOR_WAIT_ARM || s->audio.phase!=CORE_AUDIO_WAIT_STREAM ||
        s->audio.codec.phase!=CORE_CODEC_DIAG_WAIT_CLOCK || !stream_verified(c)) {
        fail(s,CORE_SUPERVISOR_PRECONDITION);
        return 0;
    }
    core_sai_bridge_conditions_t bc=bridge_conditions(c);
    uintptr_t token=s->io.enter(s->io.irq_ctx);
    int ok=core_sai_bridge_arm(s->bridge,&bc);
    s->armed_ms=now(s);
    s->io.leave(s->io.irq_ctx,token);
    if (!ok) {
        fail(s,CORE_SUPERVISOR_BRIDGE);
        return 0;
    }
    s->phase=CORE_SUPERVISOR_WAIT_ZERO;
    return 1;
}

core_supervisor_phase_t core_supervisor_step(core_supervisor_t *s,
    const core_supervisor_conditions_t *c)
{
    if (!s || s->phase==CORE_SUPERVISOR_FAILED) return CORE_SUPERVISOR_FAILED;
    if (!c) return fail(s,CORE_SUPERVISOR_ARGUMENT);
    observation_t before,after;
    if (!observe(s,c,&before) || before.sai.fault!=CORE_SAI_OK || !block_healthy(s))
        return fail(s,CORE_SUPERVISOR_BRIDGE);
    if (s->phase==CORE_SUPERVISOR_WAIT_RESET || s->phase==CORE_SUPERVISOR_WAIT_ARM) {
        if (before.sai.armed) return fail(s,CORE_SUPERVISOR_PRECONDITION);
    } else {
        if (!before.sai.armed || !stream_verified(c))
            return fail(s,CORE_SUPERVISOR_PRECONDITION);
    }
    if (s->phase==CORE_SUPERVISOR_WAIT_ZERO) {
        /* Do not activate ADC before actual zero-TX observation. This
         * timeout is a foreground check, not an independent watchdog. */
        if (before.sai.observed_ms-s->armed_ms>=CORE_SUPERVISOR_ZERO_LIMIT_MS)
            return fail(s,CORE_SUPERVISOR_ZERO_TIMEOUT);
        if (!c->codec.zero_tx_verified) return s->phase;
        s->phase=CORE_SUPERVISOR_TRACK;
    } else if ((s->phase==CORE_SUPERVISOR_TRACK || s->phase==CORE_SUPERVISOR_CAPTURE) &&
        !c->codec.zero_tx_verified) return fail(s,CORE_SUPERVISOR_PRECONDITION);

    s->io_started_ms=before.sai.observed_ms;
    s->io_slow=0;
    core_audio_phase_t prior=s->audio.phase;
    core_audio_phase_t result=core_audio_diag_step(&s->audio,&c->codec,&before.sai);
    /* Recheck even if a callback did return an error: retain underlying
     * transport fault and stop the actual bridge under exclusion. */
    if (!observe(s,c,&after) || after.sai.fault!=CORE_SAI_OK || !block_healthy(s))
        return fail(s,CORE_SUPERVISOR_BRIDGE);
    if (s->io_slow || after.sai.observed_ms-before.sai.observed_ms>=CORE_AUDIO_PROGRESS_LIMIT_MS)
        return fail(s,CORE_SUPERVISOR_IO_SLOW);
    if (result==CORE_AUDIO_FAILED) return fail(s,CORE_SUPERVISOR_AUDIO);
    if (after.sai.armed!=before.sai.armed) return fail(s,CORE_SUPERVISOR_PRECONDITION);

    if (result==CORE_AUDIO_WAIT_RESET) return s->phase;
    if (result==CORE_AUDIO_WAIT_STREAM && s->phase==CORE_SUPERVISOR_WAIT_RESET) {
        s->phase=CORE_SUPERVISOR_WAIT_ARM;
        return s->phase;
    }
    if (prior==CORE_AUDIO_CAPTURE_BASELINE && result==CORE_AUDIO_WAIT_CAPTURE) {
        /* Baseline AFTER the settle/readback and the next observation.
         * Three boundaries: possibly partial block, full block, then
         * a following exchange proving the full block was processed. */
        s->baseline_blocks=after.blocks;
        s->observed_blocks=after.blocks;
        s->last_block_ms=after.sai.observed_ms;
        s->baseline_valid=1;
    }
    if (s->baseline_valid) {
        uint32_t delta=after.blocks-s->observed_blocks;
        if (delta>0x7fffffffu) return fail(s,CORE_SUPERVISOR_COUNTER);
        if (after.sai.observed_ms-s->last_block_ms>=CORE_AUDIO_PROGRESS_LIMIT_MS)
            return fail(s,CORE_SUPERVISOR_BLOCK_STALL);
        if (delta) s->last_block_ms=after.sai.observed_ms;
        s->observed_blocks=after.blocks;
        if (result==CORE_AUDIO_CAPTURE &&
            after.blocks-s->baseline_blocks>=CORE_SUPERVISOR_CAPTURE_BLOCKS)
            s->phase=CORE_SUPERVISOR_CAPTURE;
    }
    return s->phase;
}

void core_supervisor_abort(core_supervisor_t *s)
{
    (void)fail(s,CORE_SUPERVISOR_EXTERNAL);
}
