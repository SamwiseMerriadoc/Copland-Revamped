/*
 * tdrv.h -- the "fake module" of the NetStack tests: talks to the stack ONLY through ns_submit / ns_poll, with a
 * virtual clock (the port's host clock).  Header-only (static functions), shared by ns_tests, ns_many, be_ns.
 *
 * It follows the module rules of SHIM_DESIGN section 2: keeps its own table of endpoints (handle, generation,
 * owner), sends SEND only within the granted credit, answers every DATA event with CONSUME, checks every event
 * (epoch, abi, offsets continuous, ORDREL after all data, nothing after DISCONNECTED).
 */
#ifndef TDRV_H
#define TDRV_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lwip/memp.h"
#include "lwip/stats.h"
#include "net_port.h"
#include "ns.h"

static int g_pass, g_fail;
#define CHECK(cond, what)                                                                          \
    do {                                                                                           \
        if (cond) { g_pass++; printf("  ok   %s\n", what); }                                      \
        else      { g_fail++; printf("  FAIL %s  (%s:%d)\n", what, __FILE__, __LINE__); }         \
    } while (0)
/* quiet variant for loops: counts a failure, prints only failures */
#define CHECKQ(cond, what)                                                                         \
    do { if (cond) g_pass++; else { g_fail++; printf("  FAIL %s  (%s:%d)\n", what, __FILE__, __LINE__); } } while (0)

#define IP_LO 0x7F000001u

typedef struct tep {
    int      used;
    uint32_t h, gen, owner;
    int      kind;
    /* what the events said */
    int      opened, bound, listening, connected, got_ordrel, ndisc, ncancel, nerr, nconnect;
    uint32_t bound_ip, bound_port, peer_ip, peer_port, local_port;
    uint32_t disc_reason, disc_count, ordrel_count, cancel_reason;
    uint32_t last_err, last_err_req;
    uint32_t credit, sent;                 /* TX credit (cumulative) and bytes sent */
    uint32_t rx_total, consumed;           /* RX offset, bytes consumed */
    uint32_t data_events;
    int      seq_err, order_err;           /* protocol violations seen */
    int      auto_consume;                 /* CONSUME at once (default 1) */
    /* data sink and source */
    uint8_t *rx; size_t rxcap;
    const uint8_t *tx; size_t txlen, txpos;
    int      echo;                         /* tx = rx, txlen follows rx_total */
    int      echo_overflow;                /* round 58: echo mode, and rx_total went past rxcap: only the stored bytes are ever echoed (never memory past the buffer); the owner must treat it as an error */
    int      shut_when_done;               /* SHUTDOWN_TX after tx is exhausted (and, for echo, after ORDREL) */
    int      shut_sent;
    /* UDP */
    uint32_t from_ip, from_port; uint32_t ndgram;
    /* CONN_IND queue */
    struct { uint32_t seq, h, gen, ip, port; } ci[16];
    int      nci;
} tep;

static ns_t     g_ns;
static tep      g_ep[NS_MAX_HANDLES + 1];
static uint32_t g_seq;
static int      g_stopped;
static unsigned g_unexpected;
static unsigned g_nopened, g_nconnected, g_nconn_ind, g_ndata_ev;   /* coverage counters (the fuzzers print them) */
static uint32_t g_last_open;

static void tdrv_idle(void *ctx, uint32_t ms) { (void)ctx; net_port_host_time_advance_ms(ms); }

static int tdrv_start(uint16_t epoch)
{
    int r;
    memset(g_ep, 0, sizeof g_ep);
    g_stopped = 0; g_unexpected = 0;
    net_port_host_seed_fixed(0xC0FFEEu + epoch);
    r = ns_create(&g_ns, epoch);
    if (r == 0) ns_set_idle_hook(&g_ns, tdrv_idle, NULL);
    return r;
}

/* ---- sending ---- */
static ns_msg g_m;

static int tdrv_rq_raw(uint16_t type, uint32_t h, uint32_t gen, uint32_t owner, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                       const void *pl, size_t pllen)
{
    memset(&g_m.h, 0, sizeof g_m.h);
    g_m.h.abi = NS_ABI_VERSION; g_m.h.type = type; g_m.h.epoch = g_ns.epoch; g_m.h.gen = (uint16_t)gen;
    g_m.h.handle = h; g_m.h.seq = ++g_seq; g_m.h.owner = owner;
    g_m.h.a0 = a0; g_m.h.a1 = a1; g_m.h.a2 = a2; g_m.h.a3 = a3;
    g_m.h.len = (uint32_t)pllen;
    if (pllen) memcpy(g_m.payload, pl, pllen);
    return ns_submit(&g_ns, &g_m, sizeof(ns_hdr) + pllen);
}

static int tdrv_rq(const tep *e, uint16_t type, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, size_t pllen)
{
    return tdrv_rq_raw(type, e->h, e->gen, e->owner, a0, a1, a2, a3, pl, pllen);
}

/* ---- events ---- */
static int tdrv_flush_tx(tep *e);

static void tdrv_consume(tep *e)
{
    if (e->consumed != e->rx_total) {
        int r = tdrv_rq(e, NS_REQ_CONSUME, e->rx_total, 0, 0, 0, NULL, 0);
        if (r == 0) e->consumed = e->rx_total; else g_unexpected++;
    }
}

/* network events (0x90..0x9F: FRAME_OUT, IFACE_EVENT, DNS_RESULT, PING_RESULT) are handed to this function when a test sets it */
static void (*g_tdrv_other)(const ns_event *);

static void tdrv_event(const ns_event *ev)
{
    tep *e;
    uint32_t idx = ev->h.handle;
    if (ev->h.type >= 0x90 && ev->h.type <= 0x9F && g_tdrv_other) { g_tdrv_other(ev); return; }
    if (ev->h.abi != NS_ABI_VERSION || ev->h.epoch != g_ns.epoch) { g_unexpected++; printf("  BAD event header type %x\n", ev->h.type); return; }
    if (ev->h.type == NS_EV_STOPPED) { g_stopped = 1; return; }
    if (ev->h.type == NS_EV_ERROR && (idx == 0 || idx > NS_MAX_HANDLES)) return;     /* echo of a request that named a bad handle */
    if (idx == 0 || idx > NS_MAX_HANDLES) { g_unexpected++; printf("  event %x with handle %u\n", ev->h.type, (unsigned)idx); return; }
    e = &g_ep[idx];
    switch (ev->h.type) {
    case NS_EV_OPENED:
        memset(e, 0, sizeof *e);
        g_nopened++; g_last_open = idx;
        e->used = 1; e->h = idx; e->gen = ev->h.gen; e->owner = ev->h.owner; e->kind = (int)ev->h.a0; e->opened = 1; e->auto_consume = 1;
        break;
    case NS_EV_BOUND:     e->bound = 1; e->bound_ip = ev->h.a0; e->bound_port = ev->h.a1; break;
    case NS_EV_LISTENING: e->listening = 1; break;
    case NS_EV_CONNECTED:
        g_nconnected++;
        e->connected = 1; e->nconnect++; e->peer_ip = ev->h.a0; e->peer_port = ev->h.a1; e->local_port = ev->h.a2;
        e->credit = e->sent = e->rx_total = e->consumed = 0; e->data_events = 0; e->got_ordrel = 0; e->shut_sent = 0;
        break;
    case NS_EV_CONN_IND:
        g_nconn_ind++;
        if (e->nci < 16) {
            e->ci[e->nci].seq = ev->h.seq; e->ci[e->nci].h = ev->h.a0; e->ci[e->nci].gen = ev->h.a1;
            e->ci[e->nci].ip = ev->h.a2; e->ci[e->nci].port = ev->h.a3; e->nci++;
        }
        break;
    case NS_EV_CONN_CANCEL: e->ncancel++; e->cancel_reason = ev->h.a0; break;
    case NS_EV_DATA_IND:
        g_ndata_ev++;
        if (ev->h.a0 != e->rx_total) e->seq_err++;
        if (e->got_ordrel) e->order_err++;           /* data after ORDREL_IND: S5 violated */
        if (ev->h.len == 0 || ev->h.len > NS_MAX_PAYLOAD) e->seq_err++;
        if (e->rx && e->rx_total + ev->h.len <= e->rxcap) memcpy(e->rx + e->rx_total, ev->payload, ev->h.len);
        else if (e->echo) e->echo_overflow = 1;
        e->rx_total += ev->h.len; e->data_events++;
        if (e->auto_consume) tdrv_consume(e);
        break;
    case NS_EV_DATA_FROM:
        e->from_ip = ev->h.a0; e->from_port = ev->h.a1; e->ndgram++;
        if (e->rx && e->rx_total + ev->h.len <= e->rxcap) memcpy(e->rx + e->rx_total, ev->payload, ev->h.len);
        else if (e->echo) e->echo_overflow = 1;
        e->rx_total += ev->h.len; e->data_events++;
        if (e->auto_consume) tdrv_consume(e);
        break;
    case NS_EV_ORDREL_IND:
        e->got_ordrel = 1; e->ordrel_count = ev->h.a0;
        if (ev->h.a0 != e->data_events) e->order_err++;   /* the count must be what we have seen */
        break;
    case NS_EV_SEND_CREDIT:
        if ((int32_t)(ev->h.a0 - e->credit) < 0) e->seq_err++;
        e->credit = ev->h.a0;
        break;
    case NS_EV_DISCONNECTED:
        e->ndisc++; e->disc_reason = ev->h.a0; e->disc_count = ev->h.a1; e->connected = 0;
        break;
    case NS_EV_ERROR: e->nerr++; e->last_err = ev->h.a0; e->last_err_req = ev->h.a1; break;
    case NS_EV_ADDRS: e->bound_ip = ev->h.a0; e->bound_port = ev->h.a1; e->peer_ip = ev->h.a2; e->peer_port = ev->h.a3; break;
    default: g_unexpected++; printf("  unexpected event %x\n", ev->h.type); break;
    }
}

/* send what credit allows from tx / echo; returns 1 if anything was sent */
static int tdrv_flush_tx(tep *e)
{
    int any = 0;
    size_t total;
    if (!e->used || !e->connected) return 0;
    for (;;) {
        uint32_t avail_credit = e->credit - e->sent;
        size_t want, n;
        const uint8_t *src;
        if (e->echo) { src = e->rx; total = e->rx_total; if (e->echo_overflow) total = e->txpos; }      /* round 58: after an overflow nothing more is echoed (the bytes were never stored) */ else { src = e->tx; total = e->txlen; }
        if (src == NULL || total <= e->txpos || (int32_t)avail_credit <= 0) break;
        want = total - e->txpos;
        n = want < avail_credit ? want : avail_credit;
        if (n > NS_MAX_PAYLOAD) n = NS_MAX_PAYLOAD;
        if (tdrv_rq(e, NS_REQ_SEND, 0, 0, 0, 0, src + e->txpos, n) != 0) break;
        e->txpos += n; e->sent += (uint32_t)n; any = 1;
    }
    if (e->shut_when_done && !e->shut_sent && e->connected) {
        size_t tot = e->echo ? e->rx_total : e->txlen;
        int done = e->txpos >= tot && (!e->echo || e->got_ordrel);
        if (done && tdrv_rq(e, NS_REQ_SHUTDOWN_TX, 0, 0, 0, 0, NULL, 0) == 0) { e->shut_sent = 1; any = 1; }
    }
    return any;
}

/* one round: poll events until none, then send; returns number of events handled */
static unsigned tdrv_round(void)
{
    ns_event ev;
    unsigned n = 0, i;
    while (ns_poll(&g_ns, &ev, 0) == 0) { tdrv_event(&ev); n++; }
    for (i = 1; i <= NS_MAX_HANDLES; i++) if (g_ep[i].used && tdrv_flush_tx(&g_ep[i])) n++;
    return n;
}

/* ONE event (or one tx flush); returns 0 when nothing happened: lets a test stop in the middle of a transfer */
static int tdrv_step(void)
{
    ns_event ev;
    unsigned i;
    int did = 0;
    if (ns_poll(&g_ns, &ev, 0) == 0) { tdrv_event(&ev); did = 1; }
    for (i = 1; i <= NS_MAX_HANDLES; i++) if (g_ep[i].used && tdrv_flush_tx(&g_ep[i])) did = 1;
    return did;
}

/* run until cond() or `max_ms` of virtual time passed; the clock moves through ns_poll's idle hook (10 ms per wait) */
typedef int (*tdrv_cond)(void *);
static int tdrv_until(tdrv_cond cond, void *ctx, uint32_t max_ms)
{
    uint32_t t0 = net_port_millis();
    for (;;) {
        ns_event ev;
        (void)tdrv_round();
        if (cond && cond(ctx)) return 1;
        if ((uint32_t)(net_port_millis() - t0) >= max_ms) return 0;
        if (ns_poll(&g_ns, &ev, 10) == 0) tdrv_event(&ev);     /* waits (advances the clock) when nothing is ready */
    }
}
static void tdrv_idle_ms(uint32_t ms) { (void)tdrv_until(NULL, NULL, ms); }

/* conditions */
static int c_connected(void *p) { return ((tep *)p)->connected; }
static int c_disc(void *p)      { return ((tep *)p)->ndisc > 0; }
static int c_ordrel(void *p)    { return ((tep *)p)->got_ordrel; }
static int c_nci(void *p)       { return ((tep *)p)->nci > 0; }
static int c_err(void *p)       { return ((tep *)p)->nerr > 0; }

/* ---- synchronous helpers (request, then run the loop until the reply) ---- */
static tep *tdrv_open(uint32_t owner, int kind)
{
    unsigned n0 = g_nopened;
    if (tdrv_rq_raw(NS_REQ_OPEN, 0, 0, owner, (uint32_t)kind, 0, 0, 0, NULL, 0) != 0) return NULL;
    (void)tdrv_round();
    return (g_nopened == n0) ? NULL : &g_ep[g_last_open];
}
static int tdrv_bind(tep *e, uint32_t ip, uint32_t port)
{
    int r = tdrv_rq(e, NS_REQ_BIND, ip, port, 0, 0, NULL, 0);
    (void)tdrv_round();
    return r;
}
static int tdrv_listen(tep *e, uint32_t backlog)
{
    int r = tdrv_rq(e, NS_REQ_LISTEN, backlog, 0, 0, 0, NULL, 0);
    (void)tdrv_round();
    return r;
}
static int tdrv_connect(tep *e, uint32_t ip, uint32_t port)
{
    return tdrv_rq(e, NS_REQ_CONNECT, ip, port, 0, 0, NULL, 0);
}
/* accept connection #k (index into the CONN_IND list) of listener l onto the opened endpoint r */
static int tdrv_accept(tep *l, int k, tep *r)
{
    int rc;
    if (k >= l->nci) return -1;
    /* ACCEPT carries the connection seq of CONN_IND in the header's seq field */
    memset(&g_m.h, 0, sizeof g_m.h);
    g_m.h.abi = NS_ABI_VERSION; g_m.h.type = NS_REQ_ACCEPT; g_m.h.epoch = g_ns.epoch; g_m.h.gen = (uint16_t)l->gen;
    g_m.h.handle = l->h; g_m.h.seq = l->ci[k].seq; g_m.h.owner = l->owner; g_m.h.a0 = r->h; g_m.h.a1 = r->gen;
    rc = ns_submit(&g_ns, &g_m, sizeof(ns_hdr));
    if (rc == 0) { memmove(&l->ci[k], &l->ci[k + 1], (size_t)(l->nci - k - 1) * sizeof l->ci[0]); l->nci--; }
    return rc;
}
static int tdrv_close(tep *e)
{
    int r = tdrv_rq(e, NS_REQ_CLOSE, 0, 0, 0, 0, NULL, 0);
    if (r == 0) e->used = 0;
    return r;
}

/* ---- memory counters (lwIP statistics; the tests build with -DNET_LWIP_STATS) ---- */
typedef struct { unsigned heap; unsigned pool[MEMP_MAX]; } memsnap;
static const char *const g_pool_name[MEMP_MAX] = {
#define LWIP_MEMPOOL(name, num, size, desc) #name,
#include "lwip/priv/memp_std.h"
};
static void snap(memsnap *s)
{
    int i;
    s->heap = (unsigned)lwip_stats.mem.used;
    for (i = 0; i < MEMP_MAX; i++) s->pool[i] = (unsigned)memp_pools[i]->stats->used;
}
static int snap_same(const memsnap *a, const memsnap *b, const char *what)
{
    int i, same = 1;
    if (a->heap != b->heap) { printf("  %s: heap in use %u -> %u\n", what, a->heap, b->heap); same = 0; }
    for (i = 0; i < MEMP_MAX; i++)
        if (a->pool[i] != b->pool[i]) { printf("  %s: pool %s in use %u -> %u\n", what, g_pool_name[i], a->pool[i], b->pool[i]); same = 0; }
    return same;
}
/* after destroy: let lwIP's own timers run so TIME_WAIT pcbs and the tcp timer entry go away */
#include "lwip/timeouts.h"
static void tdrv_settle_raw(uint32_t ms)
{
    uint32_t t;
    for (t = 0; t < ms; t += 100) { net_port_host_time_advance_ms(100); sys_check_timeouts(); }
}

#endif
