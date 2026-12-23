#include "core_m1_rx.h"
#include "rt1052.h"
#include <limits.h>

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core RX queue is compile-only or host-test only"
#endif

_Static_assert(UINT_MAX == UINT32_MAX && ATOMIC_INT_LOCK_FREE == 2,
    "RX requires lock-free 32-bit unsigned atomics");
_Static_assert((CORE_RX_CAPACITY & (CORE_RX_CAPACITY-1u)) == 0,
    "RX capacity must be a power of two");

static void latch(core_rx_t *r, core_rx_error_t e)
{
    if (!r) return;
    unsigned expected = CORE_RX_ERROR_NONE;
    (void)atomic_compare_exchange_strong_explicit(&r->error, &expected, e,
        memory_order_release, memory_order_relaxed);
}

core_rx_error_t core_rx_error(const core_rx_t *r)
{
    return r ? (core_rx_error_t)atomic_load_explicit(&r->error,
        memory_order_acquire) : CORE_RX_ERROR_ARGUMENT;
}

int core_rx_init(core_rx_t *r, uint32_t now_ms, uint32_t gap_ms)
{
    if (!r) return 0;
    atomic_init(&r->head, 0u);
    atomic_init(&r->tail, 0u);
    atomic_init(&r->error, CORE_RX_ERROR_NONE);
    if (!core_stream_init(&r->stream, now_ms, gap_ms)) {
        latch(r, CORE_RX_ERROR_ARGUMENT);
        return 0;
    }
    return 1;
}

static int push(core_rx_t *r, core_rx_entry_t entry)
{
    if (core_rx_error(r)) return 0;
    unsigned h = atomic_load_explicit(&r->head, memory_order_relaxed);
    unsigned t = atomic_load_explicit(&r->tail, memory_order_acquire);
    if (h-t >= CORE_RX_CAPACITY) {
        latch(r, CORE_RX_ERROR_OVERFLOW);
        return 0;
    }
    r->queue[h & (CORE_RX_CAPACITY-1u)] = entry;
    atomic_store_explicit(&r->head, h+1u, memory_order_release);
    return core_rx_error(r) == CORE_RX_ERROR_NONE;
}

int core_rx_push_byte(core_rx_t *r, uint8_t b, uint32_t now)
{
    return push(r, (core_rx_entry_t){now,b,0});
}

int core_rx_push_tick(core_rx_t *r, uint32_t now)
{
    return push(r, (core_rx_entry_t){now,0,1});
}

void core_rx_transport_lost(core_rx_t *r)
{
    latch(r, CORE_RX_ERROR_UART);
}

static core_stream_result_t stream_fault(core_rx_t *r)
{
    core_stream_transport_lost(&r->stream); /* preserves original error */
    return CORE_STREAM_FAULT;
}

core_stream_result_t core_rx_next(core_rx_t *r, core_stream_event_t *out)
{
    if (!r) return CORE_STREAM_FAULT;
    if (!out) latch(r, CORE_RX_ERROR_ARGUMENT);

    for (unsigned i=0; i<CORE_RX_DRAIN_BUDGET; ++i) {
        if (core_rx_error(r)) return stream_fault(r);
        unsigned t = atomic_load_explicit(&r->tail, memory_order_relaxed);
        unsigned h = atomic_load_explicit(&r->head, memory_order_acquire);
        if (t==h)
            return core_rx_error(r) ? stream_fault(r) : CORE_STREAM_MORE;
        core_rx_entry_t e = r->queue[t & (CORE_RX_CAPACITY-1u)];
        atomic_store_explicit(&r->tail, t+1u, memory_order_release);
        if (core_rx_error(r)) return stream_fault(r);
        core_stream_event_t event;
        core_stream_result_t result = e.tick ?
            core_stream_tick(&r->stream, e.time_ms) :
            core_stream_feed(&r->stream, e.byte, e.time_ms, &event);

        if (result == CORE_STREAM_FAULT) {
            latch(r, CORE_RX_ERROR_STREAM);
            return result;
        }
        if (core_rx_error(r)) return stream_fault(r);
        if (result != CORE_STREAM_MORE) {
            *out=event;
            return result;
        }
    }
    return core_rx_error(r) ? stream_fault(r) : CORE_STREAM_MORE;
}

/* RT1052 LPUART masks cross-checked against SDK register definitions. */
#define RX_STAT_ERRORS 0x000f0000u /* PF, FE, NF, OR */
#define RX_STAT_READY  0x00200000u /* RDRF */
#define RX_FIFO_OFFSET 0x28u
#define RX_WATER_OFFSET 0x2cu
#define RX_FIFO_ENABLE 0x00000008u
#define RX_FIFO_UNDERFLOW 0x00010000u
#define RX_WATER_COUNT 0x07000000u
#define RX_DATA_ERRORS 0x0000f000u /* RXEMPT, FRETSC, PARITYE, NOISY */

core_rx_sample_t core_rx_sample_lpuart5(core_rx_t *r, core_rx_read_t read,
    void *ctx, uint32_t arrival_ms)
{
    if (core_rx_error(r)) return CORE_RX_SAMPLE_FAULT;
    if (!read) {
        latch(r, CORE_RX_ERROR_ARGUMENT);
        return CORE_RX_SAMPLE_FAULT;
    }
    uint32_t stat = read(ctx,LPUART5_BASE+LPUART_STAT);
    uint32_t fifo = read(ctx,LPUART5_BASE+RX_FIFO_OFFSET);
    if ((stat & RX_STAT_ERRORS) || (fifo & RX_FIFO_UNDERFLOW)) {
        core_rx_transport_lost(r);
        return CORE_RX_SAMPLE_FAULT;
    }
    /* With FIFO enabled, RDRF alone can omit bytes below its watermark. */
    if (!(stat & RX_STAT_READY) &&
        (!(fifo & RX_FIFO_ENABLE) ||
         !(read(ctx,LPUART5_BASE+RX_WATER_OFFSET) & RX_WATER_COUNT)))
        return CORE_RX_SAMPLE_IDLE;

    uint32_t data = read(ctx,LPUART5_BASE+LPUART_DATA);
    /* Detect per-byte errors and any global error raised during the read.
     * Do not clear W1C flags, consume further data or attempt recovery. */
    stat = read(ctx,LPUART5_BASE+LPUART_STAT);
    fifo = read(ctx,LPUART5_BASE+RX_FIFO_OFFSET);
    if ((data & RX_DATA_ERRORS) || (stat & RX_STAT_ERRORS) ||
        (fifo & RX_FIFO_UNDERFLOW)) {
        core_rx_transport_lost(r);
        return CORE_RX_SAMPLE_FAULT;
    }
    return core_rx_push_byte(r,(uint8_t)data,arrival_ms) ?
        CORE_RX_SAMPLE_BYTE : CORE_RX_SAMPLE_FAULT;
}
