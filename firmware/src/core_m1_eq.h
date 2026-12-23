#pragma once
#include "core_m1_controls.h"

/* Standalone, normalized-float, stereo diagnostic EQ at the Core's nominal
 * 44.1 kHz. No board/SAI/DAC integration or stock coefficient tables. */
#define CORE_EQ_RATE_HZ 44100u
#define CORE_EQ_BANDS 3u
#define CORE_EQ_MAX_FRAMES 64u
#define CORE_EQ_FADE_FRAMES 512u

typedef struct {
    float db_per_step; /* explicit experimental mapping, (0,1] dB/UI step */
    float q;           /* explicit experimental bandwidth, [0.5,2] */
} core_eq_policy_t;
typedef struct { float b0,b1,b2,a1,a2; } core_eq_coeff_t;
typedef struct {
    core_eq_coeff_t band[CORE_EQ_BANDS];
    uint8_t mask; /* active nonzero-gain sections; 0 = unity */
} core_eq_plan_t;

/* Coefficient generation, not audio-context work. Fully validates view and
 * policy, even for bypass. No output modification on failure. */
int core_eq_prepare(const core_custom_eq_view_t *view, const core_eq_policy_t *policy,
    core_eq_plan_t *out);
int core_eq_prepare_from_params(const core_params_t *s, const core_eq_policy_t *policy,
    core_eq_plan_t *out);

typedef struct { float l,r; } core_eq_frame_t;
typedef struct { float z1,z2; } core_eq_delay_t;
typedef struct {
    core_eq_plan_t plan;
    core_eq_delay_t delay[2][CORE_EQ_BANDS];
} core_eq_bank_t;
typedef struct {
    core_eq_bank_t active, pending;
    unsigned fade_pos;
    uint8_t fading, faulted;
} core_eq_t;
typedef struct {
    float peak; /* pre-saturation output peak */
    unsigned over_full_scale; /* count of individual channel samples >1 abs */
} core_eq_report_t;
typedef enum { CORE_EQ_OK, CORE_EQ_ARGUMENT, CORE_EQ_FAULT } core_eq_result_t;

/* All runtime calls are serialized, audio-context owned. No ISR/foreground
 * synchronization provided. Only init/reset while quiesced; starts unity. */
void core_eq_init(core_eq_t *eq);
/* Apply a prepared finite/stable plan at a block boundary. An identical
 * target is a no-op; a different request during fade is rejected (not queued).
 * A new plan gets independent zeroed delays; linear crossfade over 512 frames.
 * Does not promise click-free transitions or match factory smoothing. */
int core_eq_request(core_eq_t *eq, const core_eq_plan_t *plan);
/* In-place stereo, 1..64 frames. Input must be finite normalized [-1,1].
 * Output remains float (unclipped) for headroom measurement, NEVER send it
 * directly to a DAC. On nonfinite/out-of-contract input or nonfinite output,
 * zero whole block and latch fault; subsequent valid-size calls return silence
 * until quiesced init. Bad pointer/size: no buffer access or state change.
 * report is optional, zero on fault; no write on argument error. Frame array,
 * report and state must be separate, caller-owned valid objects. */
core_eq_result_t core_eq_process(core_eq_t *eq, core_eq_frame_t *frames,
    unsigned n, core_eq_report_t *report);
