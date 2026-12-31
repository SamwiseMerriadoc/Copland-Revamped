/* ns_tcp.c -- TCP part of the NetStack: lwIP callbacks and the handlers of the TCP requests. */
#include <string.h>

#include "lwip/pbuf.h"
#include "lwip/priv/tcp_priv.h"
#include "lwip/tcp.h"
#include "lwip/sys.h"
#include "lwip/timeouts.h"
#include "ns_priv.h"

#if NS_RX_SLABS < MEMP_NUM_TCP_PCB
#error "NS_RX_SLABS must be at least MEMP_NUM_TCP_PCB (one receive ring per connected pcb)"
#endif
#if NS_RX_RING < TCP_WND
#error "NS_RX_RING must be at least TCP_WND (lwIP hands over coalesced chains of up to TCP_WND bytes and cannot be given part of one)"
#endif
#if !TCP_LISTEN_BACKLOG
#error "NetStack needs TCP_LISTEN_BACKLOG 1 (pending connections count against the backlog)"
#endif

static int err_ret(ns_t *ns, const ns_hdr *q, int code)
{
    (void)nse_error(ns, q->handle, q->gen, q->seq, q->owner, code, q->type, 0);
    return code;
}

static void detach(struct tcp_pcb *p)
{
    tcp_arg(p, NULL);
    tcp_recv(p, NULL);
    tcp_sent(p, NULL);
    tcp_err(p, NULL);
    tcp_poll(p, NULL, 0);
}

/* hand a pcb to lwIP for good: no callback will reach us again */
static void release_pcb(ns_handle *h)
{
    if (h->pcb) {
        detach((struct tcp_pcb *)h->pcb);
        h->pcb = NULL;
    }
}

static void drop_pcb(ns_handle *h)        /* abort (RST) */
{
    if (h->pcb) {
        struct tcp_pcb *p = (struct tcp_pcb *)h->pcb;
        detach(p);
        h->pcb = NULL;
        tcp_abort(p);
    }
}

static void close_pcb(ns_handle *h)       /* orderly close (FIN), or RST if lwIP sees unread data */
{
    if (h->pcb) {
        struct tcp_pcb *p = (struct tcp_pcb *)h->pcb;
        detach(p);
        h->pcb = NULL;
        if (tcp_close(p) != ERR_OK) tcp_abort(p);
    }
}

static int reason_of(err_t e, int connecting)
{
    if (e == ERR_RST) return connecting ? NS_E_CONNREFUSED : NS_E_CONNRESET;
    if (e == ERR_ABRT) return NS_E_TIMEDOUT;
    if (e == ERR_CLSD || e == ERR_CONN) return NS_E_CONNRESET;
    return NS_E_CONNABORTED;
}

/* a PENDING connection is gone (peer reset, timeout, reject, listener closed). notify: the module saw CONN_IND. */
static void pending_gone(ns_t *ns, ns_handle *p, int reason)
{
    ns_handle *l = &ns->h[p->listener];
    nsh_slab_put(ns, p);
    p->rx_len = 0;
    if (p->conn_ind_sent && reason != 0) {
        p->state = NS_S_DEAD;
        p->evf = NS_EVF_CANCEL;
        p->reason = (uint8_t)reason;
        p->pcb = NULL;
    } else {
        if (l->pend_cnt) l->pend_cnt--;
        nsh_free(ns, p);
    }
}

/* ---------------- lwIP callbacks ---------------- */

static err_t cb_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    ns_t *ns = ns_g;
    ns_handle *h = (ns_handle *)arg;
    uint8_t *ring;
    u16_t tot, wpos, first;
    if (ns == NULL || h == NULL) {
        if (p) { tcp_recved(pcb, p->tot_len); pbuf_free(p); }
        return ERR_OK;
    }
    if (err != ERR_OK) { if (p) pbuf_free(p); return ERR_OK; }
    if (p == NULL) {                       /* the peer's FIN */
        h->fin_rcvd = 1;
        if (h->tx_shut && h->state != NS_S_PENDING) release_pcb(h);   /* both FINs: lwIP finishes alone, the pcb may vanish silently */
        return ERR_OK;
    }
    if (h->state != NS_S_PENDING && h->state != NS_S_ESTABLISHED && h->state != NS_S_HALF_CLOSED_TX) {
        tcp_recved(pcb, p->tot_len);       /* nobody can read it: drop */
        pbuf_free(p);
        return ERR_OK;
    }
    ring = nsh_ring(ns, h);
    tot = p->tot_len;
    if (ring == NULL || (unsigned)tot > (unsigned)(NS_RX_RING - h->rx_len)) {
        ns->st.ring_refusals++;
        return ERR_MEM;                    /* lwIP keeps the pbuf (refused_data) and retries */
    }
    wpos = (u16_t)((h->rx_off + h->rx_len) % NS_RX_RING);
    first = (u16_t)((NS_RX_RING - wpos) < tot ? (NS_RX_RING - wpos) : tot);
    pbuf_copy_partial(p, ring + wpos, first, 0);
    if (tot > first) pbuf_copy_partial(p, ring, (u16_t)(tot - first), first);
    h->rx_len = (uint16_t)(h->rx_len + tot);
    pbuf_free(p);
    return ERR_OK;
}

static err_t cb_sent(void *arg, struct tcp_pcb *pcb, u16_t len)
{
    ns_handle *h = (ns_handle *)arg;
    (void)pcb;
    if (h) {
        h->tx_granted += len;
        h->evf |= NS_EVF_CREDIT;
    }
    return ERR_OK;
}

static void cb_err(void *arg, err_t err)       /* the pcb is already freed */
{
    ns_t *ns = ns_g;
    ns_handle *h = (ns_handle *)arg;
    int connecting;
    if (ns == NULL || h == NULL) return;
    h->pcb = NULL;
    if (h->state == NS_S_PENDING) {
        pending_gone(ns, h, reason_of(err, 0));
        return;
    }
    connecting = (h->state == NS_S_CONNECTING);
    if (h->disc_sent) { h->state = NS_S_DEAD; return; }   /* graceful end already reported */
    nsh_slab_put(ns, h);
    h->ev_n = 0;
    h->evf = NS_EVF_DISC;
    h->reason = (uint8_t)reason_of(err, connecting);
    h->state = connecting ? NS_S_IDLE : NS_S_DEAD;        /* a failed connect leaves a usable endpoint */
}

static err_t cb_connected(void *arg, struct tcp_pcb *pcb, err_t err)
{
    ns_handle *h = (ns_handle *)arg;
    if (err != ERR_OK || h == NULL) return err;
    h->state = NS_S_ESTABLISHED;
    h->tx_granted = tcp_sndbuf(pcb);
    h->peer_ip = nsh_ip_to_u32(&pcb->remote_ip); h->peer_port = pcb->remote_port; h->local_port = pcb->local_port;
    h->evf |= NS_EVF_CONNECTED | NS_EVF_CREDIT;
    return ERR_OK;
}

static err_t cb_accept(void *arg, struct tcp_pcb *np, err_t err)
{
    ns_t *ns = ns_g;
    ns_handle *l = (ns_handle *)arg, *p;
    if (ns == NULL || l == NULL || np == NULL) return ERR_VAL;
    if (err != ERR_OK) return err;
    if (l->state != NS_S_LISTENING || l->pend_cnt >= NS_MAX_PENDING) {
        ns->st.pending_drops++;
        tcp_abort(np);
        return ERR_ABRT;
    }
    p = nsh_alloc(ns, NS_KIND_TCP, l->owner, NS_S_PENDING);
    if (p == NULL) { ns->st.pending_drops++; tcp_abort(np); return ERR_ABRT; }
    if (nsh_slab_get(ns, p) != 0) { nsh_free(ns, p); ns->st.pending_drops++; tcp_abort(np); return ERR_ABRT; }
    p->pcb = np;
    p->peer_ip = nsh_ip_to_u32(&np->remote_ip); p->peer_port = np->remote_port; p->local_port = np->local_port;
    p->listener = (uint16_t)nsh_index(ns, l);
    p->seq = ++l->seq;
    p->t_pend = sys_now();
    p->evf = NS_EVF_CONNIND;
    l->pend_cnt++;
    tcp_arg(np, p);
    tcp_recv(np, cb_recv);
    tcp_err(np, cb_err);
    tcp_backlog_delayed(np);               /* stays counted against the listener's backlog until ACCEPT */
    return ERR_OK;
}

/* ---------------- helpers ---------------- */

static ns_handle *find_pending(ns_t *ns, unsigned lidx, uint32_t seq)
{
    unsigned i;
    for (i = 1; i <= NS_MAX_HANDLES; i++) {
        ns_handle *p = &ns->h[i];
        if (p->state == NS_S_PENDING && p->listener == lidx && p->seq == seq && p->conn_ind_sent) return p;
    }
    return NULL;
}

static void flush_conn(ns_t *ns, ns_handle *h)
{
    nsh_slab_put(ns, h);
    nsh_reset_conn(h);
}

int ns_tcp_consume(ns_t *ns, ns_handle *h, uint32_t cumulative)
{
    uint32_t delta = cumulative - h->rx_consumed;
    (void)ns;
    if ((int32_t)delta < 0 || delta > h->rx_delivered - h->rx_consumed) return NS_E_INVAL;
    h->rx_consumed += delta;
    if (h->pcb) {
        struct tcp_pcb *pcb = (struct tcp_pcb *)h->pcb;
        uint32_t d = delta;
        while (d) {
            u16_t c = (u16_t)(d > 0xFFFFu ? 0xFFFFu : d);
            tcp_recved(pcb, c);
            d -= c;
        }
        if (pcb->refused_data != NULL) (void)tcp_process_refused_data(pcb);
    }
    while (h->ev_n && (int32_t)(h->rx_consumed - h->ev_end[0]) >= 0) {
        h->ev_end[0] = h->ev_end[1];
        h->ev_n--;
    }
    return 0;
}

void ns_tcp_close_handle(ns_t *ns, ns_handle *h)
{
    unsigned i, hi = nsh_index(ns, h);
    if (h->state == NS_S_LISTENING) {
        for (i = 1; i <= NS_MAX_HANDLES; i++) {      /* children first: reset the pending connections */
            ns_handle *c = &ns->h[i];
            if (c->listener == hi && (c->state == NS_S_PENDING || (c->state == NS_S_DEAD && (c->evf & NS_EVF_CANCEL)))) {
                if (c->state == NS_S_PENDING) drop_pcb(c);
                c->pcb = NULL;
                nsh_free(ns, c);
            }
        }
        if (h->pcb) {
            struct tcp_pcb *p = (struct tcp_pcb *)h->pcb;
            tcp_arg(p, NULL);
            tcp_accept(p, NULL);
            h->pcb = NULL;
            tcp_close(p);
        }
    } else if (h->state == NS_S_BOUND || h->state == NS_S_IDLE || h->state == NS_S_CONNECTING) {
        if (h->state == NS_S_CONNECTING) drop_pcb(h); else close_pcb(h);
    } else {
        close_pcb(h);
    }
    nsh_free(ns, h);
}

void ns_tcp_close_all(ns_t *ns)
{
    unsigned i;
    for (i = 1; i <= NS_MAX_HANDLES; i++) {          /* pending connections first (their listener may be visited before) */
        ns_handle *c = &ns->h[i];
        if (c->kind == NS_KIND_TCP && c->state == NS_S_PENDING) { drop_pcb(c); nsh_free(ns, c); }
    }
    for (i = 1; i <= NS_MAX_HANDLES; i++) {
        ns_handle *c = &ns->h[i];
        if (c->state == NS_S_FREE) continue;
        if (c->kind == NS_KIND_TCP) {
            if (c->state == NS_S_DEAD && c->listener != 0) { nsh_free(ns, c); continue; }
            ns_tcp_close_handle(ns, c);
        }
    }
}

void ns_tcp_drain_lwip(void)
{
    struct tcp_pcb *p;
    unsigned guard = 0;
    while ((p = tcp_active_pcbs) != NULL && guard++ < 100000u) { detach(p); tcp_abort(p); }
    guard = 0;
    while ((p = tcp_tw_pcbs) != NULL && guard++ < 100000u) { detach(p); tcp_abort(p); }
    guard = 0;
    while ((p = tcp_bound_pcbs) != NULL && guard++ < 100000u) { detach(p); tcp_close(p); }
    guard = 0;
    while (tcp_listen_pcbs.listen_pcbs != NULL && guard++ < 100000u) {
        struct tcp_pcb_listen *lp = tcp_listen_pcbs.listen_pcbs;
        tcp_arg((struct tcp_pcb *)lp, NULL);
        tcp_accept((struct tcp_pcb *)lp, NULL);
        tcp_close((struct tcp_pcb *)lp);
    }
}

void ns_tcp_pending_sweep(ns_t *ns, uint32_t now)
{
    unsigned i;
    for (i = 1; i <= NS_MAX_HANDLES; i++) {
        ns_handle *p = &ns->h[i];
        if (p->state == NS_S_PENDING && (uint32_t)(now - p->t_pend) >= NS_PENDING_TIMEOUT_MS) {
            ns->st.pending_timeouts++;
            drop_pcb(p);
            pending_gone(ns, p, NS_E_TIMEDOUT);
        }
    }
}

void ns_tcp_retry_refused(ns_t *ns)
{
    unsigned i;
    for (i = 1; i <= NS_MAX_HANDLES; i++) {
        ns_handle *h = &ns->h[i];
        if (h->kind == NS_KIND_TCP && h->pcb && h->slab != NS_NO_SLAB && h->rx_len < NS_RX_RING &&
            (h->state == NS_S_PENDING || h->state == NS_S_ESTABLISHED || h->state == NS_S_HALF_CLOSED_TX)) {
            struct tcp_pcb *pcb = (struct tcp_pcb *)h->pcb;
            if (pcb->refused_data != NULL) (void)tcp_process_refused_data(pcb);
        }
    }
}

/* ---------------- request handlers ---------------- */

static int req_bind(ns_t *ns, const ns_hdr *q, ns_handle *h)
{
    struct tcp_pcb *pcb;
    ip_addr_t ip;
    err_t e;
    if (q->a1 > 0xFFFFu) return err_ret(ns, q, NS_E_INVAL);
    pcb = tcp_new();
    g_ns_user_pcbs++;
    if (pcb == NULL) return err_ret(ns, q, NS_E_NOMEM);
    if (q->a0 == 0) ip = *IP_ADDR_ANY; else nsh_u32_to_ip(&ip, q->a0);
    if ((q->a2 & NS_BIND_REUSE) != 0u) ip_set_option(pcb, SOF_REUSEADDR);     /* BSD semantics: TIME_WAIT connections do not hold the port (needs SO_REUSE in lwipopts.h) */
    e = tcp_bind(pcb, &ip, (u16_t)q->a1);
    if (e != ERR_OK) {
        tcp_close(pcb);
        return err_ret(ns, q, e == ERR_USE ? NS_E_ADDRINUSE : (e == ERR_MEM ? NS_E_NOMEM : NS_E_INVAL));
    }
    tcp_arg(pcb, h);
    h->pcb = pcb;
    h->state = NS_S_BOUND;
    (void)nse_push(ns, NS_EV_BOUND, q->handle, h->gen, q->seq, h->owner, nsh_ip_to_u32(&pcb->local_ip), pcb->local_port, 0, 0);
    return 0;
}

static int req_listen(ns_t *ns, const ns_hdr *q, ns_handle *h)
{
    struct tcp_pcb *pcb = (struct tcp_pcb *)h->pcb, *lp;
    err_t e = ERR_OK;
    unsigned bl = q->a0 > NS_MAX_PENDING ? NS_MAX_PENDING : (q->a0 ? q->a0 : 1u);
    lp = tcp_listen_with_backlog_and_err(pcb, (u8_t)bl, &e);
    if (lp == NULL) return err_ret(ns, q, NS_E_NOMEM);
    h->pcb = lp;
    h->state = NS_S_LISTENING;
    h->seq = 0; h->pend_cnt = 0;
    tcp_arg(lp, h);
    tcp_accept(lp, cb_accept);
    (void)nse_push(ns, NS_EV_LISTENING, q->handle, h->gen, q->seq, h->owner, 0, 0, 0, 0);
    return 0;
}

static int req_connect(ns_t *ns, const ns_hdr *q, ns_handle *h)
{
    struct tcp_pcb *pcb = (struct tcp_pcb *)h->pcb;
    int fresh = 0;
    ip_addr_t ip;
    err_t e;
    if (q->a1 == 0 || q->a1 > 0xFFFFu || q->a0 == 0) return err_ret(ns, q, NS_E_INVAL);
    if (nsh_slab_get(ns, h) != 0) return err_ret(ns, q, NS_E_NOMEM);
    if (pcb == NULL) {
        pcb = tcp_new();
        g_ns_user_pcbs++;
        if (pcb == NULL) { nsh_slab_put(ns, h); return err_ret(ns, q, NS_E_NOMEM); }
        fresh = 1;
    }
    nsh_u32_to_ip(&ip, q->a0);
    nsh_reset_conn(h);
    tcp_arg(pcb, h);
    tcp_recv(pcb, cb_recv);
    tcp_sent(pcb, cb_sent);
    tcp_err(pcb, cb_err);
    e = tcp_connect(pcb, &ip, (u16_t)q->a1, cb_connected);
    if (e != ERR_OK) {
        if (fresh) { detach(pcb); tcp_close(pcb); h->pcb = NULL; }
        else { detach(pcb); tcp_arg(pcb, h); }
        nsh_slab_put(ns, h);
        return err_ret(ns, q, e == ERR_RTE ? NS_E_NETUNREACH : (e == ERR_USE ? NS_E_ADDRINUSE : NS_E_NOMEM));
    }
    h->pcb = pcb;
    h->state = NS_S_CONNECTING;
    h->peer_ip = q->a0; h->peer_port = (uint16_t)q->a1; h->local_port = pcb->local_port;     /* known now, for the log of a failure */
    return 0;
}

static int req_accept(ns_t *ns, const ns_hdr *q, ns_handle *l)
{
    unsigned lidx = q->handle, ridx = q->a0;
    ns_handle *r, *p;
    struct tcp_pcb *pcb;
    if (ridx == 0 || ridx > NS_MAX_HANDLES || ridx == lidx) return err_ret(ns, q, NS_E_BADF);
    r = &ns->h[ridx];
    if (r->state == NS_S_FREE || r->gen != (uint16_t)q->a1) return err_ret(ns, q, NS_E_BADF);
    if (r->owner != l->owner) return err_ret(ns, q, NS_E_ACCES);
    if (r->kind != NS_KIND_TCP || (r->state != NS_S_IDLE && r->state != NS_S_BOUND)) return err_ret(ns, q, NS_E_PROTO);
    p = find_pending(ns, lidx, q->seq);
    if (p == NULL) return err_ret(ns, q, NS_E_BADF);
    if (r->pcb) close_pcb(r);                        /* a bound but unused response endpoint gives its pcb back */
    pcb = (struct tcp_pcb *)p->pcb;
    /* move connection p -> r */
    r->pcb = pcb;
    r->slab = p->slab; p->slab = NS_NO_SLAB;
    nsh_reset_conn(r);                               /* zero counters (keeps slab and rx fields set below) */
    r->rx_off = p->rx_off; r->rx_len = p->rx_len;
    r->fin_rcvd = p->fin_rcvd;
    p->rx_len = 0;
    tcp_arg(pcb, r);
    tcp_sent(pcb, cb_sent);
    tcp_backlog_accepted(pcb);
    r->state = NS_S_ESTABLISHED;
    r->tx_granted = tcp_sndbuf(pcb);
    r->peer_ip = nsh_ip_to_u32(&pcb->remote_ip); r->peer_port = pcb->remote_port; r->local_port = pcb->local_port;
    r->evf = NS_EVF_CONNECTED | NS_EVF_CREDIT;
    if (l->pend_cnt) l->pend_cnt--;
    nsh_free(ns, p);
    return 0;
}

static int req_reject(ns_t *ns, const ns_hdr *q, ns_handle *l)
{
    ns_handle *p = find_pending(ns, q->handle, q->seq);
    if (p == NULL) return err_ret(ns, q, NS_E_BADF);
    drop_pcb(p);
    if (l->pend_cnt) l->pend_cnt--;
    nsh_slab_put(ns, p);
    nsh_free(ns, p);
    return 0;
}

static int req_send(ns_t *ns, const ns_hdr *q, ns_handle *h)
{
    struct tcp_pcb *pcb = (struct tcp_pcb *)h->pcb;
    err_t e;
    if (q->len == 0) { ns->st.handler_err++; return err_ret(ns, q, NS_E_INVAL); }
    if (h->tx_shut) return err_ret(ns, q, NS_E_PROTO);
    if (pcb == NULL) return err_ret(ns, q, NS_E_NOTCONN);
    if (q->len > h->tx_granted - h->tx_used) { ns->st.no_credit++; return err_ret(ns, q, NS_E_NOBUFS); }
    e = tcp_write(pcb, ns->scratch, (u16_t)q->len, TCP_WRITE_FLAG_COPY);
    if (e != ERR_OK) { ns->st.write_mem++; return err_ret(ns, q, NS_E_NOBUFS); }
    h->tx_used += q->len;
    (void)tcp_output(pcb);
    return 0;
}

static int req_shutdown_tx(ns_t *ns, const ns_hdr *q, ns_handle *h)
{
    struct tcp_pcb *pcb = (struct tcp_pcb *)h->pcb;
    if (pcb == NULL) return err_ret(ns, q, NS_E_NOTCONN);
    if (tcp_shutdown(pcb, 0, 1) != ERR_OK) return err_ret(ns, q, NS_E_NOBUFS);
    h->tx_shut = 1;
    h->state = (h->state == NS_S_HALF_CLOSED_RX) ? NS_S_CLOSING : NS_S_HALF_CLOSED_TX;
    if (h->fin_rcvd) release_pcb(h);
    return 0;
}

static int req_disconnect(ns_t *ns, const ns_hdr *q, ns_handle *h)
{
    drop_pcb(h);
    flush_conn(ns, h);
    h->state = NS_S_IDLE;
    (void)nse_push(ns, NS_EV_DISCONNECTED, q->handle, h->gen, q->seq, h->owner, NS_E_CONNABORTED, h->data_events, 0, 0);
    return 0;
}

static int req_get_addrs(ns_t *ns, const ns_hdr *q, ns_handle *h)
{
    uint32_t lip = 0, lport = 0, rip = 0, rport = 0;
    if (h->state == NS_S_LISTENING || h->state == NS_S_BOUND) {
        if (h->state == NS_S_LISTENING) {
            const struct tcp_pcb_listen *lp = (const struct tcp_pcb_listen *)h->pcb;
            lip = nsh_ip_to_u32(&lp->local_ip); lport = lp->local_port;
        } else {
            const struct tcp_pcb *p = (const struct tcp_pcb *)h->pcb;
            lip = nsh_ip_to_u32(&p->local_ip); lport = p->local_port;
        }
    } else if (h->pcb) {
        const struct tcp_pcb *p = (const struct tcp_pcb *)h->pcb;
        lip = nsh_ip_to_u32(&p->local_ip); lport = p->local_port;
        rip = nsh_ip_to_u32(&p->remote_ip); rport = p->remote_port;
    } else {
        return err_ret(ns, q, NS_E_NOTCONN);
    }
    (void)nse_push(ns, NS_EV_ADDRS, q->handle, h->gen, q->seq, h->owner, lip, lport, rip, rport);
    return 0;
}

int ns_tcp_req(ns_t *ns, const ns_hdr *q, ns_handle *h)
{
    switch (q->type) {
    case NS_REQ_BIND:        return req_bind(ns, q, h);
    case NS_REQ_LISTEN:      return req_listen(ns, q, h);
    case NS_REQ_CONNECT:     return req_connect(ns, q, h);
    case NS_REQ_ACCEPT:      return req_accept(ns, q, h);
    case NS_REQ_REJECT:      return req_reject(ns, q, h);
    case NS_REQ_SEND:        return req_send(ns, q, h);
    case NS_REQ_SHUTDOWN_TX: return req_shutdown_tx(ns, q, h);
    case NS_REQ_DISCONNECT:  return req_disconnect(ns, q, h);
    case NS_REQ_CLOSE:       ns_tcp_close_handle(ns, h); return 0;
    case NS_REQ_CONSUME: {
        int r = ns_tcp_consume(ns, h, q->a0);
        return r ? err_ret(ns, q, r) : 0;
    }
    case NS_REQ_GET_ADDRS:   return req_get_addrs(ns, q, h);
    default:                 return err_ret(ns, q, NS_E_NOSYS);
    }
}
