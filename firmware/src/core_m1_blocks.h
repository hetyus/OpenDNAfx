#pragma once
#include "core_m1_session.h"
#include "core_m1_timing.h"

/* Offline full-duplex block transport model, NOT an eDMA/SAI driver.
 * The 64-frame block and one-block processing window are replacement design
 * choices; no proof of the factory's buffering or the physical channel map. */
#define CORE_BLOCK_FRAMES CORE_SIGNAL_MAX_FRAMES

typedef struct {
    int32_t sai[2][2]; /* interface 0/1, serial slot 0/1, signed Q1.31 */
} core_block_wire_frame_t;
typedef struct {
    core_block_wire_frame_t frame[CORE_BLOCK_FRAMES];
} core_block_wire_t;
typedef struct {
    uint8_t left_slot,right_slot; /* explicit 0..3, interface*2+slot */
} core_block_route_t;

typedef enum {
    CORE_BLOCK_ERROR_NONE, CORE_BLOCK_ERROR_ARGUMENT, CORE_BLOCK_ERROR_SEQUENCE,
    CORE_BLOCK_ERROR_DEADLINE, CORE_BLOCK_ERROR_SESSION, CORE_BLOCK_ERROR_AUDIO,
    CORE_BLOCK_ERROR_EXTERNAL, CORE_BLOCK_ERROR_TIMING
} core_block_error_t;
typedef enum {
    CORE_BLOCK_PRIME, CORE_BLOCK_MUTED, CORE_BLOCK_OUTPUT, CORE_BLOCK_FAULT
} core_block_exchange_t;
typedef enum {
    CORE_BLOCK_IDLE, CORE_BLOCK_PROCESSED, CORE_BLOCK_WORK_FAULT
} core_block_work_t;

typedef struct {
    core_session_t *session;      /* independent UART and foreground owners */
    core_block_route_t route;    /* immutable after quiesced initialization */
    atomic_uint error, rx_ready, tx_ready;
    uint32_t next_seq;            /* transport-owned */
    uint8_t primed;               /* transport-owned */
    uint32_t rx_seq, tx_seq;      /* each travels with its own slot */
    uint8_t tx_muted;
    core_block_wire_t rx,tx;
    core_timing_read_t cycles;   /* immutable, optional, independently verified */
    void *cycle_ctx;
    core_timing_meter_t exchange_meter,work_meter; /* respective owners */
} core_blocks_t;

/* Requires separately initialized session and all owners quiesced.
 * State and buffers in coherent storage, ordinary CPU copies only.
 * Route is explicit; repeated slot is permitted for deliberate mono. */
int core_blocks_init(core_blocks_t *b,core_session_t *s,
    core_block_route_t route,uint32_t first_seq);
/* Optional, before first exchange and only under full quiescence. Each
 * owner reads only its own meter live; other readers require quiescence.
 * Timing checks precede publication, not hardware scheduling guarantees.
 * Invalid budget/callback fails closed; no counter register writes. */
int core_blocks_enable_timing(core_blocks_t *b,const core_timing_budget_t *budget,
    core_timing_read_t read,void *ctx);
core_block_error_t core_blocks_error(const core_blocks_t *b);
void core_blocks_external_fault(core_blocks_t *b);

/* Transport owner only: one call for each complete, aligned capture of
 * both interfaces, every nominal 64-frame interval. seq increments modulo
 * 2^32, not a physical counter. First call returns zero output; each later
 * call must consume the completed result of the previous capture, otherwise
 * latch DEADLINE (including unconsumed RX). All four serial output slots
 * are zero on fault; never replay an old block. No polling/wait/retry.
 * Input, output, and state must be separate, valid caller-owned objects.
 * A fault after return cannot revoke already handed-off samples. */
core_block_exchange_t core_blocks_exchange(core_blocks_t *b,uint32_t seq,
    const core_block_wire_t *capture,core_block_wire_t *playback);

/* Audio owner only, at most one block. Dequantize explicit logical slots,
 * run the existing session, quantize the result and mirror each output pair.
 * No processing on transport owner, no shared non-atomic payload races.
 * Caller uses separate explicit core_session_audio_arm in this same owner.
 * No real-time timing, cache maintenance, DMA descriptors or analog mute. */
core_block_work_t core_blocks_work(core_blocks_t *b);
