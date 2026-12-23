#include "core_m1_controls.h"

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core control views are compile-only or host-test only"
#endif

int core_control_domain(uint8_t block, uint8_t sub, core_control_domain_t *out)
{
    /* MCU preset validator 0802C144..0802C2D6; F4:86/87 separate
     * system settings validated at 0802FCBC..0802FCC8. Selector is
     * one-based on wire, 0=off. No guessed minima in import validation. */
    static const uint16_t max[CORE_PARAM_GROUPS][CORE_PARAM_SLOTS] = {
        {65,100,100,100,100,100,100},
        {36,4,9,100,100,1,1},
        {3,100,100,100},
        {4,32,32,32,32,32,32,18000,18000,18000}
    };
    static const uint8_t count[CORE_PARAM_GROUPS] = {7,7,4,10};
    if (!out || block < 0xf3 || block > 0xf6 || sub < 0x81)
        return 0;
    unsigned b = block - 0xf3, n = sub - 0x81;
    if (n >= count[b]) return 0;
    *out = (core_control_domain_t){
        max[b][n],
        (block == 0xf6 && sub >= 0x88) ? 60 : 0
    };
    return 1;
}

int core_control_report(const core_params_t *s, uint8_t block,
    core_control_report_t *out)
{
    if (!s || s->faulted || !out || block < 0xf3 || block > 0xf6)
        return 0;
    const core_param_group_t *g = &s->group[block - 0xf3];
    core_control_report_t r = {0};
    core_control_domain_t d;
    for (unsigned n = 0; n < CORE_PARAM_SLOTS; ++n) {
        if (!core_control_domain(block, (uint8_t)(0x81+n), &d)) break;
        unsigned bit = 1u << n;
        if (!(g->seen & bit)) r.missing |= (uint16_t)bit;
        else if (g->raw[n] > d.import_max) r.outside_import |= (uint16_t)bit;
        else if (g->raw[n] < d.panel_min) r.below_panel_min |= (uint16_t)bit;
        if (n == 0 && g->selector_seen &&
            (!g->selector_wire || g->selector_wire > d.import_max))
            r.retained_selector_invalid = 1;
    }
    *out = r;
    return 1;
}

int core_control_amp_view(const core_params_t *s, core_amp_view_t *out)
{
    core_control_report_t r;
    if (!out || !core_control_report(s, 0xf3, &r) ||
        r.missing || r.outside_import) return 0;
    const core_param_group_t *g = &s->group[0];
    core_amp_view_t a = {0};
    a.enabled = g->raw[0] != 0; /* only import-envelope values here */
    if (g->selector_seen && !r.retained_selector_invalid) {
        a.type_known = 1;
        a.type_index = (uint8_t)(g->selector_wire - 1);
    }
    if (a.enabled && (!a.type_known || g->selector_wire != g->raw[0]))
        return 0;
    a.gain = (uint8_t)g->raw[1];
    a.bass = (uint8_t)g->raw[2];
    a.mid = (uint8_t)g->raw[3];
    a.treble = (uint8_t)g->raw[4];
    a.presence = (uint8_t)g->raw[5];
    a.master = (uint8_t)g->raw[6];
    a.gain_fraction = (float)a.gain * 0.01f;
    a.master_fraction = (float)a.master * 0.01f;
    *out = a;
    return 1;
}

core_gate_role_t core_control_gate_role(uint16_t selector_wire, uint8_t sub)
{
    if (selector_wire < 1 || selector_wire > 3 || sub < 0x82 || sub > 0x84)
        return CORE_GATE_UNKNOWN;
    if (selector_wire == 3) {
        switch (sub) {
        case 0x82: return CORE_GATE_ATTACK;
        case 0x83: return CORE_GATE_RELEASE;
        case 0x84: return CORE_GATE_THRESHOLD;
        }
    }
    if (sub != 0x82) return CORE_GATE_NOT_EXPOSED;
    return selector_wire == 1 ? CORE_GATE_THRESHOLD : CORE_GATE_SENSITIVITY;
}

int core_control_custom_eq_view(const core_params_t *s, core_custom_eq_view_t *out)
{
    /* Custom mode displays 82/84/86 as gain1/2/3 and 88/89/8A as Hz. */
    const uint16_t required = 0x03abu; /* bits 0,1,3,5,7,8,9 */
    core_control_report_t r;
    if (!out || !core_control_report(s, 0xf6, &r) ||
        ((r.missing | r.outside_import | r.below_panel_min) & required) ||
        r.retained_selector_invalid) return 0;
    const core_param_group_t *g = &s->group[3];
    if (!g->selector_seen || g->selector_wire != 4 ||
        (g->raw[0] != 0 && g->raw[0] != 4)) return 0;
    core_custom_eq_view_t e = {0};
    e.enabled = g->raw[0] == 4;
    for (unsigned i = 0; i < 3; ++i) {
        e.gain_display[i] = (int8_t)((int)g->raw[1+2*i] - 16);
        e.frequency_hz[i] = g->raw[7+i];
    }
    *out = e;
    return 1;
}
