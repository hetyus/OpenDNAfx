#pragma once
#include <stdint.h>

/* Muted, offline diagnostic candidate; not an audio effect or ISR binding.
 * Caller must own both SAI peripherals, establish stereo frame alignment and
 * external analog mute before invoking. No register/clock initialization. */
typedef uint32_t (*core_sai_read_t)(void *ctx, uint32_t address);
typedef void (*core_sai_write_t)(void *ctx, uint32_t address, uint32_t value);
typedef enum {
    CORE_SAI_OK, CORE_SAI_BAD_ARG, CORE_SAI_DISABLED, CORE_SAI_FIFO_ERROR,
    CORE_SAI_SYNC_ERROR, CORE_SAI_POINTER_ERROR, CORE_SAI_RX_STARVED,
    CORE_SAI_TX_STARVED, CORE_SAI_PEER_IRQ, CORE_SAI_EXTERNAL
} core_sai_result_t;
typedef struct {
    core_sai_read_t read;
    core_sai_write_t write;
    void *ctx;
    uint8_t armed; /* caller explicitly arms after independent hardware checks */
    core_sai_result_t fault;
    uint32_t leader_irqs, peer_irqs, rx_pairs, tx_pairs, rx_skew;
    uint32_t raw_last[2][2]; /* interface, slot (not verified physical L/R) */
    uint32_t peak[2][2];     /* raw unsigned absolute magnitude */
    uint32_t last_tcsr[2], last_rcsr[2];
} core_sai_diag_t;
#define CORE_SAI_FIFO_DEPTH 32u
#define CORE_SAI_CAPTURE_LIMIT 8u
typedef struct {
    uint32_t raw[CORE_SAI_CAPTURE_LIMIT][2][2];
    unsigned count; /* zero unless entire service passed final flag check */
} core_sai_capture_batch_t;
/* Returns 0..32 or -1 for an impossible pointer difference. */
int core_sai_fifo_level(uint32_t fr);
/* index 0 = SAI1 / leader; 1 = SAI2 / peer. Diagnostic writes zeros only.
 * On fault, masks both NVIC lines, latches state, leaves peripheral flags
 * intact for diagnosis. No restart, unmute, or clock change. */
core_sai_result_t core_sai_service(core_sai_diag_t *s, unsigned index);

/* Same zero-TX diagnostic, optionally returning every paired RX sample.
 * On error count is zero; raw storage must be ignored. Batch is caller-owned
 * and separate from state. No publication or processing inside FIFO loop. */
core_sai_result_t core_sai_service_capture(core_sai_diag_t *s,unsigned index,
    core_sai_capture_batch_t *batch);
/* Owner-only terminal stop; masks both IRQs once if armed, preserves original
 * reason. No peripheral flag clear or hardware mute/clock change. */
void core_sai_abort(core_sai_diag_t *s);
