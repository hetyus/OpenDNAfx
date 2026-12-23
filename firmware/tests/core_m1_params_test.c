#include <assert.h>
#include <stdio.h>
#include "core_m1_params.h"
#include "core_m1_rx.h"

static core_stream_event_t event(unsigned block, unsigned sub, uint16_t value)
{
    core_stream_event_t e = { .header = {
        (uint8_t)block, (uint8_t)sub, (uint8_t)(value >> 14),
        (uint8_t)(value >> 7), (uint8_t)(value & 127u) }};
    e.frame = core_m1_decode(e.header);
    assert(e.frame.value == value || e.frame.kind == CORE_FRAME_BULK);
    return e;
}

static core_params_result_t record(core_params_t *s, unsigned block,
    unsigned sub, uint16_t value)
{
    core_stream_event_t e = event(block, sub, value);
    return core_params_observe(s, CORE_STREAM_HEADER, &e);
}

int main(void)
{
    core_params_t s;
    core_params_init(&s);
    const unsigned counts[] = {7, 7, 4, 10};
    /* Exhaustive sub-ID allowlist and state isolation for all four blocks. */
    for (unsigned b = 0; b < 4; ++b) {
        assert(!s.group[b].seen && !s.group[b].selector_seen);
        for (unsigned sub = 0x80; sub <= 0xff; ++sub) {
            uint16_t v = (uint16_t)(0x4000 + b*256 + sub);
            unsigned accepted = sub >= 0x81 && sub < 0x81 + counts[b];
            assert(record(&s, 0xf3+b, sub, v) ==
                   (accepted ? CORE_PARAMS_RECORDED : CORE_PARAMS_IGNORED));
            if (accepted)
                assert(s.group[b].raw[sub-0x81] == v);
        }
        assert(s.group[b].seen == (1u << counts[b])-1);
        assert(s.group[b].enabled && s.group[b].selector_seen);
        uint16_t saved = s.group[b].selector_wire;
        assert(record(&s, 0xf3+b, 0x81, 0x8080) == CORE_PARAMS_RECORDED);
        assert(!s.group[b].enabled && s.group[b].raw[0] == 0x8080);
        assert(s.group[b].selector_seen && s.group[b].selector_wire == saved);
        assert(record(&s, 0xf3+b, 0x81, 3) == CORE_PARAMS_RECORDED);
        assert(s.group[b].enabled && s.group[b].selector_wire == 3);
    }
    assert(record(&s, 0xf4, 0xe1, 0) == CORE_PARAMS_IGNORED);
    assert(record(&s, 0xf7, 0x81, 1) == CORE_PARAMS_IGNORED);
    assert(record(&s, 0xe0, 0x83, 1) == CORE_PARAMS_IGNORED);
    assert(record(&s, 0xf6, 0x8a, 65535) == CORE_PARAMS_RECORDED);
    assert(s.group[3].raw[9] == 65535);

    core_params_init(&s);
    assert(record(&s, 0xf3, 0x81, 0) == CORE_PARAMS_RECORDED);
    assert(s.group[0].seen == 1 && !s.group[0].enabled && !s.group[0].selector_seen);
    assert(record(&s, 0xf3, 0x82, 0) == CORE_PARAMS_RECORDED);
    assert(s.group[0].seen == 3);
    assert(core_params_observe(&s, CORE_STREAM_MORE, NULL) == CORE_PARAMS_IGNORED);
    assert(core_params_observe(&s, CORE_STREAM_BULK_CONTROL, NULL) == CORE_PARAMS_IGNORED);
    assert(core_params_observe(&s, CORE_STREAM_BULK_DISCARDED, NULL) == CORE_PARAMS_IGNORED);
    assert(s.group[0].seen == 3);
    assert(core_params_observe(&s, CORE_STREAM_FAULT, NULL) == CORE_PARAMS_FAULT);
    assert(s.faulted && !s.group[0].seen);
    assert(record(&s, 0xf3, 0x81, 1) == CORE_PARAMS_FAULT);
    core_params_init(&s);
    core_stream_event_t e = event(0xf3, 0x81, 2);
    ++e.frame.value;
    assert(core_params_observe(&s, CORE_STREAM_HEADER, &e) == CORE_PARAMS_FAULT);
    core_params_init(&s);
    assert(core_params_observe(&s, CORE_STREAM_HEADER, NULL) == CORE_PARAMS_FAULT);
    core_params_init(&s);
    assert(core_params_observe(&s, (core_stream_result_t)99, NULL) == CORE_PARAMS_FAULT);
    core_params_init(&s);

    /* Exercise the actual queue/framer, including header-like bulk bytes. */
    core_rx_t r;
    assert(core_rx_init(&r, 0, 50));
    e = event(0xf6, 0x88, 0xabcd);
    for (unsigned i = 0; i < 5; ++i)
        assert(core_rx_push_byte(&r, e.header[i], i));
    core_stream_event_t out;
    core_stream_result_t result = core_rx_next(&r, &out);
    assert(result == CORE_STREAM_HEADER);
    assert(core_params_observe(&s, result, &out) == CORE_PARAMS_RECORDED);
    assert(s.group[3].raw[7] == 0xabcd && s.group[3].seen == (1u<<7));
    const uint8_t bulk_header[] = {0xfe, 0xef, 2, 0, 1};
    for (unsigned i = 0; i < 5; ++i)
        assert(core_rx_push_byte(&r, bulk_header[i], 5+i));
    assert(core_rx_next(&r, &out) == CORE_STREAM_MORE);
    for (unsigned i = 0; i < 1536; ++i) {
        assert(core_rx_push_byte(&r, e.header[i%5], 10+i/10));
        result = core_rx_next(&r, &out);
        assert(result == (i == 1535 ? CORE_STREAM_BULK_DISCARDED : CORE_STREAM_MORE));
        assert(core_params_observe(&s, result, &out) == CORE_PARAMS_IGNORED);
    }
    assert(s.group[3].seen == (1u<<7));
    core_rx_transport_lost(&r);
    result = core_rx_next(&r, &out);
    assert(result == CORE_STREAM_FAULT);
    assert(core_params_observe(&s, result, &out) == CORE_PARAMS_FAULT);
    assert(s.faulted && !s.group[3].seen);
    puts("Core parameter observation tests passed");
    return 0;
}
