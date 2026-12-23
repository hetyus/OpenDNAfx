#include "core_m1_sai.h"
#include "rt1052.h"

#if !defined(CORE_M1_COMPILE_ONLY) && !defined(CORE_M1_HOST_TEST)
#error "Core SAI diagnostic is compile-only or host-test only"
#endif

#define SAI_CSR_FWF (1u << 17)
#define CORE_SAI_NVIC_ICER1 0xe000e184u

static const uint32_t bases[2] = {SAI1_BASE, SAI2_BASE};

int core_sai_fifo_level(uint32_t fr)
{
    uint32_t level = ((fr >> 16) - fr) & 63u;
    return level <= CORE_SAI_FIFO_DEPTH ? (int)level : -1;
}

static uint32_t rd(core_sai_diag_t *s, unsigned port, uint32_t offset)
{
    return s->read(s->ctx, bases[port] + offset);
}
static void wr(core_sai_diag_t *s, unsigned port, uint32_t offset, uint32_t value)
{
    s->write(s->ctx, bases[port] + offset, value);
}

static core_sai_result_t stop(core_sai_diag_t *s, core_sai_result_t why)
{
    s->armed = 0;
    s->fault = why;
    /* IRQ 56/57. W1C ICER: leave all other IRQs alone. This is NOT a
     * hardware mute or clock shutdown; upstream must keep codec muted. */
    s->write(s->ctx, CORE_SAI_NVIC_ICER1, (1u << 24) | (1u << 25));
    return why;
}

static core_sai_result_t sample_flags(core_sai_diag_t *s)
{
    for (unsigned p = 0; p < 2; ++p) {
        s->last_tcsr[p] = rd(s,p,SAI_TCSR);
        s->last_rcsr[p] = rd(s,p,SAI_RCSR);
    }
    uint32_t flags = s->last_tcsr[0] | s->last_rcsr[0] |
                     s->last_tcsr[1] | s->last_rcsr[1];
    if (flags & SAI_CSR_SEF) return stop(s, CORE_SAI_SYNC_ERROR);
    if (flags & SAI_CSR_FEF) return stop(s, CORE_SAI_FIFO_ERROR);
    return CORE_SAI_OK;
}

static void capture(core_sai_diag_t *s, unsigned port, unsigned slot)
{
    uint32_t v = rd(s,port,SAI_RDR0);
    uint32_t mag = (v & 0x80000000u) ? 0u - v : v;
    s->raw_last[port][slot] = v;
    if (mag > s->peak[port][slot]) s->peak[port][slot] = mag;
}

core_sai_result_t core_sai_service_capture(core_sai_diag_t *s,unsigned index,
    core_sai_capture_batch_t *batch)
{
    if (batch) batch->count=0;
    if (!s || !s->read || !s->write || index > 1) return CORE_SAI_BAD_ARG;
    if (!s->armed || s->fault != CORE_SAI_OK) return CORE_SAI_DISABLED;
    if (index == 0) ++s->leader_irqs; else ++s->peer_irqs;
    core_sai_result_t e = sample_flags(s);
    if (e) return e;
    if (index == 1) {
        /* Stock peer handler does not pump audio. Diagnostic configuration
         * must disable peer warning/request IRQs; if one fires, fail closed. */
        const uint32_t warn = SAI_CSR_FWF | (1u << 9);
        const uint32_t req = SAI_CSR_FRF | SAI_CSR_FRIE;
        uint32_t t = s->last_tcsr[1], r = s->last_rcsr[1];
        if ((t & warn)==warn || (r & warn)==warn ||
            (t & req)==req || (r & req)==req)
            return stop(s, CORE_SAI_PEER_IRQ);
        return CORE_SAI_OK;
    }

    int tx[2], rx[2];
    for (unsigned p = 0; p < 2; ++p) {
        tx[p] = core_sai_fifo_level(rd(s,p,SAI_TFR0));
        rx[p] = core_sai_fifo_level(rd(s,p,SAI_RFR0));
        if (tx[p] < 0 || rx[p] < 0) return stop(s, CORE_SAI_POINTER_ERROR);
    }

    /* Shared TX service. Send identical stereo silence to both endpoints;
     * do not fill just one if the peer has no room. At most one pair per
     * warning/request, matching the leader-owned pair structure, not the
     * factory effect algorithm. */
    if (s->last_tcsr[0] & (SAI_CSR_FWF | SAI_CSR_FRF)) {
        if (tx[0] > (int)CORE_SAI_FIFO_DEPTH-2 ||
            tx[1] > (int)CORE_SAI_FIFO_DEPTH-2)
            return stop(s,CORE_SAI_TX_STARVED);
        for (unsigned p = 0; p < 2; ++p) {
            wr(s,p,SAI_TDR0,0);
            wr(s,p,SAI_TDR0,0);
        }
        ++s->tx_pairs;
    }

    /* Both ports must have a complete pair. Do not consume a single word,
     * and do not infer temporal alignment merely from equal FIFO counts. */
    if (rx[0] != rx[1]) ++s->rx_skew;
    unsigned pairs = (unsigned)(rx[0]<rx[1]?rx[0]:rx[1])/2u;
    if (pairs > CORE_SAI_CAPTURE_LIMIT) pairs = CORE_SAI_CAPTURE_LIMIT;
    if (!pairs && ((s->last_rcsr[0] | s->last_rcsr[1]) & SAI_CSR_FWF))
        return stop(s,CORE_SAI_RX_STARVED);
    for (unsigned i = 0; i < pairs; ++i) {
        for (unsigned p = 0; p < 2; ++p) {
            capture(s,p,0);
            capture(s,p,1);
            if (batch) {
                batch->raw[i][p][0]=s->raw_last[p][0];
                batch->raw[i][p][1]=s->raw_last[p][1];
            }
        }
        ++s->rx_pairs;
    }
    e=sample_flags(s);
    if (!e && batch) batch->count=pairs;
    return e;
}

core_sai_result_t core_sai_service(core_sai_diag_t *s,unsigned index)
{
    return core_sai_service_capture(s,index,0);
}

void core_sai_abort(core_sai_diag_t *s)
{
    if (s && s->armed && s->write) {
        (void)stop(s,s->fault==CORE_SAI_OK?CORE_SAI_EXTERNAL:s->fault);
    }
}
