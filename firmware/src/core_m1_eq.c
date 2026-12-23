#include "core_m1_eq.h"
#include <math.h>

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core EQ is compile-only or host-test only"
#endif

#define CORE_EQ_PI 3.1415926535897932384626433832795
#define EQ_MASK ((1u << CORE_EQ_BANDS)-1u)

/* Schur/Jury inequalities on the actual rounded float denominator.
 * Also bound numerator and require the peaking-section b1==a1 convention.
 * This is defense-in-depth for a prepared plan, not validation of arbitrary
 * externally supplied filter designs. */
static int valid_coeff(const core_eq_coeff_t *c)
{
    if (!isfinite(c->b0) || !isfinite(c->b1) || !isfinite(c->b2) ||
        !isfinite(c->a1) || !isfinite(c->a2)) return 0;
    if (fabsf(c->b0)>8.0f || fabsf(c->b2)>8.0f || c->b0<=0.0f ||
        c->b1!=c->a1 || fabsf(c->a1)>=2.0f || fabsf(c->a2)>=1.0f)
        return 0;
    return 1.0+(double)c->a1+(double)c->a2>0.0 &&
           1.0-(double)c->a1+(double)c->a2>0.0;
}

static int valid_plan(const core_eq_plan_t *p)
{
    if (!p || (p->mask & ~EQ_MASK)) return 0;
    for (unsigned i=0;i<CORE_EQ_BANDS;i++)
        if ((p->mask & (1u<<i)) && !valid_coeff(&p->band[i])) return 0;
    return 1;
}

int core_eq_prepare(const core_custom_eq_view_t *view, const core_eq_policy_t *policy,
    core_eq_plan_t *out)
{
    if (!view || !policy || !out || view->enabled>1 ||
        !isfinite(policy->db_per_step) || policy->db_per_step<=0.0f ||
        policy->db_per_step>1.0f || !isfinite(policy->q) ||
        policy->q<0.5f || policy->q>2.0f) return 0;

    core_eq_plan_t p = {0};
    for (unsigned i=0;i<CORE_EQ_BANDS;i++) {
        const int steps = view->gain_display[i];
        const unsigned f = view->frequency_hz[i];
        if (steps < -16 || steps > 16 || f < 60 || f > 18000) return 0;
        if (!view->enabled || !steps) continue;

        /* Generic peaking filter from the bilinear transform of a
         * second-order analog peaking section. Double precision only in
         * offline coefficient generation, not sample processing. */
        const double a = pow(10.0, (double)steps*policy->db_per_step/40.0);
        const double w = (2.0*CORE_EQ_PI*f)/CORE_EQ_RATE_HZ;
        const double alpha = sin(w)/(2.0*policy->q);
        const double a0 = 1.0+alpha/a;
        core_eq_coeff_t c;
        c.b0 = (float)((1.0+alpha*a)/a0);
        c.b1 = c.a1 = (float)(-2.0*cos(w)/a0);
        c.b2 = (float)((1.0-alpha*a)/a0);
        c.a2 = (float)((1.0-alpha/a)/a0);
        if (!valid_coeff(&c)) return 0;
        p.band[i] = c;
        p.mask |= (uint8_t)(1u<<i);
    }
    *out = p;
    return 1;
}

int core_eq_prepare_from_params(const core_params_t *s, const core_eq_policy_t *policy,
    core_eq_plan_t *out)
{
    core_custom_eq_view_t v;
    return core_control_custom_eq_view(s,&v) && core_eq_prepare(&v,policy,out);
}

void core_eq_init(core_eq_t *eq)
{
    if (eq) *eq = (core_eq_t){0};
}

static int same_plan(const core_eq_plan_t *a, const core_eq_plan_t *b)
{
    if (a->mask != b->mask) return 0;
    for (unsigned i=0;i<CORE_EQ_BANDS;i++) {
        if (!(a->mask & (1u<<i))) continue;
        const core_eq_coeff_t *x=&a->band[i], *y=&b->band[i];
        if (x->b0!=y->b0 || x->b1!=y->b1 || x->b2!=y->b2 ||
            x->a1!=y->a1 || x->a2!=y->a2) return 0;
    }
    return 1;
}

int core_eq_request(core_eq_t *eq, const core_eq_plan_t *plan)
{
    if (!eq || eq->faulted || !valid_plan(plan)) return 0;
    if (eq->fading) return same_plan(&eq->pending.plan,plan);
    if (same_plan(&eq->active.plan,plan)) return 1;
    eq->pending = (core_eq_bank_t){ .plan=*plan };
    eq->fade_pos = 0;
    eq->fading = 1;
    return 1;
}

/* Transposed direct-form II; separate delay memory for both channels.
 * No coefficient math, allocation, I/O, locks or waits in sample path. */
static float bank_sample(core_eq_bank_t *bank, unsigned ch, float x)
{
    for (unsigned i=0;i<CORE_EQ_BANDS;i++) {
        if (!(bank->plan.mask & (1u<<i))) continue;
        const core_eq_coeff_t *c = &bank->plan.band[i];
        core_eq_delay_t *d = &bank->delay[ch][i];
        const float y = c->b0*x+d->z1;
        d->z1 = c->b1*x-c->a1*y+d->z2;
        d->z2 = c->b2*x-c->a2*y;
        x = y;
    }
    return x;
}

static core_eq_result_t silence_fault(core_eq_t *eq, core_eq_frame_t *frames,
    unsigned n, core_eq_report_t *report)
{
    eq->faulted = 1;
    eq->fading = 0;
    for (unsigned i=0;i<n;i++) frames[i] = (core_eq_frame_t){0};
    if (report) *report = (core_eq_report_t){0};
    return CORE_EQ_FAULT;
}

core_eq_result_t core_eq_process(core_eq_t *eq, core_eq_frame_t *frames,
    unsigned n, core_eq_report_t *report)
{
    if (!eq || !frames || !n || n>CORE_EQ_MAX_FRAMES) return CORE_EQ_ARGUMENT;
    if (eq->faulted) return silence_fault(eq,frames,n,report);
    for (unsigned i=0;i<n;i++) {
        if (!isfinite(frames[i].l) || !isfinite(frames[i].r) ||
            fabsf(frames[i].l)>1.0f || fabsf(frames[i].r)>1.0f)
            return silence_fault(eq,frames,n,report);
    }
    core_eq_report_t r = {0};
    for (unsigned i=0;i<n;i++) {
        const float l = frames[i].l, rr = frames[i].r;
        float y_l = bank_sample(&eq->active,0,l);
        float y_r = bank_sample(&eq->active,1,rr);
        if (eq->fading) {
            const float p_l = bank_sample(&eq->pending,0,l);
            const float p_r = bank_sample(&eq->pending,1,rr);
            /* Explicit endpoints avoid 0*NaN masking; nonfinite intermediate
             * output faults even on an endpoint. */
            if (!isfinite(p_l) || !isfinite(p_r) || !isfinite(y_l) || !isfinite(y_r))
                return silence_fault(eq,frames,n,report);
            const float w = (float)eq->fade_pos/(CORE_EQ_FADE_FRAMES-1u);
            if (eq->fade_pos) {
                if (eq->fade_pos==CORE_EQ_FADE_FRAMES-1u) {
                    y_l=p_l; y_r=p_r;
                } else {
                    y_l=(1.0f-w)*y_l+w*p_l;
                    y_r=(1.0f-w)*y_r+w*p_r;
                }
            }
            if (++eq->fade_pos == CORE_EQ_FADE_FRAMES) {
                eq->active=eq->pending;
                eq->fading=0;
                eq->fade_pos=0;
            }
        }
        if (!isfinite(y_l) || !isfinite(y_r)) return silence_fault(eq,frames,n,report);
        frames[i] = (core_eq_frame_t){y_l,y_r};
        const float al=fabsf(y_l), ar=fabsf(y_r);
        if (al>r.peak) r.peak=al;
        if (ar>r.peak) r.peak=ar;
        r.over_full_scale += (al>1.0f) + (ar>1.0f);
    }
    if (report) *report=r;
    return CORE_EQ_OK;
}
