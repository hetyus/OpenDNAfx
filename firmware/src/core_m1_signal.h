#pragma once
#include "core_m1_eq.h"

/* Standalone three-stage diagnostic audio path, not wired to hardware.
 * All time/level laws below are explicit replacement design policies.
 * No factory acoustical scaling is inferred from 0..100 UI values. */
#define CORE_SIGNAL_RATE_HZ CORE_EQ_RATE_HZ
#define CORE_SIGNAL_MAX_FRAMES CORE_EQ_MAX_FRAMES
#define CORE_SIGNAL_ARM_FRAMES 512u

typedef struct {
    float threshold_min_db, threshold_max_db; /* -100..-6 dBFS, increasing */
    float attack_min_ms, attack_max_ms;       /* 0.25..100 ms, increasing */
    float release_min_ms, release_max_ms;     /* 1..2000 ms, increasing */
    float detector_release_ms;               /* 5..100 ms */
    float hysteresis_db;                      /* 1..12 dB */
    float closed_gain;                        /* 0..0.1 */
} core_gate_policy_t;

typedef struct {
    float trim;                  /* linear 0..1, not factory master mapping */
    float ceiling;               /* 0.1..0.95 normalized digital peak */
    float release_ms;            /* 10..1000 ms, one time constant */
} core_output_policy_t;

typedef struct {
    core_gate_policy_t gate;
    core_eq_policy_t eq;
    core_output_policy_t output;
} core_signal_policy_t;

typedef struct {
    float open_threshold, close_threshold, attack_alpha, release_alpha;
    float detector_decay, closed_gain;
    uint8_t enabled;
} core_gate_plan_t;
typedef struct { float trim, ceiling, release_alpha; } core_output_plan_t;
typedef struct {
    core_gate_plan_t gate;
    core_eq_plan_t eq;
    core_output_plan_t output;
} core_signal_plan_t;

/* Prepare only from a serialized raw observation. Enabled F5 must be
 * selector 3 (Attack, Release, Threshold), enabled F6 selector 4 (Custom).
 * Explicitly observed off permits bypass even if prior type is unknown.
 * Other enabled types, unseen or malformed required fields and transport
 * faults fail closed at preparation; out unchanged. Policy is mandatory. */
int core_signal_prepare(const core_params_t *s, const core_signal_policy_t *policy,
    core_signal_plan_t *out);

typedef struct {
    core_eq_t eq;
    core_gate_plan_t gate;
    core_output_plan_t output;
    float detector, gate_gain, limiter_gain;
    unsigned arm_pos;
    uint8_t configured, armed, faulted, gate_open;
} core_signal_t;

typedef struct {
    float gate_gain, detector, eq_peak, pre_limit_peak, output_peak, limiter_gain;
    unsigned limited_frames; /* peak limiter actively reducing gain */
    unsigned over_ceiling_frames; /* pre-limiter sample peak > ceiling */
} core_signal_report_t;

typedef enum {
    CORE_SIGNAL_OK, CORE_SIGNAL_MUTED, CORE_SIGNAL_ARGUMENT, CORE_SIGNAL_FAULT
} core_signal_result_t;

/* All runtime calls are serialized, one audio owner. Init while quiesced
 * starts MUTED. No foreground/ISR mailbox, register or codec access. */
void core_signal_init(core_signal_t *s);
/* Apply complete prepared plan at a block boundary. Invalid plan or a different
 * busy EQ transition rejects the entire update; existing state unchanged.
 * Caller must explicitly fault on receive loss or unusable new preset; a failed
 * prepare/request does NOT revoke a previous plan automatically. */
int core_signal_request(core_signal_t *s, const core_signal_plan_t *plan);
/* Offline simulation only: explicit successful plan followed by arm. Fades
 * from silence over 512 frames. Not permission to unmute a physical codec. */
int core_signal_arm(core_signal_t *s);
/* Invalidate current configuration on a known receiver/clock/audio fault.
 * No rearm until a verified fresh session and quiesced init. */
void core_signal_fault(core_signal_t *s);
/* In-place stereo, finite normalized input, 1..64 frames; output is bounded
 * in sample peak, not true peak, and NOT an analog safety guarantee.
 * Unarmed/faulted output silence. Invalid pointer/size: no mutation.
 * Separate valid caller-owned state, frame buffer and optional report. */
core_signal_result_t core_signal_process(core_signal_t *s, core_eq_frame_t *frames,
    unsigned n, core_signal_report_t *report);
