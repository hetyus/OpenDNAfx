#pragma once
#include "core_m1_signal.h"

/* Candidate software cycle budget. Clock must be independently measured
 * and stable; neither this code nor the meter enables a hardware counter.
 * Read callback must be bounded, safe in both owners and return modulo-2^32
 * monotonically advancing CPU cycles (not milliseconds). */
typedef uint32_t (*core_timing_read_t)(void *ctx);
typedef struct {
    uint32_t clock_hz,period_cycles,exchange_cycles,work_cycles;
} core_timing_budget_t;
typedef enum {
    CORE_TIMING_OK, CORE_TIMING_OVER_BUDGET, CORE_TIMING_INVALID
} core_timing_result_t;
typedef struct {
    uint32_t limit, samples, min_cycles, max_cycles;
    uint64_t total_cycles;
    core_timing_result_t fault;
} core_timing_meter_t;

/* Nominal 64 frames at 44.1 kHz. Explicit allocation in per-mille;
 * both nonzero, sum <=1000. Remainder reserved for other work and jitter.
 * Engineering range 1 MHz..1 GHz; use actual verified clock. Floors budgets,
 * no integer division in the per-block measurement path. */
int core_timing_budget(uint32_t clock_hz,unsigned exchange_permille,
    unsigned work_permille,core_timing_budget_t *out);
int core_timing_meter_init(core_timing_meter_t *m,uint32_t limit);
/* Single owner only. Zero delta, ambiguous >=2^31 delta, or invalid
 * configuration faults. One wrap within a verified measurement is allowed.
 * Counter stopping during a nonzero delta or multiple wraps are not
 * detectable from two observations; external watchdog still required.
 * Counters saturate, fault latches; no reset during active measurement. */
core_timing_result_t core_timing_record(core_timing_meter_t *m,
    uint32_t start,uint32_t end);
