#include "core_m1_blocks.h"
#include <limits.h>
#include <math.h>

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core block transport is compile-only or host-test only"
#endif

_Static_assert(UINT_MAX==UINT32_MAX && ATOMIC_INT_LOCK_FREE==2,
    "Block transport requires lock-free 32-bit unsigned atomics");
_Static_assert(CORE_BLOCK_FRAMES==64u,"Explicit diagnostic block size");

static void latch(core_blocks_t *b,core_block_error_t e)
{
    if (!b) return;
    unsigned expected=CORE_BLOCK_ERROR_NONE;
    (void)atomic_compare_exchange_strong_explicit(&b->error,&expected,e,
        memory_order_release,memory_order_relaxed);
    if (b->session && e!=CORE_BLOCK_ERROR_SESSION &&
        !core_session_error(b->session)) core_session_external_fault(b->session);
}

core_block_error_t core_blocks_error(const core_blocks_t *b)
{
    if (!b) return CORE_BLOCK_ERROR_ARGUMENT;
    unsigned e=atomic_load_explicit(&b->error,memory_order_acquire);
    if (e) return (core_block_error_t)e;
    return core_session_error(b->session)?CORE_BLOCK_ERROR_SESSION:CORE_BLOCK_ERROR_NONE;
}

static int faulted(core_blocks_t *b)
{
    if (!b) return 1;
    if (core_session_error(b->session)) latch(b,CORE_BLOCK_ERROR_SESSION);
    return core_blocks_error(b)!=CORE_BLOCK_ERROR_NONE;
}

static void zero_block(core_block_wire_t *p)
{
    if (p) for (unsigned i=0;i<CORE_BLOCK_FRAMES;++i)
        p->frame[i]=(core_block_wire_frame_t){0};
}

int core_blocks_init(core_blocks_t *b,core_session_t *s,core_block_route_t route,
    uint32_t first_seq)
{
    if (!b) return 0;
    b->session=s;
    b->route=route;
    atomic_init(&b->error,CORE_BLOCK_ERROR_NONE);
    atomic_init(&b->rx_ready,0u);
    atomic_init(&b->tx_ready,0u);
    b->next_seq=first_seq;
    b->primed=0;
    b->rx_seq=b->tx_seq=0;
    b->tx_muted=1;
    b->cycles=0;
    b->cycle_ctx=0;
    b->exchange_meter=(core_timing_meter_t){0};
    b->work_meter=(core_timing_meter_t){0};
    zero_block(&b->rx);
    zero_block(&b->tx);
    if (!s || route.left_slot>3u || route.right_slot>3u) {
        latch(b,CORE_BLOCK_ERROR_ARGUMENT);
        return 0;
    }
    return !faulted(b);
}

int core_blocks_enable_timing(core_blocks_t *b,const core_timing_budget_t *budget,
    core_timing_read_t read,void *ctx)
{
    if (faulted(b)) return 0;
    if (b->primed || b->cycles || !budget || !read ||
        budget->clock_hz<1000000u || budget->clock_hz>1000000000u ||
        budget->period_cycles!=(uint32_t)((uint64_t)budget->clock_hz*
            CORE_BLOCK_FRAMES/CORE_SIGNAL_RATE_HZ) ||
        !budget->exchange_cycles || !budget->work_cycles ||
        budget->exchange_cycles>budget->period_cycles ||
        budget->work_cycles>budget->period_cycles-budget->exchange_cycles) {
        latch(b,CORE_BLOCK_ERROR_TIMING);
        return 0;
    }
    if (!core_timing_meter_init(&b->exchange_meter,budget->exchange_cycles) ||
        !core_timing_meter_init(&b->work_meter,budget->work_cycles)) {
        latch(b,CORE_BLOCK_ERROR_TIMING);
        return 0;
    }
    b->cycle_ctx=ctx;
    b->cycles=read;
    return 1;
}

static int timing_ok(core_blocks_t *b,core_timing_meter_t *meter,uint32_t start)
{
    if (!b->cycles) return 1;
    if (core_timing_record(meter,start,b->cycles(b->cycle_ctx))==CORE_TIMING_OK)
        return 1;
    latch(b,CORE_BLOCK_ERROR_TIMING);
    return 0;
}

void core_blocks_external_fault(core_blocks_t *b)
{
    latch(b,CORE_BLOCK_ERROR_EXTERNAL);
}

static core_block_exchange_t silence(core_block_wire_t *out)
{
    zero_block(out);
    return CORE_BLOCK_FAULT;
}

core_block_exchange_t core_blocks_exchange(core_blocks_t *b,uint32_t seq,
    const core_block_wire_t *capture,core_block_wire_t *playback)
{
    if (!b || !capture || !playback) {
        latch(b,CORE_BLOCK_ERROR_ARGUMENT);
        return silence(playback);
    }
    if (faulted(b)) return silence(playback);
    if (seq!=b->next_seq) {
        latch(b,CORE_BLOCK_ERROR_SEQUENCE);
        return silence(playback);
    }
    uint32_t start=b->cycles?b->cycles(b->cycle_ctx):0;
    core_block_exchange_t result=CORE_BLOCK_PRIME;
    /* In steady state the previous input must already have been reclaimed
     * AND a complete result must have been published before this boundary. */
    if (b->primed) {
        if (!atomic_load_explicit(&b->tx_ready,memory_order_acquire) ||
            atomic_load_explicit(&b->rx_ready,memory_order_acquire)) {
            latch(b,CORE_BLOCK_ERROR_DEADLINE);
            return silence(playback);
        }
        if (b->tx_seq!=seq-1u) {
            latch(b,CORE_BLOCK_ERROR_SEQUENCE);
            return silence(playback);
        }
        *playback=b->tx;
        result=b->tx_muted?CORE_BLOCK_MUTED:CORE_BLOCK_OUTPUT;
        atomic_store_explicit(&b->tx_ready,0u,memory_order_release);
    } else zero_block(playback);
    if (faulted(b)) return silence(playback);

    b->rx=*capture;
    b->rx_seq=seq;
    if (!timing_ok(b,&b->exchange_meter,start) || faulted(b))
        return silence(playback);
    b->primed=1;
    b->next_seq=seq+1u;
    atomic_store_explicit(&b->rx_ready,1u,memory_order_release);
    return faulted(b)?silence(playback):result;
}

static float normalized(const core_block_wire_frame_t *f,unsigned slot)
{
    /* Upper extreme may round to +1.0 in binary32; valid normalized input.
     * Physical bit alignment/role must be established separately. */
    return (float)f->sai[slot/2u][slot%2u]*0x1p-31f;
}

static int quantize(float v,int32_t *out)
{
    if (!isfinite(v) || v < -1.0f || v > 1.0f) return 0;
    if (v>=1.0f) *out=INT32_MAX;
    else if (v<=-1.0f) *out=INT32_MIN;
    else *out=(int32_t)(v*0x1p31f); /* truncation toward zero, never wrap */
    return 1;
}

core_block_work_t core_blocks_work(core_blocks_t *b)
{
    if (faulted(b)) return CORE_BLOCK_WORK_FAULT;
    if (!atomic_load_explicit(&b->rx_ready,memory_order_acquire)) return CORE_BLOCK_IDLE;
    /* Transport reclaims TX before publishing new RX. A stale TX here
     * violates the single transport/single worker protocol. */
    if (atomic_load_explicit(&b->tx_ready,memory_order_acquire)) {
        latch(b,CORE_BLOCK_ERROR_DEADLINE);
        return CORE_BLOCK_WORK_FAULT;
    }
    uint32_t start=b->cycles?b->cycles(b->cycle_ctx):0;
    core_eq_frame_t f[CORE_BLOCK_FRAMES];
    uint32_t seq=b->rx_seq;
    for (unsigned i=0;i<CORE_BLOCK_FRAMES;++i) {
        f[i].l=normalized(&b->rx.frame[i],b->route.left_slot);
        f[i].r=normalized(&b->rx.frame[i],b->route.right_slot);
    }
    atomic_store_explicit(&b->rx_ready,0u,memory_order_release);
    if (faulted(b)) return CORE_BLOCK_WORK_FAULT;
    core_signal_result_t r=core_session_audio_process(b->session,f,CORE_BLOCK_FRAMES,0);
    if (r!=CORE_SIGNAL_OK && r!=CORE_SIGNAL_MUTED) {
        latch(b,CORE_BLOCK_ERROR_AUDIO);
        return CORE_BLOCK_WORK_FAULT;
    }
    if (faulted(b)) return CORE_BLOCK_WORK_FAULT;
    for (unsigned i=0;i<CORE_BLOCK_FRAMES;++i) {
        int32_t l,rr;
        if (!quantize(f[i].l,&l) || !quantize(f[i].r,&rr)) {
            latch(b,CORE_BLOCK_ERROR_AUDIO);
            return CORE_BLOCK_WORK_FAULT;
        }
        b->tx.frame[i]=(core_block_wire_frame_t){.sai={{l,rr},{l,rr}}};
    }
    if (faulted(b)) return CORE_BLOCK_WORK_FAULT;
    b->tx_seq=seq;
    b->tx_muted=(uint8_t)(r==CORE_SIGNAL_MUTED);
    if (!timing_ok(b,&b->work_meter,start) || faulted(b)) return CORE_BLOCK_WORK_FAULT;
    atomic_store_explicit(&b->tx_ready,1u,memory_order_release);
    return faulted(b)?CORE_BLOCK_WORK_FAULT:CORE_BLOCK_PROCESSED;
}
