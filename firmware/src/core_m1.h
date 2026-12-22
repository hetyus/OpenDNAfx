#pragma once
#include <stdint.h>
/* Core M1 static candidate. No runtime permission implied. */
#define CORE_STOCK_SAMPLE_RATE 44100u
#define CORE_SAI1_PLL_DIV 30u
#define CORE_SAI1_PLL_NUM 66u
#define CORE_SAI1_PLL_DEN 625u
#define CORE_UART_BAUD_REG ((4u << 24) | (1u << 17) | 139u)
#define CORE_GPIO_INPUT_PAD 0xF0B0u
#define CORE_RESET_FINAL_CYCLES 120000000u

typedef enum {
    CORE_FRAME_INVALID, CORE_FRAME_IGNORED, CORE_FRAME_PARAMETER,
    CORE_FRAME_SAI_CHANGE, CORE_FRAME_BULK
} core_frame_kind_t;

typedef struct {
    core_frame_kind_t kind;
    uint16_t value;
    uint16_t payload_size;
} core_frame_t;

/* Offline header classification only; no TX, audio, flash or register I/O. */
core_frame_t core_m1_decode(const uint8_t header[5]);
