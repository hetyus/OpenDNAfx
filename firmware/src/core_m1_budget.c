#include "core_m1_blocks.h"
#include "core_m1_audio_diag.h"
#include "core_m1_i2c.h"

#if !defined(CORE_M1_COMPILE_ONLY)
#error "Core reservation belongs only in the nonbootable layout audit"
#endif

/* Budget-only reservation, deliberately not referenced by any runtime.
 * Include the CPU-owned state, simulated boundary buffers, existing muted
 * diagnostics and intentional alignment in the relocatable BSS audit.
 * These are NOT DMA allocations, physical addresses, or a startup image. */
_Alignas(32) core_session_t core_budget_session;
_Alignas(32) core_blocks_t core_budget_blocks;
_Alignas(32) core_block_wire_t core_budget_capture;
_Alignas(32) core_block_wire_t core_budget_playback;
_Alignas(32) core_audio_diag_t core_budget_audio_diag;
_Alignas(32) core_sai_diag_t core_budget_sai_diag;
_Alignas(32) core_i2c_t core_budget_i2c;
_Alignas(32) core_codec_conditions_t core_budget_codec_conditions;
_Alignas(32) core_audio_sai_snapshot_t core_budget_sai_snapshot;

_Static_assert(sizeof(core_budget_session)+sizeof(core_budget_blocks)+
    sizeof(core_budget_capture)+sizeof(core_budget_playback)+
    sizeof(core_budget_audio_diag)+sizeof(core_budget_sai_diag)+
    sizeof(core_budget_i2c)+sizeof(core_budget_codec_conditions)+
    sizeof(core_budget_sai_snapshot)+9u*31u<=16384u,
    "CPU-side diagnostic state exceeds provisional 16 KiB reservation");
