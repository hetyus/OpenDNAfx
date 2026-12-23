#pragma once
#include "core_m1_rx.h"
#include "core_m1_signal.h"

/* Compile-only diagnostic session, not a hardware driver or a full preset
 * manager. Three serialized owners: UART producer (rx only), foreground
 * observer/publisher, and audio consumer. All state in coherent internal RAM;
 * never copy, reinitialize or inspect another owner's mutable fields live. */
typedef enum {
    CORE_SESSION_ERROR_NONE, CORE_SESSION_ERROR_ARGUMENT,
    CORE_SESSION_ERROR_RX, CORE_SESSION_ERROR_OBSERVATION,
    CORE_SESSION_ERROR_PLAN, CORE_SESSION_ERROR_AUDIO,
    CORE_SESSION_ERROR_EXTERNAL
} core_session_error_t;

typedef enum {
    CORE_SESSION_PUBLISHED, CORE_SESSION_BUSY, CORE_SESSION_NOT_READY,
    CORE_SESSION_PUBLISH_FAULT
} core_session_publish_t;

typedef struct {
    core_rx_t rx;
    core_params_t params;       /* foreground only */
    core_signal_t signal;       /* audio owner only */
    atomic_uint error, ready;
    core_signal_plan_t slot;    /* SPSC: writer owns when ready=0, reader when 1 */
} core_session_t;

/* Only while all owners are quiescent and a fresh frame boundary is verified. */
int core_session_init(core_session_t *s,uint32_t now_ms,uint32_t gap_ms);
core_session_error_t core_session_error(const core_session_t *s);
/* Any owner may latch an external known clock/transport/output fault. */
void core_session_external_fault(core_session_t *s);

/* Foreground only; bounded RX drain, records at most one event. No automatic
 * publication on a header, idle or bulk marker; no known preset transaction. */
core_stream_result_t core_session_poll(core_session_t *s);
/* Foreground only, at an explicitly caller-established coherent observation
 * boundary. Reject queued/partial input (NOT_READY, retry after draining).
 * This is not a hardware idle test: caller must establish completeness.
 * Invalid parameters/policy at that boundary fault the whole session, even
 * with a pending slot. BUSY retains the pending plan; caller must retry if
 * needed. No overwrite or automatic retry; no inferred factory defaults. */
core_session_publish_t core_session_publish(core_session_t *s,
    const core_signal_policy_t *policy);

/* Audio owner only. Process consumes a pending plan at a block boundary,
 * deferring it during an active EQ transition; while unarmed, the latest
 * consumed plan replaces the previous muted configuration without waiting.
 * A separate explicit arm after consumption is required (offline only).
 * Arm fails while a plan is pending, or before the first valid plan. */
int core_session_audio_arm(core_session_t *s);
/* Valid 1..64 frames. On a detected fault, zero the entire block and latch
 * silence. Receiver error is checked even if foreground has not polled yet.
 * Entry/exit checks do not protect already released/DMA buffers or guarantee
 * an analog mute. No MMIO or physical codec unmute. */
core_signal_result_t core_session_audio_process(core_session_t *s,
    core_eq_frame_t *frames,unsigned n,core_signal_report_t *report);
