#include "core_m1_ram_init.h"

#if (!defined(CORE_M1_HOST_TEST) || CORE_M1_HOST_TEST != 1) && (!defined(OPEN_DNAFX_CORE) || OPEN_DNAFX_CORE != 1 || !defined(CORE_M1_COMPILE_ONLY) || CORE_M1_COMPILE_ONLY != 1)
#error "Core M1 RAM initialization is compile-only"
#endif

core_ram_banks_t core_ram_decode_banks(uint32_t map)
{
    core_ram_banks_t b = {0, 0, 0, 0};
    for (unsigned i = 0; i < 16; ++i, map >>= 2) {
        switch (map & 3u) {
        case 0: b.disabled += CORE_RAM_BANK_BYTES; break;
        case 1: b.ocram += CORE_RAM_BANK_BYTES; break;
        case 2: b.dtcm += CORE_RAM_BANK_BYTES; break;
        case 3: b.itcm += CORE_RAM_BANK_BYTES; break;
        }
    }
    return b;
}

static bool in_range(uint32_t a, uint32_t n, uint32_t lo, uint32_t hi)
{
    /* Exclusive upper limit, checked before subtracting or adding. */
    return n && !(a & 3u) && !(n & 3u) &&
           a >= lo && a < hi && n <= hi-a;
}

static bool overlap(uint32_t a, uint32_t n, uint32_t b, uint32_t m)
{
    /* Inputs have already been range-validated, including no overflow. */
    return n && m && a < b+m && b < a+n;
}

static bool valid_copy(core_ram_copy_t c, uint32_t lo, uint32_t hi)
{
    return c.bytes ?
        in_range(c.load, c.bytes, CORE_RAM_XIP_START + CORE_RAM_VECTOR_RESERVE,
                 CORE_RAM_XIP_END) && in_range(c.run, c.bytes, lo, hi)
        : !c.load && !c.run;
}

core_ram_status_t core_ram_validate(const core_ram_plan_t *p,
                                    const core_ram_observation_t *o)
{
    if (!p || p->vector_base != CORE_RAM_XIP_START ||
        p->stack_low != CORE_RAM_STACK_LOW || p->stack_top != CORE_RAM_STACK_TOP ||
        !in_range(p->text.address, p->text.bytes,
                  CORE_RAM_XIP_START + CORE_RAM_VECTOR_RESERVE, CORE_RAM_XIP_END) ||
        !valid_copy(p->ramfunc, 0, CORE_RAM_ITCM_END) ||
        !valid_copy(p->data, CORE_RAM_DTCM_START, CORE_RAM_STACK_LOW) ||
        (p->bss.bytes ? !in_range(p->bss.address, p->bss.bytes,
                                  CORE_RAM_DTCM_START, CORE_RAM_STACK_LOW)
                      : p->bss.address != 0u))
        return CORE_RAM_BAD_PLAN;

    if (overlap(p->text.address, p->text.bytes, p->ramfunc.load, p->ramfunc.bytes) ||
        overlap(p->text.address, p->text.bytes, p->data.load, p->data.bytes) ||
        overlap(p->ramfunc.load, p->ramfunc.bytes, p->data.load, p->data.bytes) ||
        overlap(p->data.run, p->data.bytes, p->bss.address, p->bss.bytes))
        return CORE_RAM_BAD_PLAN;

    /* GPR16 bit 2 selects GPR17. Other fields are not written or inferred.
     * Same bank counts but different arrangement are not accepted. */
    if (!o || o->gpr17 != CORE_RAM_BANK_MAP || !(o->gpr16 & 4u) ||
        o->msp < CORE_RAM_STACK_LOW + CORE_RAM_MIN_STACK_HEADROOM ||
        o->msp > CORE_RAM_STACK_TOP || (o->msp & 7u) ||
        o->conditions != CORE_RAM_REQUIRED ||
        o->primask != 1u || (o->control & 7u) || o->ipsr ||
        (o->ccr & (3u << 16)) || (o->cpacr & (15u << 20)) != (15u << 20) ||
        o->vtor != p->vector_base)
        return CORE_RAM_BAD_OBSERVATION;

    return CORE_RAM_OK;
}

static bool transfer(core_ram_report_t *r, core_ram_io_t io, uint32_t load,
                     uint32_t run, uint32_t n, bool zero)
{
    for (uint32_t off = 0; off < n; off += 4) {
        uint32_t word = 0, actual;
        if (!zero && !io.read(io.ctx, load+off, &word)) {
            r->status = CORE_RAM_READ_FAILED;
            r->address = load+off;
            return false;
        }
        if (!io.write(io.ctx, run+off, word)) {
            r->status = CORE_RAM_WRITE_FAILED;
            r->address = run+off;
            return false;
        }
        ++r->words_written;
        if (!io.read(io.ctx, run+off, &actual)) {
            r->status = CORE_RAM_READ_FAILED;
            r->address = run+off;
            return false;
        }
        if (actual != word) {
            r->status = CORE_RAM_VERIFY_FAILED;
            r->address = run+off;
            return false;
        }
    }
    return true;
}

core_ram_report_t core_ram_init_model(const core_ram_plan_t *p,
                                     const core_ram_observation_t *o,
                                     const core_ram_io_t *io)
{
    core_ram_report_t r = {CORE_RAM_BAD_PLAN, CORE_RAM_NONE, 0, 0};
    if (!p || !o) {
        r.status = core_ram_validate(p, o);
        return r;
    }
    /* Snapshot the descriptors before the first callback. No mutation by
     * other owners is permitted, including during this snapshot. */
    const core_ram_plan_t plan = *p;
    const core_ram_observation_t observation = *o;
    r.status = core_ram_validate(&plan, &observation);
    if (r.status != CORE_RAM_OK)
        return r;
    if (!io || !io->read || !io->write) {
        r.status = CORE_RAM_BAD_IO;
        return r;
    }
    const core_ram_io_t ops = *io;
    r.stage = CORE_RAM_RAMFUNC;
    if (!transfer(&r, ops, plan.ramfunc.load, plan.ramfunc.run, plan.ramfunc.bytes, false))
        return r;
    r.stage = CORE_RAM_DATA;
    if (!transfer(&r, ops, plan.data.load, plan.data.run, plan.data.bytes, false))
        return r;
    r.stage = CORE_RAM_BSS;
    if (!transfer(&r, ops, 0, plan.bss.address, plan.bss.bytes, true))
        return r;
    r.stage = CORE_RAM_NONE;
    return r;
}
