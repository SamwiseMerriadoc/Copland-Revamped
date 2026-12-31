/*
 * ethdrv.h -- the fake MODULE of the Ethernet tests: talks to the stack only through ns_submit / ns_poll (like tdrv.h), plays
 * the NIC driver (every FRAME_OUT event goes to the in-memory peer of netpeer.h, whatever the peer answers goes back with
 * FRAME_IN), records every network event, and has helpers for the network requests.  Virtual clock only.
 */
#ifndef ETHDRV_H
#define ETHDRV_H

#include "tdrv.h"
#include "netpeer.h"
#include "lwip/netif.h"
#include "lwip/dhcp.h"
#include "ns_priv.h"

static const uint8_t US_MAC[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x10 };
#define OWN 7u

static peer      P;
static int       g_tap_drop;           /* the "cable" loses every frame the stack sends */
static unsigned  g_nfo, g_nfo_drops_seen;
static uint32_t  g_fo_last_a0;
static uint8_t   g_fo_last[1600]; static unsigned g_fo_last_len;
static unsigned  g_fi_ok, g_fi_rej;

typedef struct { uint32_t kind, a1, a2, a3, seq; int has_info; ns_ifinfo info; uint32_t t; } ifev;
#define MAXIFE 1024
static ifev     g_ife[MAXIFE]; static unsigned g_nife;
typedef struct { uint32_t seq, err, n, ip0, ip[4]; unsigned len; } dnsr;
static dnsr     g_dnsr[64]; static unsigned g_ndnsr;
typedef struct { uint32_t seq, err, rtt, pseq, plen; } pingr;
static pingr    g_pingr[64]; static unsigned g_npingr;
static unsigned g_ev_unknown;
#define FLOG 256
typedef struct { uint16_t len; uint8_t d[1520]; } flog_e;
static flog_e   g_flog[FLOG]; static unsigned g_nflog;     /* every FRAME_OUT since the last eth_clear_logs / eth_boot (first FLOG kept) */

static void eth_event(const ns_event *ev);
static void (*g_deliver_filter)(uint8_t *f, size_t *n);   /* fuzzer: may change or drop (n = 0) every frame the peer sends back */
static void (*g_frame_sink)(const uint8_t *f, unsigned n);   /* two-process test: FRAME_OUT goes here instead of the in-memory peer */
static void (*g_peer_cfg)(void);     /* called after peer_init: lets a test configure the peer before the first frame */
static memsnap g_s0;                   /* lwIP pools right after ns_create: every test ends by comparing with it */

static int eth_rq(uint16_t type, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, size_t n)
{
    return tdrv_rq_raw(type, 0, 0, OWN, a0, a1, a2, a3, pl, n);
}
static int eth_frame_in(const uint8_t *f, size_t n)
{
    static ns_msg m;
    int r;
    memset(&m.h, 0, sizeof m.h);
    m.h.abi = NS_ABI_VERSION; m.h.type = NS_REQ_FRAME_IN; m.h.epoch = g_ns.epoch; m.h.owner = OWN; m.h.seq = ++g_seq; m.h.len = (uint32_t)n;
    memcpy(m.payload, f, n > sizeof m.payload ? sizeof m.payload : n);   /* a longer `n` only changes the length field: ns_submit must refuse it */
    r = ns_submit(&g_ns, &m, sizeof(ns_hdr) + n);
    if (r == 0) g_fi_ok++; else g_fi_rej++;
    return r;
}

/* hand the peer's pending answers to the stack */
static unsigned eth_deliver(void)
{
    unsigned i, done = 0;
    for (i = 0; i < P.nout; i++) {
        int r;
        size_t fl = P.out[i].len;
        if (g_deliver_filter) g_deliver_filter(P.out[i].d, &fl);
        if (fl == 0) { done++; continue; }
        r = eth_frame_in(P.out[i].d, fl);
        if (r == -NS_E_AGAIN) break;
        done++;
    }
    if (done < P.nout) memmove(&P.out[0], &P.out[done], (P.nout - done) * sizeof P.out[0]);
    P.nout -= done;
    return done;
}

static void eth_event(const ns_event *ev)
{
    switch (ev->h.type) {
    case NS_EV_FRAME_OUT:
        g_nfo++; g_nfo_drops_seen = ev->h.a1; g_fo_last_a0 = ev->h.a0;
        g_fo_last_len = ev->h.len; memcpy(g_fo_last, ev->payload, ev->h.len);
        if (g_nflog < FLOG) { g_flog[g_nflog].len = (uint16_t)ev->h.len; memcpy(g_flog[g_nflog].d, ev->payload, ev->h.len); g_nflog++; }
        if (g_frame_sink) g_frame_sink(ev->payload, ev->h.len);
        else if (!g_tap_drop) peer_rx(&P, ev->payload, ev->h.len);
        break;
    case NS_EV_IFACE_EVENT:
        if (g_nife < MAXIFE) {
            ifev *e = &g_ife[g_nife++];
            memset(e, 0, sizeof *e);
            e->kind = ev->h.a0; e->a1 = ev->h.a1; e->a2 = ev->h.a2; e->a3 = ev->h.a3; e->seq = ev->h.seq; e->t = net_port_millis();
            if (ev->h.len == sizeof(ns_ifinfo)) { e->has_info = 1; memcpy(&e->info, ev->payload, sizeof e->info); }
        }
        break;
    case NS_EV_DNS_RESULT:
        if (g_ndnsr < 64) {
            dnsr *d = &g_dnsr[g_ndnsr++];
            memset(d, 0, sizeof *d);
            d->seq = ev->h.seq; d->err = ev->h.a0; d->n = ev->h.a1; d->len = ev->h.len;
            if (ev->h.len >= 4) { unsigned k; for (k = 0; k < 4 && 4 * k + 4 <= ev->h.len; k++) memcpy(&d->ip[k], ev->payload + 4 * k, 4); d->ip0 = d->ip[0]; }
        }
        break;
    case NS_EV_PING_RESULT:
        if (g_npingr < 64) {
            pingr *p = &g_pingr[g_npingr++];
            p->seq = ev->h.seq; p->err = ev->h.a0; p->rtt = ev->h.a1; p->pseq = ev->h.a2; p->plen = ev->h.a3;
        }
        break;
    default:
        if (ev->h.type >= 0x90 && ev->h.type <= 0x9F) g_ev_unknown++;      /* an unknown network event: counted, never passed on (it would come back here) */
        else tdrv_event(ev);
        break;
    }
}

static void eth_pump(void)
{
    ns_event ev;
    unsigned guard;
    for (guard = 0; guard < 100000; guard++) {
        unsigned n = 0;
        while (ns_poll(&g_ns, &ev, 0) == 0) { eth_event(&ev); n++; }
        n += eth_deliver();
        { unsigned i; for (i = 1; i <= NS_MAX_HANDLES; i++) if (g_ep[i].used && tdrv_flush_tx(&g_ep[i])) n++; }
        if (!n) break;
    }
}

/* run `ms` of virtual time: the clock moves in ns_poll's idle hook, frames and events are served on the way */
static void eth_run_ms(uint32_t ms)
{
    uint32_t t0 = net_port_millis();
    ns_event ev;
    for (;;) {
        uint32_t el;
        eth_pump();
        el = net_port_millis() - t0;
        if (el >= ms) break;
        if (ns_poll(&g_ns, &ev, ms - el) == 0) eth_event(&ev);
    }
    eth_pump();
}

static unsigned ife_count(unsigned kind, uint32_t a1)
{
    unsigned i, n = 0;
    for (i = 0; i < g_nife; i++) if (g_ife[i].kind == kind && (a1 == 0xFFFFFFFFu || g_ife[i].a1 == a1)) n++;
    return n;
}
static int ife_seen_dhcp(unsigned state) { return ife_count(NS_IFE_DHCP, state) > 0; }
static void eth_clear_logs(void)
{
    g_nife = 0; g_ndnsr = 0; g_npingr = 0; g_nfo = 0; g_nflog = 0; g_ev_unknown = 0;
    P.nout = 0;
}

static ns_ifinfo eth_get_info(void)
{
    ns_ifinfo z;
    unsigned before = g_nife, i;
    memset(&z, 0, sizeof z);
    eth_rq(NS_REQ_IFACE_GET, 0, 0, 0, 0, NULL, 0);
    eth_pump();
    for (i = before; i < g_nife; i++) if (g_ife[i].kind == NS_IFE_ADDRS && g_ife[i].has_info && g_ife[i].seq == g_seq) return g_ife[i].info;
    return z;
}

/* configure + bring up: dhcp != 0 -> DHCP, link up first or after */
static int g_boot_unseed;       /* test hook: empty the entropy pool right after the stack is created (before the interface is configured) */
static int eth_boot(uint16_t epoch, int dhcp, int link_first)
{
    uint8_t pl[6 + 12];
    int r;
    g_tdrv_other = eth_event;
    peer_init(&P);
    if (g_peer_cfg) g_peer_cfg();
    g_tap_drop = 0; g_nfo = 0; g_nflog = 0; g_nife = 0; g_ndnsr = 0; g_npingr = 0; g_fi_ok = g_fi_rej = 0; g_ev_unknown = 0;
    r = tdrv_start(epoch);
    if (r != 0) return r;
    if (g_boot_unseed) net_port_rand_reset();
    snap(&g_s0); if (getenv("NSDBG")) printf("   [snap: SYS_TIMEOUT used %u]\n", g_s0.pool[MEMP_SYS_TIMEOUT]);
    net_port_host_time_advance_ms(1000);
    memcpy(pl, US_MAC, 6); memcpy(pl + 6, "copland-test", 12);
    r = eth_rq(NS_REQ_IFACE_SET, 0, 0, 0, 0, pl, sizeof pl);
    if (r) return r;
    if (link_first) { r = eth_rq(NS_REQ_LINK, 1, 0, 0, 0, NULL, 0); if (r) return r; }
    r = eth_rq(NS_REQ_IFACE_UP, dhcp ? NS_IF_DHCP : 0, 0, 0, 0, NULL, 0);
    if (r) return r;
    if (!link_first) { r = eth_rq(NS_REQ_LINK, 1, 0, 0, 0, NULL, 0); if (r) return r; }
    eth_pump();
    return 0;
}

static int eth_static(uint32_t ip, uint32_t mask, uint32_t gw, uint32_t dns, const void *pl, size_t n)
{
    int r = eth_rq(NS_REQ_SET_ADDR, ip, mask, gw, dns, pl, n);
    eth_pump();
    return r;
}

static int eth_dns(const char *name)
{
    int r = eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, name, strlen(name));
    eth_pump();
    return r;
}
static int eth_ping(uint32_t dst, unsigned size, unsigned timeout)
{
    int r = eth_rq(NS_REQ_PING, dst, size, timeout, 0, NULL, 0);
    eth_pump();
    return r;
}

/* end of a test: invariants, destroy, let lwIP's own timers run, pools and heap equal the start values */
static void eth_end(const char *name)
{
    memsnap s1;
    char msg[160];
    snprintf(msg, sizeof msg, "%s: ns_check() == 0 at the end", name);
    CHECK(ns_check(&g_ns) == 0, msg);
    ns_destroy(&g_ns);
    tdrv_settle_raw(130000);
    snap(&s1);
    if (getenv("NSDBG")) printf("   [end: SYS_TIMEOUT s0 %u s1 %u]\n", g_s0.pool[MEMP_SYS_TIMEOUT], s1.pool[MEMP_SYS_TIMEOUT]);
    snprintf(msg, sizeof msg, "%s: lwIP heap and pools equal the start values after destroy", name);
    CHECK(snap_same(&g_s0, &s1, name), msg);
}

#endif
