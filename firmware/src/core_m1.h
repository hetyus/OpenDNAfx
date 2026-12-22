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


/* Candidate codec identification from documented AK4619 registers.
 * The check is read-only and configuration matching is NOT silicon ID. */
#define CORE_CODEC_ADDR7 0x11u
typedef int (*core_codec_read_t)(void *ctx, uint8_t addr7, uint8_t reg, uint8_t *value);
typedef enum {
    CORE_CODEC_MATCH, CORE_CODEC_MISMATCH, CORE_CODEC_IO_ERROR
} core_codec_result_t;
core_codec_result_t core_m1_codec_check(core_codec_read_t read, void *ctx,
                                       uint8_t *failed_reg);

typedef enum {
    CORE_BOOT_WAIT_CODEC, CORE_BOOT_WAIT_SAI, CORE_BOOT_READY,
    CORE_BOOT_SWITCH_PENDING, CORE_BOOT_FAILED
} core_boot_phase_t;
typedef struct {
    core_boot_phase_t phase;
    uint8_t initial_ready_pending;
    uint8_t requested_master;
} core_boot_t;
typedef enum {
    CORE_BOOT_NO_ACTION, CORE_BOOT_SEND_FRAME, CORE_BOOT_SWITCH_SAI
} core_boot_action_t;
void core_m1_boot_init(core_boot_t *boot);
void core_m1_boot_codec_done(core_boot_t *boot, int verified);
void core_m1_boot_sai_done(core_boot_t *boot, int verified);
int core_m1_boot_take_ready(core_boot_t *boot, uint8_t tx[4]);
/* Complete headers only; caller owns UART framing and bulk payload handling.
 * tx is valid only for CORE_BOOT_SEND_FRAME. No I/O is performed. */
core_boot_action_t core_m1_boot_rx(core_boot_t *boot, const uint8_t header[5],
                                  uint8_t tx[4]);
/* Call only after verified clock + SAI transition. No ACK on failure. */
int core_m1_boot_switch_done(core_boot_t *boot, int verified, uint8_t tx[4]);
