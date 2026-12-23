#pragma once
#include "core_m1_sai_bridge.h"

/* Compile-only orchestration of the muted diagnostic, not a board startup
 * implementation. Foreground exclusively owns supervisor and codec I2C.
 * IRQ owner is independent. Platform supplies short exclusion that serializes
 * both SAI IRQs and any direct transport caller, restores prior state, and
 * never waits for a worker. No I2C inside this exclusion. */
typedef uintptr_t (*core_supervisor_enter_t)(void *ctx);
typedef void (*core_supervisor_leave_t)(void *ctx,uintptr_t token);
typedef struct {
    core_codec_read_t read;
    core_codec_write_t write;
    core_codec_now_t now_ms; /* bounded, monotonic modulo 2^32, no I2C */
    void *codec_ctx;
    core_supervisor_enter_t enter;
    core_supervisor_leave_t leave;
    void *irq_ctx;
} core_supervisor_io_t;
typedef struct {
    core_codec_conditions_t codec;
    uint8_t exclusive_owner_verified,frame_alignment_verified;
} core_supervisor_conditions_t;

#define CORE_SUPERVISOR_ZERO_LIMIT_MS 10u /* trial software observation window */
#define CORE_SUPERVISOR_CAPTURE_BLOCKS 3u /* conservative post-baseline result */

typedef enum {
    CORE_SUPERVISOR_WAIT_RESET, CORE_SUPERVISOR_WAIT_ARM,
    CORE_SUPERVISOR_WAIT_ZERO, CORE_SUPERVISOR_TRACK,
    CORE_SUPERVISOR_CAPTURE, CORE_SUPERVISOR_FAILED
} core_supervisor_phase_t;
typedef enum {
    CORE_SUPERVISOR_NONE, CORE_SUPERVISOR_ARGUMENT, CORE_SUPERVISOR_PRECONDITION,
    CORE_SUPERVISOR_BRIDGE, CORE_SUPERVISOR_AUDIO, CORE_SUPERVISOR_ZERO_TIMEOUT,
    CORE_SUPERVISOR_IO_SLOW, CORE_SUPERVISOR_COUNTER, CORE_SUPERVISOR_BLOCK_STALL,
    CORE_SUPERVISOR_EXTERNAL
} core_supervisor_error_t;
typedef struct {
    core_audio_diag_t audio;
    core_sai_bridge_t *bridge;
    core_supervisor_io_t io;
    core_supervisor_phase_t phase;
    core_supervisor_error_t error;
    uint32_t armed_ms, baseline_blocks, observed_blocks,last_block_ms;
    uint32_t io_started_ms;
    uint8_t baseline_valid,io_slow;
} core_supervisor_t;

/* All owners quiescent, fresh initialized session/block/bridge and externally
 * verified reset. No callbacks invoked; no hardware permission implied. */
int core_supervisor_init(core_supervisor_t *s,core_sai_bridge_t *bridge,
    const core_supervisor_io_t *io);
/* Explicit simulated SAI arm only after codec reset profile + soft mute.
 * Verified clocks, mute, supply/PDN, owner and alignment required. Actual
 * NVIC/clock enable remains external. Missing/invalid gates fail closed. */
int core_supervisor_arm(core_supervisor_t *s,const core_supervisor_conditions_t *c);
/* Foreground step: snapshot under exclusion, then release before codec I2C.
 * WAIT_ZERO allows independent verification of zero TX after arm. CAPTURE
 * requires post-settle RX/TX progress and three completed capture boundaries
 * after a post-settle baseline; proves at least one full post-baseline block
 * was processed by the synthetic transport before the third exchange.
 * Neither CAPTURE nor any other state sends MCU READY/ACK or unmutes output.
 * On failure, stop bridge/mask IRQs and latch software failure; physical
 * mute and safe power/clock shutdown are still externally owned. */
core_supervisor_phase_t core_supervisor_step(core_supervisor_t *s,
    const core_supervisor_conditions_t *c);
void core_supervisor_abort(core_supervisor_t *s);
