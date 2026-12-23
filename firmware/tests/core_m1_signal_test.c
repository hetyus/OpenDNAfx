#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "core_m1_signal.h"

#define PI 3.1415926535897932384626433832795
static const core_signal_policy_t policy={
    .gate={-60,-20,1,21,10,110,5,3,0.01f},
    .eq={1,1},
    .output={1,0.8f,100}
};

static void record(core_params_t *s,uint8_t b,uint8_t sub,uint16_t v)
{
    core_stream_event_t e={.header={b,sub,(uint8_t)(v>>14),
        (uint8_t)(v>>7),(uint8_t)(v&127)}};
    e.frame=core_m1_decode(e.header);
    assert(e.frame.value==v);
    assert(core_params_observe(s,CORE_STREAM_HEADER,&e)==CORE_PARAMS_RECORDED);
}
static void off(core_params_t *s)
{
    core_params_init(s);
    record(s,0xf5,0x81,0); record(s,0xf6,0x81,0);
}
static void gate(core_params_t *s,uint16_t a,uint16_t r,uint16_t t)
{
    record(s,0xf5,0x81,3); record(s,0xf5,0x82,a);
    record(s,0xf5,0x83,r); record(s,0xf5,0x84,t);
}
static void boost_eq(core_params_t *s)
{
    record(s,0xf6,0x81,4);
    record(s,0xf6,0x82,32); record(s,0xf6,0x84,32); record(s,0xf6,0x86,32);
    record(s,0xf6,0x88,1000); record(s,0xf6,0x89,1000); record(s,0xf6,0x8a,1000);
}
static void start(core_signal_t *s,const core_signal_plan_t *p)
{
    core_signal_init(s);
    assert(!core_signal_arm(s));
    assert(core_signal_request(s,p));
    assert(core_signal_arm(s));
}
static core_eq_frame_t sample(core_signal_t *s,float l,float r)
{
    core_eq_frame_t f={l,r};
    assert(core_signal_process(s,&f,1,NULL)==CORE_SIGNAL_OK);
    return f;
}
static void close_to(float actual,double expect,double tol)
{
    assert(fabs((double)actual-expect)<tol);
}

int main(void)
{
    core_params_t params;
    core_signal_plan_t p,bypass,gate_plan,boost_plan;
    core_signal_init(NULL);
    core_params_init(&params);
    assert(!core_signal_prepare(&params,&policy,&p));
    off(&params);
    assert(core_signal_prepare(&params,&policy,&bypass));
    assert(!bypass.gate.enabled && !bypass.eq.mask);
    assert(bypass.output.ceiling==0.8f);
    record(&params,0xf5,0x81,128); /* permissive raw DSP off, malformed MCU envelope */
    assert(!core_signal_prepare(&params,&policy,&p));
    for(unsigned type=1;type<=2;type++) {
        record(&params,0xf5,0x81,(uint16_t)type);
        assert(!core_signal_prepare(&params,&policy,&p));
    }
    record(&params,0xf5,0x81,3);
    assert(!core_signal_prepare(&params,&policy,&p)); /* missing A/R/T */
    gate(&params,0,0,100);
    assert(core_signal_prepare(&params,&policy,&gate_plan));
    close_to(gate_plan.gate.open_threshold,0.1,1e-6);
    close_to(gate_plan.gate.close_threshold,pow(10,-23.0/20),1e-6);
    close_to(gate_plan.gate.attack_alpha,1-exp(-1000.0/44100),1e-6);
    close_to(gate_plan.gate.release_alpha,1-exp(-100.0/44100),1e-6);
    gate(&params,100,100,0);
    assert(core_signal_prepare(&params,&policy,&p));
    close_to(p.gate.open_threshold,0.001,1e-7);
    close_to(p.gate.attack_alpha,1-exp(-1000.0/(21*44100.0)),1e-7);
    close_to(p.gate.release_alpha,1-exp(-1000.0/(110*44100.0)),1e-7);
    gate(&params,101,0,100);
    assert(!core_signal_prepare(&params,&policy,&p));
    gate(&params,0,0,100);
    record(&params,0xf6,0x81,1);
    assert(!core_signal_prepare(&params,&policy,&p));
    record(&params,0xf6,0x81,4);
    assert(!core_signal_prepare(&params,&policy,&p));
    boost_eq(&params);
    assert(core_signal_prepare(&params,&policy,&p) && p.eq.mask==7 && p.gate.enabled);
    record(&params,0xf6,0x88,59);
    assert(!core_signal_prepare(&params,&policy,&p));
    off(&params); boost_eq(&params);
    assert(core_signal_prepare(&params,&policy,&boost_plan));
    assert(!boost_plan.gate.enabled && boost_plan.eq.mask==7);
    core_signal_policy_t bad=policy;
    bad.gate.attack_max_ms=NAN; assert(!core_signal_prepare(&params,&bad,&p));
    bad=policy; bad.output.ceiling=1; assert(!core_signal_prepare(&params,&bad,&p));
    bad=policy; bad.output.trim=INFINITY; assert(!core_signal_prepare(&params,&bad,&p));
    bad=policy; bad.eq.q=0; assert(!core_signal_prepare(&params,&bad,&p));
    bad=policy; bad.gate.threshold_max_db=-90; assert(!core_signal_prepare(&params,&bad,&p));

    /* Policy extrema remain representable/valid in prepared coefficients. */
    core_signal_policy_t extreme={
        .gate={-100,-6,0.25f,100,1,2000,5,12,0},
        .eq={0.1f,0.5f},.output={0,0.1f,10}
    };
    off(&params);
    for(unsigned x=0;x<=100;x+=100) {
        gate(&params,(uint16_t)x,(uint16_t)x,(uint16_t)x);
        assert(core_signal_prepare(&params,&extreme,&p));
    }
    extreme.gate.detector_release_ms=100; extreme.output.release_ms=1000;
    assert(core_signal_prepare(&params,&extreme,&p));

    /* Cold start stays muted, even after a valid plan until explicit arm. */
    core_signal_t s; core_signal_init(&s);
    core_eq_frame_t f[CORE_SIGNAL_MAX_FRAMES]={{0.25f,-0.5f}};
    core_signal_report_t rep;
    assert(core_signal_process(&s,f,1,&rep)==CORE_SIGNAL_MUTED && f[0].l==0 && f[0].r==0);
    assert(core_signal_request(&s,&bypass));
    f[0]=(core_eq_frame_t){0.25f,-0.5f};
    assert(core_signal_process(&s,f,1,&rep)==CORE_SIGNAL_MUTED && f[0].l==0);
    assert(core_signal_arm(&s));
    core_eq_frame_t y=sample(&s,0.2f,-0.1f);
    assert(y.l==0 && y.r==0);
    for(unsigned i=1;i<CORE_SIGNAL_ARM_FRAMES;i++) y=sample(&s,0.2f,-0.1f);
    assert(y.l==0.2f && y.r==-0.1f);
    assert(core_signal_arm(&s) && s.arm_pos==CORE_SIGNAL_ARM_FRAMES);
    y=sample(&s,1.0f,-0.5f);
    assert(y.l==0.8f && y.r==-0.4f);
    close_to(s.limiter_gain,0.8,1e-6);
    for(unsigned i=0;i<4410;i++) y=sample(&s,0.1f,-0.05f);
    close_to(s.limiter_gain,1-0.2*exp(-1),0.0002);
    printf("Limiter gain after 100 ms release: %.6f\n",s.limiter_gain);
    assert(fabsf(y.l/2+y.r)<1e-6);

    /* Threshold + hysteresis + attack/release time constants. Right input
     * opens both channels; DC steps isolate the detector from zero crossings. */
    start(&s,&gate_plan);
    for(unsigned i=0;i<CORE_SIGNAL_ARM_FRAMES;i++) y=sample(&s,0.01f,0.01f);
    assert(!s.gate_open && s.gate_gain==gate_plan.gate.closed_gain);
    close_to(y.l,0.0001,1e-8);
    y=sample(&s,0.01f,0.085f);
    assert(!s.gate_open); /* between close and open boundaries */
    for(unsigned i=0;i<44;i++) y=sample(&s,0.05f,0.15f);
    assert(s.gate_open);
    const double attack_expected=1-0.99*exp(-44.0/44.1);
    close_to(s.gate_gain,attack_expected,2e-6);
    printf("Gate opening gain after 44 frames: %.6f\n",s.gate_gain);
    close_to(y.l/y.r,1.0/3,1e-6);
    for(unsigned i=0;i<1000;i++) y=sample(&s,0.02f,0.085f);
    assert(s.gate_open); /* hysteresis keeps it open in the gap */
    unsigned close_frames=0;
    while(s.gate_open && close_frames<2000) {
        y=sample(&s,0.01f,0.01f); ++close_frames;
    }
    assert(!s.gate_open && close_frames>0 && close_frames<2000);
    float start_close=s.gate_gain;
    for(unsigned i=0;i<441;i++) y=sample(&s,0.01f,0.01f);
    close_to(s.gate_gain,0.01+(start_close-0.01)*exp(-1),1e-5);
    printf("Detector close delay %u frames; gate gain after 10 ms release: %.6f\n",
           close_frames,s.gate_gain);
    float prior=s.gate_gain;
    assert(core_signal_request(&s,&bypass));
    y=sample(&s,0.2f,-0.1f);
    assert(s.gate_gain>prior && s.gate_gain<1);
    close_to(y.l/y.r,-2,1e-5);

    /* A real EQ plan can produce >12 FS internally. The output stage
     * must keep both channels within ceiling on every frame, including fade. */
    start(&s,&boost_plan);
    float maximum_pre=0,maximum_post=0;
    unsigned limited=0,over=0;
    for(unsigned j=0;j<8192;j+=CORE_SIGNAL_MAX_FRAMES) {
        for(unsigned i=0;i<CORE_SIGNAL_MAX_FRAMES;i++) {
            const float x=0.05f*(float)sin(2*PI*1000*(j+i)/CORE_SIGNAL_RATE_HZ);
            f[i]=(core_eq_frame_t){x,-x*0.5f};
        }
        assert(core_signal_process(&s,f,CORE_SIGNAL_MAX_FRAMES,&rep)==CORE_SIGNAL_OK);
        if(rep.pre_limit_peak>maximum_pre) maximum_pre=rep.pre_limit_peak;
        if(rep.output_peak>maximum_post) maximum_post=rep.output_peak;
        limited+=rep.limited_frames;over+=rep.over_ceiling_frames;
        for(unsigned i=0;i<CORE_SIGNAL_MAX_FRAMES;i++) {
            assert(fabsf(f[i].l)<=policy.output.ceiling &&
                   fabsf(f[i].r)<=policy.output.ceiling);
            close_to(f[i].r,-f[i].l*0.5,2e-5);
        }
    }
    assert(maximum_pre>12 && maximum_post<=policy.output.ceiling && limited && over);
    printf("Combined overlap: pre %.3f, post %.6f, limited %u frames, over ceiling %u\n",
           maximum_pre,maximum_post,limited,over);

    /* Combined active gate and EQ: block partition must not affect audio,
     * detector, arm fade or limiter. */
    off(&params);gate(&params,0,0,100);boost_eq(&params);
    assert(core_signal_prepare(&params,&policy,&p));
    core_signal_t a,b;start(&a,&p);start(&b,&p);
    for(unsigned j=0;j<2048;j+=CORE_SIGNAL_MAX_FRAMES) {
        core_eq_frame_t x[CORE_SIGNAL_MAX_FRAMES],z[CORE_SIGNAL_MAX_FRAMES];
        for(unsigned i=0;i<CORE_SIGNAL_MAX_FRAMES;i++) {
            float t=0.15f*(float)sin(2*PI*1000*(j+i)/CORE_SIGNAL_RATE_HZ);
            x[i]=z[i]=(core_eq_frame_t){0.25f*t,t};
        }
        assert(core_signal_process(&a,x,CORE_SIGNAL_MAX_FRAMES,NULL)==CORE_SIGNAL_OK);
        for(unsigned i=0;i<CORE_SIGNAL_MAX_FRAMES;i++)
            assert(core_signal_process(&b,&z[i],1,NULL)==CORE_SIGNAL_OK);
        for(unsigned i=0;i<CORE_SIGNAL_MAX_FRAMES;i++)
            assert(x[i].l==z[i].l && x[i].r==z[i].r);
    }
    assert(a.gate_gain==b.gate_gain && a.limiter_gain==b.limiter_gain);
    /* Invalid or busy request must not partially commit other settings. */
    start(&s,&boost_plan);
    core_signal_plan_t change=gate_plan;
    change.output.ceiling=0.2f;
    assert(!core_signal_request(&s,&change));
    assert(!s.gate.enabled && s.output.ceiling==0.8f);
    change=boost_plan;change.output.ceiling=NAN;
    assert(!core_signal_request(&s,&change));
    change=boost_plan;change.gate.attack_alpha=2;
    assert(!core_signal_request(&s,&change));
    assert(!s.gate.enabled && s.output.ceiling==0.8f);
    assert(core_signal_request(&s,&boost_plan));
    f[0]=(core_eq_frame_t){0.1f,-0.1f};
    assert(core_signal_process(&s,f,0,&rep)==CORE_SIGNAL_ARGUMENT && f[0].l==0.1f);
    assert(core_signal_process(&s,f,CORE_SIGNAL_MAX_FRAMES+1,&rep)==CORE_SIGNAL_ARGUMENT);
    f[1]=(core_eq_frame_t){NAN,0};
    assert(core_signal_process(&s,f,2,&rep)==CORE_SIGNAL_FAULT && !f[0].l && !f[1].l);
    assert(s.faulted && !s.armed && !core_signal_arm(&s));
    assert(!core_signal_request(&s,&bypass));
    f[0]=(core_eq_frame_t){1,-1};
    assert(core_signal_process(&s,f,1,&rep)==CORE_SIGNAL_FAULT && !f[0].l && !f[0].r);
    start(&s,&bypass);
    core_signal_fault(&s);
    f[0]=(core_eq_frame_t){1,-1};
    assert(core_signal_process(&s,f,1,&rep)==CORE_SIGNAL_FAULT && !f[0].l && !f[0].r);
    assert(!core_signal_arm(&s));
    assert(core_params_observe(&params,CORE_STREAM_FAULT,NULL)==CORE_PARAMS_FAULT);
    assert(!core_signal_prepare(&params,&policy,&p));
    puts("Core gate/EQ/output protection tests passed");
    return 0;
}
