#include <assert.h>
#include <string.h>
#include "core_m1.h"

typedef struct { int error; unsigned calls; uint8_t mismatch; } fake_codec_t;
static int fake_read(void *ctx, uint8_t addr, uint8_t reg, uint8_t *v)
{
    fake_codec_t *f = ctx;
    assert(addr == 0x11);
    assert(reg <= 0x14);
    f->calls++;
    if (f->error) return -1;
    switch (reg) {
        case 0x00: *v = 0x37; break;
        case 0x01: case 0x02: *v = 0x0c; break;
        case 0x03: *v = 0; break;
        case 0x12: *v = 4; break;
        case 0x13: *v = 5; break;
        case 0x14: *v = 10; break;
        default: assert(0);
    }
    if (reg == f->mismatch) *v ^= 1;
    return 0;
}
int main(void)
{
    fake_codec_t c = {0,0,0xff};
    uint8_t failed;
    assert(core_m1_codec_check(fake_read,&c,&failed) == CORE_CODEC_MATCH);
    assert(c.calls == 7 && failed == 0xff);
    c.mismatch = 0x02;
    assert(core_m1_codec_check(fake_read,&c,&failed) == CORE_CODEC_MISMATCH);
    assert(failed == 0x02);
    c.error = 1;
    assert(core_m1_codec_check(fake_read,&c,&failed) == CORE_CODEC_IO_ERROR);
    assert(failed == 0x00);
    assert(core_m1_codec_check(0,&c,&failed) == CORE_CODEC_IO_ERROR);

    core_boot_t b;
    uint8_t tx[4] = {0};
    const uint8_t poll[5] = {0xfb,0x86,0,0,1};
    const uint8_t malformed[5] = {0xfb,0x86,0,0,0};
    const uint8_t slave[5] = {0xe0,0x83,0,0,1};
    const uint8_t master[5] = {0xe0,0x83,0,0,0};
    const uint8_t ready[4] = {0xaa,0xaa,0,0}, ack[4] = {0xe0,0x84,0,0};
    core_m1_boot_init(&b);
    core_m1_boot_sai_done(&b,1);
    assert(b.phase == CORE_BOOT_WAIT_CODEC);
    assert(!core_m1_boot_take_ready(&b,tx));
    assert(core_m1_boot_rx(&b,poll,tx) == CORE_BOOT_NO_ACTION);
    core_m1_boot_codec_done(&b,1);
    assert(b.phase == CORE_BOOT_WAIT_SAI);
    assert(core_m1_boot_rx(&b,master,tx) == CORE_BOOT_NO_ACTION);
    core_m1_boot_sai_done(&b,1);
    assert(core_m1_boot_take_ready(&b,tx) && !memcmp(tx,ready,4));
    assert(!core_m1_boot_take_ready(&b,tx));
    assert(core_m1_boot_rx(&b,malformed,tx) == CORE_BOOT_NO_ACTION);
    assert(core_m1_boot_rx(&b,poll,tx) == CORE_BOOT_SEND_FRAME && !memcmp(tx,ready,4));
    assert(!core_m1_boot_switch_done(&b,1,tx));
    assert(core_m1_boot_rx(&b,slave,tx) == CORE_BOOT_SWITCH_SAI);
    assert(!b.requested_master && b.phase == CORE_BOOT_SWITCH_PENDING);
    assert(core_m1_boot_rx(&b,poll,tx) == CORE_BOOT_NO_ACTION);
    assert(core_m1_boot_rx(&b,master,tx) == CORE_BOOT_NO_ACTION);
    assert(core_m1_boot_switch_done(&b,1,tx) && !memcmp(tx,ack,4));
    assert(core_m1_boot_rx(&b,master,tx) == CORE_BOOT_SWITCH_SAI && b.requested_master);
    assert(!core_m1_boot_switch_done(&b,0,tx) && b.phase == CORE_BOOT_FAILED);
    assert(core_m1_boot_rx(&b,poll,tx) == CORE_BOOT_NO_ACTION);
    assert(!core_m1_boot_take_ready(&b,tx));
    core_m1_boot_init(&b);
    core_m1_boot_codec_done(&b,0);
    core_m1_boot_sai_done(&b,1);
    assert(b.phase == CORE_BOOT_FAILED);
    core_m1_boot_init(&b);
    core_m1_boot_codec_done(&b,1);
    core_m1_boot_sai_done(&b,0);
    assert(b.phase == CORE_BOOT_FAILED);
    core_m1_boot_init(&b);
    core_m1_boot_codec_done(&b,1);
    core_m1_boot_sai_done(&b,1);
    assert(core_m1_boot_rx(&b,poll,tx) == CORE_BOOT_SEND_FRAME);
    assert(!core_m1_boot_take_ready(&b,tx));
    return 0;
}
