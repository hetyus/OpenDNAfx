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
