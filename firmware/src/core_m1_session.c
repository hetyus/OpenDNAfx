#include "core_m1_session.h"
#include <limits.h>
#include <stddef.h>

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core session is compile-only or host-test only"
#endif

_Static_assert(UINT_MAX==UINT32_MAX && ATOMIC_INT_LOCK_FREE==2,
    "Core session requires lock-free 32-bit unsigned atomics");

static void latch(core_session_t *s,core_session_error_t error)
{
    if (!s) return;
    unsigned expected=CORE_SESSION_ERROR_NONE;
    (void)atomic_compare_exchange_strong_explicit(&s->error,&expected,error,
        memory_order_release,memory_order_relaxed);
}

core_session_error_t core_session_error(const core_session_t *s)
{
    if (!s) return CORE_SESSION_ERROR_ARGUMENT;
    unsigned e=atomic_load_explicit(&s->error,memory_order_acquire);
    if (e) return (core_session_error_t)e;
    return core_rx_error(&s->rx)?CORE_SESSION_ERROR_RX:CORE_SESSION_ERROR_NONE;
}

static int faulted(core_session_t *s)
{
    if (!s) return 1;
    if (core_rx_error(&s->rx)) latch(s,CORE_SESSION_ERROR_RX);
    return core_session_error(s)!=CORE_SESSION_ERROR_NONE;
}

int core_session_init(core_session_t *s,uint32_t now_ms,uint32_t gap_ms)
{
    if (!s) return 0;
    atomic_init(&s->error,CORE_SESSION_ERROR_NONE);
    atomic_init(&s->ready,0u);
    core_params_init(&s->params);
    core_signal_init(&s->signal);
    s->slot=(core_signal_plan_t){0};
    if (!core_rx_init(&s->rx,now_ms,gap_ms)) {
        latch(s,CORE_SESSION_ERROR_ARGUMENT);
        return 0;
    }
    return 1;
}

void core_session_external_fault(core_session_t *s)
{
    latch(s,CORE_SESSION_ERROR_EXTERNAL);
}

static core_stream_result_t control_fault(core_session_t *s)
{
    if (s) (void)core_params_observe(&s->params,CORE_STREAM_FAULT,NULL);
    return CORE_STREAM_FAULT;
}

core_stream_result_t core_session_poll(core_session_t *s)
{
    if (faulted(s)) return control_fault(s);
    core_stream_event_t event;
    core_stream_result_t result=core_rx_next(&s->rx,&event);
    if (result==CORE_STREAM_FAULT) {
        latch(s,CORE_SESSION_ERROR_RX);
        return control_fault(s);
    }
    if (faulted(s)) return control_fault(s);
    if (core_params_observe(&s->params,result,
            result==CORE_STREAM_HEADER?&event:NULL)==CORE_PARAMS_FAULT) {
        latch(s,CORE_SESSION_ERROR_OBSERVATION);
        return control_fault(s);
    }
    return faulted(s)?control_fault(s):result;
}

static int boundary(const core_session_t *s)
{
    /* Tail/stream are foreground-owned. This is only an instantaneous
     * software boundary, not a UART/preset transaction marker. */
    return !s->rx.stream.header_used && !s->rx.stream.remaining &&
        atomic_load_explicit(&s->rx.head,memory_order_acquire)==
        atomic_load_explicit(&s->rx.tail,memory_order_relaxed);
}

static core_session_publish_t publish_fault(core_session_t *s)
{
    (void)control_fault(s);
    return CORE_SESSION_PUBLISH_FAULT;
}

core_session_publish_t core_session_publish(core_session_t *s,
    const core_signal_policy_t *policy)
{
    if (faulted(s)) return publish_fault(s);
    if (!boundary(s)) return CORE_SESSION_NOT_READY;
    core_signal_plan_t plan;
    int valid=core_signal_prepare(&s->params,policy,&plan);
    if (faulted(s)) return publish_fault(s);
    if (!boundary(s)) return CORE_SESSION_NOT_READY;
    if (!valid) {
        latch(s,CORE_SESSION_ERROR_PLAN);
        return publish_fault(s);
    }
    if (atomic_load_explicit(&s->ready,memory_order_acquire))
        return CORE_SESSION_BUSY;
    /* The audio owner releases ready only AFTER making its own full copy.
     * No seqlock with racing non-atomic payload, no spin or blocking lock. */
    s->slot=plan;
    atomic_store_explicit(&s->ready,1u,memory_order_release);
    return faulted(s)?publish_fault(s):CORE_SESSION_PUBLISHED;
}

int core_session_audio_arm(core_session_t *s)
{
    if (faulted(s)) {
        if (s) core_signal_fault(&s->signal);
        return 0;
    }
    if (atomic_load_explicit(&s->ready,memory_order_acquire)) return 0;
    int armed=core_signal_arm(&s->signal);
    if (faulted(s)) {
        core_signal_fault(&s->signal);
        return 0;
    }
    return armed;
}

static core_signal_result_t audio_silence(core_session_t *s,core_eq_frame_t *f,
    unsigned n,core_signal_report_t *report)
{
    core_signal_fault(&s->signal);
    for (unsigned i=0;i<n;++i) f[i]=(core_eq_frame_t){0};
    if (report) *report=(core_signal_report_t){0};
    return CORE_SIGNAL_FAULT;
}

core_signal_result_t core_session_audio_process(core_session_t *s,
    core_eq_frame_t *f,unsigned n,core_signal_report_t *report)
{
    if (!s || !f || !n || n>CORE_SIGNAL_MAX_FRAMES) return CORE_SIGNAL_ARGUMENT;
    if (faulted(s)) return audio_silence(s,f,n,report);
    if (s->signal.faulted || s->signal.eq.faulted) {
        latch(s,CORE_SESSION_ERROR_AUDIO);
        return audio_silence(s,f,n,report);
    }
    if ((!s->signal.armed || !s->signal.eq.fading) &&
        atomic_load_explicit(&s->ready,memory_order_acquire)) {
        core_signal_plan_t plan=s->slot;
        atomic_store_explicit(&s->ready,0u,memory_order_release);
        /* A muted EQ fade cannot progress. Replace only the unarmed,
         * audio-owned instance; never reset an active or faulted session. */
        if (!s->signal.armed) core_signal_init(&s->signal);
        if (!core_signal_request(&s->signal,&plan)) {
            latch(s,CORE_SESSION_ERROR_PLAN);
            return audio_silence(s,f,n,report);
        }
    }
    if (faulted(s)) return audio_silence(s,f,n,report);
    core_signal_result_t result=core_signal_process(&s->signal,f,n,report);
    if (result==CORE_SIGNAL_FAULT) latch(s,CORE_SESSION_ERROR_AUDIO);
    if (faulted(s)) return audio_silence(s,f,n,report);
    return result;
}
