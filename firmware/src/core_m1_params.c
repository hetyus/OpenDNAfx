#include "core_m1_params.h"

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core parameter observation is compile-only or host-test only"
#endif

void core_params_init(core_params_t *s)
{
    if (s) *s = (core_params_t){0};
}

static core_params_result_t fault(core_params_t *s)
{
    if (s) {
        *s = (core_params_t){0};
        s->faulted = 1;
    }
    return CORE_PARAMS_FAULT;
}

core_params_result_t core_params_observe(core_params_t *s,
    core_stream_result_t result, const core_stream_event_t *event)
{
    if (!s || s->faulted) return CORE_PARAMS_FAULT;
    if (result == CORE_STREAM_FAULT) return fault(s);
    if (result == CORE_STREAM_MORE || result == CORE_STREAM_BULK_CONTROL ||
        result == CORE_STREAM_BULK_DISCARDED) return CORE_PARAMS_IGNORED;
    if (result != CORE_STREAM_HEADER || !event) return fault(s);

    const core_frame_t decoded = core_m1_decode(event->header);
    if (decoded.kind != event->frame.kind ||
        decoded.value != event->frame.value ||
        decoded.payload_size != event->frame.payload_size ||
        decoded.kind == CORE_FRAME_INVALID || decoded.kind == CORE_FRAME_BULK)
        return fault(s);
    if (decoded.kind != CORE_FRAME_PARAMETER) return CORE_PARAMS_IGNORED;

    unsigned block = event->header[0];
    unsigned sub = event->header[1];
    static const uint8_t counts[CORE_PARAM_GROUPS] = {7, 7, 4, 10};
    if (block < 0xf3 || block > 0xf6 || sub < 0x81)
        return CORE_PARAMS_IGNORED;
    unsigned group = block - 0xf3;
    unsigned slot = sub - 0x81;
    if (slot >= counts[group]) return CORE_PARAMS_IGNORED;

    core_param_group_t *g = &s->group[group];
    g->raw[slot] = decoded.value;
    g->seen |= (uint16_t)(1u << slot);
    if (slot == 0) {
        /* Factory DSP checks only low 7 bits, and does not overwrite its
         * selector field on disable. Preserve the enabled wire value. */
        g->enabled = !!(decoded.value & 0x7fu);
        if (g->enabled) {
            g->selector_wire = decoded.value;
            g->selector_seen = 1;
        }
    }
    return CORE_PARAMS_RECORDED;
}
