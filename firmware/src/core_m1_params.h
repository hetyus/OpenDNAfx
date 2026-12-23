#pragma once
#include "core_m1_stream.h"

/* Offline observation of the four cross-checked Core parameter groups.
 * No effect dispatch, unit conversion, hardware access or preset activation.
 * Foreground-owned diagnostic state, not a thread-safe audio snapshot. */
#define CORE_PARAM_GROUPS 4u
#define CORE_PARAM_SLOTS 10u
typedef struct {
    uint16_t raw[CORE_PARAM_SLOTS]; /* indices: wire sub-ID minus 0x81 */
    uint16_t seen;                 /* bit i: raw[i] was observed */
    uint16_t selector_wire;        /* last enabled 0x81 value; NOT a slot index */
    uint8_t enabled;               /* meaningful only when bit 0 in seen */
    uint8_t selector_seen;          /* may be unknown even after disable */
} core_param_group_t;
typedef struct {
    core_param_group_t group[CORE_PARAM_GROUPS]; /* F3,F4,F5,F6 */
    uint8_t faulted;
} core_params_t;
typedef enum {
    CORE_PARAMS_IGNORED, CORE_PARAMS_RECORDED, CORE_PARAMS_FAULT
} core_params_result_t;

/* Only for a fresh, externally established session boundary. Zero is
 * storage initialization, not an asserted factory default. */
void core_params_init(core_params_t *s);
/* Consume a framer result (only HEADER uses event). On transport/parser
 * fault caller MUST deliver FAULT, even if no complete event was emitted.
 * A fault invalidates all observations until a verified fresh session.
 * Every supported header is re-decoded; inconsistent event metadata faults.
 * Other groups, unsupported sub-IDs and bulk events do not change state. */
core_params_result_t core_params_observe(core_params_t *s,
    core_stream_result_t result, const core_stream_event_t *event);
