#include "core_m1.h"

core_frame_t core_m1_decode(const uint8_t h[5])
{
    core_frame_t f = {CORE_FRAME_INVALID, 0, 0};
    if (!(h[0] & 0x80) || !(h[1] & 0x80)) return f;
    if (h[0] == 0xFE && h[1] == 0xEF) {
        if (h[2] < 1 || h[2] > 2 || h[3] > 10 || h[4] > 1) return f;
        f.kind = CORE_FRAME_BULK;
        f.payload_size = h[4] ? (h[2] == 1 ? 2048 : 1536) : 0;
        return f;
    }
    f.value = (uint16_t)(((h[2] & 3u) << 14) | ((uint16_t)h[3] << 7) | h[4]);
    if (h[0] == 0xE0 && h[1] == 0x83) f.kind = CORE_FRAME_SAI_CHANGE;
    else if (h[0] == 0xE0 || (h[0] >= 0xE2 && h[0] <= 0xE4) ||
             h[0] == 0xF0 || h[0] == 0xF1 || (h[0] >= 0xF3 && h[0] <= 0xFB))
        f.kind = CORE_FRAME_PARAMETER;
    else f.kind = CORE_FRAME_IGNORED;
    return f;
}


core_codec_result_t core_m1_codec_check(core_codec_read_t read, void *ctx,
                                       uint8_t *failed_reg)
{
    /* Documented registers only; do not touch unknown 0x81/0x82. */
    static const uint8_t expected[][2] = {
        {0x00,0x37}, {0x01,0x0C}, {0x02,0x0C}, {0x03,0x00},
        {0x12,0x04}, {0x13,0x05}, {0x14,0x0A}
    };
    if (failed_reg) *failed_reg = 0xff;
    if (!read) return CORE_CODEC_IO_ERROR;
    for (unsigned i = 0; i < sizeof expected / sizeof expected[0]; ++i) {
        uint8_t v = 0;
        int rc = read(ctx, CORE_CODEC_ADDR7, expected[i][0], &v);
        if (rc || v != expected[i][1]) {
            if (failed_reg) *failed_reg = expected[i][0];
            return rc ? CORE_CODEC_IO_ERROR : CORE_CODEC_MISMATCH;
        }
    }
    return CORE_CODEC_MATCH;
}

static void core_boot_frame(uint8_t tx[4], uint8_t a, uint8_t b)
{
    tx[0] = a; tx[1] = b; tx[2] = 0; tx[3] = 0;
}
void core_m1_boot_init(core_boot_t *b)
{
    b->phase = CORE_BOOT_WAIT_CODEC;
    b->initial_ready_pending = 0;
    b->requested_master = 0;
}
void core_m1_boot_codec_done(core_boot_t *b, int verified)
{
    if (b->phase == CORE_BOOT_WAIT_CODEC)
        b->phase = verified ? CORE_BOOT_WAIT_SAI : CORE_BOOT_FAILED;
}
void core_m1_boot_sai_done(core_boot_t *b, int verified)
{
    if (b->phase != CORE_BOOT_WAIT_SAI) return;
    b->phase = verified ? CORE_BOOT_READY : CORE_BOOT_FAILED;
    b->initial_ready_pending = !!verified;
}
int core_m1_boot_take_ready(core_boot_t *b, uint8_t tx[4])
{
    if (b->phase != CORE_BOOT_READY || !b->initial_ready_pending) return 0;
    b->initial_ready_pending = 0;
    core_boot_frame(tx, 0xAA, 0xAA);
    return 1;
}
core_boot_action_t core_m1_boot_rx(core_boot_t *b, const uint8_t h[5],
                                  uint8_t tx[4])
{
    if (b->phase != CORE_BOOT_READY) return CORE_BOOT_NO_ACTION;
    if (h[0] == 0xFB && h[1] == 0x86 && h[2] == 0 && h[3] == 0 && h[4] == 1) {
        /* Candidate interoperability policy, not a proven stock reply path. */
        b->initial_ready_pending = 0;
        core_boot_frame(tx, 0xAA, 0xAA);
        return CORE_BOOT_SEND_FRAME;
    }
    if (h[0] == 0xE0 && h[1] == 0x83) {
        b->requested_master = h[4] == 0;
        b->phase = CORE_BOOT_SWITCH_PENDING;
        return CORE_BOOT_SWITCH_SAI;
    }
    return CORE_BOOT_NO_ACTION;
}
int core_m1_boot_switch_done(core_boot_t *b, int verified, uint8_t tx[4])
{
    if (b->phase != CORE_BOOT_SWITCH_PENDING) return 0;
    b->phase = verified ? CORE_BOOT_READY : CORE_BOOT_FAILED;
    if (!verified) return 0;
    core_boot_frame(tx, 0xE0, 0x84);
    return 1;
}
