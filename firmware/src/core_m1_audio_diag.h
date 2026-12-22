#pragma once
#include "core_m1_codec.h"
#include "core_m1_sai.h"

/* Foreground integration candidate. A single owner must serialize calls.
 * The SAI ISR remains independent; provide a coherent, fresh snapshot from
 * a short critical section (never hold it during codec I2C). All verification
 * flags describe independent physical observations, not inferred pinmux. */
#define CORE_AUDIO_OBSERVATION_MAX_MS 2u
#define CORE_AUDIO_PROGRESS_LIMIT_MS 10u
typedef enum {
    CORE_AUDIO_WAIT_RESET, CORE_AUDIO_WAIT_STREAM, CORE_AUDIO_SETTLE,
    CORE_AUDIO_CAPTURE_BASELINE, CORE_AUDIO_WAIT_CAPTURE, CORE_AUDIO_CAPTURE, CORE_AUDIO_FAILED
} core_audio_phase_t;
typedef enum {
    CORE_AUDIO_NONE, CORE_AUDIO_ARGUMENT, CORE_AUDIO_PRECONDITION,
    CORE_AUDIO_CODEC, CORE_AUDIO_SAI, CORE_AUDIO_STALE,
    CORE_AUDIO_COUNTER, CORE_AUDIO_TX_STALL, CORE_AUDIO_RX_STALL
} core_audio_error_t;
typedef struct {
    uint8_t armed, exclusive_owner_verified, frame_alignment_verified;
    core_sai_result_t fault;
    uint32_t observed_ms, tx_pairs, rx_pairs;
} core_audio_sai_snapshot_t;
typedef struct {
    core_codec_diag_t codec;
    core_audio_phase_t phase;
    core_audio_error_t error;
    uint8_t tracking;
    uint32_t last_step_ms, last_tx_ms, last_rx_ms, tx_pairs, rx_pairs;
} core_audio_diag_t;

/* Initialize only for a new externally verified hardware reset. Does not
 * reset hardware, arm SAI, touch UART or call any callbacks. */
void core_audio_diag_init(core_audio_diag_t *d, core_codec_read_t read,
    core_codec_write_t write, core_codec_now_t now, void *ctx);

/* WAIT_STREAM permits the external supervisor to prepare muted clocks and
 * SAI. Capture is diagnostic only: no ready/ACK, no sound output. FAILED
 * requires external mute to remain asserted and supervisor-owned shutdown;
 * the coordinator does not attempt clock or power changes on fault.
 * Explicit clock measurements and zero-TX verification remain mandatory.
 * The 10 ms stall limit is a software diagnostic, not a hardware watchdog. */
core_audio_phase_t core_audio_diag_step(core_audio_diag_t *d,
    const core_codec_conditions_t *conditions,
    const core_audio_sai_snapshot_t *s);
