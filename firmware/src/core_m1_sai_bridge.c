#include "core_m1_sai_bridge.h"
#include <limits.h>

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core SAI bridge is compile-only or host-test only"
#endif

static int verified(const core_sai_bridge_conditions_t *c)
{
    return c && c->external_mute_verified && c->exclusive_owner_verified &&
        c->clocks_verified && c->frame_alignment_verified;
}
static core_sai_bridge_result_t fail(core_sai_bridge_t *b,core_sai_bridge_result_t e)
{
    if (b) {
        if (!b->error) b->error=e;
        b->used=0;
        /* Fault software independently of the hardware callback. Preserve
         * a block/session failure if it was already detected. */
        if (b->blocks && !core_blocks_error(b->blocks))
            core_blocks_external_fault(b->blocks);
        core_sai_abort(&b->sai);
        return b->error;
    }
    return e;
}

int core_sai_bridge_init(core_sai_bridge_t *b,core_blocks_t *blocks,
    core_sai_read_t read,core_sai_write_t write,void *ctx)
{
    if (!b) return 0;
    b->sai=(core_sai_diag_t){0};
    b->seq=b->blocks_delivered=0;
    b->used=0;
    b->error=CORE_SAI_BRIDGE_OK;
    b->cycles=0;
    b->cycle_ctx=0;
    b->irq_meter=(core_timing_meter_t){0};
    /* No need to initialize capture/discard payload: capture is filled
     * completely before exchange, and exchange writes all discard words. */
    b->blocks=blocks;
    b->sai.read=read;
    b->sai.write=write;
    b->sai.ctx=ctx;
    if (!blocks || !read || !write) {
        fail(b,CORE_SAI_BRIDGE_ARGUMENT);
        return 0;
    }
    if (core_blocks_error(blocks) || blocks->primed ||
        atomic_load_explicit(&blocks->rx_ready,memory_order_acquire) ||
        atomic_load_explicit(&blocks->tx_ready,memory_order_acquire)) {
        fail(b,CORE_SAI_BRIDGE_BLOCK_FAULT);
        return 0;
    }
    b->seq=blocks->next_seq;
    return 1;
}

int core_sai_bridge_enable_timing(core_sai_bridge_t *b,uint32_t limit,
    core_timing_read_t read,void *ctx)
{
    if (!b || b->error) return 0;
    if (b->sai.armed || b->cycles || !read ||
        !core_timing_meter_init(&b->irq_meter,limit)) {
        fail(b,CORE_SAI_BRIDGE_TIMING);
        return 0;
    }
    b->cycles=read;
    b->cycle_ctx=ctx;
    return 1;
}

int core_sai_bridge_arm(core_sai_bridge_t *b,const core_sai_bridge_conditions_t *c)
{
    if (!b || b->error) return 0;
    if (!b->blocks || !b->sai.read || !b->sai.write || b->sai.armed ||
        !verified(c)) {
        fail(b,CORE_SAI_BRIDGE_PRECONDITION);
        return 0;
    }
    if (core_blocks_error(b->blocks) || b->blocks->primed) {
        fail(b,CORE_SAI_BRIDGE_BLOCK_FAULT);
        return 0;
    }
    b->sai.armed=1;
    return 1;
}

static int32_t signed_word(uint32_t raw)
{
    /* Explicit two's-complement interpretation, including 0x80000000.
     * Avoid implementation-defined out-of-range unsigned-to-signed cast. */
    return raw<=INT32_MAX?(int32_t)raw:-1-(int32_t)(UINT32_MAX-raw);
}

core_sai_bridge_result_t core_sai_bridge_irq(core_sai_bridge_t *b,unsigned index,
    const core_sai_bridge_conditions_t *c)
{
    if (!b) return CORE_SAI_BRIDGE_ARGUMENT;
    if (b->error) return b->error;
    if (!b->sai.armed) return CORE_SAI_BRIDGE_NOT_ARMED;
    if (index>1) return fail(b,CORE_SAI_BRIDGE_ARGUMENT);
    if (!verified(c)) return fail(b,CORE_SAI_BRIDGE_PRECONDITION);
    if (core_blocks_error(b->blocks)) return fail(b,CORE_SAI_BRIDGE_BLOCK_FAULT);

    uint32_t start=b->cycles?b->cycles(b->cycle_ctx):0u;
    core_sai_capture_batch_t batch;
    core_sai_result_t e=core_sai_service_capture(&b->sai,index,&batch);
    if (e!=CORE_SAI_OK) return fail(b,CORE_SAI_BRIDGE_SAI_FAULT);
    if (core_blocks_error(b->blocks)) return fail(b,CORE_SAI_BRIDGE_BLOCK_FAULT);

    /* A batch is returned only after the final FIFO/sync flag check;
     * retain all returned frames, including a tail after a block boundary. */
    for (unsigned i=0;i<batch.count;++i) {
        for (unsigned p=0;p<2;++p) for (unsigned k=0;k<2;++k)
            b->capture.frame[b->used].sai[p][k]=signed_word(batch.raw[i][p][k]);
        if (++b->used==CORE_BLOCK_FRAMES) {
            if (core_blocks_exchange(b->blocks,b->seq,&b->capture,&b->discard)==CORE_BLOCK_FAULT)
                return fail(b,CORE_SAI_BRIDGE_BLOCK_FAULT);
            ++b->seq;
            ++b->blocks_delivered;
            b->used=0;
        }
    }
    if (b->cycles && core_timing_record(&b->irq_meter,start,
        b->cycles(b->cycle_ctx))!=CORE_TIMING_OK)
        return fail(b,CORE_SAI_BRIDGE_TIMING);
    if (core_blocks_error(b->blocks)) return fail(b,CORE_SAI_BRIDGE_BLOCK_FAULT);
    return CORE_SAI_BRIDGE_OK;
}

int core_sai_bridge_snapshot(const core_sai_bridge_t *b,
    const core_sai_bridge_conditions_t *c,uint32_t observed_ms,
    core_audio_sai_snapshot_t *out)
{
    if (!b || !c || !out) return 0;
    core_sai_result_t reason=b->sai.fault;
    if (reason==CORE_SAI_OK && (b->error || core_blocks_error(b->blocks)))
        reason=CORE_SAI_EXTERNAL;
    *out=(core_audio_sai_snapshot_t){
        .armed=b->sai.armed,
        .exclusive_owner_verified=c->exclusive_owner_verified,
        .frame_alignment_verified=c->frame_alignment_verified,
        .fault=reason,.observed_ms=observed_ms,
        .tx_pairs=b->sai.tx_pairs,.rx_pairs=b->sai.rx_pairs};
    return 1;
}

void core_sai_bridge_abort(core_sai_bridge_t *b)
{
    (void)fail(b,CORE_SAI_BRIDGE_EXTERNAL);
}
