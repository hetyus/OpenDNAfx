#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Compile-only reset groundwork after RAM/stack preconditions. Addresses
 * are logical model addresses; no physical pointers or MMIO callbacks supplied. */
#define CORE_RAM_BANK_MAP   UINT32_C(0x5FFAAAAA)
#define CORE_RAM_BANK_BYTES UINT32_C(0x8000)
#define CORE_RAM_XIP_START  UINT32_C(0x60002000)
#define CORE_RAM_XIP_END    UINT32_C(0x600BEE00)
#define CORE_RAM_VECTOR_RESERVE UINT32_C(0x400)
#define CORE_RAM_ITCM_END   UINT32_C(0x20000)
#define CORE_RAM_DTCM_START UINT32_C(0x20000000)
#define CORE_RAM_STACK_LOW  UINT32_C(0x2004C000)
#define CORE_RAM_STACK_TOP  UINT32_C(0x20050000)
#define CORE_RAM_MIN_STACK_HEADROOM UINT32_C(0x1000)

typedef struct {
    uint32_t itcm, dtcm, ocram, disabled; /* bytes physically assigned by map */
} core_ram_banks_t;
core_ram_banks_t core_ram_decode_banks(uint32_t map);

typedef struct { uint32_t address, bytes; } core_ram_span_t;
typedef struct { uint32_t load, run, bytes; } core_ram_copy_t;
typedef struct {
    core_ram_span_t text; /* executable/read-only XIP interval, excluding vectors */
    core_ram_copy_t ramfunc, data;
    core_ram_span_t bss;
    uint32_t vector_base, stack_low, stack_top;
} core_ram_plan_t;

enum {
    CORE_RAM_IRQ_MASKED = 1u << 0,
    CORE_RAM_QUIESCED   = 1u << 1,
    CORE_RAM_MUTE       = 1u << 2,
    CORE_RAM_MAP_VERIFIED = 1u << 3,
    CORE_RAM_CACHE_POLICY = 1u << 4,
    CORE_RAM_REQUIRED = 0x1fu
};
typedef struct {
    uint32_t gpr17, gpr16, msp, conditions;
    /* Supplied register snapshot, not read from the processor here. */
    uint32_t primask, control, ipsr, ccr, cpacr, vtor;
} core_ram_observation_t;
typedef enum {
    CORE_RAM_OK, CORE_RAM_BAD_PLAN, CORE_RAM_BAD_OBSERVATION,
    CORE_RAM_BAD_IO, CORE_RAM_READ_FAILED, CORE_RAM_WRITE_FAILED,
    CORE_RAM_VERIFY_FAILED
} core_ram_status_t;
typedef enum {
    CORE_RAM_NONE, CORE_RAM_RAMFUNC, CORE_RAM_DATA, CORE_RAM_BSS
} core_ram_stage_t;
typedef struct {
    core_ram_status_t status;
    core_ram_stage_t stage;
    uint32_t address; /* failing access, or zero */
    uint32_t words_written; /* only acknowledged writes; failure may be partial */
} core_ram_report_t;

/* A whole plan is validated before any I/O. Empty optional spans must be
 * canonical all-zero triples/pairs. ITCM address zero is a logical address. */
core_ram_status_t core_ram_validate(const core_ram_plan_t *plan,
                                    const core_ram_observation_t *observation);

typedef bool (*core_ram_read_t)(void *ctx, uint32_t addr, uint32_t *value);
typedef bool (*core_ram_write_t)(void *ctx, uint32_t addr, uint32_t value);
typedef struct {
    core_ram_read_t read;
    core_ram_write_t write;
    void *ctx;
} core_ram_io_t;

/* Only the synthetic, single-owner memory model is implemented/tested.
 * Caller guarantees callback and plan lifetime/independence and quiescence.
 * No retry/rollback; stop immediately on failure. No physical startup use. */
core_ram_report_t core_ram_init_model(const core_ram_plan_t *plan,
                                     const core_ram_observation_t *observation,
                                     const core_ram_io_t *io);
