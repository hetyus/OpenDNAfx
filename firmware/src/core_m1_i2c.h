#pragma once
#include <stdint.h>

/* Core-only candidate. Caller supplies MMIO; no implicit hardware access.
 * Exclusive ownership, verified clock source and muted hardware are required.
 * Not called by main, not approved for runtime use. */
typedef uint32_t (*core_mmio_read_t)(void *ctx, uint32_t address);
typedef void (*core_mmio_write_t)(void *ctx, uint32_t address, uint32_t value);
typedef enum {
    CORE_I2C_OK, CORE_I2C_BAD_ARG, CORE_I2C_NOT_READY, CORE_I2C_BUSY,
    CORE_I2C_TIMEOUT, CORE_I2C_NACK, CORE_I2C_ARBITRATION,
    CORE_I2C_FIFO, CORE_I2C_PIN_LOW
} core_i2c_status_t;
typedef struct {
    core_mmio_read_t read;
    core_mmio_write_t write;
    void *ctx;
    uint32_t poll_limit; /* per wait, not milliseconds */
    uint8_t initialized;
    core_i2c_status_t last_error;
} core_i2c_t;
#define CORE_I2C_BASE 0x403f0000u
#define CORE_I2C_ROOT_HZ 10000000u
#define CORE_I2C_MCCR0 0x070f0f1eu
/* Initializes controller only, never writes codec configuration. */
core_i2c_status_t core_i2c_init(core_i2c_t *bus);
/* One-byte register address plus repeated START. No retries on error.
 * Read is limited to the documented codec registers 0x00..0x14. */
core_i2c_status_t core_i2c_read_reg(core_i2c_t *bus, uint8_t addr7,
                                  uint8_t reg, uint8_t *value);
/* Adapter for core_m1_codec_check. */
int core_i2c_codec_read(void *bus, uint8_t addr7, uint8_t reg, uint8_t *value);

/* Diagnostic-only writes: DAC soft-mute or ADC-only activation.
 * Caller must use the separately gated codec diagnostic state machine;
 * transport allowlisting is not proof of safe board state. */
core_i2c_status_t core_i2c_diag_write_reg(core_i2c_t *bus,uint8_t addr7,
                                        uint8_t reg,uint8_t value);
int core_i2c_codec_diag_write(void *bus,uint8_t addr7,uint8_t reg,uint8_t value);
