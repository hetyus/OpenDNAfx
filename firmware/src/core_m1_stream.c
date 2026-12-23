#include "core_m1_stream.h"

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core UART stream is compile-only or host-test only"
#endif

static core_stream_result_t fault(core_stream_t *s, core_stream_error_t e)
{
    if (s && s->error == CORE_STREAM_ERROR_NONE)
        s->error = e;
    return CORE_STREAM_FAULT;
}

int core_stream_init(core_stream_t *s, uint32_t now_ms, uint32_t gap_ms)
{
    if (!s) return 0;
    *s = (core_stream_t){0};
    s->last_observed_ms = s->last_byte_ms = now_ms;
    s->gap_ms = gap_ms;
    if (!gap_ms || gap_ms > 0x7fffffffu) {
        s->error = CORE_STREAM_ERROR_ARGUMENT;
        return 0;
    }
    return 1;
}

core_stream_result_t core_stream_transport_lost(core_stream_t *s)
{
    return fault(s, CORE_STREAM_ERROR_TRANSPORT);
}

core_stream_result_t core_stream_tick(core_stream_t *s, uint32_t now_ms)
{
    if (!s || s->error) return CORE_STREAM_FAULT;
    if (!s->gap_ms || s->gap_ms > 0x7fffffffu)
        return fault(s, CORE_STREAM_ERROR_ARGUMENT);
    if (now_ms - s->last_observed_ms > 0x7fffffffu)
        return fault(s, CORE_STREAM_ERROR_TIME);
    s->last_observed_ms = now_ms;
    if ((s->header_used || s->remaining) &&
        now_ms - s->last_byte_ms >= s->gap_ms)
        return fault(s, CORE_STREAM_ERROR_TIMEOUT);
    return CORE_STREAM_MORE;
}

static core_stream_result_t emit(core_stream_t *s, core_stream_event_t *out,
    core_frame_t frame, core_stream_result_t result)
{
    for (unsigned i = 0; i < sizeof s->header; ++i)
        out->header[i] = s->header[i];
    out->frame = frame;
    s->header_used = 0;
    return result;
}

core_stream_result_t core_stream_feed(core_stream_t *s, uint8_t byte,
    uint32_t now_ms, core_stream_event_t *out)
{
    if (!s || s->error) return CORE_STREAM_FAULT;
    if (!out) return fault(s, CORE_STREAM_ERROR_ARGUMENT);
    if (core_stream_tick(s, now_ms) == CORE_STREAM_FAULT)
        return CORE_STREAM_FAULT;
    s->last_byte_ms = now_ms;
    if (s->remaining) {
        /* Payload can contain literally any value, including FE EF, FB 86,
         * and E0 83. Only the exact byte count ends this state. */
        --s->remaining;
        if (s->remaining) return CORE_STREAM_MORE;
        return emit(s, out, core_m1_decode(s->header),
                    CORE_STREAM_BULK_DISCARDED);
    }

    /* The factory tests bit 7 of the first two bytes. Unlike stock, do not
     * silently resynchronize after a bad byte: it could be a truncated bulk. */
    if (s->header_used >= sizeof s->header ||
        (s->header_used < 2 && !(byte & 0x80u)))
        return fault(s, CORE_STREAM_ERROR_HEADER);
    s->header[s->header_used++] = byte;
    if (s->header_used < sizeof s->header) return CORE_STREAM_MORE;

    core_frame_t frame = core_m1_decode(s->header);
    if (frame.kind == CORE_FRAME_INVALID)
        return fault(s, CORE_STREAM_ERROR_HEADER);
    if (frame.kind == CORE_FRAME_BULK) {
        if (frame.payload_size) {
            s->remaining = frame.payload_size;
            return CORE_STREAM_MORE;
        }
        return emit(s, out, frame, CORE_STREAM_BULK_CONTROL);
    }
    return emit(s, out, frame, CORE_STREAM_HEADER);
}
