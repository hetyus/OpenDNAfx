#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "core_m1_eq.h"

#define PI 3.1415926535897932384626433832795
static const core_eq_policy_t policy={1.0f,1.0f};

static void record(core_params_t *s, uint8_t sub, uint16_t v)
{
    core_stream_event_t e={.header={0xf6,sub,(uint8_t)(v>>14),
        (uint8_t)(v>>7),(uint8_t)(v&127)}};
    e.frame=core_m1_decode(e.header);
    assert(e.frame.value==v);
    assert(core_params_observe(s,CORE_STREAM_HEADER,&e)==CORE_PARAMS_RECORDED);
}

static core_eq_plan_t single(int gain, unsigned f)
{
    core_custom_eq_view_t v={1,{(int8_t)gain,0,0},{(uint16_t)f,1000,1000}};
    core_eq_plan_t p;
    assert(core_eq_prepare(&v,&policy,&p));
    assert(p.mask==(gain?1:0));
    return p;
}

static double response(unsigned center,unsigned freq,int gain)
{
    core_eq_plan_t p=single(gain,center);
    core_eq_t eq;
    core_eq_init(&eq);
    assert(core_eq_request(&eq,&p));
    double in2=0,out2=0;
    unsigned over=0;
    for (unsigned j=0;j<8192+CORE_EQ_RATE_HZ;) {
        unsigned n=8192+CORE_EQ_RATE_HZ-j;
        if (n>CORE_EQ_MAX_FRAMES) n=CORE_EQ_MAX_FRAMES;
        core_eq_frame_t f[CORE_EQ_MAX_FRAMES];
        for (unsigned i=0;i<n;i++)
            f[i]=(core_eq_frame_t){0.01f*(float)sin(2.0*PI*freq*(j+i)/CORE_EQ_RATE_HZ),0};
        core_eq_report_t r;
        assert(core_eq_process(&eq,f,n,&r)==CORE_EQ_OK);
        over+=r.over_full_scale;
        for (unsigned i=0;i<n;i++) {
            assert(f[i].r==0.0f); /* no inter-channel delay contamination */
            if (j+i>=8192) {
                double x=0.01f*(float)sin(2.0*PI*freq*(j+i)/CORE_EQ_RATE_HZ);
                in2+=x*x;
                out2+=(double)f[i].l*f[i].l;
            }
        }
        j+=n;
    }
    assert(!over && !eq.fading);
    const double measured=10.0*log10(out2/in2);
    printf("EQ center %5u Hz, test %5u Hz, setting %+3d dB: %+.4f dB\n",center,freq,gain,measured);
    return measured;
}

int main(void)
{
    core_eq_t eq;
    core_eq_plan_t p;
    core_eq_init(&eq);
    core_eq_frame_t f[CORE_EQ_MAX_FRAMES]={{0.25f,-0.75f},{-1.0f,1.0f}};
    core_eq_report_t r;
    assert(core_eq_process(&eq,f,2,&r)==CORE_EQ_OK && r.peak==1.0f && !r.over_full_scale);
    assert(f[0].l==0.25f && f[0].r==-0.75f && f[1].l==-1.0f && f[1].r==1.0f);
    assert(core_eq_process(&eq,f,0,&r)==CORE_EQ_ARGUMENT);
    assert(core_eq_process(&eq,f,CORE_EQ_MAX_FRAMES+1,&r)==CORE_EQ_ARGUMENT);
    assert(core_eq_process(NULL,f,1,&r)==CORE_EQ_ARGUMENT);
    assert(core_eq_process(&eq,NULL,1,&r)==CORE_EQ_ARGUMENT);
    assert(f[0].l==0.25f && !eq.faulted);

    core_custom_eq_view_t v={1,{0,0,0},{60,1000,18000}};
    assert(core_eq_prepare(&v,&policy,&p) && !p.mask);
    assert(core_eq_request(&eq,&p) && !eq.fading);
    v.gain_display[0]=16;
    v.enabled=0;
    assert(core_eq_prepare(&v,&policy,&p) && !p.mask);
    v.enabled=1;
    p.mask=123;
    v.frequency_hz[1]=59;
    assert(!core_eq_prepare(&v,&policy,&p) && p.mask==123);
    v.frequency_hz[1]=18001;
    assert(!core_eq_prepare(&v,&policy,&p));
    v.frequency_hz[1]=1000;
    v.gain_display[2]=17;
    assert(!core_eq_prepare(&v,&policy,&p));
    v.gain_display[2]=-17;
    assert(!core_eq_prepare(&v,&policy,&p));
    v.gain_display[2]=0;
    const core_eq_policy_t invalid[]={{0,1},{1.001f,1},{NAN,1},{INFINITY,1},
        {1,0.499f},{1,2.001f},{1,NAN},{1,INFINITY}};
    for(unsigned i=0;i<sizeof invalid/sizeof invalid[0];i++)
        assert(!core_eq_prepare(&v,&invalid[i],&p));

    /* Quantized coefficient stability across every integer panel frequency
     * at both gain and Q extrema, plus every gain step at three corners. */
    unsigned sweep=0;
    for (unsigned hz=60;hz<=18000;hz++) {
        v.frequency_hz[0]=(uint16_t)hz;
        for (int g=-16;g<=16;g+=32) {
            v.gain_display[0]=(int8_t)g;
            for (float q=0.5f;q<=2.0f;q+=1.5f) {
                core_eq_policy_t pol={1.0f,q};
                assert(core_eq_prepare(&v,&pol,&p) && p.mask==1);
                ++sweep;
            }
        }
    }
    for (unsigned k=0;k<3;k++) {
        static const uint16_t freq[]={60,1000,18000};
        v.frequency_hz[0]=freq[k];
        for (int g=-16;g<=16;g++) {
            v.gain_display[0]=(int8_t)g;
            assert(core_eq_prepare(&v,&policy,&p));
            assert(p.mask==(g?1:0));
        }
    }
    printf("Validated %u frequency/gain/Q corner combinations\n",sweep);

    /* Frequency response using actual streaming samples, not only coefficients. */
    for (int g=-16;g<=16;g+=32) {
        assert(fabs(response(60,60,g)-g)<0.15);
        assert(fabs(response(1000,1000,g)-g)<0.15);
        assert(fabs(response(18000,18000,g)-g)<0.15);
    }

    /* Verify a boost is frequency-selective, not a broadband gain. */
    assert(fabs(response(1000,125,16))<2.0);
    assert(fabs(response(1000,8000,16))<2.0);

    /* Real observer -> typed controls -> plan. Unseen/invalid/faulted
     * parameters must not create a replacement plan. */
    core_params_t s;
    core_params_init(&s);
    assert(!core_eq_prepare_from_params(&s,&policy,&p));
    record(&s,0x81,4);
    record(&s,0x82,32); record(&s,0x84,0); record(&s,0x86,16);
    record(&s,0x88,60); record(&s,0x89,1000); record(&s,0x8a,18000);
    assert(core_eq_prepare_from_params(&s,&policy,&p) && p.mask==3);
    const core_eq_plan_t candidate=p;
    record(&s,0x88,59);
    assert(!core_eq_prepare_from_params(&s,&policy,&p) && p.mask==3);
    record(&s,0x88,60);
    record(&s,0x81,1);
    assert(!core_eq_prepare_from_params(&s,&policy,&p));
    record(&s,0x81,4);
    record(&s,0x81,0);
    assert(core_eq_prepare_from_params(&s,&policy,&p) && !p.mask);
    assert(core_params_observe(&s,CORE_STREAM_FAULT,NULL)==CORE_PARAMS_FAULT);
    assert(!core_eq_prepare_from_params(&s,&policy,&p));

    /* Transition old/new independently; block partition cannot change
     * the ramp or state. Repeated request must not restart it. */
    core_eq_t a,b,reference;
    core_eq_init(&a);core_eq_init(&b);core_eq_init(&reference);
    reference.active.plan=candidate; /* test-only immediate reference */
    const core_eq_plan_t bypass={0};
    assert(core_eq_request(&a,&candidate) && core_eq_request(&b,&candidate));
    core_eq_plan_t bad=candidate;
    bad.mask=128;assert(!core_eq_request(&a,&bad));
    bad=candidate;bad.band[0].a2=1;assert(!core_eq_request(&a,&bad));
    bad=candidate;bad.band[0].a1=-2;assert(!core_eq_request(&a,&bad));
    bad=candidate;bad.band[0].b1=NAN;assert(!core_eq_request(&a,&bad));
    for(unsigned j=0;j<CORE_EQ_FADE_FRAMES+CORE_EQ_MAX_FRAMES;j+=CORE_EQ_MAX_FRAMES) {
        core_eq_frame_t u[CORE_EQ_MAX_FRAMES],w[CORE_EQ_MAX_FRAMES],z[CORE_EQ_MAX_FRAMES];
        for(unsigned i=0;i<CORE_EQ_MAX_FRAMES;i++)
            u[i]=w[i]=z[i]=(core_eq_frame_t){0.05f*(float)sin((j+i)*0.07),0.03f};
        const float initial_l=u[0].l,initial_r=u[0].r;
        assert(core_eq_process(&a,u,CORE_EQ_MAX_FRAMES,NULL)==CORE_EQ_OK);
        assert(core_eq_process(&reference,z,CORE_EQ_MAX_FRAMES,NULL)==CORE_EQ_OK);
        for(unsigned i=0;i<CORE_EQ_MAX_FRAMES;i++)
            assert(core_eq_process(&b,&w[i],1,NULL)==CORE_EQ_OK);
        for(unsigned i=0;i<CORE_EQ_MAX_FRAMES;i++) {
            assert(u[i].l==w[i].l && u[i].r==w[i].r);
            if(j+i>=CORE_EQ_FADE_FRAMES-1)
                assert(u[i].l==z[i].l && u[i].r==z[i].r);
        }
        if(!j) {
            assert(u[0].l==initial_l && u[0].r==initial_r);
            assert(a.fade_pos==CORE_EQ_MAX_FRAMES);
            assert(core_eq_request(&a,&candidate) && a.fade_pos==CORE_EQ_MAX_FRAMES);
            assert(!core_eq_request(&a,&bypass));
        }
    }
    assert(!a.fading && !b.fading);
    assert(core_eq_request(&a,&bypass) && a.fading);
    for(unsigned j=0;j<CORE_EQ_FADE_FRAMES;j+=CORE_EQ_MAX_FRAMES) {
        for(unsigned i=0;i<CORE_EQ_MAX_FRAMES;i++) f[i]=(core_eq_frame_t){0.1f,-0.1f};
        assert(core_eq_process(&a,f,CORE_EQ_MAX_FRAMES,NULL)==CORE_EQ_OK);
    }
    assert(!a.fading && !a.active.plan.mask);
    assert(f[CORE_EQ_MAX_FRAMES-1].l==0.1f && f[CORE_EQ_MAX_FRAMES-1].r==-0.1f);

    /* Overlapping boost is measured, not hidden by clipping. */
    core_eq_init(&eq);
    v=(core_custom_eq_view_t){1,{16,16,16},{1000,1000,1000}};
    assert(core_eq_prepare(&v,&policy,&p) && p.mask==7);
    assert(core_eq_request(&eq,&p));
    unsigned over=0;
    float peak=0;
    for(unsigned j=0;j<8192;j+=CORE_EQ_MAX_FRAMES) {
        for(unsigned i=0;i<CORE_EQ_MAX_FRAMES;i++)
            f[i]=(core_eq_frame_t){0.05f*(float)sin(2*PI*1000*(j+i)/CORE_EQ_RATE_HZ),0};
        assert(core_eq_process(&eq,f,CORE_EQ_MAX_FRAMES,&r)==CORE_EQ_OK);
        over+=r.over_full_scale;
        if(r.peak>peak) peak=r.peak;
    }
    printf("Overlapping boost: peak %.3f, over-full-scale samples %u\n",peak,over);
    assert(peak>10 && over>0);

    const float faults[]={NAN,INFINITY,-INFINITY,1.001f,-1.001f};
    for(unsigned i=0;i<sizeof faults/sizeof faults[0];i++) {
        core_eq_init(&eq);
        f[0]=(core_eq_frame_t){0.5f,-0.5f};f[1]=(core_eq_frame_t){0.0f,faults[i]};
        assert(core_eq_process(&eq,f,2,&r)==CORE_EQ_FAULT);
        assert(eq.faulted && !r.peak && !r.over_full_scale);
        assert(!f[0].l && !f[0].r && !f[1].l && !f[1].r);
        f[0]=(core_eq_frame_t){0.1f,0.1f};
        assert(core_eq_process(&eq,f,1,&r)==CORE_EQ_FAULT && !f[0].l && !f[0].r);
        assert(!core_eq_request(&eq,&p));
    }
    core_eq_init(&eq);
    eq.active.plan=p;
    eq.active.delay[0][0].z1=NAN;
    f[0]=(core_eq_frame_t){0.1f,0.1f};
    assert(core_eq_process(&eq,f,1,&r)==CORE_EQ_FAULT);
    assert(eq.faulted && !f[0].l && !f[0].r);
    puts("Core stereo diagnostic EQ tests passed");
    return 0;
}
