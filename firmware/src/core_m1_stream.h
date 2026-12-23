#pragma once
#include "core_m1.h"

/* Offline MCU -> DSP framing only. Not a UART driver or a command dispatcher.
 * A caller must establish the first byte's frame boundary externally.
 * Never reinitialise a faulted stream merely because bytes stop arriving. */
typedef enum {
    CORE_STREAM_MORE = 0, CORE_STREAM_HEADER, CORE_STREAM_BULK_CONTROL,
    CORE_STREAM_BULK_DISCARDED, CORE_STREAM_FAULT
} core_stream_result_t;

typedef enum {
    CORE_STREAM_ERROR_NONE = 0, CORE_STREAM_ERROR_ARGUMENT,
    CORE_STREAM_ERROR_HEADER, CORE_STREAM_ERROR_TIMEOUT,
    CORE_STREAM_ERROR_TIME, CORE_STREAM_ERROR_TRANSPORT
} core_stream_error_t;

typedef struct {
    uint8_t header[5];
    core_frame_t frame;
} core_stream_event_t;

typedef struct {
    uint8_t header[5];
    uint8_t header_used;
    uint16_t remaining;
    uint32_t gap_ms, last_observed_ms, last_byte_ms;
    core_stream_error_t error;
} core_stream_t;

/* gap_ms is a caller-selected diagnostic policy, NOT a factory timing.
 * It must be 1..INT32_MAX. Calls must be serialized and timestamps must
 * progress monotonically modulo 2^32, with <2^31 ms between observations.
 * Only use init after independently establishing a fresh session boundary. */
int core_stream_init(core_stream_t *s, uint32_t now_ms, uint32_t gap_ms);

/* Returns an event only on completion of a whole header or bulk frame.
 * All bulk data bytes are discarded; they are never decoded as commands.
 * output is written only on an event result, never on MORE/FAULT.
 * now_ms must represent byte-arrival time, not an arbitrary batch-drain time. */
core_stream_result_t core_stream_feed(core_stream_t *s, uint8_t byte,
    uint32_t now_ms, core_stream_event_t *output);

/* Check timeout while no bytes arrive; idle between frames has no timeout.
 * A partial frame cannot be recovered by scanning for a header signature. */
core_stream_result_t core_stream_tick(core_stream_t *s, uint32_t now_ms);

/* Call on overrun, framing/parity error, queue overflow or any known byte
 * loss before passing subsequent bytes. The first fault remains latched. */
core_stream_result_t core_stream_transport_lost(core_stream_t *s);
