#include "core_m1_signal.h"
#include <math.h>

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core signal chain is compile-only or host-test only"
#endif

static int within(float v,float lo,float hi)
{
    return isfinite(v) && v>=lo && v<=hi;
}
static float max2(float a,float b) { return a>b?a:b; }
static float min2(float a,float b) { return a<b?a:b; }
static float lerp(float lo,float hi,uint16_t v)
{
    return lo+(hi-lo)*(float)v*0.01f;
}
static float time_alpha(float ms)
{
    return (float)(1.0-exp(-1000.0/((double)ms*CORE_SIGNAL_RATE_HZ)));
}
static float db_to_linear(float db)
{
    return (float)pow(10.0,db/20.0);
}
static int valid_gate_policy(const core_gate_policy_t *g)
{
    return within(g->threshold_min_db,-100,-6) &&
           within(g->threshold_max_db,g->threshold_min_db,-6) &&
           within(g->attack_min_ms,0.25f,100) &&
           within(g->attack_max_ms,g->attack_min_ms,100) &&
           within(g->release_min_ms,1,2000) &&
           within(g->release_max_ms,g->release_min_ms,2000) &&
           within(g->detector_release_ms,5,100) &&
           within(g->hysteresis_db,1,12) &&
           within(g->closed_gain,0,0.1f);
}
static int valid_gate_plan(const core_gate_plan_t *g)
{
    return g->enabled<=1 && within(g->open_threshold,0.0000099f,0.502f) &&
           within(g->close_threshold,0.0000024f,g->open_threshold) &&
           g->close_threshold<g->open_threshold &&
           within(g->attack_alpha,0.0002f,0.09f) &&
           within(g->release_alpha,0.00001f,0.023f) &&
           within(g->detector_decay,0.995f,0.9999f) &&
           within(g->closed_gain,0,0.1f);
}
static int valid_output_plan(const core_output_plan_t *p)
{
    return within(p->trim,0,1) && within(p->ceiling,0.1f,0.95f) &&
           within(p->release_alpha,0.00002f,0.0023f);
}
static int valid_eq_policy(const core_eq_policy_t *p)
{
    return isfinite(p->db_per_step) && p->db_per_step>0 &&
           p->db_per_step<=1 && within(p->q,0.5f,2);
}

int core_signal_prepare(const core_params_t *s,const core_signal_policy_t *policy,
    core_signal_plan_t *out)
{
    if (!s || s->faulted || !policy || !out ||
        !valid_gate_policy(&policy->gate) || !valid_eq_policy(&policy->eq) ||
        !within(policy->output.trim,0,1) ||
        !within(policy->output.ceiling,0.1f,0.95f) ||
        !within(policy->output.release_ms,10,1000)) return 0;
    core_control_report_t g_rep,e_rep;
    if (!core_control_report(s,0xf5,&g_rep) || !core_control_report(s,0xf6,&e_rep))
        return 0;
    const core_param_group_t *g=&s->group[2], *e=&s->group[3];
    /* Do not interpret hidden settings of a confirmed-disabled effect. */
    if ((g_rep.missing|g_rep.outside_import)&1u ||
        (e_rep.missing|e_rep.outside_import)&1u) return 0;
    const uint16_t g_type=g->raw[0], e_type=e->raw[0];
    if ((g_type!=0 && g_type!=3) || (e_type!=0 && e_type!=4)) return 0;
    if (g_type && (g_rep.missing || g_rep.outside_import ||
                  g_rep.retained_selector_invalid || !g->selector_seen ||
                  g->selector_wire!=3)) return 0;
    const core_gate_policy_t *gp=&policy->gate;
    core_signal_plan_t plan={0};
    const uint16_t attack=g_type?g->raw[1]:0;
    const uint16_t release=g_type?g->raw[2]:0;
    const uint16_t threshold=g_type?g->raw[3]:0;
    const float db=lerp(gp->threshold_min_db,gp->threshold_max_db,threshold);
    plan.gate=(core_gate_plan_t){
        .open_threshold=db_to_linear(db),
        .close_threshold=db_to_linear(db-gp->hysteresis_db),
        .attack_alpha=time_alpha(lerp(gp->attack_min_ms,gp->attack_max_ms,attack)),
        .release_alpha=time_alpha(lerp(gp->release_min_ms,gp->release_max_ms,release)),
        .detector_decay=1.0f-time_alpha(gp->detector_release_ms),
        .closed_gain=gp->closed_gain,
        .enabled=(uint8_t)(g_type!=0)
    };
    if (e_type && !core_eq_prepare_from_params(s,&policy->eq,&plan.eq)) return 0;
    plan.output=(core_output_plan_t){policy->output.trim,policy->output.ceiling,
        time_alpha(policy->output.release_ms)};
    if (!valid_gate_plan(&plan.gate) || !valid_output_plan(&plan.output)) return 0;
    *out=plan;
    return 1;
}

void core_signal_init(core_signal_t *s)
{
    if (s) {
        *s=(core_signal_t){0};
        core_eq_init(&s->eq);
        s->limiter_gain=1.0f;
        s->gate_gain=1.0f;
    }
}

int core_signal_request(core_signal_t *s,const core_signal_plan_t *plan)
{
    if (!s || s->faulted || !plan || !valid_gate_plan(&plan->gate) ||
        !valid_output_plan(&plan->output)) return 0;
    /* EQ request is the only fallible mutation; it is transactional itself.
     * Nothing else is committed if a different plan is busy or invalid. */
    if (!core_eq_request(&s->eq,&plan->eq)) return 0;
    s->gate=plan->gate;
    s->output=plan->output;
    if (!s->armed) {
        s->gate_gain=s->gate.enabled?s->gate.closed_gain:1.0f;
        s->gate_open=0;
        s->detector=0;
        s->limiter_gain=1.0f;
    }
    if (!s->gate.enabled) s->gate_open=0;
    s->configured=1;
    return 1;
}

int core_signal_arm(core_signal_t *s)
{
    if (!s || s->faulted || s->eq.faulted || !s->configured) return 0;
    if (!s->armed) {
        s->arm_pos=0;
        s->armed=1;
    }
    return 1;
}

void core_signal_fault(core_signal_t *s)
{
    if (s) {
        s->faulted=1;
        s->armed=0;
        s->configured=0;
    }
}
static core_signal_result_t silence(core_signal_t *s,core_eq_frame_t *f,unsigned n,
    core_signal_report_t *report,core_signal_result_t code)
{
    if (code==CORE_SIGNAL_FAULT) core_signal_fault(s);
    for (unsigned i=0;i<n;i++) f[i]=(core_eq_frame_t){0};
    if (report) *report=(core_signal_report_t){0};
    return code;
}
static float clamp_ceiling(float v,float c)
{
    /* Final roundoff guard even when product of rounded floats overshoots. */
    return v>c?c:(v<-c?-c:v);
}

core_signal_result_t core_signal_process(core_signal_t *s,core_eq_frame_t *f,
    unsigned n,core_signal_report_t *report)
{
    if (!s || !f || !n || n>CORE_SIGNAL_MAX_FRAMES) return CORE_SIGNAL_ARGUMENT;
    if (s->faulted || s->eq.faulted) return silence(s,f,n,report,CORE_SIGNAL_FAULT);
    if (!s->armed) return silence(s,f,n,report,CORE_SIGNAL_MUTED);
    if (!s->configured || !within(s->gate_gain,0,1) || !within(s->detector,0,1) ||
        !within(s->limiter_gain,0,1)) return silence(s,f,n,report,CORE_SIGNAL_FAULT);
    for (unsigned i=0;i<n;i++) {
        if (!within(f[i].l,-1,1) || !within(f[i].r,-1,1))
            return silence(s,f,n,report,CORE_SIGNAL_FAULT);
    }
    /* Linked detector/gain: both stereo channels get identical scaling. */
    for (unsigned i=0;i<n;i++) {
        const float peak=max2(fabsf(f[i].l),fabsf(f[i].r));
        s->detector=max2(peak,s->detector*s->gate.detector_decay);
        if (s->gate.enabled) {
            if (s->detector>=s->gate.open_threshold) s->gate_open=1;
            else if (s->detector<=s->gate.close_threshold) s->gate_open=0;
        }
        const float target=(!s->gate.enabled || s->gate_open)?1.0f:s->gate.closed_gain;
        const float alpha=target>s->gate_gain?s->gate.attack_alpha:s->gate.release_alpha;
        s->gate_gain+=(target-s->gate_gain)*alpha;
        /* Roundoff guard keeps EQ input within its [-1,1] contract. */
        s->gate_gain=min2(1.0f,max2(0.0f,s->gate_gain));
        f[i].l*=s->gate_gain;
        f[i].r*=s->gate_gain;
    }
    core_eq_report_t eq_report;
    if (core_eq_process(&s->eq,f,n,&eq_report)!=CORE_EQ_OK)
        return silence(s,f,n,report,CORE_SIGNAL_FAULT);
    core_signal_report_t r={.gate_gain=s->gate_gain,.detector=s->detector,
        .eq_peak=eq_report.peak};
    /* No lookahead: immediate linked sample-peak attenuation, slower return
     * toward unity. Not a true-peak or mastering limiter. */
    for (unsigned i=0;i<n;i++) {
        const float l=f[i].l*s->output.trim, rr=f[i].r*s->output.trim;
        const float peak=max2(fabsf(l),fabsf(rr));
        if (!isfinite(l) || !isfinite(rr)) return silence(s,f,n,report,CORE_SIGNAL_FAULT);
        if (peak>r.pre_limit_peak) r.pre_limit_peak=peak;
        const float required=peak>s->output.ceiling?s->output.ceiling/peak:1.0f;
        if (peak>s->output.ceiling) ++r.over_ceiling_frames;
        const float released=s->limiter_gain+(1.0f-s->limiter_gain)*s->output.release_alpha;
        s->limiter_gain=min2(released,required);
        r.limited_frames+=(s->limiter_gain<1.0f);
        float fade=1.0f;
        if (s->arm_pos<CORE_SIGNAL_ARM_FRAMES) {
            fade=(float)s->arm_pos/(CORE_SIGNAL_ARM_FRAMES-1u);
            ++s->arm_pos;
        }
        const float y_l=clamp_ceiling(l*s->limiter_gain,s->output.ceiling)*fade;
        const float y_r=clamp_ceiling(rr*s->limiter_gain,s->output.ceiling)*fade;
        if (!isfinite(y_l) || !isfinite(y_r)) return silence(s,f,n,report,CORE_SIGNAL_FAULT);
        f[i]=(core_eq_frame_t){y_l,y_r};
        r.output_peak=max2(r.output_peak,max2(fabsf(y_l),fabsf(y_r)));
    }
    r.limiter_gain=s->limiter_gain;
    if (report) *report=r;
    return CORE_SIGNAL_OK;
}
