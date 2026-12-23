#pragma once
#include "core_m1_audio_diag.h"
#include "core_m1_blocks.h"

/* Compile-only muted IRQ adapter. Uses only supplied MMIO callbacks.
 * No interrupt vector/enable, clock or codec setup. All bridge calls and
 * snapshots serialized in a single non-reentrant IRQ owner; init/arm/timing
 * setup only while all owners are quiescent. Never wire this into startup
 * without independently verified physical mute and clock/channel alignment. */
typedef struct {
    uint8_t external_mute_verified, exclusive_owner_verified;
    uint8_t clocks_verified, frame_alignment_verified;
} core_sai_bridge_conditions_t;

typedef enum {
    CORE_SAI_BRIDGE_OK, CORE_SAI_BRIDGE_NOT_ARMED, CORE_SAI_BRIDGE_ARGUMENT,
    CORE_SAI_BRIDGE_PRECONDITION, CORE_SAI_BRIDGE_SAI_FAULT,
    CORE_SAI_BRIDGE_BLOCK_FAULT, CORE_SAI_BRIDGE_TIMING, CORE_SAI_BRIDGE_EXTERNAL
} core_sai_bridge_result_t;

typedef struct {
    core_sai_diag_t sai;
    core_blocks_t *blocks;
    core_block_wire_t capture,discard; /* CPU buffers; NEVER sent to SAI TX */
    uint32_t seq, blocks_delivered;
    unsigned used;
    core_sai_bridge_result_t error;
    core_timing_read_t cycles;
    void *cycle_ctx;
    core_timing_meter_t irq_meter;
} core_sai_bridge_t;

/* A freshly initialized block transport (its first sequence is copied).
 * No MMIO at init or arm; arm is permission to simulate only. */
int core_sai_bridge_init(core_sai_bridge_t *b,core_blocks_t *blocks,
    core_sai_read_t read,core_sai_write_t write,void *ctx);
int core_sai_bridge_enable_timing(core_sai_bridge_t *b,uint32_t limit,
    core_timing_read_t read,void *ctx);
int core_sai_bridge_arm(core_sai_bridge_t *b,const core_sai_bridge_conditions_t *c);

/* SAI1 leader=0, SAI2 peer=1. Each call checks explicit observations, pumps
 * bounded zero TX and at most eight aligned RX frames, stages/publishes at
 * most one complete wire block, keeping any remaining partial block.
 * DSP worker is a separate owner; no effect runs here. Timing failure after
 * an exchange cannot revoke its publication but faults the session.
 * Every actual TX word is zero, irrespective of DSP output or arm state.
 * On fault, masks both IRQs if armed, preserves diagnostic flags, discards
 * partial input and latches block/session failure; requires quiesced reset.
 * Does not detect missing IRQ calls, perform real analog mute or stop clocks. */
core_sai_bridge_result_t core_sai_bridge_irq(core_sai_bridge_t *b,unsigned index,
    const core_sai_bridge_conditions_t *c);

/* Snapshot for the existing muted codec supervisor. Caller must serialize
 * with IRQ owner (e.g. short critical section) and supply observation time
 * and independent flags; do not hold exclusion during I2C. No inferred
 * physical mute/clock/identity evidence and no MMIO in this function. */
int core_sai_bridge_snapshot(const core_sai_bridge_t *b,
    const core_sai_bridge_conditions_t *c,uint32_t observed_ms,
    core_audio_sai_snapshot_t *out);

/* Terminal external stop. Same serialized owner/critical-section contract
 * as IRQ. No codec writes, clock changes or auto-restart. */
void core_sai_bridge_abort(core_sai_bridge_t *b);
