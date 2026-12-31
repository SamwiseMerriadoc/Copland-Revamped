/* ns_core.c -- NetStack lifecycle, message validation and dispatch, event delivery (ns_submit / ns_poll). */
#include <string.h>

#include "lwip/init.h"
#include "lwip/ip.h"
#include "lwip/stats.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/tcp.h"
#include "lwip/sys.h"
#include "lwip/timeouts.h"
#include "net_port.h"
#include "ns_priv.h"

#if !LWIP_HAVE_LOOPIF || !LWIP_NETIF_LOOPBACK
#error "NetStack needs the loop interface: build with -I<this directory> first so its lwipopts.h is used"
#endif
#if NS_MAX_HANDLES > 65000u
#error "NS_MAX_HANDLES too large"
#endif

#define NS_MAGIC 0x4E534C57u

ns_t *ns_g;
static int      g_lwip_up;
static int      g_have_epoch;
static uint16_t g_last_epoch;

/* ---- legality of every request per handle state (bit n = state n) ---- */
#define SB(x) (1u << NS_S_##x)
#define TCP_CONNECTED_STATES (SB(ESTABLISHED) | SB(HALF_CLOSED_TX) | SB(HALF_CLOSED_RX) | SB(CLOSING))

static const uint16_t g_legal_tcp[NS_REQ_LAST_HANDLE + 1u] = {
    0,
    0,                                                             /* OPEN: no handle */
    SB(IDLE),                                                      /* BIND */
    SB(BOUND),                                                     /* LISTEN */
    SB(IDLE) | SB(BOUND),                                          /* CONNECT */
    SB(LISTENING),                                                 /* ACCEPT */
    SB(LISTENING),                                                 /* REJECT */
    SB(ESTABLISHED) | SB(HALF_CLOSED_RX),                          /* SEND */
    0,                                                             /* SEND_TO */
    SB(ESTABLISHED) | SB(HALF_CLOSED_RX),                          /* SHUTDOWN_TX */
    SB(CONNECTING) | TCP_CONNECTED_STATES,                         /* DISCONNECT */
    SB(IDLE) | SB(BOUND) | SB(LISTENING) | SB(CONNECTING) | TCP_CONNECTED_STATES | SB(DEAD),   /* CLOSE */
    TCP_CONNECTED_STATES,                                          /* CONSUME */
    SB(BOUND) | SB(LISTENING) | SB(CONNECTING) | TCP_CONNECTED_STATES,   /* GET_ADDRS */
    0,                                                             /* STOP: no handle */
};
static const uint16_t g_legal_udp[NS_REQ_LAST_HANDLE + 1u] = {
    0, 0,
    SB(IDLE),                  /* BIND */
    0, 0, 0, 0, 0,
    SB(BOUND),                 /* SEND_TO */
    0, 0,
    SB(IDLE) | SB(BOUND),      /* CLOSE */
    SB(BOUND),                 /* CONSUME */
    SB(BOUND),                 /* GET_ADDRS */
    0,
};

static int reject(ns_t *ns, const ns_hdr *q, int code, uint32_t *counter)
{
    if (counter) (*counter)++;
    (void)nse_error(ns, q->handle, q->gen, q->seq, q->owner, code, q->type, 0);
    return -code;
}

/* ---- lifecycle ---- */

int ns_create(ns_t *ns, uint16_t epoch)
{
    unsigned i;
    if (ns == NULL) return -NS_E_INVAL;
    if (ns_g != NULL) return -NS_E_AGAIN;                    /* one instance per process */
    if (g_have_epoch && epoch == g_last_epoch) return -NS_E_INVAL;
    memset(ns, 0, sizeof *ns);
    ns->magic = NS_MAGIC;
    ns->epoch = epoch;
    for (i = 0; i <= NS_MAX_HANDLES; i++) { ns->h[i].gen = 1; ns->h[i].slab = NS_NO_SLAB; }
    if (!g_lwip_up) { lwip_init(); g_lwip_up = 1; }
    ns_g = ns;
    ns->running = 1;
    ns_net_create(ns);
    return 0;
}

/* Loop interface: deliver at most `budget` queued packets (lwIP's netif_poll() has no limit).  Same steps as
 * netif_poll() of lwIP 2.2.1 (netif.c, "netif_poll"), restricted to public struct members; LWIP_LOOPBACK_MAX_PBUFS is 0.
 * Why not netif_poll_all(): two lwIP ends of a loopback connection that both have a zero receive window answer each
 * other's pure ACKs forever (tcp_in.c tcp_receive: a zero-length segment is "not within the window" when rcv_wnd == 0, so
 * it is ACKed again).  Inside one unbounded poll that never returns: the module never gets to CONSUME, the windows never
 * open.  With a budget per ns_poll the module keeps running; the storm ends as soon as one side consumes. */
static unsigned loop_poll(unsigned budget)
{
    struct netif *nif;
    unsigned n = 0;
    NETIF_FOREACH(nif) {
        while (n < budget && nif->loop_first != NULL) {
            struct pbuf *in = nif->loop_first, *in_end = in;
            while (in_end->len != in_end->tot_len) in_end = in_end->next;
            if (in_end == nif->loop_last) nif->loop_first = nif->loop_last = NULL;
            else nif->loop_first = in_end->next;
            in_end->next = NULL;
            in->if_idx = netif_get_index(nif);
            LINK_STATS_INC(link.recv);
            if (ip_input(in, nif) != ERR_OK) pbuf_free(in);
            n++;
        }
    }
    return n;
}

static void flush_loop(void)
{
    unsigned guard;
    for (guard = 0; guard < 1000u; guard++)
        if (loop_poll(1000u) == 0) break;
}

void ns_destroy(ns_t *ns)
{
    unsigned i;
    if (ns == NULL || ns != ns_g) return;
    for (i = 1; i <= NS_MAX_HANDLES; i++) {                  /* UDP handles first, then every TCP handle */
        ns_handle *h = &ns->h[i];
        if (h->state != NS_S_FREE && h->kind == NS_KIND_UDP) ns_udp_close_handle(ns, h);
    }
    ns_tcp_close_all(ns);
    ns_net_destroy(ns);                                      /* interface down (no DHCPRELEASE), raw pcb, DNS/ping slots */
    ns_tcp_drain_lwip();                                     /* lwIP has no deinit: empty its pcb lists (TIME_WAIT, FIN_WAIT, bound) */
    flush_loop();
    ns_tcp_drain_lwip();
    flush_loop();
    g_last_epoch = ns->epoch;
    g_have_epoch = 1;
    ns->magic = 0;
    ns->running = 0;
    ns_g = NULL;
}

void ns_set_idle_hook(ns_t *ns, ns_idle_fn fn, void *ctx)
{
    ns->idle = fn;
    ns->idle_ctx = ctx;
}

/* ---- ns_submit ---- */

static int do_open(ns_t *ns, const ns_hdr *q)
{
    ns_handle *h;
    if (q->a0 != NS_KIND_TCP && q->a0 != NS_KIND_UDP) return reject(ns, q, NS_E_INVAL, &ns->st.bad_arg);
    if (!nsh_quota_ok(ns, q->owner, q->a0)) return reject(ns, q, NS_E_DQUOT, &ns->st.quota_hits);
    h = nsh_alloc(ns, (uint8_t)q->a0, q->owner, NS_S_IDLE);
    if (h == NULL) return reject(ns, q, NS_E_NOMEM, NULL);
    ns->st.dispatched++;
    (void)nse_push(ns, NS_EV_OPENED, nsh_index(ns, h), h->gen, q->seq, q->owner, q->a0, 0, 0, 0);
    return 0;
}

static int do_stop(ns_t *ns, const ns_hdr *q)
{
    unsigned i;
    ns->st.dispatched++;
    for (i = 1; i <= NS_MAX_HANDLES; i++) {
        ns_handle *h = &ns->h[i];
        if (h->state != NS_S_FREE && h->kind == NS_KIND_UDP) ns_udp_close_handle(ns, h);
    }
    ns_tcp_close_all(ns);
    ns_net_stop(ns);
    ns->evq_n = 0;                                           /* nothing else is delivered after STOP; STOPPED is last */
    ns->stopped = 1;
    (void)nse_push(ns, NS_EV_STOPPED, 0, 0, q->seq, q->owner, 0, 0, 0, 0);
    return 0;
}

int ns_submit(ns_t *ns, const ns_msg *m, size_t len)
{
    ns_hdr q;
    ns_handle *h;
    const uint16_t *legal;
    unsigned idx;
    if (ns == NULL || ns != ns_g || ns->magic != NS_MAGIC) return -NS_E_INVAL;
    ns->st.submitted++;
    /* S2: copy the header once, validate the copy, never read the caller's memory again except the payload bytes */
    if (m == NULL || len < sizeof q || len > sizeof(ns_msg)) { ns->st.bad_len++; return -NS_E_MSGSIZE; }
    memcpy(&q, m, sizeof q);
    if (q.abi != NS_ABI_VERSION) { ns->st.bad_abi++; return -NS_E_INVAL; }
    if (q.epoch != ns->epoch) { ns->st.bad_epoch++; return -NS_E_STALE; }
    if (q.len > (q.type == NS_REQ_FRAME_IN ? NS_MAX_FRAME : NS_MAX_PAYLOAD) || (size_t)q.len != len - sizeof q) { ns->st.bad_len++; return -NS_E_MSGSIZE; }
    if (ns->evq_n >= NS_EVQ) { ns->st.again++; return -NS_E_AGAIN; }       /* nothing consumed */
    if (q.len && q.type != NS_REQ_FRAME_IN) memcpy(ns->scratch, (const uint8_t *)m + sizeof q, q.len);   /* the single copy of the payload (a frame goes straight into its pbuf) */
    if (ns->stopped) return reject(ns, &q, NS_E_NETDOWN, &ns->st.bad_state);
    if (q.type == NS_REQ_FRAME_IN) return ns_net_frame_in(ns, &q, (const uint8_t *)m + sizeof q);
    if (q.type >= NS_REQ_IFACE_GET && q.type <= NS_REQ_LAST_NET) {
        int r = ns_net_req(ns, &q, ns->scratch);          /* 0 or NS_E_x (ERROR event already queued) */
        return r ? -r : 0;
    }
    if (q.type == 0 || q.type > NS_REQ_LAST_HANDLE) return reject(ns, &q, NS_E_NOSYS, &ns->st.bad_type);
    if (q.len != 0 && q.type != NS_REQ_SEND && q.type != NS_REQ_SEND_TO) return reject(ns, &q, NS_E_MSGSIZE, &ns->st.bad_len);
    if (q.type == NS_REQ_OPEN) return do_open(ns, &q);
    if (q.type == NS_REQ_STOP) return do_stop(ns, &q);
    idx = q.handle;
    if (idx == 0 || idx > NS_MAX_HANDLES) return reject(ns, &q, NS_E_BADF, &ns->st.bad_handle);
    h = &ns->h[idx];
    if (h->state == NS_S_FREE) return reject(ns, &q, NS_E_BADF, &ns->st.bad_handle);
    if (h->gen != q.gen) return reject(ns, &q, NS_E_BADF, &ns->st.bad_gen);
    if (h->owner != q.owner) return reject(ns, &q, NS_E_ACCES, &ns->st.bad_owner);
    legal = (h->kind == NS_KIND_UDP) ? g_legal_udp : g_legal_tcp;
    if (!((legal[q.type] >> h->state) & 1u) || h->listener != 0)      /* listener != 0: pending / cancelled children are not addressable */
        return reject(ns, &q, NS_E_PROTO, &ns->st.bad_state);
    ns->st.dispatched++;
    {
        int r = (h->kind == NS_KIND_UDP) ? ns_udp_req(ns, &q, h, ns->scratch) : ns_tcp_req(ns, &q, h);
        return r ? -r : 0;
    }
}

/* ---- ns_poll ---- */

static void fill(ns_t *ns, ns_event *out, uint16_t type, unsigned idx, const ns_handle *h,
                 uint32_t seq, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3)
{
    memset(&out->h, 0, sizeof out->h);
    out->h.abi = NS_ABI_VERSION;
    out->h.type = type;
    out->h.epoch = ns->epoch;
    out->h.gen = h->gen;
    out->h.handle = (uint32_t)idx;
    out->h.seq = seq;
    out->h.owner = h->owner;
    out->h.a0 = a0; out->h.a1 = a1; out->h.a2 = a2; out->h.a3 = a3;
}

static int handle_event(ns_t *ns, unsigned idx, ns_event *out)
{
    ns_handle *h = &ns->h[idx];
    if (h->state == NS_S_FREE) return 0;
    if (h->kind == NS_KIND_UDP) {
        return (h->state == NS_S_BOUND) ? ns_udp_next_dgram(ns, idx, out) : 0;
    }
    if (h->evf & NS_EVF_CANCEL) {                         /* DEAD pending connection: report to the listener, then free the slot */
        ns_handle *l = &ns->h[h->listener];
        fill(ns, out, NS_EV_CONN_CANCEL, h->listener, l, h->seq, h->reason, 0, 0, 0);
        out->h.len = 0;
        if (l->pend_cnt) l->pend_cnt--;
        nsh_free(ns, h);
        return 1;
    }
    if (h->evf & NS_EVF_DISC) {
        h->evf = (uint16_t)(h->evf & ~NS_EVF_DISC);
        fill(ns, out, NS_EV_DISCONNECTED, idx, h, 0, h->reason, h->data_events, 0, 0);
        return 1;
    }
    if (h->evf & NS_EVF_CONNECTED) {
        h->evf = (uint16_t)(h->evf & ~NS_EVF_CONNECTED);
        fill(ns, out, NS_EV_CONNECTED, idx, h, 0, h->peer_ip, h->peer_port, h->local_port, 0);
        return 1;
    }
    if ((h->evf & NS_EVF_CONNIND) && h->state == NS_S_PENDING) {
        const struct tcp_pcb *p = (const struct tcp_pcb *)h->pcb;
        ns_handle *l = &ns->h[h->listener];
        h->evf = (uint16_t)(h->evf & ~NS_EVF_CONNIND);
        h->conn_ind_sent = 1;
        fill(ns, out, NS_EV_CONN_IND, h->listener, l, h->seq, idx, h->gen, nsh_ip_to_u32(&p->remote_ip), p->remote_port);
        return 1;
    }
    if (h->evf & NS_EVF_CREDIT) {
        h->evf = (uint16_t)(h->evf & ~NS_EVF_CREDIT);
        if (h->tx_granted != h->credit_sent && h->state != NS_S_DEAD) {
            h->credit_sent = h->tx_granted;
            fill(ns, out, NS_EV_SEND_CREDIT, idx, h, 0, h->tx_granted, 0, 0, 0);
            return 1;
        }
    }
    if (h->state == NS_S_ESTABLISHED || h->state == NS_S_HALF_CLOSED_TX || h->state == NS_S_HALF_CLOSED_RX) {
        if (h->rx_len > 0 && h->ev_n < NS_MAX_INFLIGHT) {
            uint8_t *ring = nsh_ring(ns, h);
            unsigned n = h->rx_len < NS_MAX_PAYLOAD ? h->rx_len : NS_MAX_PAYLOAD;
            unsigned first = NS_RX_RING - h->rx_off;
            if (ring == NULL) return 0;
            if (first > n) first = n;
            fill(ns, out, NS_EV_DATA_IND, idx, h, 0, h->rx_delivered, 0, 0, 0);
            out->h.len = n;
            memcpy(out->payload, ring + h->rx_off, first);
            if (n > first) memcpy(out->payload + first, ring, n - first);
            h->rx_off = (uint16_t)((h->rx_off + n) % NS_RX_RING);
            h->rx_len = (uint16_t)(h->rx_len - n);
            h->rx_delivered += n;
            h->ev_end[h->ev_n++] = h->rx_delivered;
            h->data_events++;
            ns->st.data_events_out++;
            return 1;
        }
        if (h->fin_rcvd && !h->ordrel_sent && h->rx_len == 0 &&
            (h->state == NS_S_ESTABLISHED || h->state == NS_S_HALF_CLOSED_TX)) {
            h->ordrel_sent = 1;                           /* S5: only after every data event was delivered */
            h->state = (h->state == NS_S_ESTABLISHED) ? NS_S_HALF_CLOSED_RX : NS_S_CLOSING;
            fill(ns, out, NS_EV_ORDREL_IND, idx, h, 0, h->data_events, 0, 0, 0);
            return 1;
        }
    }
    if (h->state == NS_S_CLOSING && !h->disc_sent) {
        h->disc_sent = 1;
        fill(ns, out, NS_EV_DISCONNECTED, idx, h, 0, 0, h->data_events, 0, 0);
        return 1;
    }
    return 0;
}

static int next_event(ns_t *ns, ns_event *out)
{
    unsigned k;
    if (ns->evq_n) {
        out->h = ns->evq[ns->evq_head];
        ns->evq_head = (ns->evq_head + 1u) % NS_EVQ;
        ns->evq_n--;
        return 1;
    }
    if (ns->stopped) return 0;
    if (!(ns->net.alt++ & 1u) && ns_net_next_event(ns, out)) return 1;       /* network events and handle events alternate, so neither starves the other */
    for (k = 0; k < NS_MAX_HANDLES; k++) {
        unsigned idx = 1u + (ns->rr + k) % NS_MAX_HANDLES;
        out->h.len = 0;
        if (handle_event(ns, idx, out)) {
            ns->rr = idx % NS_MAX_HANDLES;
            return 1;
        }
    }
    if (ns_net_next_event(ns, out)) return 1;
    return 0;
}

/* Round 35e: lwIP picks the START of its ephemeral TCP and UDP port counters (tcp_init, udp_init) at lwip_init(), before the entropy pool is ready.  Once the pool is ready for the
 * first time, and only if no endpoint of a program was ever created (g_ns_user_pcbs == 0: nobody has used the counters), both counters are drawn again.  Otherwise they stay. */
void tcp_init(void);                          /* lwIP priv headers (tcp_priv.h, init.c); picks the start of the ephemeral port counter */
void udp_init(void);
static int g_ports_checked;
static unsigned g_ports_redrawn;
uint32_t g_ns_user_pcbs;
unsigned ns_ports_redrawn(void) { return g_ports_redrawn; }
void ns_ports_state_reset(void) { g_ports_checked = 0; g_ports_redrawn = 0; g_ns_user_pcbs = 0; }
static void ports_redraw_when_ready(void)
{
    if (g_ports_checked || !net_port_entropy_ready()) return;
    g_ports_checked = 1;
    if (g_ns_user_pcbs == 0u) { tcp_init(); udp_init(); g_ports_redrawn++; }
}

static void drive(ns_t *ns)
{
    if (ns->net.suspended) return;
    ports_redraw_when_ready();                      /* SUSPEND: no timers, no loop delivery, no output; state is kept */
    if (loop_poll(NS_LOOP_BUDGET) >= NS_LOOP_BUDGET) ns->st.loop_budget_hits++;
    sys_check_timeouts();
    ns_tcp_pending_sweep(ns, sys_now());
    ns_tcp_retry_refused(ns);
    ns_net_drive(ns);
    if (loop_poll(NS_LOOP_BUDGET) >= NS_LOOP_BUDGET) ns->st.loop_budget_hits++;
}

int ns_poll(ns_t *ns, ns_event *out, uint32_t timeout_ms)
{
    uint32_t remaining = timeout_ms;
    if (ns == NULL || ns != ns_g || out == NULL) return -NS_E_INVAL;
    for (;;) {
        uint32_t wait;
        if (!ns->stopped) drive(ns);
        if (next_event(ns, out)) { ns->st.events_out++; return 0; }
        if (remaining == 0 || ns->idle == NULL || ns->stopped) return 1;
        wait = ns->net.suspended ? 100u : sys_timeouts_sleeptime();
        if (wait > remaining) wait = remaining;
        if (wait > 100u) wait = 100u;
        if (wait == 0) wait = 1;
        ns->idle(ns->idle_ctx, wait);
        remaining -= wait;
    }
}
