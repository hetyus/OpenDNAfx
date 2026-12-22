#include <assert.h>
#include "core_m1.h"
int main(void)
{
    const uint8_t sample[] = {0xF3,0x82,3,127,127};
    const uint8_t sai[] = {0xE0,0x83,0,0,0};
    const uint8_t ready_query[] = {0xFB,0x86,0,0,1};
    const uint8_t ir[] = {0xFE,0xEF,2,10,1};
    const uint8_t bulk[] = {0xFE,0xEF,1,0,1};
    const uint8_t header[] = {0xFE,0xEF,2,3,0};
    const uint8_t badslot[] = {0xFE,0xEF,2,11,1};
    const uint8_t badflag[] = {0xFE,0xEF,2,3,2};
    const uint8_t ignored[] = {0xF2,0x81,0,0,1};
    const uint8_t invalid[] = {0xF3,0x02,0,0,1};
    assert(core_m1_decode(sample).kind == CORE_FRAME_PARAMETER);
    assert(core_m1_decode(sample).value == 65535);
    assert(core_m1_decode(sai).kind == CORE_FRAME_SAI_CHANGE);
    assert(core_m1_decode(ready_query).kind == CORE_FRAME_PARAMETER);
    assert(core_m1_decode(ir).kind == CORE_FRAME_BULK);
    assert(core_m1_decode(ir).payload_size == 1536);
    assert(core_m1_decode(bulk).payload_size == 2048);
    assert(core_m1_decode(header).payload_size == 0);
    assert(core_m1_decode(badslot).kind == CORE_FRAME_INVALID);
    assert(core_m1_decode(badflag).kind == CORE_FRAME_INVALID);
    assert(core_m1_decode(ignored).kind == CORE_FRAME_IGNORED);
    assert(core_m1_decode(invalid).kind == CORE_FRAME_INVALID);
    return 0;
}
