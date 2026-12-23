#pragma once
#include <stdatomic.h>
#include "core_m1_stream.h"

/* Compile-only candidate: one producer (ISR or serialized polling source)
 * and one foreground consumer. No ISR vector, direct MMIO, TX or effects.
 * State has to live in coherent, suitably aligned internal RAM. */
#define CORE_RX_CAPACITY 256u
#define CORE_RX_DRAIN_BUDGET 32u

typedef enum {
    CORE_RX_ERROR_NONE = 0, CORE_RX_ERROR_ARGUMENT,
    CORE_RX_ERROR_OVERFLOW, CORE_RX_ERROR_UART,
    CORE_RX_ERROR_STREAM
} core_rx_error_t;

typedef struct {
    uint32_t time_ms;
    uint8_t byte, tick;
} core_rx_entry_t;

typedef struct {
    atomic_uint head, tail, error;
    core_stream_t stream; /* consumer-owned */
    core_rx_entry_t queue[CORE_RX_CAPACITY];
} core_rx_t;

/* Both sides quiesced, fresh externally verified frame boundary required.
 * Must not copy or reinitialize this state during an active session. */
int core_rx_init(core_rx_t *r, uint32_t now_ms, uint32_t gap_ms);
core_rx_error_t core_rx_error(const core_rx_t *r);

/* Producer only, in arrival order. A timer observation may be enqueued only
 * after all older UART bytes have been captured; never enqueue a speculative
 * idle observation ahead of a pending byte. Timestamps must be monotonic. */
int core_rx_push_byte(core_rx_t *r, uint8_t byte, uint32_t arrival_ms);
int core_rx_push_tick(core_rx_t *r, uint32_t ordered_ms);
void core_rx_transport_lost(core_rx_t *r);

/* Consumer only. Processes at most CORE_RX_DRAIN_BUDGET items and returns
 * at most one complete stream event. Output is unchanged on MORE/FAULT.
 * MORE may mean work remains; it is not proof of an idle hardware UART.
 * Check error again before future use of an event. No command execution. */
core_stream_result_t core_rx_next(core_rx_t *r, core_stream_event_t *out);

/* One bounded LPUART5 sample given a read-only MMIO callback. DATA reads
 * consume hardware bytes. Caller is responsible for exclusive ownership,
 * verified clock/configuration, timestamps, IRQ mask/clear and recovery.
 * On FAULT an eventual ISR wrapper must suppress further IRQ servicing. */
typedef uint32_t (*core_rx_read_t)(void *ctx, uint32_t addr);
typedef enum {
    CORE_RX_SAMPLE_IDLE, CORE_RX_SAMPLE_BYTE, CORE_RX_SAMPLE_FAULT
} core_rx_sample_t;
core_rx_sample_t core_rx_sample_lpuart5(core_rx_t *r, core_rx_read_t read,
    void *ctx, uint32_t arrival_ms);
