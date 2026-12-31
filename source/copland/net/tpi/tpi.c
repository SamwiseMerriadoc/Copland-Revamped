/*
 * tpi.c -- TPI mapping layer.  Freestanding C99, MSVC-clean (no VLAs, no bitfields, no unions, no compound-literal tricks).
 * See tpi.h for the contract and README.md for what is verified.
 */
#include <string.h>

#include "tpi.h"

/* ---- NetStack handle state of an endpoint ---- */
#define NSS_NONE    0u    /* no handle (closed, or never opened) */
#define NSS_READY   1u    /* a handle in NS state IDLE (TS_UNBND) / BOUND (TS_IDLE) / LISTENING, no plan running */
#define NSS_CONN    2u    /* connecting or connected (also: a connection accepted from this endpoint) */
#define NSS_PLAN    3u    /* the plan engine is running (open, bind, unbind, recycle after a connection, accept on the listener itself) */
#define NSS_BROKEN  4u    /* no usable handle (OPEN failed); the next bind / unbind tries again */

/* ---- plan engine: phases (in this order) and the plan bits ---- */
enum { PH_DISC, PH_CLOSE_A, PH_OPEN, PH_WOPEN, PH_BIND, PH_WBOUND, PH_LISTEN, PH_WLISTEN, PH_ACCEPT, PH_CLOSE_B, PH_END };
#define PB(x) ((uint16_t)(1u << PH_##x))
/* what to do when the plan is complete */
enum { AF_NONE, AF_OPEN, AF_BIND, AF_UNBIND, AF_REBIND, AF_ACCEPT };
#define SEEN_BOUND     0x01u
#define SEEN_LISTENING 0x02u
#define SEEN_RETRY0    0x04u   /* a rebind that found its port busy has been retried with port 0 */

/* owed notifications */
#define OWED_NONE   0u
#define OWED_DISCON 1u
#define OWED_MERR   2u

/* ---------------------------------------------------------------------------------------------------- small helpers */

static void put32(uint8_t *p, int32_t v) { memcpy(p, &v, 4); }
static int32_t get32(const uint8_t *p) { int32_t v; memcpy(&v, p, 4); return v; }
static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static uint32_t be16(const uint8_t *p) { return ((uint32_t)p[0] << 8) | p[1]; }
static void wbe32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void wbe16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

static void put_inet(uint8_t *p, uint32_t ip, uint32_t port)
{
    memset(p, 0, TPI_INETADDR_BYTES);
    wbe16(p, (uint32_t)TPI_AF_INET); wbe16(p + 2, port); wbe32(p + 4, ip);
}

#define MAKE_TPI_EERROR(e) ((int32_t)((((uint32_t)(uint16_t)(e)) << 16) | (uint32_t)TPI_TSYSERR))   /* MakeTPIEError of OpenTptModule.h (VERIFIED) */

const char *tpi_prim_name(int p)
{
    switch (p) {
    case T_TIMER_REQ: return "T_TIMER_REQ";
    case T_MIB_REQ: return "T_MIB_REQ";
    case T_MIB_ACK: return "T_MIB_ACK";
    case T_BIND_REQ: return "T_BIND_REQ";
    case T_CONN_REQ: return "T_CONN_REQ";
    case T_CONN_RES: return "T_CONN_RES";
    case T_DATA_REQ: return "T_DATA_REQ";
    case T_DISCON_REQ: return "T_DISCON_REQ";
    case T_EXDATA_REQ: return "T_EXDATA_REQ";
    case T_INFO_REQ: return "T_INFO_REQ";
    case T_OPTMGMT_REQ: return "T_OPTMGMT_REQ";
    case T_ORDREL_REQ: return "T_ORDREL_REQ";
    case T_UNBIND_REQ: return "T_UNBIND_REQ";
    case T_UNITDATA_REQ: return "T_UNITDATA_REQ";
    case T_ADDR_REQ: return "T_ADDR_REQ";
    case T_RESOLVEADDR_REQ: return "T_RESOLVEADDR_REQ";
    case T_BIND_ACK: return "T_BIND_ACK";
    case T_CONN_CON: return "T_CONN_CON";
    case T_CONN_IND: return "T_CONN_IND";
    case T_DATA_IND: return "T_DATA_IND";
    case T_DISCON_IND: return "T_DISCON_IND";
    case T_ERROR_ACK: return "T_ERROR_ACK";
    case T_EXDATA_IND: return "T_EXDATA_IND";
    case T_INFO_ACK: return "T_INFO_ACK";
    case T_OK_ACK: return "T_OK_ACK";
    case T_OPTMGMT_ACK: return "T_OPTMGMT_ACK";
    case T_ORDREL_IND: return "T_ORDREL_IND";
    case T_UNITDATA_IND: return "T_UNITDATA_IND";
    case T_UDERROR_IND: return "T_UDERROR_IND";
    case T_ADDR_ACK: return "T_ADDR_ACK";
    case T_RESOLVEADDR_ACK: return "T_RESOLVEADDR_ACK";
    default: return "T_?";
    }
}

const char *tpi_state_name(int s)
{
    static const char *const n[] = { "TS_?", "TS_UNBND", "TS_WACK_BREQ", "TS_WACK_UREQ", "TS_IDLE", "TS_WACK_OPTREQ", "TS_WACK_CREQ", "TS_WCON_CREQ",
        "TS_WRES_CIND", "TS_WACK_CRES", "TS_DATA_XFER", "TS_WIND_ORDREL", "TS_WREQ_ORDREL", "TS_WACK_DREQ6", "TS_WACK_DREQ7", "TS_WACK_DREQ9",
        "TS_WACK_DREQ10", "TS_WACK_DREQ11" };
    return (s >= 1 && s < TS_NOSTATES) ? n[s] : "TS_?";
}

/* ---------------------------------------------------------------------------------------------------- hub */

void tpi_hub_init(tpi_hub *hub, const tpi_env *env, uint16_t epoch)
{
    memset(hub, 0, sizeof *hub);
    hub->env = *env;
    hub->epoch = epoch;
    hub->seq = 0x100u;
}

static int hub_register(tpi_hub *hub, tpi_ep *ep)
{
    unsigned i;
    for (i = 0; i < TPI_MAX_EPS; i++) if (hub->eps[i] == NULL) { hub->eps[i] = ep; return 0; }
    return -1;
}

static void hub_unregister(tpi_hub *hub, tpi_ep *ep)
{
    unsigned i;
    for (i = 0; i < TPI_MAX_EPS; i++) if (hub->eps[i] == ep) hub->eps[i] = NULL;
}

static uint32_t next_seq(tpi_hub *hub) { hub->seq++; if (hub->seq == 0) hub->seq = 1; return hub->seq; }

/* ---- NetStack requests ---- */

static int hub_submit(tpi_hub *hub, uint16_t type, uint32_t h, uint16_t gen, uint32_t owner, uint32_t seq,
                      uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, size_t n)
{
    int rc;
    ns_hdr *q = &hub->msg.h;
    if (n > NS_MAX_PAYLOAD) return -NS_E_MSGSIZE;
    memset(q, 0, sizeof *q);
    q->abi = NS_ABI_VERSION; q->type = type; q->epoch = hub->epoch; q->gen = gen; q->handle = h;
    q->seq = seq ? seq : next_seq(hub); q->owner = owner;
    q->a0 = a0; q->a1 = a1; q->a2 = a2; q->a3 = a3; q->len = (uint32_t)n;
    if (n && pl != hub->msg.payload) memcpy(hub->msg.payload, pl, n);
    hub->st.ns_requests++;
    rc = hub->env.ns_submit(hub->env.ctx, &hub->msg, sizeof(ns_hdr) + n);
    if (rc == -NS_E_AGAIN) hub->st.ns_again++;
    else if (rc != 0) hub->st.ns_failed++;
    return rc;
}

static int ns_req(tpi_ep *ep, uint16_t type, uint32_t h, uint16_t gen, uint32_t seq, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                  const void *pl, size_t n)
{
    if (ep->stale) return -NS_E_STALE;
    return hub_submit(ep->hub, type, h, gen, ep->owner, seq, a0, a1, a2, a3, pl, n);
}

/* CLOSE a handle the endpoint no longer owns; remembered in the hub when the NetStack's queue is full */
static void hub_close_handle(tpi_hub *hub, uint32_t h, uint16_t gen, uint32_t owner)
{
    unsigned i;
    int rc;
    if (h == 0) return;
    rc = hub_submit(hub, NS_REQ_CLOSE, h, gen, owner, 0, 0, 0, 0, 0, NULL, 0);
    if (rc != -NS_E_AGAIN) return;                       /* done, or the handle is gone already (stale / bad) */
    for (i = 0; i < TPI_CLOSEQ; i++)
        if (!hub->closeq[i].used) { hub->closeq[i].used = 1; hub->closeq[i].h = h; hub->closeq[i].gen = gen; hub->closeq[i].owner = owner; return; }
    hub->st.close_lost++;
}

static void hub_orphan(tpi_hub *hub, uint32_t seq, uint32_t owner)
{
    unsigned i;
    for (i = 0; i < TPI_ORPHANS; i++)
        if (!hub->orph[i].used) { hub->orph[i].used = 1; hub->orph[i].seq = seq; hub->orph[i].owner = owner; return; }
    hub->st.close_lost++;
}

/* ---- upstream messages ---- */

static void up(tpi_ep *ep, tpi_mblk *mp)
{
    ep->n_up++;
    ep->hub->env.up_put(ep->hub->env.ctx, ep, mp);
}

static void freemsg(tpi_hub *hub, tpi_mblk *mp) { tpi_freemsg(&hub->env.mem, mp); }

static tpi_mblk *mk(tpi_hub *hub, size_t size, uint8_t type) { return tpi_alloc_zeroed(&hub->env.mem, size, type); }

static void rxq_drop_all(tpi_ep *ep)
{
    while (ep->rx_n) {
        freemsg(ep->hub, ep->rxq[ep->rx_head].mp);
        ep->rxq[ep->rx_head].mp = NULL;
        ep->rx_head = (ep->rx_head + 1u) % TPI_RXQ;
        ep->rx_n--;
    }
}

/* a new connection restarts the NetStack's counters at 0: queued messages of the old one must not move the new consume mark */
static void rxq_forget_consume(tpi_ep *ep)
{
    unsigned i;
    for (i = 0; i < ep->rx_n; i++) ep->rxq[(ep->rx_head + i) % TPI_RXQ].consume_to = 0;
}

static void rxq_push(tpi_ep *ep, tpi_mblk *mp, uint32_t consume_to, uint8_t data)
{
    if (ep->rx_n >= TPI_RXQ) { freemsg(ep->hub, mp); ep->hub->st.rxq_overflow++; return; }
    ep->rxq[(ep->rx_head + ep->rx_n) % TPI_RXQ].data = data;
    ep->rxq[(ep->rx_head + ep->rx_n) % TPI_RXQ].mp = mp;
    ep->rxq[(ep->rx_head + ep->rx_n) % TPI_RXQ].consume_to = consume_to;
    ep->rx_n++;
}

static void wake(tpi_ep *ep)
{
    if (ep->hub->env.wake) ep->hub->env.wake(ep->hub->env.ctx, ep);
}

static int is_state_conn(unsigned s)
{
    return s == TS_WCON_CREQ || s == TS_DATA_XFER || s == TS_WIND_ORDREL || s == TS_WREQ_ORDREL;
}

/* ---- message builders (NULL = no memory; nothing else changes) ---- */

static tpi_mblk *mk_prim(tpi_hub *hub, int32_t prim, size_t size, uint8_t type)
{
    tpi_mblk *mp = mk(hub, size, type);
    if (mp) put32(mp->b_rptr, prim);
    return mp;
}

static void fill_ok(tpi_mblk *mp, int32_t correct) { put32(mp->b_rptr, T_OK_ACK); put32(mp->b_rptr + 4, correct); mp->b_wptr = mp->b_rptr + sizeof(tpi_ok_ack); }
static void fill_err(tpi_mblk *mp, int32_t prim, int32_t tli, int32_t unx)
{
    put32(mp->b_rptr, T_ERROR_ACK); put32(mp->b_rptr + 4, prim); put32(mp->b_rptr + 8, tli); put32(mp->b_rptr + 12, unx);
    mp->b_wptr = mp->b_rptr + sizeof(tpi_error_ack);
}

static tpi_mblk *mk_ok_ack(tpi_hub *hub, int32_t correct)
{
    tpi_mblk *mp = mk_prim(hub, T_OK_ACK, sizeof(tpi_ok_ack), TPI_M_PCPROTO);
    if (mp) put32(mp->b_rptr + 4, correct);
    return mp;
}

static tpi_mblk *mk_err_ack(tpi_hub *hub, int32_t prim, int32_t tli, int32_t unx)
{
    tpi_mblk *mp = mk_prim(hub, T_ERROR_ACK, sizeof(tpi_error_ack), TPI_M_PCPROTO);
    if (mp) { put32(mp->b_rptr + 4, prim); put32(mp->b_rptr + 8, tli); put32(mp->b_rptr + 12, unx); }
    return mp;
}

static tpi_mblk *mk_discon_ind(tpi_hub *hub, int32_t reason, int32_t seq)
{
    tpi_mblk *mp = mk_prim(hub, T_DISCON_IND, sizeof(tpi_discon_ind), TPI_M_PROTO);
    if (mp) { put32(mp->b_rptr + 4, reason); put32(mp->b_rptr + 8, seq); }
    return mp;
}

/* M_FLUSH(FLUSHR) for the stream head: an abort discards the data that is still unread there (RFC 793: a reset flushes the segment queues; Apple's OT book:
 * "with a T_DISCONNECT event, any remaining unread data is discarded").  That the OT stream head honours an upstream M_FLUSH is a HYPOTHESIS (live run). */
static tpi_mblk *mk_flush_r(tpi_hub *hub)
{
    tpi_mblk *mp = mk(hub, 1, TPI_M_FLUSH);
    if (mp) { mp->b_rptr[0] = TPI_FLUSHR; mp->b_wptr = mp->b_rptr + 1; }
    return mp;
}

static tpi_mblk *mk_merror(tpi_hub *hub, int err)
{
    tpi_mblk *mp = mk(hub, 2, TPI_M_ERROR);
    if (mp) { mp->b_rptr[0] = (uint8_t)err; mp->b_rptr[1] = (uint8_t)err; mp->b_wptr = mp->b_rptr + 2; }
    return mp;
}

/* a data message: M_PROTO(prim header of `hdr` bytes + address `alen`) + M_DATA copy of the payload */
static tpi_mblk *mk_data_msg(tpi_hub *hub, int32_t prim, size_t hdr, size_t alen, const uint8_t *data, size_t n)
{
    tpi_mblk *ctl, *d = NULL;
    ctl = mk_prim(hub, prim, hdr + alen, TPI_M_PROTO);
    if (ctl == NULL) return NULL;
    if (n) {
        d = tpi_alloc_zeroed(&hub->env.mem, n, TPI_M_DATA);
        if (d == NULL) { freemsg(hub, ctl); return NULL; }
        memcpy(d->b_rptr, data, n);
        ctl->b_cont = d;
    }
    return ctl;
}

/* ---- NetStack error -> TPI error ---- */

static void map_nserr(int rc, int bind_ctx, int32_t *tli, int32_t *unx)
{
    int e = rc < 0 ? -rc : rc;
    *tli = TPI_TSYSERR;
    switch (e) {
    case NS_E_NOMEM:       *unx = TPI_ENOMEM; break;
    case NS_E_DQUOT:       *unx = TPI_ENOBUFS; break;
    case NS_E_NOBUFS:      *unx = TPI_ENOBUFS; break;
    case NS_E_INVAL:       if (bind_ctx) { *tli = TPI_TBADADDR; *unx = 0; } else *unx = TPI_EINVAL; break;
    case NS_E_ADDRINUSE:   if (bind_ctx) { *tli = TPI_TADDRBUSY; *unx = 0; } else *unx = TPI_EADDRINUSE; break;
    case NS_E_NETUNREACH:  *unx = TPI_ENETUNREACH; break;
    case NS_E_NETDOWN:     *unx = TPI_ENETDOWN; break;
    case NS_E_STALE:       *unx = TPI_ENETDOWN; break;
    case NS_E_PROTO:       *tli = TPI_TOUTSTATE; *unx = 0; break;
    case NS_E_BADF:        *tli = TPI_TBADF; *unx = 0; break;
    case NS_E_ACCES:       *tli = TPI_TACCES; *unx = 0; break;
    case NS_E_NOTCONN:     *unx = TPI_ENOTCONN; break;
    case NS_E_MSGSIZE:     *unx = TPI_EMSGSIZE; break;
    case NS_E_NOSYS:       *unx = TPI_EOPNOTSUPP; break;
    default:               *unx = TPI_EPROTO; break;
    }
}

/* NetStack reason (DISCONNECTED / CONN_CANCEL a0) -> OT errno for T_DISCON_IND.DISCON_reason (HYPOTHESIS: OT uses plain errno values) */
static int32_t map_reason(uint32_t r)
{
    switch (r) {
    case NS_E_CONNRESET:   return TPI_ECONNRESET;
    case NS_E_CONNREFUSED: return TPI_ECONNREFUSED;
    case NS_E_TIMEDOUT:    return TPI_ETIMEDOUT;
    case NS_E_CONNABORTED: return TPI_ECONNABORTED;
    case NS_E_NETUNREACH:  return TPI_ENETUNREACH;
    case NS_E_NETDOWN:     return TPI_ENETDOWN;
    case NS_E_NOMEM: case NS_E_NOBUFS: return TPI_ENOBUFS;
    default:               return TPI_ECONNRESET;
    }
}

static int is_lost_rc(int rc) { return rc == -NS_E_STALE || rc == -NS_E_NETDOWN; }

/* ---------------------------------------------------------------------------------------------------- the preallocated acknowledgement */

#define PRE_BYTES 48u

static tpi_mblk *pre_take(tpi_ep *ep)
{
    tpi_mblk *m = ep->pre;
    ep->pre = NULL;
    if (m == NULL) return NULL;
    m->b_rptr = m->db_base;
    memset(m->db_base, 0, PRE_BYTES);
    m->db_type = TPI_M_PCPROTO;
    m->b_wptr = m->b_rptr;
    return m;
}

static void pre_ok(tpi_ep *ep, int32_t correct)
{
    tpi_mblk *m = pre_take(ep);
    if (m == NULL) { ep->hub->st.malformed++; return; }
    fill_ok(m, correct);
    ep->hub->st.acks_ok++;
    up(ep, m);
}

static void pre_err(tpi_ep *ep, int32_t prim, int32_t tli, int32_t unx)
{
    tpi_mblk *m = pre_take(ep);
    if (m == NULL) { ep->hub->st.malformed++; return; }
    fill_err(m, prim, tli, unx);
    ep->hub->st.acks_err++;
    up(ep, m);
}

static void pre_bind_ack(tpi_ep *ep)
{
    tpi_mblk *m = pre_take(ep);
    if (m == NULL) { ep->hub->st.malformed++; return; }
    put32(m->b_rptr, T_BIND_ACK); put32(m->b_rptr + 4, (int32_t)TPI_INETADDR_BYTES); put32(m->b_rptr + 8, (int32_t)sizeof(tpi_bind_ack));
    put32(m->b_rptr + 12, ep->kind == NS_KIND_TCP ? (int32_t)ep->conind : 0);
    put_inet(m->b_rptr + sizeof(tpi_bind_ack), ep->lip, ep->lport);
    m->b_wptr = m->b_rptr + sizeof(tpi_bind_ack) + TPI_INETADDR_BYTES;
    ep->hub->st.acks_ok++;
    up(ep, m);
}

/* ---------------------------------------------------------------------------------------------------- the plan engine */

static void ep_ns_lost(tpi_ep *ep);
static void plan_run(tpi_ep *ep);

static void conn_counters_reset(tpi_ep *ep)
{
    ep->tx_granted = ep->tx_used = 0;
    ep->rx_total = ep->consumed = ep->consume_want = 0;
}

static void plan_start(tpi_ep *ep, uint16_t plan, uint8_t after)
{
    ep->plan = plan; ep->after = after; ep->ph = PH_DISC; ep->nss = NSS_PLAN;
    ep->bound_seen = 0; ep->eng_blocked = 0;
    ep->consumable = 0;
    rxq_forget_consume(ep);
    if (plan & (PB(OPEN) | PB(CLOSE_A))) { ep->old_h = ep->h; ep->old_gen = ep->gen; ep->h = 0; ep->gen = 0; }
    plan_run(ep);
}

static void plan_done(tpi_ep *ep)
{
    uint8_t after = ep->after;
    ep->plan = 0; ep->after = AF_NONE; ep->ph = PH_END;
    switch (after) {
    case AF_BIND:
        ep->state = TS_IDLE;
        ep->listening = (ep->kind == NS_KIND_TCP && ep->conind > 0) ? 1u : 0u;
        if (ep->kind == NS_KIND_UDP) { ep->consumable = 1; conn_counters_reset(ep); }
        pre_bind_ack(ep);
        ep->nss = NSS_READY;
        break;
    case AF_UNBIND:
        ep->state = TS_UNBND; ep->want_ip = ep->want_port = ep->lip = ep->lport = 0;
        ep->listening = 0; ep->conind = 0; ep->npend = 0; memset(ep->pend, 0, sizeof ep->pend);
        ep->consumable = 0;
        pre_ok(ep, T_UNBIND_REQ);
        ep->nss = NSS_BROKEN;      /* lost-close repair (round 7): an unbound stream holds NO NetStack handle; the next T_BIND_REQ opens one (NSS_BROKEN = "none yet" here) */
        break;
    case AF_ACCEPT: {
        unsigned i;
        for (i = 0; i < TPI_MAX_PEND; i++) if (ep->pend[i].used && ep->pend[i].seq == ep->acc_seq) { ep->peer_ip = ep->pend[i].ip; ep->peer_port = ep->pend[i].port; }
        memset(ep->pend, 0, sizeof ep->pend); ep->npend = 0;
        ep->listening = 0; ep->conind = 0;
        ep->state = TS_DATA_XFER; ep->consumable = 1; conn_counters_reset(ep);
        ep->old_h = 0; ep->old_gen = 0;
        pre_ok(ep, T_CONN_RES);
        ep->nss = NSS_CONN;
        break;
    }
    case AF_OPEN: case AF_REBIND: default:
        ep->nss = NSS_READY;
        break;
    }
    wake(ep);
}

static void plan_failed(tpi_ep *ep, unsigned phase, int rc)
{
    int32_t tli, unx;
    uint8_t after = ep->after;
    int bindctx = (phase == PH_BIND || phase == PH_LISTEN);
    map_nserr(rc, bindctx, &tli, &unx);
    ep->plan = 0; ep->after = AF_NONE; ep->ph = PH_END; ep->eng_blocked = 0;
    switch (after) {
    case AF_BIND:
        pre_err(ep, T_BIND_REQ, tli, unx);
        ep->state = TS_UNBND; ep->want_ip = ep->want_port = ep->lip = ep->lport = 0; ep->listening = 0; ep->conind = 0;
        if (phase == PH_OPEN) { ep->nss = NSS_BROKEN; }
        else if (phase == PH_BIND) { ep->nss = NSS_READY; }       /* BIND failed: the handle is still IDLE */
        else { ep->nss = NSS_READY; plan_start(ep, (uint16_t)(PB(CLOSE_A) | PB(OPEN)), AF_OPEN); return; }   /* LISTEN failed: the handle is BOUND, start clean */
        break;
    case AF_UNBIND:
        pre_err(ep, T_UNBIND_REQ, tli, unx);
        ep->nss = ep->h == 0 ? NSS_BROKEN : NSS_READY;
        break;
    case AF_REBIND:
        if (phase == PH_BIND && ep->want_port != 0 && !(ep->bound_seen & SEEN_RETRY0)) {   /* the old port is busy: take any */
            ep->want_port = 0; ep->bound_seen = SEEN_RETRY0; ep->plan = (uint16_t)(PB(BIND)); ep->after = AF_REBIND; ep->ph = PH_BIND; ep->nss = NSS_PLAN;
            plan_run(ep);
            return;
        }
        ep->nss = NSS_BROKEN;
        break;
    case AF_ACCEPT: {
        tpi_hub *hub = ep->hub;
        pre_err(ep, T_CONN_RES, tli, unx);
        if (ep->h) hub_close_handle(hub, ep->h, ep->gen, ep->owner);   /* the half-made response handle */
        ep->h = ep->old_h; ep->gen = ep->old_gen; ep->old_h = 0; ep->old_gen = 0;
        ep->state = TS_WRES_CIND; ep->nss = ep->h ? NSS_READY : NSS_BROKEN; ep->consumable = 0;
        break;
    }
    case AF_OPEN: default:
        ep->nss = NSS_BROKEN;
        break;
    }
    wake(ep);
}

static void plan_run(tpi_ep *ep)
{
    tpi_hub *hub = ep->hub;
    for (;;) {
        int rc;
        switch (ep->ph) {
        case PH_DISC:
            if ((ep->plan & PB(DISC)) && ep->old_h) {
                rc = ns_req(ep, NS_REQ_DISCONNECT, ep->old_h, ep->old_gen, 0, 0, 0, 0, 0, NULL, 0);
                if (rc == -NS_E_AGAIN) { ep->eng_blocked = 1; return; }
                if (is_lost_rc(rc)) { ep_ns_lost(ep); return; }
            }
            ep->ph = PH_CLOSE_A; break;
        case PH_CLOSE_A:
            if ((ep->plan & PB(CLOSE_A)) && ep->old_h) {
                rc = ns_req(ep, NS_REQ_CLOSE, ep->old_h, ep->old_gen, 0, 0, 0, 0, 0, NULL, 0);
                if (rc == -NS_E_AGAIN) { ep->eng_blocked = 1; return; }
                if (is_lost_rc(rc)) { ep_ns_lost(ep); return; }
                ep->old_h = 0; ep->old_gen = 0;
            }
            ep->ph = PH_OPEN; break;
        case PH_OPEN:
            if (ep->plan & PB(OPEN)) {
                uint32_t seq = ep->open_seq ? ep->open_seq : next_seq(hub);
                rc = ns_req(ep, NS_REQ_OPEN, 0, 0, seq, ep->kind, 0, 0, 0, NULL, 0);
                if (rc == -NS_E_AGAIN) { ep->eng_blocked = 1; return; }
                if (is_lost_rc(rc)) { ep_ns_lost(ep); return; }
                if (rc != 0) { plan_failed(ep, PH_OPEN, rc); return; }
                ep->open_seq = seq;
                ep->ph = PH_WOPEN;
            } else ep->ph = PH_BIND;
            break;
        case PH_WOPEN:
            if (ep->h == 0) return;                       /* waiting for OPENED */
            ep->open_seq = 0;
            ep->ph = PH_BIND; break;
        case PH_BIND:
            if (ep->plan & PB(BIND)) {
                rc = ns_req(ep, NS_REQ_BIND, ep->h, ep->gen, 0, ep->want_ip, ep->want_port,
                            (ep->after == AF_REBIND || ep->opt.reuseaddr == TPI_T_YES) ? NS_BIND_REUSE : 0u, 0, NULL, 0);   /* re-bind after a connection: its TIME_WAIT must not block the port (BSD SO_REUSEADDR) */
                if (rc == -NS_E_AGAIN) { ep->eng_blocked = 1; return; }
                if (is_lost_rc(rc)) { ep_ns_lost(ep); return; }
                if (rc != 0) { plan_failed(ep, PH_BIND, rc); return; }
                ep->ph = PH_WBOUND;
            } else ep->ph = PH_LISTEN;
            break;
        case PH_WBOUND:
            if (!(ep->bound_seen & SEEN_BOUND)) return;
            ep->ph = PH_LISTEN; break;
        case PH_LISTEN:
            if (ep->plan & PB(LISTEN)) {
                rc = ns_req(ep, NS_REQ_LISTEN, ep->h, ep->gen, 0, ep->conind, 0, 0, 0, NULL, 0);
                if (rc == -NS_E_AGAIN) { ep->eng_blocked = 1; return; }
                if (is_lost_rc(rc)) { ep_ns_lost(ep); return; }
                if (rc != 0) { plan_failed(ep, PH_LISTEN, rc); return; }
                ep->ph = PH_WLISTEN;
            } else ep->ph = PH_ACCEPT;
            break;
        case PH_WLISTEN:
            if (!(ep->bound_seen & SEEN_LISTENING)) return;
            ep->ph = PH_ACCEPT; break;
        case PH_ACCEPT:
            if (ep->plan & PB(ACCEPT)) {
                rc = ns_req(ep, NS_REQ_ACCEPT, ep->old_h, ep->old_gen, ep->acc_seq, ep->h, ep->gen, 0, 0, NULL, 0);
                if (rc == -NS_E_AGAIN) { ep->eng_blocked = 1; return; }
                if (is_lost_rc(rc)) { ep_ns_lost(ep); return; }
                if (rc != 0) { plan_failed(ep, PH_ACCEPT, rc); return; }
            }
            ep->ph = PH_CLOSE_B; break;
        case PH_CLOSE_B:
            if ((ep->plan & PB(CLOSE_B)) && ep->old_h) {
                rc = ns_req(ep, NS_REQ_CLOSE, ep->old_h, ep->old_gen, 0, 0, 0, 0, 0, NULL, 0);
                if (rc == -NS_E_AGAIN) { ep->eng_blocked = 1; return; }
                if (is_lost_rc(rc)) { ep_ns_lost(ep); return; }
                ep->old_h = 0; ep->old_gen = 0;
            }
            ep->ph = PH_END; break;
        default:
            plan_done(ep);
            return;
        }
        ep->eng_blocked = 0;
    }
}

/* ---------------------------------------------------------------------------------------------------- fatal errors, loss of the NetStack */

static void ep_release_ns(tpi_ep *ep)
{
    tpi_hub *hub = ep->hub;
    if (ep->h) hub_close_handle(hub, ep->h, ep->gen, ep->owner);
    if (ep->old_h) hub_close_handle(hub, ep->old_h, ep->old_gen, ep->owner);
    if (ep->ph == PH_WOPEN && ep->h == 0 && ep->open_seq) hub_orphan(hub, ep->open_seq, ep->owner);
    ep->h = ep->old_h = 0; ep->gen = ep->old_gen = 0; ep->open_seq = 0;
    ep->plan = 0; ep->after = AF_NONE; ep->ph = PH_END; ep->eng_blocked = 0;
    ep->consumable = 0;
    ep->nss = NSS_NONE;
}

/* the NetStack is gone: forget its handles WITHOUT sending anything (a CLOSE for an old handle would hit the new NetStack: bad handle / gen) */
static void ep_forget_ns(tpi_ep *ep)
{
    ep->h = ep->old_h = 0; ep->gen = ep->old_gen = 0; ep->open_seq = 0;
    ep->plan = 0; ep->after = AF_NONE; ep->ph = PH_END; ep->eng_blocked = 0;
    ep->consumable = 0;
    ep->nss = NSS_NONE;
}

static void ep_free_pre(tpi_ep *ep)
{
    if (ep->pre) { freemsg(ep->hub, ep->pre); ep->pre = NULL; }
}

/* a fatal protocol error: M_ERROR upstream, the endpoint is dead (everything it receives is discarded) until closed.  The caller made
 * sure `mp` (the M_ERROR) exists. */
static void ep_die(tpi_ep *ep, tpi_mblk *merr)
{
    tpi_hub *hub = ep->hub;
    hub->st.fatal++;
    rxq_drop_all(ep);
    ep_free_pre(ep);
    ep_release_ns(ep);
    ep->dead = 1; ep->npend = 0; memset(ep->pend, 0, sizeof ep->pend);
    up(ep, merr);
}

/* the NetStack is gone (restart / stopped / our epoch is stale): tell the user once, then refuse everything.  A failed allocation
 * leaves the notification owed (tpi_hub_run retries). */
static void ep_lost_notify(tpi_ep *ep, int32_t reason)
{
    tpi_hub *hub = ep->hub;
    tpi_mblk *dis[TPI_MAX_PEND + 1u], *merr = NULL;
    unsigned nd = 0, i, want_conn = is_state_conn(ep->state), wantpend = ep->npend;
    if (ep->stale && (ep->owed == OWED_NONE)) return;      /* already told */
    ep->stale = 1;
    rxq_drop_all(ep);
    ep_free_pre(ep);
    ep_forget_ns(ep);
    if (ep->owed == OWED_NONE) {
        /* decide what to say, from the state at the time of the loss */
        if (want_conn) {
            dis[0] = mk_discon_ind(hub, reason, -1);
            if (dis[0] == NULL) { ep->owed = OWED_DISCON; return; }
            nd = 1;
            ep->state = TS_IDLE; ep->crossing = 1; ep->listening = 0;
        } else {
            for (i = 0; i < TPI_MAX_PEND; i++) {
                if (!ep->pend[i].used) continue;
                dis[nd] = mk_discon_ind(hub, reason, (int32_t)ep->pend[i].seq);
                if (dis[nd] == NULL) { while (nd) freemsg(hub, dis[--nd]); ep->owed = OWED_MERR; return; }
                nd++;
            }
            merr = mk_merror(hub, TPI_ENETDOWN);
            if (merr == NULL) { while (nd) freemsg(hub, dis[--nd]); ep->owed = OWED_MERR; return; }
            ep->dead = 1;
        }
        (void)wantpend;
    } else if (ep->owed == OWED_DISCON) {
        dis[0] = mk_discon_ind(hub, reason, -1);
        if (dis[0] == NULL) return;
        nd = 1; ep->state = TS_IDLE; ep->crossing = 1; ep->listening = 0; ep->owed = OWED_NONE;
    } else {
        merr = mk_merror(hub, TPI_ENETDOWN);
        if (merr == NULL) return;
        ep->dead = 1; ep->owed = OWED_NONE;
    }
    ep->npend = 0; memset(ep->pend, 0, sizeof ep->pend);
    for (i = 0; i < nd; i++) up(ep, dis[i]);
    if (merr) up(ep, merr);
    if (ep->owed == OWED_NONE) hub->st.restarts++;
}

static void ep_ns_lost(tpi_ep *ep) { ep_lost_notify(ep, TPI_ENETDOWN); }

/* ---------------------------------------------------------------------------------------------------- consume / delivery */

static void ep_consume(tpi_ep *ep)
{
    int rc;
    if (!ep->used || ep->dead || ep->stale || !ep->consumable || ep->h == 0) return;
    if (ep->consume_want == ep->consumed) return;
    rc = ns_req(ep, NS_REQ_CONSUME, ep->h, ep->gen, 0, ep->consume_want, 0, 0, 0, NULL, 0);
    if (rc == 0) ep->consumed = ep->consume_want;
    else if (rc == -NS_E_AGAIN) return;                       /* tpi_hub_run retries */
    else if (is_lost_rc(rc)) ep_ns_lost(ep);
    else { ep->consumable = 0; ep->hub->st.ev_bad++; }         /* the NetStack handle is not in a state that takes CONSUME: stop trying */
}

void tpi_rsrv(tpi_ep *ep)
{
    tpi_hub *hub;
    if (ep == NULL || !ep->used) return;
    hub = ep->hub;
    while (ep->rx_n && !ep->dead) {
        tpi_rxent e;
        if (hub->env.up_canput && !hub->env.up_canput(hub->env.ctx, ep)) break;
        e = ep->rxq[ep->rx_head];
        ep->rxq[ep->rx_head].mp = NULL;
        ep->rx_head = (ep->rx_head + 1u) % TPI_RXQ;
        ep->rx_n--;
        up(ep, e.mp);
        if (e.consume_to && (int32_t)(e.consume_to - ep->consume_want) > 0) ep->consume_want = e.consume_to;
    }
    ep_consume(ep);
}

/* ---------------------------------------------------------------------------------------------------- request handling */

typedef struct pctx {
    tpi_ep   *ep;
    tpi_mblk *mp;
    int32_t   prim;
    size_t    clen;                 /* control bytes available (copied), at most TPI_MAX_CTL */
    uint8_t   ctl[TPI_MAX_CTL];
} pctx;

static int retry(tpi_ep *ep, uint8_t why)
{
    ep->retry_why = why;
    if (why == TPI_WHY_CREDIT) ep->hub->st.retries_credit++;
    else if (why == TPI_WHY_NSBUSY) ep->hub->st.retries_nsbusy++;
    else ep->hub->st.retries_mem++;
    return TPI_RETRY;
}

static int ack_err(pctx *c, int32_t tli, int32_t unx)
{
    tpi_mblk *m = mk_err_ack(c->ep->hub, c->prim, tli, unx);
    if (m == NULL) return retry(c->ep, TPI_WHY_MEM);
    c->ep->hub->st.acks_err++;
    up(c->ep, m);
    freemsg(c->ep->hub, c->mp);
    return TPI_DONE;
}

static int fatal(pctx *c, int err)
{
    tpi_mblk *m = mk_merror(c->ep->hub, err);
    if (m == NULL) return retry(c->ep, TPI_WHY_MEM);
    freemsg(c->ep->hub, c->mp);
    ep_die(c->ep, m);
    return TPI_DONE;
}

static int done_free(pctx *c) { freemsg(c->ep->hub, c->mp); return TPI_DONE; }

/* a field range [off, off+len) inside the control part, after the fixed structure of `minoff` bytes; len 0 needs nothing */
static int rng_ok(const pctx *c, int32_t off, int32_t len, size_t minoff)
{
    if (len < 0) return 0;
    if (len == 0) return 1;
    if (off < 0 || (size_t)off < minoff || (size_t)off > c->clen || (size_t)len > c->clen - (size_t)off) return 0;
    return 1;
}


static int parse_inet(const uint8_t *p, uint32_t *ip, uint32_t *port)
{
    if (be16(p) != (uint32_t)TPI_AF_INET) return -1;
    *port = be16(p + 2); *ip = be32(p + 4);
    return 0;
}

static int ack_type_of(int32_t prim)
{
    return prim == T_CONN_REQ || prim == T_CONN_RES || prim == T_DISCON_REQ || prim == T_INFO_REQ || prim == T_BIND_REQ ||
           prim == T_UNBIND_REQ || prim == T_OPTMGMT_REQ || prim == T_ADDR_REQ;
}

static int rx_state_conn(unsigned s) { return s == TS_DATA_XFER || s == TS_WREQ_ORDREL; }

/* ---- T_INFO_REQ ---- */
static int h_info_req(pctx *c)
{
    tpi_ep *ep = c->ep;
    tpi_mblk *m = mk_prim(ep->hub, T_INFO_ACK, sizeof(tpi_info_ack), TPI_M_PCPROTO);
    uint8_t *p;
    if (m == NULL) return retry(ep, TPI_WHY_MEM);
    p = m->b_rptr;
    put32(p + 4,  ep->kind == NS_KIND_TCP ? 0 : (int32_t)NS_MAX_PAYLOAD);     /* TSDU_size: 0 = byte stream */
    put32(p + 8,  TPI_T_INVALID);                                                /* ETSDU_size: no expedited data */
    put32(p + 12, TPI_T_INVALID);                                                /* CDATA_size: no data on connect */
    put32(p + 16, TPI_T_INVALID);                                                /* DDATA_size: no data on disconnect */
    put32(p + 20, (int32_t)TPI_INETADDR_BYTES);                                  /* ADDR_size */
    put32(p + 24, TPI_T_INFINITE);                                               /* OPT_size */
    put32(p + 28, (int32_t)NS_MAX_PAYLOAD);                                      /* TIDU_size */
    put32(p + 32, ep->kind == NS_KIND_TCP ? TPI_T_COTS_ORD : TPI_T_CLTS);        /* SERV_type */
    put32(p + 36, (int32_t)ep->state);                                           /* CURRENT_state */
    put32(p + 40, 0);                                                            /* PROVIDER_flag */
    ep->hub->st.acks_ok++;
    up(ep, m);
    return done_free(c);
}

/* ---- T_BIND_REQ ---- */
static int h_bind_req(pctx *c)
{
    tpi_ep *ep = c->ep;
    int32_t alen = get32(c->ctl + 4), aoff = get32(c->ctl + 8), conind = get32(c->ctl + 12);
    uint32_t ip = 0, port = 0;
    uint16_t plan;
    if (ep->state != TS_UNBND) return ack_err(c, TPI_TOUTSTATE, 0);
    if (ep->nss == NSS_PLAN) return retry(ep, TPI_WHY_NSBUSY);
    if (ep->nss != NSS_READY && ep->nss != NSS_BROKEN) return ack_err(c, TPI_TSYSERR, TPI_ENETDOWN);
    if (alen != 0) {
        if (alen != (int32_t)TPI_INETADDR_BYTES || !rng_ok(c, aoff, alen, sizeof(tpi_bind_req))) return ack_err(c, TPI_TBADADDR, 0);
        if (parse_inet(c->ctl + aoff, &ip, &port) != 0) return ack_err(c, TPI_TBADADDR, 0);
    }
    if (conind < 0) return ack_err(c, TPI_TSYSERR, TPI_EINVAL);
    if (ep->pre == NULL) {
        ep->pre = tpi_alloc_zeroed(&ep->hub->env.mem, PRE_BYTES, TPI_M_PCPROTO);
        if (ep->pre == NULL) return retry(ep, TPI_WHY_MEM);
    }
    ep->want_ip = ip; ep->want_port = port; ep->req_port = port;
    ep->conind = ep->kind == NS_KIND_TCP ? (uint8_t)(conind > (int32_t)TPI_MAX_PEND ? (int32_t)TPI_MAX_PEND : conind) : 0u;
    plan = PB(BIND);
    if (ep->conind > 0) plan |= PB(LISTEN);
    if (ep->nss == NSS_BROKEN) plan |= PB(OPEN);
    freemsg(ep->hub, c->mp);
    ep->state = TS_WACK_BREQ;
    plan_start(ep, plan, AF_BIND);
    return TPI_DONE;
}

/* ---- T_UNBIND_REQ ---- */
static int h_unbind_req(pctx *c)
{
    tpi_ep *ep = c->ep;
    if (ep->state != TS_IDLE) return ack_err(c, TPI_TOUTSTATE, 0);
    if (ep->nss == NSS_PLAN) return retry(ep, TPI_WHY_NSBUSY);
    if (ep->nss != NSS_READY && ep->nss != NSS_BROKEN) return ack_err(c, TPI_TSYSERR, TPI_ENETDOWN);
    if (ep->pre == NULL) {
        ep->pre = tpi_alloc_zeroed(&ep->hub->env.mem, PRE_BYTES, TPI_M_PCPROTO);
        if (ep->pre == NULL) return retry(ep, TPI_WHY_MEM);
    }
    freemsg(ep->hub, c->mp);
    ep->state = TS_WACK_UREQ;
    plan_start(ep, (uint16_t)PB(CLOSE_A), AF_UNBIND);
    return TPI_DONE;
}

/* ---- T_OPTMGMT_REQ ---- */
static int h_optmgmt_req(pctx *c)
{
    tpi_ep *ep = c->ep;
    int32_t olen = get32(c->ctl + 4), ooff = get32(c->ctl + 8);
    uint32_t flags = (uint32_t)get32(c->ctl + 12);
    uint8_t out[TPI_OPT_MAX_OUT];
    uint8_t in[TPI_MAX_CTL];
    size_t outlen = 0;
    uint32_t overall = TPI_T_SUCCESS;
    tpi_optvals tmp;
    tpi_mblk *m;
    if (!(ep->state == TS_UNBND || ep->state == TS_IDLE || ep->state == TS_WCON_CREQ || ep->state == TS_WRES_CIND || ep->state == TS_DATA_XFER ||
          ep->state == TS_WIND_ORDREL || ep->state == TS_WREQ_ORDREL))
        return ack_err(c, TPI_TOUTSTATE, 0);
    if (flags != TPI_T_NEGOTIATE && flags != TPI_T_CHECK && flags != TPI_T_DEFAULT && flags != TPI_T_CURRENT) return ack_err(c, TPI_TBADFLAG, 0);
    if (!rng_ok(c, ooff, olen, sizeof(tpi_optmgmt_req))) return ack_err(c, TPI_TBADOPT, 0);
    if (olen > 0) memcpy(in, c->ctl + ooff, (size_t)olen);
    tmp = ep->opt;
    if (tpi_opt_process(&tmp, ep->kind, ep->state, flags, in, (size_t)olen, out, &outlen, &overall) != 0) return ack_err(c, TPI_TBADOPT, 0);
    m = mk_prim(ep->hub, T_OPTMGMT_ACK, sizeof(tpi_optmgmt_ack) + outlen, TPI_M_PCPROTO);
    if (m == NULL) return retry(ep, TPI_WHY_MEM);
    put32(m->b_rptr + 4, (int32_t)outlen); put32(m->b_rptr + 8, (int32_t)sizeof(tpi_optmgmt_ack)); put32(m->b_rptr + 12, (int32_t)overall);
    if (outlen) memcpy(m->b_rptr + sizeof(tpi_optmgmt_ack), out, outlen);
    ep->opt = tmp;
    ep->hub->st.acks_ok++;
    up(ep, m);
    return done_free(c);
}

/* the connection of `ep` ends by the provider's decision (error, abort): T_DISCON_IND, state back to TS_IDLE, handle recycled.
 * Returns 0, or -1 when the allocation failed (nothing changed). */
static int conn_died(tpi_ep *ep, int32_t reason, int do_disconnect)
{
    tpi_mblk *m = mk_discon_ind(ep->hub, reason, -1);
    tpi_mblk *fl = NULL;
    uint16_t plan;
    /* ROUND 5: a connect that is refused ends in TS_WCON_CREQ.  No data was ever delivered, so there is nothing to flush, and the T_OK_ACK of the T_CONN_REQ may still be
     * UNREAD at the stream head (the loopback answer comes in the same pump).  Live loop4 phase 16 (all three machines, and loop4_quit): the program's OTConnect never
     * returned after "up M_FLUSH" (the same phase passed in round 3, before the flush existed; STRONGLY SUPPORTED that the flush is the cause; that OT's stream head
     * throws the unread T_OK_ACK away is a HYPOTHESIS, a standard stream head keeps high-priority messages on FLUSHDATA).  So: flush only an established connection. */
    int flush = (ep->state != TS_WCON_CREQ);
    if (m == NULL) return -1;
    if (flush) {
        fl = mk_flush_r(ep->hub);                       /* ROUND 4: the data already delivered upstream must not sit in front of the T_DISCON_IND (live loop3 phase 32) */
        if (fl == NULL) { freemsg(ep->hub, m); return -1; }
    }
    rxq_drop_all(ep);
    ep->crossing = 1;
    ep->state = TS_IDLE;
    ep->want_ip = ep->lip; ep->want_port = ep->req_port != 0 ? ep->lport : 0;   /* an ephemeral port is not kept: a re-bind to it would hit the old connection's TIME_WAIT (rc -98, live loop2) */
    if (fl != NULL) { ep->hub->st.abort_flushes++; up(ep, fl); }
    up(ep, m);
    plan = (uint16_t)(PB(CLOSE_A) | PB(OPEN) | PB(BIND));
    if (do_disconnect) plan |= PB(DISC);
    plan_start(ep, plan, AF_REBIND);
    return 0;
}

/* ---- T_CONN_REQ ---- */
static int h_conn_req(pctx *c)
{
    tpi_ep *ep = c->ep;
    tpi_hub *hub = ep->hub;
    int32_t dlen = get32(c->ctl + 4), doff = get32(c->ctl + 8), olen = get32(c->ctl + 12), ooff = get32(c->ctl + 16);
    uint32_t ip = 0, port = 0;
    tpi_optvals tmp;
    tpi_mblk *ack;
    int rc;
    if (ep->kind != NS_KIND_TCP) return ack_err(c, TPI_TNOTSUPPORT, 0);
    if (ep->state != TS_IDLE || ep->listening) return ack_err(c, TPI_TOUTSTATE, 0);
    if (ep->nss == NSS_PLAN) return retry(ep, TPI_WHY_NSBUSY);
    if (ep->nss != NSS_READY) return ack_err(c, TPI_TSYSERR, TPI_ENETDOWN);
    if (dlen == 0) return ack_err(c, TPI_TNOADDR, 0);
    if (dlen != (int32_t)TPI_INETADDR_BYTES || !rng_ok(c, doff, dlen, sizeof(tpi_conn_req))) return ack_err(c, TPI_TBADADDR, 0);
    if (parse_inet(c->ctl + doff, &ip, &port) != 0 || ip == 0 || port == 0) return ack_err(c, TPI_TBADADDR, 0);
    if (!rng_ok(c, ooff, olen, sizeof(tpi_conn_req))) return ack_err(c, TPI_TBADOPT, 0);
    tmp = ep->opt;
    if (olen > 0 && tpi_opt_apply_strict(&tmp, ep->kind, ep->state, c->ctl + ooff, (size_t)olen) != 0) return ack_err(c, TPI_TBADOPT, 0);
    if (tpi_datalen(c->mp) > 0) return ack_err(c, TPI_TBADDATA, 0);
    ack = mk_ok_ack(hub, T_CONN_REQ);
    if (ack == NULL) return retry(ep, TPI_WHY_MEM);
    rc = ns_req(ep, NS_REQ_CONNECT, ep->h, ep->gen, 0, ip, port, 0, 0, NULL, 0);
    if (rc == -NS_E_AGAIN) { freemsg(hub, ack); return retry(ep, TPI_WHY_NSBUSY); }
    if (is_lost_rc(rc)) { freemsg(hub, ack); ep_ns_lost(ep); return done_free(c); }
    if (rc != 0) {
        int32_t tli, unx;
        freemsg(hub, ack);
        map_nserr(rc, 0, &tli, &unx);
        return ack_err(c, tli, unx);
    }
    ep->opt = tmp;
    ep->state = TS_WCON_CREQ; ep->nss = NSS_CONN;
    ep->peer_ip = ip; ep->peer_port = port;
    ep->consumable = 0; conn_counters_reset(ep); rxq_forget_consume(ep);
    hub->st.acks_ok++;
    up(ep, ack);
    return done_free(c);
}

static int pend_find(const tpi_ep *ep, uint32_t seq)
{
    unsigned i;
    for (i = 0; i < TPI_MAX_PEND; i++) if (ep->pend[i].used && ep->pend[i].seq == seq) return (int)i;
    return -1;
}

static void pend_remove(tpi_ep *ep, int i)
{
    if (i < 0 || !ep->pend[i].used) return;
    ep->pend[i].used = 0;
    if (ep->npend) ep->npend--;
    if (ep->npend == 0 && ep->state == TS_WRES_CIND) ep->state = TS_IDLE;
}

/* ---- T_CONN_RES ---- */
static int h_conn_res(pctx *c)
{
    tpi_ep *ep = c->ep, *a;
    tpi_hub *hub = ep->hub;
    uint32_t id = (uint32_t)get32(c->ctl + 4);
    int32_t olen = get32(c->ctl + 8), ooff = get32(c->ctl + 12);
    uint32_t seq = (uint32_t)get32(c->ctl + 16);
    int pi, rc;
    tpi_optvals tmp;
    tpi_mblk *ack;
    if (ep->kind != NS_KIND_TCP) return ack_err(c, TPI_TNOTSUPPORT, 0);
    if (ep->state != TS_WRES_CIND) return ack_err(c, TPI_TOUTSTATE, 0);
    if (ep->nss == NSS_PLAN) return retry(ep, TPI_WHY_NSBUSY);
    if (ep->nss != NSS_READY) return ack_err(c, TPI_TSYSERR, TPI_ENETDOWN);
    pi = pend_find(ep, seq);
    if (pi < 0) return ack_err(c, TPI_TBADSEQ, 0);
    if (!rng_ok(c, ooff, olen, sizeof(tpi_conn_res))) return ack_err(c, TPI_TBADOPT, 0);
    a = hub->env.resolve ? hub->env.resolve(hub->env.ctx, id) : NULL;
    if (a == NULL || !a->used || a->hub != hub || a->dead || a->stale) return ack_err(c, TPI_TBADF, 0);
    if (a->kind != NS_KIND_TCP || a->owner != ep->owner) return ack_err(c, TPI_TPROVMISMATCH, 0);
    tmp = a->opt;
    if (a == ep) {
        if (ep->npend != 1) return ack_err(c, TPI_TINDOUT, 0);
        if (olen > 0 && tpi_opt_apply_strict(&tmp, a->kind, TS_IDLE, c->ctl + ooff, (size_t)olen) != 0) return ack_err(c, TPI_TBADOPT, 0);
        if (ep->pre == NULL) {
            ep->pre = tpi_alloc_zeroed(&hub->env.mem, PRE_BYTES, TPI_M_PCPROTO);
            if (ep->pre == NULL) return retry(ep, TPI_WHY_MEM);
        }
        ep->opt = tmp;
        ep->acc_seq = seq;
        freemsg(hub, c->mp);
        ep->state = TS_WACK_CRES;
        plan_start(ep, (uint16_t)(PB(OPEN) | PB(ACCEPT) | PB(CLOSE_B)), AF_ACCEPT);
        return TPI_DONE;
    }
    if (a->state != TS_IDLE) return ack_err(c, TPI_TOUTSTATE, 0);
    if (a->listening) return ack_err(c, TPI_TRESQLEN, 0);
    if (a->nss == NSS_PLAN) return retry(ep, TPI_WHY_NSBUSY);
    if (a->nss != NSS_READY) return ack_err(c, TPI_TBADF, 0);
    if (olen > 0 && tpi_opt_apply_strict(&tmp, a->kind, TS_IDLE, c->ctl + ooff, (size_t)olen) != 0) return ack_err(c, TPI_TBADOPT, 0);
    ack = mk_ok_ack(hub, T_CONN_RES);
    if (ack == NULL) return retry(ep, TPI_WHY_MEM);
    rc = ns_req(ep, NS_REQ_ACCEPT, ep->h, ep->gen, seq, a->h, a->gen, 0, 0, NULL, 0);
    if (rc == -NS_E_AGAIN) { freemsg(hub, ack); return retry(ep, TPI_WHY_NSBUSY); }
    if (is_lost_rc(rc)) { freemsg(hub, ack); ep_ns_lost(ep); return done_free(c); }
    if (rc != 0) {
        int32_t tli, unx;
        freemsg(hub, ack);
        map_nserr(rc, 0, &tli, &unx);
        if (rc == -NS_E_BADF) tli = TPI_TBADSEQ;           /* the pending connection is gone (a CONN_CANCEL is on its way) */
        return ack_err(c, tli, unx);
    }
    a->opt = tmp;
    a->state = TS_DATA_XFER; a->nss = NSS_CONN; a->consumable = 1;
    a->peer_ip = ep->pend[pi].ip; a->peer_port = ep->pend[pi].port;
    conn_counters_reset(a); rxq_forget_consume(a);
    pend_remove(ep, pi);
    hub->st.acks_ok++;
    up(ep, ack);
    return done_free(c);
}

/* ---- T_DISCON_REQ ---- */
static int h_discon_req(pctx *c)
{
    tpi_ep *ep = c->ep;
    tpi_hub *hub = ep->hub;
    uint32_t seq = (uint32_t)get32(c->ctl + 4);
    tpi_mblk *ack;
    int rc;
    if (ep->kind != NS_KIND_TCP) return ack_err(c, TPI_TNOTSUPPORT, 0);
    if (ep->state == TS_WRES_CIND) {
        int pi = pend_find(ep, seq);
        if (pi < 0) return ack_err(c, TPI_TBADSEQ, 0);
        if (ep->nss != NSS_READY) return retry(ep, TPI_WHY_NSBUSY);
        ack = mk_ok_ack(hub, T_DISCON_REQ);
        if (ack == NULL) return retry(ep, TPI_WHY_MEM);
        rc = ns_req(ep, NS_REQ_REJECT, ep->h, ep->gen, seq, 0, 0, 0, 0, NULL, 0);
        if (rc == -NS_E_AGAIN) { freemsg(hub, ack); return retry(ep, TPI_WHY_NSBUSY); }
        if (is_lost_rc(rc)) { freemsg(hub, ack); ep_ns_lost(ep); return done_free(c); }
        if (rc != 0 && rc != -NS_E_BADF) {                  /* BADF: the connection was cancelled meanwhile; the answer is the same */
            int32_t tli, unx;
            freemsg(hub, ack);
            map_nserr(rc, 0, &tli, &unx);
            return ack_err(c, tli, unx);
        }
        pend_remove(ep, pi);
        hub->st.acks_ok++;
        up(ep, ack);
        return done_free(c);
    }
    if (!(ep->state == TS_WCON_CREQ || ep->state == TS_DATA_XFER || ep->state == TS_WIND_ORDREL || ep->state == TS_WREQ_ORDREL))
        return ack_err(c, TPI_TOUTSTATE, 0);
    if (ep->nss != NSS_CONN) return retry(ep, TPI_WHY_NSBUSY);
    ack = mk_ok_ack(hub, T_DISCON_REQ);
    if (ack == NULL) return retry(ep, TPI_WHY_MEM);
    rxq_drop_all(ep);
    ep->state = TS_IDLE; ep->crossing = 0;
    ep->want_ip = ep->lip; ep->want_port = ep->req_port != 0 ? ep->lport : 0;   /* an ephemeral port is not kept: a re-bind to it would hit the old connection's TIME_WAIT (rc -98, live loop2) */
    hub->st.acks_ok++;
    up(ep, ack);
    plan_start(ep, (uint16_t)(PB(DISC) | PB(CLOSE_A) | PB(OPEN) | PB(BIND)), AF_REBIND);
    return done_free(c);
}

/* ---- T_DATA_REQ / M_DATA ---- */
static int send_data(pctx *c)
{
    tpi_ep *ep = c->ep;
    tpi_hub *hub = ep->hub;
    size_t total = tpi_datalen(c->mp);
    if (!rx_state_conn(ep->state)) {
        if (ep->crossing) { hub->st.crossing_drops++; return done_free(c); }
        return fatal(c, TPI_EPROTO);
    }
    if (!tpi_data_only(c->mp)) return fatal(c, TPI_EPROTO);
    if (total == 0) return done_free(c);                        /* zero-length TSDU: T_SENDZERO is not offered, ignored */
    if (ep->nss != NSS_CONN) return retry(ep, TPI_WHY_NSBUSY);
    for (;;) {
        size_t remaining = tpi_datalen(c->mp), chunk;
        uint32_t credit;
        int rc;
        if (remaining == 0) break;
        credit = ep->tx_granted - ep->tx_used;
        if (credit == 0) return retry(ep, TPI_WHY_CREDIT);
        chunk = remaining;
        if (chunk > credit) chunk = credit;
        if (chunk > NS_MAX_PAYLOAD) chunk = NS_MAX_PAYLOAD;
        tpi_copy_data(c->mp, 0, hub->msg.payload, chunk);
        rc = hub_submit(hub, NS_REQ_SEND, ep->h, ep->gen, ep->owner, 0, 0, 0, 0, 0, hub->msg.payload, chunk);
        if (rc == 0) {
            ep->tx_used += (uint32_t)chunk;
            hub->st.data_bytes_out += (uint32_t)chunk;
            tpi_trim_data(&hub->env.mem, &c->mp, chunk);
            continue;
        }
        if (rc == -NS_E_AGAIN) return retry(ep, TPI_WHY_NSBUSY);
        if (rc == -NS_E_NOBUFS) return retry(ep, TPI_WHY_CREDIT);
        if (is_lost_rc(rc)) { ep_ns_lost(ep); return done_free(c); }
        /* anything else means the NetStack's view of the connection differs from ours: end the connection */
        if (conn_died(ep, rc == -NS_E_NOTCONN ? TPI_ENOTCONN : TPI_EPROTO, 1) != 0) return retry(ep, TPI_WHY_MEM);
        return done_free(c);
    }
    return done_free(c);
}

static int h_exdata_req(pctx *c)
{
    tpi_ep *ep = c->ep;
    if (ep->crossing && !rx_state_conn(ep->state)) { ep->hub->st.crossing_drops++; return done_free(c); }
    return fatal(c, TPI_EPROTO);              /* ETSDU_size is T_INVALID: expedited data is refused */
}

/* ---- T_ORDREL_REQ ---- */
static int h_ordrel_req(pctx *c)
{
    tpi_ep *ep = c->ep;
    int rc;
    if (ep->kind != NS_KIND_TCP) return fatal(c, TPI_EPROTO);
    if (ep->state != TS_DATA_XFER && ep->state != TS_WREQ_ORDREL) {
        if (ep->crossing) { ep->hub->st.crossing_drops++; return done_free(c); }
        return fatal(c, TPI_EPROTO);
    }
    if (ep->nss != NSS_CONN) return retry(ep, TPI_WHY_NSBUSY);
    rc = ns_req(ep, NS_REQ_SHUTDOWN_TX, ep->h, ep->gen, 0, 0, 0, 0, 0, NULL, 0);
    if (rc == -NS_E_AGAIN) return retry(ep, TPI_WHY_NSBUSY);
    if (is_lost_rc(rc)) { ep_ns_lost(ep); return done_free(c); }
    if (rc != 0) {
        if (conn_died(ep, TPI_EPROTO, 1) != 0) return retry(ep, TPI_WHY_MEM);
        return done_free(c);
    }
    if (ep->state == TS_DATA_XFER) ep->state = TS_WIND_ORDREL;
    else {
        ep->state = TS_IDLE;
        ep->want_ip = ep->lip; ep->want_port = ep->req_port != 0 ? ep->lport : 0;   /* an ephemeral port is not kept: a re-bind to it would hit the old connection's TIME_WAIT (rc -98, live loop2) */
        rxq_drop_all(ep);
        plan_start(ep, (uint16_t)(PB(CLOSE_A) | PB(OPEN) | PB(BIND)), AF_REBIND);
    }
    return done_free(c);
}

/* ---- T_UNITDATA_REQ ---- */
static int h_unitdata_req(pctx *c)
{
    tpi_ep *ep = c->ep;
    tpi_hub *hub = ep->hub;
    int32_t dlen = get32(c->ctl + 4), doff = get32(c->ctl + 8), olen = get32(c->ctl + 12), ooff = get32(c->ctl + 16);
    uint32_t ip = 0, port = 0;
    size_t n;
    int32_t err = 0;
    int rc;
    if (ep->kind != NS_KIND_UDP || ep->state != TS_IDLE) return fatal(c, TPI_EPROTO);
    if (!tpi_data_only(c->mp)) return fatal(c, TPI_EPROTO);
    if (ep->nss == NSS_PLAN) return retry(ep, TPI_WHY_NSBUSY);
    if (ep->nss != NSS_READY) return fatal(c, TPI_EPROTO);
    n = tpi_datalen(c->mp);
    if (!rng_ok(c, doff, dlen, sizeof(tpi_unitdata_req)) || dlen != (int32_t)TPI_INETADDR_BYTES || parse_inet(c->ctl + doff, &ip, &port) != 0 ||
        ip == 0 || port == 0) err = TPI_TBADADDR;
    else if (!rng_ok(c, ooff, olen, sizeof(tpi_unitdata_req)) ||
             (olen > 0 && tpi_opt_check_strict(&ep->opt, ep->kind, ep->state, c->ctl + ooff, (size_t)olen) != 0)) err = TPI_TBADOPT;
    else if (n > NS_MAX_PAYLOAD) err = TPI_TBADDATA;
    else if (n == 0) return done_free(c);                       /* zero-length datagram: ignored */
    if (err == 0) {
        tpi_copy_data(c->mp, 0, hub->msg.payload, n);
        rc = hub_submit(hub, NS_REQ_SEND_TO, ep->h, ep->gen, ep->owner, 0, ip, port, 0, 0, hub->msg.payload, n);
        if (rc == -NS_E_AGAIN) return retry(ep, TPI_WHY_NSBUSY);
        if (is_lost_rc(rc)) { ep_ns_lost(ep); return done_free(c); }
        if (rc == 0) { hub->st.data_bytes_out += (uint32_t)n; return done_free(c); }
        err = rc == -NS_E_MSGSIZE ? TPI_TBADDATA : MAKE_TPI_EERROR(rc == -NS_E_NOMEM ? TPI_ENOMEM : TPI_ENOBUFS);
    }
    {   /* T_UDERROR_IND carries back the destination address (and no options) */
        tpi_mblk *m = mk_prim(hub, T_UDERROR_IND, sizeof(tpi_uderror_ind) + TPI_INETADDR_BYTES, TPI_M_PROTO);
        if (m == NULL) return retry(ep, TPI_WHY_MEM);
        put32(m->b_rptr + 4, (int32_t)TPI_INETADDR_BYTES); put32(m->b_rptr + 8, (int32_t)sizeof(tpi_uderror_ind));
        put32(m->b_rptr + 12, 0); put32(m->b_rptr + 16, 0); put32(m->b_rptr + 20, err);
        put_inet(m->b_rptr + sizeof(tpi_uderror_ind), ip, port);
        rxq_push(ep, m, 0, 0);
    }
    freemsg(hub, c->mp);
    tpi_rsrv(ep);
    return TPI_DONE;
}

/* ---- M_FLUSH ---- */
static int do_flush(tpi_ep *ep, tpi_mblk *mp)
{
    tpi_hub *hub = ep->hub;
    uint8_t f;
    if (tpi_blklen(mp) < 1) { freemsg(hub, mp); return TPI_DONE; }
    f = mp->b_rptr[0];
    if ((f & TPI_FLUSHW) && hub->env.flush_write) hub->env.flush_write(hub->env.ctx, ep);
    if (f & TPI_FLUSHR) {
        unsigned i, n = ep->rx_n, keep = 0;
        tpi_rxent tmp[TPI_RXQ];
        for (i = 0; i < n; i++) {                              /* data goes, control indications stay: losing a T_ORDREL_IND or T_DISCON_IND would break the state machine */
            tpi_rxent *e = &ep->rxq[(ep->rx_head + i) % TPI_RXQ];
            if (e->data) {
                if (e->consume_to && (int32_t)(e->consume_to - ep->consume_want) > 0) ep->consume_want = e->consume_to;
                freemsg(hub, e->mp);
            } else tmp[keep++] = *e;
            e->mp = NULL;
        }
        for (i = 0; i < keep; i++) ep->rxq[i] = tmp[i];
        ep->rx_head = 0; ep->rx_n = keep;
        ep_consume(ep);
        mp->b_rptr[0] = (uint8_t)(f & ~TPI_FLUSHW);
        up(ep, mp);                                            /* reply: the stream head flushes its read side */
        return TPI_DONE;
    }
    freemsg(hub, mp);
    return TPI_DONE;
}

static size_t min_prim_size(int32_t p)
{
    switch (p) {
    case T_CONN_REQ: return sizeof(tpi_conn_req);
    case T_CONN_RES: return sizeof(tpi_conn_res);
    case T_DISCON_REQ: return sizeof(tpi_discon_req);
    case T_DATA_REQ: return sizeof(tpi_data_req);
    case T_EXDATA_REQ: return sizeof(tpi_exdata_req);
    case T_INFO_REQ: return sizeof(tpi_info_req);
    case T_BIND_REQ: return sizeof(tpi_bind_req);
    case T_UNBIND_REQ: return sizeof(tpi_unbind_req);
    case T_UNITDATA_REQ: return sizeof(tpi_unitdata_req);
    case T_OPTMGMT_REQ: return sizeof(tpi_optmgmt_req);
    case T_ORDREL_REQ: return sizeof(tpi_ordrel_req);
    default: return 0;
    }
}

int tpi_wput(tpi_ep *ep, tpi_mblk *mp)
{
    tpi_hub *hub;
    pctx c;
    size_t clen;
    if (ep == NULL || mp == NULL) return TPI_DONE;
    hub = ep->hub;
    ep->retry_why = TPI_WHY_NONE;
    if (!ep->used || ep->dead) { hub->st.malformed++; freemsg(hub, mp); return TPI_DONE; }
    ep->n_in++;
    switch (mp->db_type) {
    case TPI_M_FLUSH: return do_flush(ep, mp);
    case TPI_M_DATA:
        hub->st.prims_in++;
        c.ep = ep; c.mp = mp; c.prim = T_DATA_REQ; c.clen = 0;
        if (ep->stale) return done_free(&c);
        if (ep->kind != NS_KIND_TCP) return fatal(&c, TPI_EPROTO);
        return send_data(&c);
    case TPI_M_PROTO: case TPI_M_PCPROTO: break;
    default: hub->st.unknown_type++; freemsg(hub, mp); return TPI_DONE;
    }
    hub->st.prims_in++;
    c.ep = ep; c.mp = mp;
    clen = tpi_ctllen(mp);
    if (clen < 4) {
        c.prim = -1;
        hub->st.malformed++;
        return fatal(&c, TPI_EPROTO);
    }
    c.clen = clen > TPI_MAX_CTL ? TPI_MAX_CTL : clen;
    tpi_copy_ctl(mp, 0, c.ctl, c.clen);
    c.prim = get32(c.ctl);
    if (mp->db_type == TPI_M_PCPROTO && c.prim != T_INFO_REQ) hub->st.pc_unexpected++;
    if (c.prim < T_FIRST_REQ || c.prim > T_LAST_REQ) return ack_err(&c, TPI_TNOTSUPPORT, 0);         /* an indication or an unknown number sent downstream (T_ERROR_ACK carries the number received) */
    if (ep->stale) {
        if (c.prim == T_INFO_REQ) return h_info_req(&c);
        if (ack_type_of(c.prim)) return ack_err(&c, TPI_TSYSERR, TPI_ENETDOWN);
        return done_free(&c);
    }
    if (c.clen < min_prim_size(c.prim) || clen > TPI_MAX_CTL || !tpi_data_only(mp)) {
        hub->st.malformed++;
        if (ack_type_of(c.prim)) return ack_err(&c, TPI_TSYSERR, TPI_EPROTO);
        return fatal(&c, TPI_EPROTO);
    }
    /* a primitive that is not T_INFO_REQ is refused in a transient wait state: the user has to wait for the acknowledgement */
    if (c.prim != T_INFO_REQ && (ep->state == TS_WACK_BREQ || ep->state == TS_WACK_UREQ || ep->state == TS_WACK_CRES)) {
        if (ack_type_of(c.prim)) return ack_err(&c, TPI_TOUTSTATE, 0);
        return fatal(&c, TPI_EPROTO);
    }
    if (c.prim != T_DATA_REQ && c.prim != T_ORDREL_REQ && c.prim != T_EXDATA_REQ && c.prim != T_UNITDATA_REQ) ep->crossing = 0;
    switch (c.prim) {
    case T_INFO_REQ:     return h_info_req(&c);
    case T_BIND_REQ:     return h_bind_req(&c);
    case T_UNBIND_REQ:   return h_unbind_req(&c);
    case T_OPTMGMT_REQ:  return h_optmgmt_req(&c);
    case T_CONN_REQ:     return h_conn_req(&c);
    case T_CONN_RES:     return h_conn_res(&c);
    case T_DISCON_REQ:   return h_discon_req(&c);
    case T_DATA_REQ:
        if (ep->kind != NS_KIND_TCP) return fatal(&c, TPI_EPROTO);
        return send_data(&c);
    case T_EXDATA_REQ:   return h_exdata_req(&c);
    case T_ORDREL_REQ:   return h_ordrel_req(&c);
    case T_UNITDATA_REQ: return h_unitdata_req(&c);
    default:             return ack_err(&c, TPI_TNOTSUPPORT, 0);
    }
}

/* ---------------------------------------------------------------------------------------------------- endpoint lifecycle */

int tpi_ep_open(tpi_hub *hub, tpi_ep *ep, uint8_t kind, uint32_t owner, void *user)
{
    if (hub == NULL || ep == NULL || (kind != NS_KIND_TCP && kind != NS_KIND_UDP)) return -TPI_E_INVAL;
    memset(ep, 0, sizeof *ep);
    ep->hub = hub; ep->user = user; ep->owner = owner; ep->kind = kind;
    ep->used = 1; ep->state = TS_UNBND; ep->ph = PH_END;
    tpi_opt_defaults(&ep->opt, kind);
    if (hub_register(hub, ep) != 0) { ep->used = 0; return -TPI_E_NOSPACE; }
    plan_start(ep, PB(OPEN), AF_OPEN);
    if (ep->nss == NSS_BROKEN) {                       /* the NetStack refused the OPEN (quota, no handle) */
        hub_unregister(hub, ep);
        ep->used = 0;
        return -TPI_E_NOMEM;
    }
    return 0;
}

void tpi_ep_close(tpi_ep *ep)
{
    tpi_hub *hub;
    if (ep == NULL || !ep->used) return;
    hub = ep->hub;
    rxq_drop_all(ep);
    ep_free_pre(ep);
    if (!ep->stale) ep_release_ns(ep);
    else { ep->h = ep->old_h = 0; }
    hub_unregister(hub, ep);
    ep->used = 0;
}

/* ---------------------------------------------------------------------------------------------------- events from the NetStack */

static tpi_ep *find_ep(tpi_hub *hub, const ns_hdr *h)
{
    unsigned i;
    for (i = 0; i < TPI_MAX_EPS; i++) {
        tpi_ep *ep = hub->eps[i];
        if (ep != NULL && ep->used && ep->h == h->handle && ep->h != 0 && ep->gen == h->gen && ep->owner == h->owner) return ep;
    }
    return NULL;
}

static tpi_ep *find_opening(tpi_hub *hub, uint32_t seq, uint32_t owner)
{
    unsigned i;
    for (i = 0; i < TPI_MAX_EPS; i++) {
        tpi_ep *ep = hub->eps[i];
        if (ep != NULL && ep->used && ep->ph == PH_WOPEN && ep->h == 0 && ep->open_seq == seq && ep->owner == owner) return ep;
    }
    return NULL;
}

static int ev_opened(tpi_hub *hub, const ns_hdr *h)
{
    tpi_ep *ep = find_opening(hub, h->seq, h->owner);
    unsigned i;
    if (ep != NULL) {
        ep->h = h->handle; ep->gen = h->gen;
        plan_run(ep);
        return TPI_DONE;
    }
    for (i = 0; i < TPI_ORPHANS; i++)
        if (hub->orph[i].used && hub->orph[i].seq == h->seq && hub->orph[i].owner == h->owner) {
            hub->orph[i].used = 0;
            hub->st.orphans_closed++;
            hub_close_handle(hub, h->handle, h->gen, h->owner);
            return TPI_DONE;
        }
    hub->st.ev_unknown++;
    return TPI_DONE;
}

static int ev_data(tpi_ep *ep, const ns_msg *ev)
{
    tpi_hub *hub = ep->hub;
    size_t n = ev->h.len;
    tpi_mblk *m;
    if (ep->kind != NS_KIND_TCP || n == 0 || n > NS_MAX_PAYLOAD || !(ep->state == TS_DATA_XFER || ep->state == TS_WIND_ORDREL) || ev->h.a0 != ep->rx_total) {
        hub->st.ev_bad++;
        return TPI_DONE;
    }
    m = mk_data_msg(hub, T_DATA_IND, sizeof(tpi_data_ind), 0, ev->payload, n);
    if (m == NULL) return TPI_RETRY;
    ep->rx_total += (uint32_t)n;
    hub->st.data_bytes_in += (uint32_t)n;
    rxq_push(ep, m, ep->rx_total, 1);
    tpi_rsrv(ep);
    return TPI_DONE;
}

static int ev_data_from(tpi_ep *ep, const ns_msg *ev)
{
    tpi_hub *hub = ep->hub;
    size_t n = ev->h.len;
    tpi_mblk *m;
    if (ep->kind != NS_KIND_UDP || ep->state != TS_IDLE || n > NS_MAX_PAYLOAD || ev->h.a2 != ep->rx_total) { hub->st.ev_bad++; return TPI_DONE; }
    m = mk_data_msg(hub, T_UNITDATA_IND, sizeof(tpi_unitdata_ind), TPI_INETADDR_BYTES, ev->payload, n);
    if (m == NULL) return TPI_RETRY;
    put32(m->b_rptr + 4, (int32_t)TPI_INETADDR_BYTES); put32(m->b_rptr + 8, (int32_t)sizeof(tpi_unitdata_ind));
    put32(m->b_rptr + 12, 0); put32(m->b_rptr + 16, 0);
    put_inet(m->b_rptr + sizeof(tpi_unitdata_ind), ev->h.a0, ev->h.a1);
    ep->rx_total += (uint32_t)n;
    hub->st.data_bytes_in += (uint32_t)n;
    rxq_push(ep, m, ep->rx_total ? ep->rx_total : 1u, 1);
    tpi_rsrv(ep);
    return TPI_DONE;
}

static int ev_connected(tpi_ep *ep, const ns_msg *ev)
{
    tpi_hub *hub = ep->hub;
    if (ep->state == TS_WCON_CREQ) {
        tpi_mblk *m = mk_prim(hub, T_CONN_CON, sizeof(tpi_conn_con) + TPI_INETADDR_BYTES, TPI_M_PROTO);
        if (m == NULL) return TPI_RETRY;
        put32(m->b_rptr + 4, (int32_t)TPI_INETADDR_BYTES); put32(m->b_rptr + 8, (int32_t)sizeof(tpi_conn_con));
        put32(m->b_rptr + 12, 0); put32(m->b_rptr + 16, 0);
        put_inet(m->b_rptr + sizeof(tpi_conn_con), ev->h.a0, ev->h.a1);
        ep->peer_ip = ev->h.a0; ep->peer_port = ev->h.a1;
        ep->state = TS_DATA_XFER; ep->consumable = 1;
        rxq_push(ep, m, 0, 0);
        tpi_rsrv(ep);
        return TPI_DONE;
    }
    if (ep->state == TS_DATA_XFER || ep->state == TS_WACK_CRES || ep->nss == NSS_PLAN) {   /* an accepted connection: already announced by T_OK_ACK */
        ep->peer_ip = ev->h.a0; ep->peer_port = ev->h.a1;
        return TPI_DONE;
    }
    hub->st.ev_bad++;
    return TPI_DONE;
}

static int ev_ordrel(tpi_ep *ep)
{
    tpi_hub *hub = ep->hub;
    tpi_mblk *m;
    if (ep->kind != NS_KIND_TCP || !(ep->state == TS_DATA_XFER || ep->state == TS_WIND_ORDREL)) { hub->st.ev_bad++; return TPI_DONE; }
    m = mk_prim(hub, T_ORDREL_IND, sizeof(tpi_ordrel_ind), TPI_M_PROTO);
    if (m == NULL) return TPI_RETRY;
    rxq_push(ep, m, 0, 0);
    if (ep->state == TS_DATA_XFER) ep->state = TS_WREQ_ORDREL;
    else {                                                /* both directions are done: the handle is recycled (the queued data is still delivered) */
        ep->state = TS_IDLE;
        ep->want_ip = ep->lip; ep->want_port = ep->req_port != 0 ? ep->lport : 0;   /* an ephemeral port is not kept: a re-bind to it would hit the old connection's TIME_WAIT (rc -98, live loop2) */
        plan_start(ep, (uint16_t)(PB(CLOSE_A) | PB(OPEN) | PB(BIND)), AF_REBIND);
    }
    tpi_rsrv(ep);
    return TPI_DONE;
}

static int ev_disconnected(tpi_ep *ep, const ns_msg *ev)
{
    tpi_hub *hub = ep->hub;
    uint32_t reason = ev->h.a0;
    if (ep->kind != NS_KIND_TCP) { hub->st.ev_bad++; return TPI_DONE; }
    if (ep->state == TS_IDLE && ep->nss == NSS_PLAN) return TPI_DONE;       /* the echo of our own recycle */
    if (reason == 0) {
        if (ep->state == TS_IDLE || ep->state == TS_UNBND) return TPI_DONE;
        /* a graceful end although we did not see both orderly releases: end it like an abort */
    }
    if (!is_state_conn(ep->state)) { hub->st.ev_bad++; return TPI_DONE; }
    if (conn_died(ep, reason == 0 ? TPI_ECONNRESET : map_reason(reason), 0) != 0) return TPI_RETRY;
    tpi_rsrv(ep);
    return TPI_DONE;
}

static int ev_conn_ind(tpi_ep *ep, const ns_msg *ev)
{
    tpi_hub *hub = ep->hub;
    unsigned i;
    tpi_mblk *m;
    int slot = -1;
    if (ep->kind != NS_KIND_TCP || !ep->listening || !(ep->state == TS_IDLE || ep->state == TS_WRES_CIND) || ep->nss != NSS_READY) { hub->st.ev_bad++; return TPI_DONE; }
    for (i = 0; i < TPI_MAX_PEND; i++) if (!ep->pend[i].used) { slot = (int)i; break; }
    if (slot < 0 || ep->npend >= ep->conind || pend_find(ep, ev->h.seq) >= 0) {
        hub->st.ev_bad++;
        (void)ns_req(ep, NS_REQ_REJECT, ep->h, ep->gen, ev->h.seq, 0, 0, 0, 0, NULL, 0);
        return TPI_DONE;
    }
    m = mk_prim(hub, T_CONN_IND, sizeof(tpi_conn_ind) + TPI_INETADDR_BYTES, TPI_M_PROTO);
    if (m == NULL) return TPI_RETRY;
    put32(m->b_rptr + 4, (int32_t)TPI_INETADDR_BYTES); put32(m->b_rptr + 8, (int32_t)sizeof(tpi_conn_ind));
    put32(m->b_rptr + 12, 0); put32(m->b_rptr + 16, 0); put32(m->b_rptr + 20, (int32_t)ev->h.seq);
    put_inet(m->b_rptr + sizeof(tpi_conn_ind), ev->h.a2, ev->h.a3);
    ep->pend[slot].used = 1; ep->pend[slot].seq = ev->h.seq; ep->pend[slot].ip = ev->h.a2; ep->pend[slot].port = ev->h.a3;
    ep->npend++;
    ep->state = TS_WRES_CIND;
    rxq_push(ep, m, 0, 0);
    tpi_rsrv(ep);
    return TPI_DONE;
}

static int ev_conn_cancel(tpi_ep *ep, const ns_msg *ev)
{
    tpi_hub *hub = ep->hub;
    int pi = pend_find(ep, ev->h.seq);
    tpi_mblk *m;
    if (pi < 0) return TPI_DONE;                           /* accepted or rejected meanwhile */
    m = mk_discon_ind(hub, map_reason(ev->h.a0), (int32_t)ev->h.seq);
    if (m == NULL) return TPI_RETRY;
    pend_remove(ep, pi);
    rxq_push(ep, m, 0, 0);
    tpi_rsrv(ep);
    return TPI_DONE;
}

int tpi_event(tpi_hub *hub, const ns_msg *ev)
{
    tpi_ep *ep;
    hub->st.ev_in++;
    if (ev->h.abi != NS_ABI_VERSION || ev->h.epoch != hub->epoch) { hub->st.ev_stale++; return TPI_DONE; }
    if (ev->h.len > NS_MAX_PAYLOAD) { hub->st.ev_bad++; return TPI_DONE; }
    if (ev->h.type == NS_EV_OPENED) return ev_opened(hub, &ev->h);
    if (ev->h.type < NS_EV_OPENED || ev->h.type > NS_EV_CONN_CANCEL) { hub->st.ev_unknown++; return TPI_DONE; }   /* network events (0x90..) are not ours */
    ep = find_ep(hub, &ev->h);
    if (ep == NULL) { hub->st.ev_unknown++; return TPI_DONE; }
    if (ep->dead || ep->stale) { hub->st.ev_unknown++; return TPI_DONE; }
    switch (ev->h.type) {
    case NS_EV_BOUND:
        if (ep->nss == NSS_PLAN && ep->ph == PH_WBOUND) {
            ep->lip = ev->h.a0; ep->lport = ev->h.a1;
            if (ep->after != AF_REBIND) { ep->want_ip = ev->h.a0; ep->want_port = ev->h.a1; }
            ep->bound_seen |= SEEN_BOUND;
            plan_run(ep);
        } else hub->st.ev_bad++;
        return TPI_DONE;
    case NS_EV_LISTENING:
        if (ep->nss == NSS_PLAN && ep->ph == PH_WLISTEN) { ep->bound_seen |= SEEN_LISTENING; plan_run(ep); } else hub->st.ev_bad++;
        return TPI_DONE;
    case NS_EV_CONNECTED:  return ev_connected(ep, ev);
    case NS_EV_CONN_IND:   return ev_conn_ind(ep, ev);
    case NS_EV_DATA_IND:   return ev_data(ep, ev);
    case NS_EV_DATA_FROM:  return ev_data_from(ep, ev);
    case NS_EV_ORDREL_IND: return ev_ordrel(ep);
    case NS_EV_SEND_CREDIT:
        if ((int32_t)(ev->h.a0 - ep->tx_granted) > 0) ep->tx_granted = ev->h.a0;
        if (ep->retry_why == TPI_WHY_CREDIT) { ep->retry_why = TPI_WHY_NONE; wake(ep); }
        return TPI_DONE;
    case NS_EV_DISCONNECTED: return ev_disconnected(ep, ev);
    case NS_EV_CONN_CANCEL: return ev_conn_cancel(ep, ev);
    case NS_EV_ERROR:
        hub->st.ev_shadow_err++;                           /* every ERROR event shadows an ns_submit that already returned an error */
        return TPI_DONE;
    default:
        hub->st.ev_unknown++;
        return TPI_DONE;
    }
}

/* ---------------------------------------------------------------------------------------------------- housekeeping, restart, checks */

void tpi_hub_run(tpi_hub *hub)
{
    unsigned i;
    for (i = 0; i < TPI_CLOSEQ; i++) {
        int rc;
        if (!hub->closeq[i].used) continue;
        rc = hub_submit(hub, NS_REQ_CLOSE, hub->closeq[i].h, hub->closeq[i].gen, hub->closeq[i].owner, 0, 0, 0, 0, 0, NULL, 0);
        if (rc == -NS_E_AGAIN) break;
        hub->closeq[i].used = 0;
    }
    for (i = 0; i < TPI_MAX_EPS; i++) {
        tpi_ep *ep = hub->eps[i];
        if (ep == NULL || !ep->used) continue;
        if (ep->owed != OWED_NONE) { ep_lost_notify(ep, TPI_ENETDOWN); continue; }
        if (ep->dead || ep->stale) continue;
        if (ep->eng_blocked) plan_run(ep);
        ep_consume(ep);
    }
}

void tpi_hub_ns_restart(tpi_hub *hub, uint16_t new_epoch)
{
    unsigned i;
    hub->epoch = new_epoch;
    memset(hub->closeq, 0, sizeof hub->closeq);
    memset(hub->orph, 0, sizeof hub->orph);
    for (i = 0; i < TPI_MAX_EPS; i++) {
        tpi_ep *ep = hub->eps[i];
        if (ep == NULL || !ep->used) continue;
        if (ep->stale && ep->owed == OWED_NONE) continue;
        ep->stale = 0;                                    /* ep_lost_notify skips an endpoint already told; this one is told now */
        ep_lost_notify(ep, TPI_ECONNRESET);
    }
}


int tpi_ep_check(const tpi_ep *ep)
{
    unsigned i, cnt = 0;
    if (!ep->used) return 0;
    if (ep->kind != NS_KIND_TCP && ep->kind != NS_KIND_UDP) return 1;
    if (ep->state < TS_UNBND || ep->state >= TS_NOSTATES) return 2;
    if (ep->dead) { if (ep->rx_n != 0 || ep->pre != NULL || ep->h != 0 || ep->old_h != 0) return 3; return 0; }
    if (ep->rx_n > TPI_RXQ) return 4;
    for (i = 0; i < TPI_MAX_PEND; i++) if (ep->pend[i].used) cnt++;
    if (cnt != ep->npend) return 5;
    if (ep->npend > ep->conind && !ep->stale) return 6;
    if (ep->state == TS_UNBND && (ep->listening || ep->npend)) return 7;
    if (ep->kind == NS_KIND_UDP && (ep->npend || ep->listening || ep->conind)) return 8;
    if (ep->state == TS_WRES_CIND && ep->npend == 0) return 9;
    if (ep->state == TS_IDLE && ep->npend != 0 && ep->nss != NSS_PLAN && !ep->stale) return 10;
    if (ep->tx_used - ep->tx_granted != 0 && (int32_t)(ep->tx_granted - ep->tx_used) < 0) return 11;
    if ((int32_t)(ep->consumed - ep->consume_want) > 0) return 12;
    if (ep->stale) { if (ep->h != 0 || ep->old_h != 0 || ep->pre != NULL) return 13; return 0; }
    if (ep->nss == NSS_PLAN && ep->plan == 0) return 14;
    if (ep->nss != NSS_PLAN && ep->plan != 0) return 15;
    if (is_state_conn(ep->state) && ep->nss != NSS_CONN) return 16;
    if (ep->nss == NSS_CONN && !is_state_conn(ep->state)) return 17;
    if (ep->nss == NSS_READY && ep->h == 0) return 18;
    if (ep->listening && ep->nss == NSS_READY && ep->state != TS_IDLE && ep->state != TS_WRES_CIND) return 19;
    if (ep->state == TS_WACK_BREQ || ep->state == TS_WACK_UREQ || ep->state == TS_WACK_CRES) { if (ep->nss != NSS_PLAN || ep->pre == NULL) return 20; }
    else if (ep->state != TS_IDLE || ep->nss != NSS_PLAN) { if (ep->pre != NULL && ep->nss != NSS_PLAN && ep->state != TS_UNBND && ep->state != TS_IDLE) return 21; }
    if (ep->consumable && ep->h == 0) return 22;
    if (ep->nss == NSS_NONE) return 23;
    return 0;
}

int tpi_hub_check(const tpi_hub *hub)
{
    unsigned i, j;
    for (i = 0; i < TPI_MAX_EPS; i++) {
        const tpi_ep *a = hub->eps[i];
        if (a == NULL) continue;
        if (!a->used || a->hub != hub) return 100;
        for (j = i + 1; j < TPI_MAX_EPS; j++) if (hub->eps[j] == a) return 101;
        if (a->h != 0)
            for (j = i + 1; j < TPI_MAX_EPS; j++) {
                const tpi_ep *b = hub->eps[j];
                if (b != NULL && b->used && b->h == a->h && b->gen == a->gen && b->owner == a->owner) return 102;
            }
        { int r = tpi_ep_check(a); if (r) return r; }
    }
    return 0;
}
