#pragma once
#include "core_m1_params.h"

/* Typed, offline views; none of these functions changes the audio engine.
 * Import bounds are the observed stock MCU unsigned validation envelope,
 * not DSP safety bounds or proof every value is reachable on the panel. */
typedef struct {
    uint16_t import_max;
    uint16_t panel_min; /* separately demonstrated positive minimum, else 0 */
} core_control_domain_t;
int core_control_domain(uint8_t block, uint8_t sub, core_control_domain_t *out);

typedef struct {
    uint16_t missing;          /* bit n = wire sub-ID 0x81+n */
    uint16_t outside_import;   /* observed raw value > import_max */
    uint16_t below_panel_min;  /* e.g. EQ frequency 0..59, NOT import rejection */
    uint8_t retained_selector_invalid;
} core_control_report_t;
/* Return 0 on invalid arguments or faulted observation; out unchanged.
 * A clear report is not permission to change audio or activate a preset. */
int core_control_report(const core_params_t *s, uint8_t block,
    core_control_report_t *out);

typedef struct {
    uint8_t enabled, type_known, type_index; /* UI model index; not a profile slot */
    uint8_t gain, bass, mid, treble, presence, master; /* UI values 0..100 */
    float gain_fraction, master_fraction; /* observed DSP pre-conversion, NOT linear audio gain */
} core_amp_view_t;
/* Requires all seven current fields in the import envelope. A disabled
 * group may have unknown type. Never infer a model from a disable frame. */
int core_control_amp_view(const core_params_t *s, core_amp_view_t *out);

typedef enum {
    CORE_GATE_UNKNOWN, CORE_GATE_NOT_EXPOSED, CORE_GATE_THRESHOLD,
    CORE_GATE_SENSITIVITY, CORE_GATE_ATTACK, CORE_GATE_RELEASE
} core_gate_role_t;
/* Wire selector 1 = type 0, etc.; 0/invalid yields UNKNOWN.
 * Roles report stock UI labels, not dB/ms conversion. */
core_gate_role_t core_control_gate_role(uint16_t selector_wire, uint8_t sub);

typedef struct {
    uint8_t enabled;
    int8_t gain_display[3]; /* centered -16..+16 UI values; no dB assertion */
    uint16_t frequency_hz[3];
} core_custom_eq_view_t;
/* Only type 4 (wire selector), only its three gain and three frequency
 * fields plus 0x81, no guessed band Q or coefficients. Requires observed
 * type, valid current 0x81 and panel-range frequencies, including if off. */
int core_control_custom_eq_view(const core_params_t *s, core_custom_eq_view_t *out);
