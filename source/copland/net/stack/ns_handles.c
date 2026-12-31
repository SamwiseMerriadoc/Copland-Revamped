/* ns_handles.c -- handle table, receive rings, quota, synchronous event queue, invariants. */
#include <string.h>

#include "lwip/opt.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "ns_priv.h"

unsigned nsh_index(const ns_t *ns, const ns_handle *h)
{
    return (unsigned)(h - ns->h);
}

unsigned nsh_quota(unsigned kind)
{
    /* owner quota = half the pool of the protocol (lowmem: 4/2 = 2, default 8/2 = 4); at least 1 */
    unsigned q = (kind == NS_KIND_UDP) ? (unsigned)MEMP_NUM_UDP_PCB / 2u : (unsigned)MEMP_NUM_TCP_PCB / 2u;
#ifdef NS_OWNER_QUOTA_TCP
    /* Open Transport module (ROUND 3): every stream of the module has the SAME owner (OT gives a module no client identity), so a quota of half the pool would
     * limit the whole machine to 4 TCP endpoints; the build states the real bound (the lwIP pools: they answer ERR_MEM when full) */
    if (kind != NS_KIND_UDP) q = (unsigned)NS_OWNER_QUOTA_TCP;
#endif
#ifdef NS_OWNER_QUOTA_UDP
    if (kind == NS_KIND_UDP) q = (unsigned)NS_OWNER_QUOTA_UDP;
#endif
    return q ? q : 1u;
}

unsigned ns_owner_count(const ns_t *ns, uint32_t owner, unsigned kind)
{
    unsigned i, n = 0;
    for (i = 1; i <= NS_MAX_HANDLES; i++) {
        const ns_handle *h = &ns->h[i];
        /* pending / cancelled connections (listener != 0) are bounded by their listener (NS_MAX_PENDING each), not charged to the owner */
        if (h->state != NS_S_FREE && h->listener == 0 && h->owner == owner && (kind == 0 || h->kind == kind))
            n++;
    }
    return n;
}

int nsh_quota_ok(const ns_t *ns, uint32_t owner, unsigned kind)
{
    return ns_owner_count(ns, owner, kind) < nsh_quota(kind);
}

ns_handle *nsh_alloc(ns_t *ns, uint8_t kind, uint32_t owner, uint8_t state)
{
    unsigned i;
    for (i = 1; i <= NS_MAX_HANDLES; i++) {
        ns_handle *h = &ns->h[i];
        if (h->state == NS_S_FREE) {
            uint16_t gen = h->gen;
            memset(h, 0, sizeof *h);
            h->gen = gen;
            h->state = state;
            h->kind = kind;
            h->owner = owner;
            h->slab = NS_NO_SLAB;
            return h;
        }
    }
    return NULL;
}

void nsh_free(ns_t *ns, ns_handle *h)
{
    uint16_t gen = h->gen;
    nsh_slab_put(ns, h);
    memset(h, 0, sizeof *h);
    gen = (uint16_t)(gen + 1u);
    if (gen == 0) gen = 1;
    h->gen = gen;
    h->slab = NS_NO_SLAB;
    h->state = NS_S_FREE;
}

int nsh_slab_get(ns_t *ns, ns_handle *h)
{
    unsigned i;
    if (h->slab != NS_NO_SLAB) return 0;
    for (i = 0; i < NS_RX_SLABS; i++) {
        if (!ns->slab_used[i]) {
            ns->slab_used[i] = 1;
            h->slab = (uint8_t)i;
            h->rx_off = 0; h->rx_len = 0;
            return 0;
        }
    }
    return -1;
}

void nsh_slab_put(ns_t *ns, ns_handle *h)
{
    if (h->slab != NS_NO_SLAB && h->slab < NS_RX_SLABS) ns->slab_used[h->slab] = 0;
    h->slab = NS_NO_SLAB;
    h->rx_off = 0; h->rx_len = 0;
}

uint8_t *nsh_ring(ns_t *ns, ns_handle *h)
{
    return (h->slab < NS_RX_SLABS) ? ns->slab[h->slab] : NULL;
}

void nsh_reset_conn(ns_handle *h)
{
    h->fin_rcvd = h->ordrel_sent = h->disc_sent = h->tx_shut = 0;
    h->ev_n = 0;
    h->rx_off = h->rx_len = 0;
    h->rx_delivered = h->rx_consumed = 0;
    h->ev_end[0] = h->ev_end[1] = 0;
    h->data_events = 0;
    h->tx_granted = h->tx_used = h->credit_sent = 0;
    h->evf = 0;
    h->reason = 0;
}

int nse_push(ns_t *ns, uint16_t type, unsigned hidx, uint16_t gen, uint32_t seq, uint32_t owner,
             uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3)
{
    ns_hdr *e;
    if (ns->evq_n >= NS_EVQ) return -1;
    e = &ns->evq[(ns->evq_head + ns->evq_n) % NS_EVQ];
    memset(e, 0, sizeof *e);
    e->abi = NS_ABI_VERSION;
    e->type = type;
    e->epoch = ns->epoch;
    e->gen = gen;
    e->handle = (uint32_t)hidx;
    e->seq = seq;
    e->owner = owner;
    e->a0 = a0; e->a1 = a1; e->a2 = a2; e->a3 = a3;
    ns->evq_n++;
    return ns_net_check(ns);               /* 101.. : the Ethernet side (ns_eth.c, ns_dns.c, ns_ping.c) */
}

int nse_error(ns_t *ns, unsigned hidx, uint16_t gen, uint32_t seq, uint32_t owner, int err, unsigned reqtype, uint32_t detail)
{
    return nse_push(ns, NS_EV_ERROR, hidx, gen, seq, owner, (uint32_t)err, reqtype, detail, 0);
}

uint32_t nsh_ip_to_u32(const ip_addr_t *a)
{
    return ((uint32_t)ip4_addr1(ip_2_ip4(a)) << 24) | ((uint32_t)ip4_addr2(ip_2_ip4(a)) << 16) |
           ((uint32_t)ip4_addr3(ip_2_ip4(a)) << 8) | (uint32_t)ip4_addr4(ip_2_ip4(a));
}

void nsh_u32_to_ip(ip_addr_t *a, uint32_t v)
{
    IP_ADDR4(a, (v >> 24) & 0xffu, (v >> 16) & 0xffu, (v >> 8) & 0xffu, v & 0xffu);
}

/* ---- invariants ---------------------------------------------------------------------------------------
 *  1 evq_n / head out of range             2 FREE handle holds a pcb, slab, or event flags
 *  3 non-FREE handle with kind not tcp/udp 4 gen == 0
 *  5 slab index invalid or two handles share a slab, or slab_used mismatch
 *  6 rx_len > ring or rx_off >= ring       7 data in ring without a slab
 *  8 ev_n > MAX_INFLIGHT                   9 consumed > delivered (wrapping difference)
 * 10 state needs a pcb and has none        11 PENDING handle without a live listener / listener count mismatch
 * 12 owner over quota                      13 UDP datagram slot inconsistent
 * 14 tx_used > tx_granted (wrapping)       15 pcb back pointer (callback_arg) does not point at this handle
 */
int ns_check(const ns_t *ns)
{
    unsigned i, k;
    unsigned seen[NS_RX_SLABS];
    unsigned pend[NS_MAX_HANDLES + 1u];
    if (ns->evq_n > NS_EVQ || ns->evq_head >= NS_EVQ) return 1;
    memset(seen, 0, sizeof seen);
    memset(pend, 0, sizeof pend);
    for (i = 1; i <= NS_MAX_HANDLES; i++) {
        const ns_handle *h = &ns->h[i];
        if (h->gen == 0) return 4;
        if (h->state == NS_S_FREE) {
            if (h->pcb || h->slab != NS_NO_SLAB || h->evf || h->rx_len) return 2;
            continue;
        }
        if (h->state >= NS_S_COUNT) return 3;
        if (h->kind != NS_KIND_TCP && h->kind != NS_KIND_UDP) return 3;
        if (h->slab != NS_NO_SLAB) {
            if (h->slab >= NS_RX_SLABS) return 5;
            if (!ns->slab_used[h->slab]) return 5;
            if (++seen[h->slab] > 1) return 5;
        }
        if (h->rx_len > NS_RX_RING || h->rx_off >= NS_RX_RING) return 6;
        if (h->rx_len && h->slab == NS_NO_SLAB) return 7;
        if (h->ev_n > NS_MAX_INFLIGHT) return 8;
        if (h->kind == NS_KIND_TCP) {
            if ((int32_t)(h->rx_delivered - h->rx_consumed) < 0) return 9;
            if ((int32_t)(h->tx_granted - h->tx_used) < 0) return 14;
        }
        if (h->kind == NS_KIND_TCP) {
            switch (h->state) {
            case NS_S_BOUND: case NS_S_LISTENING: case NS_S_PENDING: case NS_S_CONNECTING:
            case NS_S_ESTABLISHED: case NS_S_HALF_CLOSED_RX:
                if (!h->pcb) return 10;
                if (((const struct tcp_pcb *)h->pcb)->callback_arg != (void *)h) return 15;
                break;
            case NS_S_HALF_CLOSED_TX: case NS_S_CLOSING:
                /* the pcb is handed back to lwIP as soon as both FINs are known: then there is none */
                if (!h->pcb && !(h->fin_rcvd && h->tx_shut)) return 10;
                if (h->pcb && ((const struct tcp_pcb *)h->pcb)->callback_arg != (void *)h) return 15;
                break;
            case NS_S_IDLE: case NS_S_DEAD:
                if (h->pcb) return 10;
                break;
            default: break;
            }
            if (h->state == NS_S_PENDING || (h->state == NS_S_DEAD && (h->evf & NS_EVF_CANCEL))) {
                const ns_handle *l;
                if (h->listener == 0 || h->listener > NS_MAX_HANDLES) return 11;
                l = &ns->h[h->listener];
                if (l->state != NS_S_LISTENING) return 11;
                pend[h->listener]++;
            }
        } else {
            if (h->state == NS_S_BOUND && !h->pcb) return 10;
            if (h->state == NS_S_BOUND && ((const struct udp_pcb *)h->pcb)->recv_arg != (void *)h) return 15;
            if (h->state == NS_S_IDLE && h->pcb) return 10;
        }
    }
    for (i = 1; i <= NS_MAX_HANDLES; i++) {
        const ns_handle *h = &ns->h[i];
        if (h->state != NS_S_FREE && h->kind == NS_KIND_TCP && h->state == NS_S_LISTENING && h->pend_cnt != pend[i]) return 11;
    }
    for (k = 0; k < NS_RX_SLABS; k++)
        if (ns->slab_used[k] != seen[k]) return 5;
    for (i = 1; i <= NS_MAX_HANDLES; i++) {
        const ns_handle *h = &ns->h[i];
        if (h->state == NS_S_FREE) continue;
        /* the quota is checked whenever a handle is created (OPEN, accept callback) */
        if (ns_owner_count(ns, h->owner, h->kind) > nsh_quota(h->kind)) return 12;
    }
    for (k = 0; k < NS_UDP_DGRAMS; k++) {
        const ns_dgram *d = &ns->dg[k];
        if (!d->used) continue;
        if (d->owner_h == 0 || d->owner_h > NS_MAX_HANDLES || d->len > NS_MAX_PAYLOAD) return 13;
        if (ns->h[d->owner_h].state != NS_S_BOUND || ns->h[d->owner_h].kind != NS_KIND_UDP) return 13;
    }
    return ns_net_check(ns);               /* 101.. : the Ethernet side (ns_eth.c, ns_dns.c, ns_ping.c) */
}
