#include "core_m1_irq_runtime.h"
#include "core_m1_supervisor.h"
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
_Alignas(32) core_sai_bridge_t core_budget_sai_bridge;
_Alignas(32) core_supervisor_t core_budget_supervisor;
_Alignas(32) core_irq_runtime_t core_budget_irq_runtime;
_Alignas(32) core_i2c_t core_budget_i2c;
_Alignas(32) core_codec_conditions_t core_budget_codec_conditions;
_Alignas(32) core_audio_sai_snapshot_t core_budget_sai_snapshot;

_Static_assert(sizeof(core_budget_session)+sizeof(core_budget_blocks)+
    sizeof(core_budget_sai_bridge)+
    sizeof(core_budget_supervisor)+sizeof(core_budget_irq_runtime)+
    sizeof(core_budget_i2c)+sizeof(core_budget_codec_conditions)+
    sizeof(core_budget_sai_snapshot)+8u*31u<=16384u,
    "CPU-side diagnostic state exceeds provisional 16 KiB reservation");
