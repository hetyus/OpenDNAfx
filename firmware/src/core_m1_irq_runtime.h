#pragma once
#include "core_m1_ram_init.h"
#include "core_m1_supervisor.h"

/* Compile-only orchestration: callbacks represent synthetic Cortex-M NVIC
 * and LPUART registers, never actual MMIO pointers. The isolated startup
 * hold vectors remain unchanged. No CPSIE, TX, or audible output. */
#define CORE_IRQ_UART5 24u
#define CORE_IRQ_SAI1 56u
#define CORE_IRQ_SAI2 57u
#define CORE_IRQ_ISER0 UINT32_C(0xe000e100)
#define CORE_IRQ_ISER1 UINT32_C(0xe000e104)
#define CORE_IRQ_ICER0 UINT32_C(0xe000e180)
#define CORE_IRQ_ICER1 UINT32_C(0xe000e184)
#define CORE_IRQ_ISPR0 UINT32_C(0xe000e200)
#define CORE_IRQ_ISPR1 UINT32_C(0xe000e204)
#define CORE_IRQ_UART_MASK (1u<<24)
#define CORE_IRQ_SAI_MASK ((1u<<24)|(1u<<25))

typedef struct {
    core_rx_read_t uart_read;
    core_sai_read_t nvic_read;
    core_sai_write_t nvic_write;
    void *ctx;
} core_irq_io_t;

typedef struct {
    core_supervisor_conditions_t supervisor;
    uint8_t startup_and_vectors_verified, irq_serialization_verified;
    uint8_t uart_config_verified, fresh_boundary_verified;
    uint8_t sai_sources_verified;
} core_irq_conditions_t;

typedef enum {
    CORE_IRQ_NONE, CORE_IRQ_ARGUMENT, CORE_IRQ_RAM,
    CORE_IRQ_PRECONDITION, CORE_IRQ_UNEXPECTED, CORE_IRQ_NVIC,
    CORE_IRQ_RECEIVER, CORE_IRQ_AUDIO, CORE_IRQ_EXTERNAL
} core_irq_error_t;
typedef enum { CORE_IRQ_SERVICED, CORE_IRQ_FAULT } core_irq_result_t;

typedef struct {
    core_supervisor_t *supervisor;
    core_blocks_t *blocks;
    core_session_t *session;
    core_irq_io_t io;
    core_irq_error_t error;
    uint8_t initialized,uart_enabled,sai_enabled,mask_verified;
    uint32_t uart_irqs,sai1_irqs,sai2_irqs;
} core_irq_runtime_t;

/* Init only under full quiescence. Validate completed RAM model report
 * against the original plan/snapshot and a freshly initialized supervisor.
 * No I/O. Report consistency IS NOT proof of actual memory/boot state. */
int core_irq_init(core_irq_runtime_t *r,core_supervisor_t *s,
    const core_ram_plan_t *p,const core_ram_observation_t *o,
    const core_ram_report_t *report,const core_irq_io_t *io);

/* Exclusive foreground. Reuses supervisor's exclusion; no I2C inside it.
 * IRQ calls and ordered ticks must share ONE non-reentrant producer owner.
 * Worker uses core_blocks_work separately, no runtime state access live.
 * Actual peripheral configuration, vector hookup and global IRQ unmask
 * are absent. Conditions are immutable caller observations per call. */
int core_irq_start_uart(core_irq_runtime_t *r,const core_irq_conditions_t *c);
core_supervisor_phase_t core_irq_foreground_step(core_irq_runtime_t *r,
    const core_irq_conditions_t *c);
int core_irq_arm_sai(core_irq_runtime_t *r,const core_irq_conditions_t *c);

/* Dispatch by actual IRQ number, not vector index. One UART byte sample
 * per dispatch; timestamp supplied by the arrival observer. IDLE interrupt
 * fails closed to avoid an unhandled interrupt source. NO speculative tick. */
core_irq_result_t core_irq_dispatch(core_irq_runtime_t *r,unsigned irq,
    uint32_t arrival_ms,const core_irq_conditions_t *c);
core_irq_result_t core_irq_ordered_tick(core_irq_runtime_t *r,uint32_t time_ms,
    int older_bytes_captured,const core_irq_conditions_t *c);
/* Foreground terminal abort. Masks only the three owned IRQs, if enabled,
 * retains flags and latches common block/session failure. No restart. */
void core_irq_abort(core_irq_runtime_t *r);
