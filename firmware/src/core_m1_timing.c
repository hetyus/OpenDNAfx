#include "core_m1_timing.h"

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core timing meter is compile-only or host-test only"
#endif

int core_timing_budget(uint32_t clock,unsigned exchange,unsigned work,
    core_timing_budget_t *out)
{
    if (!out || clock<1000000u || clock>1000000000u ||
        !exchange || !work || exchange>1000u || work>1000u ||
        exchange+work>1000u) return 0;
    uint32_t period=(uint32_t)((uint64_t)clock*CORE_SIGNAL_MAX_FRAMES/CORE_SIGNAL_RATE_HZ);
    uint32_t e=(uint32_t)((uint64_t)period*exchange/1000u);
    uint32_t w=(uint32_t)((uint64_t)period*work/1000u);
    if (!e || !w) return 0;
    *out=(core_timing_budget_t){clock,period,e,w};
    return 1;
}

int core_timing_meter_init(core_timing_meter_t *m,uint32_t limit)
{
    if (!m) return 0;
    *m=(core_timing_meter_t){0};
    if (!limit || limit>0x7fffffffu) {
        m->fault=CORE_TIMING_INVALID;
        return 0;
    }
    m->limit=limit;
    return 1;
}

core_timing_result_t core_timing_record(core_timing_meter_t *m,uint32_t start,
    uint32_t end)
{
    if (!m) return CORE_TIMING_INVALID;
    if (m->fault) return m->fault;
    uint32_t elapsed=end-start;
    if (!m->limit || m->limit>0x7fffffffu || !elapsed || elapsed>0x7fffffffu)
        return m->fault=CORE_TIMING_INVALID;
    if (!m->samples || elapsed<m->min_cycles) m->min_cycles=elapsed;
    if (elapsed>m->max_cycles) m->max_cycles=elapsed;
    if (m->samples<UINT32_MAX) ++m->samples;
    m->total_cycles=UINT64_MAX-m->total_cycles<elapsed?UINT64_MAX:m->total_cycles+elapsed;
    if (elapsed>m->limit) m->fault=CORE_TIMING_OVER_BUDGET;
    return m->fault;
}
