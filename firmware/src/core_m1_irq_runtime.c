#include "core_m1_irq_runtime.h"

#if (!defined(CORE_M1_HOST_TEST) || CORE_M1_HOST_TEST != 1) && (!defined(OPEN_DNAFX_CORE) || OPEN_DNAFX_CORE != 1 || !defined(CORE_M1_COMPILE_ONLY) || CORE_M1_COMPILE_ONLY != 1)
#error "Core M1 IRQ runtime is compile-only"
#endif

static int common(const core_irq_conditions_t *c)
{
    return c && c->startup_and_vectors_verified && c->irq_serialization_verified &&
        c->uart_config_verified && c->supervisor.codec.external_mute_verified;
}
static int sai_ready(const core_irq_conditions_t *c)
{
    return common(c) && c->sai_sources_verified &&
        c->supervisor.codec.physical_identity_verified &&
        c->supervisor.codec.supplies_and_pdn_verified &&
        c->supervisor.codec.pdn_high_ms>=CORE_CODEC_PDN_GUARD_MS &&
        c->supervisor.codec.audio_clocks_verified &&
        c->supervisor.exclusive_owner_verified && c->supervisor.frame_alignment_verified;
}
static uintptr_t enter(core_irq_runtime_t *r)
{
    return r->supervisor->io.enter(r->supervisor->io.irq_ctx);
}
static void leave(core_irq_runtime_t *r,uintptr_t token)
{
    r->supervisor->io.leave(r->supervisor->io.irq_ctx,token);
}
static uint32_t rd(core_irq_runtime_t *r,uint32_t a)
{
    return r->io.nvic_read(r->io.ctx,a);
}
static void wr(core_irq_runtime_t *r,uint32_t a,uint32_t v)
{
    r->io.nvic_write(r->io.ctx,a,v);
}
static int healthy(core_irq_runtime_t *r)
{
    return !r->error && !core_blocks_error(r->blocks);
}
static int enables_match(core_irq_runtime_t *r)
{
    return (rd(r,CORE_IRQ_ISER0)&CORE_IRQ_UART_MASK)==(r->uart_enabled?CORE_IRQ_UART_MASK:0u) &&
           (rd(r,CORE_IRQ_ISER1)&CORE_IRQ_SAI_MASK)==(r->sai_enabled?CORE_IRQ_SAI_MASK:0u);
}

/* Caller holds exclusion or is the serialized IRQ owner. Never invoke
 * supervisor abort here (its own exclusion would nest). Block/session
 * error immediately suppresses guarded foreground I2C and worker output. */
static void stop(core_irq_runtime_t *r,core_irq_error_t why)
{
    if (!r->error) r->error=why;
    if (!r->initialized) return;
    if (!r->uart_enabled && !r->sai_enabled && r->mask_verified) return;
    if (!core_blocks_error(r->blocks)) core_blocks_external_fault(r->blocks);
    core_sai_bridge_abort(r->supervisor->bridge);
    r->uart_enabled=r->sai_enabled=0;
    /* Bridge may already have masked both SAI lines. Read back before
     * an additional W1C request. Do not clear any pending/peripheral flag. */
    if (rd(r,CORE_IRQ_ISER0)&CORE_IRQ_UART_MASK)
        wr(r,CORE_IRQ_ICER0,CORE_IRQ_UART_MASK);
    if (rd(r,CORE_IRQ_ISER1)&CORE_IRQ_SAI_MASK)
        wr(r,CORE_IRQ_ICER1,CORE_IRQ_SAI_MASK);
    r->mask_verified=(uint8_t)enables_match(r);
}

int core_irq_init(core_irq_runtime_t *r,core_supervisor_t *s,
    const core_ram_plan_t *p,const core_ram_observation_t *o,
    const core_ram_report_t *report,const core_irq_io_t *io)
{
    if (!r) return 0;
    *r=(core_irq_runtime_t){0};
    if (!s || !io || !io->uart_read || !io->nvic_read || !io->nvic_write ||
        !s->bridge || !s->bridge->blocks || !s->bridge->blocks->session ||
        !s->io.enter || !s->io.leave || s->phase!=CORE_SUPERVISOR_WAIT_RESET) {
        r->error=CORE_IRQ_ARGUMENT;return 0;
    }
    if (!report || core_ram_validate(p,o)!=CORE_RAM_OK ||
        report->status!=CORE_RAM_OK || report->stage!=CORE_RAM_NONE ||
        report->address || report->words_written!=(p->ramfunc.bytes+p->data.bytes+p->bss.bytes)/4u) {
        r->error=CORE_IRQ_RAM;return 0;
    }
    if (s->bridge->sai.armed || s->bridge->error || s->bridge->blocks->primed ||
        core_blocks_error(s->bridge->blocks)) {
        r->error=CORE_IRQ_PRECONDITION;return 0;
    }
    core_session_t *session=s->bridge->blocks->session;
    if (atomic_load_explicit(&session->rx.head,memory_order_acquire) ||
        atomic_load_explicit(&session->rx.tail,memory_order_acquire) ||
        session->rx.stream.header_used || session->rx.stream.remaining || session->signal.armed ||
        atomic_load_explicit(&session->ready,memory_order_acquire) ||
        atomic_load_explicit(&s->bridge->blocks->rx_ready,memory_order_acquire) ||
        atomic_load_explicit(&s->bridge->blocks->tx_ready,memory_order_acquire)) {
        r->error=CORE_IRQ_PRECONDITION;return 0;
    }
    r->supervisor=s;r->blocks=s->bridge->blocks;r->session=session;r->io=*io;
    r->initialized=1;
    return 1;
}

int core_irq_start_uart(core_irq_runtime_t *r,const core_irq_conditions_t *c)
{
    if (!r || !r->initialized) return 0;
    uintptr_t t=enter(r);
    int ok=0;
    if (!healthy(r) || r->uart_enabled || r->sai_enabled ||
        !common(c) || !c->fresh_boundary_verified)
        stop(r,CORE_IRQ_PRECONDITION);
    else if (!enables_match(r) || (rd(r,CORE_IRQ_ISPR0)&CORE_IRQ_UART_MASK) ||
             (rd(r,CORE_IRQ_ISPR1)&CORE_IRQ_SAI_MASK))
        stop(r,CORE_IRQ_NVIC);
    else {
        r->uart_enabled=1; /* publish route before releasing exclusion */
        wr(r,CORE_IRQ_ISER0,CORE_IRQ_UART_MASK);
        if (!enables_match(r)) stop(r,CORE_IRQ_NVIC); else ok=1;
    }
    leave(r,t);
    return ok;
}

static int foreground_gate(core_irq_runtime_t *r,const core_irq_conditions_t *c)
{
    uintptr_t t=enter(r);
    int ok=healthy(r) && r->uart_enabled && common(c) &&
        (!r->sai_enabled || sai_ready(c));
    if (!ok) stop(r,CORE_IRQ_PRECONDITION);
    else if (!enables_match(r)) {stop(r,CORE_IRQ_NVIC);ok=0;}
    leave(r,t);
    return ok;
}

core_supervisor_phase_t core_irq_foreground_step(core_irq_runtime_t *r,
    const core_irq_conditions_t *c)
{
    if (!r || !r->initialized) return CORE_SUPERVISOR_FAILED;
    if (!foreground_gate(r,c)) goto failed;
    if (core_session_poll(r->session)==CORE_STREAM_FAULT) {
        uintptr_t t=enter(r);stop(r,CORE_IRQ_RECEIVER);leave(r,t);
        goto failed;
    }
    /* The existing supervisor obtains its own coherent snapshots and
     * guards each codec callback against asynchronous block/session error. */
    core_supervisor_phase_t phase=core_supervisor_step(r->supervisor,&c->supervisor);
    if (phase==CORE_SUPERVISOR_FAILED) {
        uintptr_t t=enter(r);stop(r,CORE_IRQ_AUDIO);leave(r,t);
        goto failed;
    }
    if (!foreground_gate(r,c)) goto failed;
    return phase;
failed:
    core_supervisor_abort(r->supervisor);
    return CORE_SUPERVISOR_FAILED;
}

int core_irq_arm_sai(core_irq_runtime_t *r,const core_irq_conditions_t *c)
{
    if (!r || !r->initialized) return 0;
    uintptr_t t=enter(r);
    int ok=healthy(r) && r->uart_enabled && !r->sai_enabled && sai_ready(c) &&
        r->supervisor->phase==CORE_SUPERVISOR_WAIT_ARM;
    if (!ok) stop(r,CORE_IRQ_PRECONDITION);
    else if (!enables_match(r) || (rd(r,CORE_IRQ_ISPR1)&CORE_IRQ_SAI_MASK)) {
        stop(r,CORE_IRQ_NVIC);ok=0;
    }
    leave(r,t);
    /* Supervisor owns its own exclusion. Real NVIC SAI lines are still
     * disabled during this interval; unexpected delivery must fault. */
    if (ok) ok=core_supervisor_arm(r->supervisor,&c->supervisor);
    t=enter(r);
    if (!ok || !healthy(r)) {stop(r,CORE_IRQ_AUDIO);ok=0;}
    else if (!enables_match(r) || (rd(r,CORE_IRQ_ISPR1)&CORE_IRQ_SAI_MASK)) {
        stop(r,CORE_IRQ_NVIC);ok=0;
    } else {
        r->sai_enabled=1;
        wr(r,CORE_IRQ_ISER1,CORE_IRQ_SAI_MASK);
        if (!enables_match(r)) {stop(r,CORE_IRQ_NVIC);ok=0;}
    }
    leave(r,t);
    if (!ok) core_supervisor_abort(r->supervisor);
    return ok;
}

core_irq_result_t core_irq_dispatch(core_irq_runtime_t *r,unsigned irq,
    uint32_t arrival_ms,const core_irq_conditions_t *c)
{
    if (!r || !r->initialized) return CORE_IRQ_FAULT;
    if (!healthy(r) || !common(c) || (r->sai_enabled && !sai_ready(c))) {
        stop(r,CORE_IRQ_PRECONDITION);return CORE_IRQ_FAULT;
    }
    if (irq==CORE_IRQ_UART5 && r->uart_enabled) {
        ++r->uart_irqs;
        core_rx_sample_t v=core_rx_sample_lpuart5(&r->session->rx,r->io.uart_read,
            r->io.ctx,arrival_ms);
        if (v!=CORE_RX_SAMPLE_BYTE) {stop(r,CORE_IRQ_RECEIVER);return CORE_IRQ_FAULT;}
    } else if ((irq==CORE_IRQ_SAI1 || irq==CORE_IRQ_SAI2) && r->sai_enabled && sai_ready(c)) {
        core_sai_bridge_conditions_t bc={c->supervisor.codec.external_mute_verified,
            c->supervisor.exclusive_owner_verified,c->supervisor.codec.audio_clocks_verified,
            c->supervisor.frame_alignment_verified};
        if (irq==CORE_IRQ_SAI1) ++r->sai1_irqs; else ++r->sai2_irqs;
        if (core_sai_bridge_irq(r->supervisor->bridge,irq-CORE_IRQ_SAI1,&bc)!=CORE_SAI_BRIDGE_OK) {
            stop(r,CORE_IRQ_AUDIO);return CORE_IRQ_FAULT;
        }
    } else {stop(r,CORE_IRQ_UNEXPECTED);return CORE_IRQ_FAULT;}
    if (!healthy(r)) {stop(r,CORE_IRQ_AUDIO);return CORE_IRQ_FAULT;}
    return CORE_IRQ_SERVICED;
}

core_irq_result_t core_irq_ordered_tick(core_irq_runtime_t *r,uint32_t time_ms,
    int older_bytes_captured,const core_irq_conditions_t *c)
{
    if (!r || !r->initialized) return CORE_IRQ_FAULT;
    if (!healthy(r) || !r->uart_enabled || !common(c) || (r->sai_enabled && !sai_ready(c)) || !older_bytes_captured ||
        !core_rx_push_tick(&r->session->rx,time_ms)) {
        stop(r,CORE_IRQ_RECEIVER);return CORE_IRQ_FAULT;
    }
    if (!healthy(r)) {stop(r,CORE_IRQ_AUDIO);return CORE_IRQ_FAULT;}
    return CORE_IRQ_SERVICED;
}

void core_irq_abort(core_irq_runtime_t *r)
{
    if (!r || !r->initialized) return;
    uintptr_t t=enter(r);stop(r,CORE_IRQ_EXTERNAL);leave(r,t);
    core_supervisor_abort(r->supervisor);
}
