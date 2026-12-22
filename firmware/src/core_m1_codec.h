#pragma once
#include "core_m1.h"

/* AK4619 candidate: ADC-only muted diagnostic, never normal operation.
 * Physical identity, PDN timing, external analog mute and clocks must be
 * verified independently by the caller. No board GPIO or ready signal. */
#define CORE_CODEC_DIAG_MUTE 0x3au
#define CORE_CODEC_DIAG_ADC  0x31u
#define CORE_CODEC_PDN_GUARD_MS 100u
#define CORE_CODEC_ADC_GUARD_MS 30u

typedef int (*core_codec_write_t)(void *ctx, uint8_t addr7, uint8_t reg, uint8_t value);
typedef uint32_t (*core_codec_now_t)(void *ctx);
typedef enum {
    CORE_CODEC_DIAG_RESET, CORE_CODEC_DIAG_WAIT_CLOCK,
    CORE_CODEC_DIAG_SETTLE, CORE_CODEC_DIAG_ACTIVE, CORE_CODEC_DIAG_FAILED
} core_codec_diag_phase_t;
typedef enum {
    CORE_CODEC_DIAG_NONE, CORE_CODEC_DIAG_PRECONDITION,
    CORE_CODEC_DIAG_IO, CORE_CODEC_DIAG_READBACK, CORE_CODEC_DIAG_TIME
} core_codec_diag_error_t;
typedef struct {
    core_codec_read_t read;
    core_codec_write_t write;
    core_codec_now_t now_ms;
    void *ctx;
    core_codec_diag_phase_t phase;
    core_codec_diag_error_t error;
    uint8_t failed_reg;
    uint32_t settle_started_ms;
} core_codec_diag_t;
typedef struct {
    uint8_t physical_identity_verified;
    uint8_t external_mute_verified;
    uint8_t supplies_and_pdn_verified;
    uint8_t audio_clocks_verified;
    uint8_t zero_tx_verified;
    uint32_t pdn_high_ms;
} core_codec_conditions_t;

/* Advance one phase, never blocks waiting for the clock or delay.
 * The callback provides a monotonic millisecond clock (wrap allowed).
 * ACTIVE is ADC-only diagnostic, NOT core_m1_boot_codec_done success.
 * No retry or shutdown attempt after I/O fault; external mute is mandatory. */
core_codec_diag_phase_t core_codec_diag_step(core_codec_diag_t *d,
                                             const core_codec_conditions_t *c);
