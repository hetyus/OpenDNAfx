#include <assert.h>
#include <stdio.h>
#include "core_m1_controls.h"

static void record(core_params_t *s, uint8_t b, uint8_t sub, uint16_t v)
{
    core_stream_event_t e = { .header = {
        b, sub, (uint8_t)(v >> 14), (uint8_t)(v >> 7), (uint8_t)(v & 127)
    }};
    e.frame = core_m1_decode(e.header);
    assert(e.frame.value == v);
    assert(core_params_observe(s, CORE_STREAM_HEADER, &e) == CORE_PARAMS_RECORDED);
}

int main(void)
{
    core_params_t s;
    core_control_report_t r;
    core_control_domain_t d;
    static const uint16_t max[][10] = {
        {65,100,100,100,100,100,100},
        {36,4,9,100,100,1,1},
        {3,100,100,100},
        {4,32,32,32,32,32,32,18000,18000,18000}
    };
    const unsigned counts[] = {7,7,4,10};
    core_params_init(&s);
    unsigned total=0;
    for (unsigned b=0; b<4; ++b) {
        uint8_t block = (uint8_t)(0xf3+b);
        assert(core_control_report(&s, block, &r));
        assert(r.missing == (1u<<counts[b])-1 && !r.outside_import);
        for (unsigned n=0; n<128; ++n) {
            uint8_t sub=(uint8_t)(0x80+n);
            int supported=n>=1 && n<=counts[b];
            assert(core_control_domain(block,sub,&d)==supported);
            if (!supported) continue;
            ++total;
            assert(d.import_max==max[b][n-1]);
            assert(d.panel_min==(b==3 && sub>=0x88 ? 60 : 0));
            record(&s,block,sub,d.import_max);
            assert(core_control_report(&s,block,&r) && !r.outside_import);
            record(&s,block,sub,(uint16_t)(d.import_max+1));
            assert(core_control_report(&s,block,&r) && r.outside_import==(1u<<(n-1)));
            record(&s,block,sub,d.import_max);
        }
        assert(core_control_report(&s,block,&r));
        assert(!r.missing && !r.outside_import && !r.retained_selector_invalid);
    }
    assert(total==28);
    assert(!core_control_domain(0xf4,0xe1,&d));
    assert(!core_control_domain(0xf7,0x81,&d));
    assert(!core_control_domain(0xf3,0x81,NULL));

    core_amp_view_t a;
    core_params_init(&s);
    assert(!core_control_amp_view(&s,&a));
    record(&s,0xf3,0x81,0);
    for (unsigned n=1;n<7;n++) record(&s,0xf3,(uint8_t)(0x81+n),(uint16_t)(n*10));
    assert(core_control_amp_view(&s,&a) && !a.enabled && !a.type_known);
    record(&s,0xf3,0x81,65);
    assert(core_control_amp_view(&s,&a) && a.enabled && a.type_known && a.type_index==64);
    assert(a.gain==10 && a.bass==20 && a.mid==30 && a.treble==40 && a.presence==50 && a.master==60);
    assert(a.gain_fraction>0.0999f && a.gain_fraction<0.1001f);
    assert(a.master_fraction>0.5999f && a.master_fraction<0.6001f);
    /* Synthetic full sweeps for the typed AMP fields; physical
     * panel sweeps currently confirm Gain and Bass, not every field. */
    for (unsigned field=0; field<6; ++field) {
        uint16_t expected[6] = {10,20,30,40,50,60};
        for (unsigned n=0; n<6; ++n)
            record(&s,0xf3,(uint8_t)(0x82+n),expected[n]);
        for (unsigned direction=0; direction<2; ++direction) {
            for (unsigned i=0; i<=100; ++i) {
                uint16_t value = (uint16_t)(direction ? 100-i : i);
                expected[field]=value;
                record(&s,0xf3,(uint8_t)(0x82+field),value);
                assert(core_control_report(&s,0xf3,&r));
                assert(!r.missing && !r.outside_import && !r.below_panel_min && !r.retained_selector_invalid);
                assert(core_control_amp_view(&s,&a) && a.enabled && a.type_known && a.type_index==64);
                const uint8_t actual[6] = {a.gain,a.bass,a.mid,a.treble,a.presence,a.master};
                for (unsigned n=0; n<6; ++n) {
                    assert(s.group[0].raw[1+n]==expected[n]);
                    assert(actual[n]==expected[n]);
                }
                float gain=(float)expected[0]/100.0f;
                float master=(float)expected[5]/100.0f;
                assert(a.gain_fraction>gain-0.00001f && a.gain_fraction<gain+0.00001f);
                assert(a.master_fraction>master-0.00001f && a.master_fraction<master+0.00001f);
            }
        }
    }
    record(&s,0xf3,0x81,0);
    assert(core_control_amp_view(&s,&a) && !a.enabled && a.type_known && a.type_index==64);
    record(&s,0xf3,0x81,128); /* DSP disable, outside MCU selector envelope */
    assert(!core_control_amp_view(&s,&a));
    record(&s,0xf3,0x81,66);
    record(&s,0xf3,0x81,0);
    assert(core_control_report(&s,0xf3,&r) && r.retained_selector_invalid);
    assert(core_control_amp_view(&s,&a) && !a.enabled && !a.type_known);
    record(&s,0xf3,0x82,101);
    a.gain=123;
    assert(!core_control_amp_view(&s,&a) && a.gain==123);
    assert(s.group[0].raw[1]==101); /* no silent clamp */

    assert(core_control_gate_role(0,0x82)==CORE_GATE_UNKNOWN);
    assert(core_control_gate_role(4,0x82)==CORE_GATE_UNKNOWN);
    assert(core_control_gate_role(3,0x81)==CORE_GATE_UNKNOWN);
    assert(core_control_gate_role(1,0x82)==CORE_GATE_THRESHOLD);
    assert(core_control_gate_role(2,0x82)==CORE_GATE_SENSITIVITY);
    for (unsigned i=1;i<=2;++i) {
        assert(core_control_gate_role((uint16_t)i,0x83)==CORE_GATE_NOT_EXPOSED);
        assert(core_control_gate_role((uint16_t)i,0x84)==CORE_GATE_NOT_EXPOSED);
    }
    assert(core_control_gate_role(3,0x82)==CORE_GATE_ATTACK);
    assert(core_control_gate_role(3,0x83)==CORE_GATE_RELEASE);
    assert(core_control_gate_role(3,0x84)==CORE_GATE_THRESHOLD);

    core_custom_eq_view_t e;
    core_params_init(&s);
    record(&s,0xf6,0x81,4);
    record(&s,0xf6,0x82,0);
    record(&s,0xf6,0x84,16);
    record(&s,0xf6,0x86,32);
    record(&s,0xf6,0x88,60);
    record(&s,0xf6,0x89,1000);
    assert(!core_control_custom_eq_view(&s,&e));
    record(&s,0xf6,0x8a,18000);
    assert(core_control_custom_eq_view(&s,&e) && e.enabled);
    assert(e.gain_display[0]==-16 && e.gain_display[1]==0 && e.gain_display[2]==16);
    assert(e.frequency_hz[0]==60 && e.frequency_hz[1]==1000 && e.frequency_hz[2]==18000);
    record(&s,0xf6,0x88,59);
    assert(core_control_report(&s,0xf6,&r) && r.below_panel_min==(1u<<7) && !r.outside_import);
    assert(!core_control_custom_eq_view(&s,&e));
    record(&s,0xf6,0x88,60);
    record(&s,0xf6,0x8a,18001);
    assert(!core_control_custom_eq_view(&s,&e));
    record(&s,0xf6,0x8a,18000);
    record(&s,0xf6,0x81,0);
    assert(core_control_custom_eq_view(&s,&e) && !e.enabled);
    record(&s,0xf6,0x81,3);
    assert(!core_control_custom_eq_view(&s,&e));
    assert(core_params_observe(&s,CORE_STREAM_FAULT,NULL)==CORE_PARAMS_FAULT);
    r.missing=1234;
    assert(!core_control_report(&s,0xf6,&r) && r.missing==1234);
    assert(!core_control_amp_view(&s,&a) && !core_control_custom_eq_view(&s,&e));
    puts("Core control-domain and typed-view tests passed");
    return 0;
}
