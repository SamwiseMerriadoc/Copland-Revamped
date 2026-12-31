/*
 * ns_fuzz.c -- test 11: message fuzzer for ns_submit / ns_poll.
 *
 *   ns_fuzz <seed> <iterations>
 *
 * Deterministic (xorshift64 from the seed).  Each iteration is one of: a structured request that is legal in the fake
 * module's belief of the endpoint state (so connections really happen), a request with a stale/random handle or
 * generation or owner, a MUTATED copy of an earlier message (bit flips, special values, truncated or oversize length,
 * wrong abi/epoch/type), a random-bytes message, a poll that drains events (the module consumes most data, accepts
 * some connections, sometimes does not), or a clock jump (small, or up to 15 s so pending timeouts and retransmissions
 * fire).  STOP happens now and then; the instance is then destroyed and re-created with epoch+1 and the old messages
 * keep being replayed into it.
 * Checked on every step: no crash/sanitizer report (the build is ASan+UBSan), every event well-formed and legal for the
 * module's shadow state (offsets continuous, no data after ORDREL_IND or DISCONNECTED, ORDREL count right, credits never
 * decrease), a message counted as rejected never reached a handler (st.dispatched), ns_check() == 0 every 256 steps,
 * and at the end: STOP, destroy, and the lwIP heap and pools equal the values after the first ns_create (no leak).
 */
#include <stdint.h>
#include <string.h>

#include "tdrv.h"

typedef struct fe {
    int active, kind, connected, listening, bound, closed;
    uint32_t gen, owner;
    uint32_t credit, sent, off, consumed, devents;
    int ordrel, disc;
    int nci;
    struct { uint32_t seq; } ci[8];
} fe;

static unsigned long g_iter;
static fe       E[NS_MAX_HANDLES + 1];
static uint64_t rs;
static unsigned g_evtype[0x100];
static unsigned g_viol;
static unsigned g_nsubmit_ok, g_nsubmit_rej, g_nevents;
#define LASTN 16
static ns_msg   g_last[LASTN];
static size_t   g_lastlen[LASTN];
static unsigned g_nlast;
static unsigned g_restarts;
typedef struct tr { unsigned long it; char k; unsigned type, handle, gen, a0, a1, a2; int r; } tr;
#define TRN 4096
static tr g_tr[TRN]; static unsigned g_ntr;
static void trace(char k, unsigned type, unsigned handle, unsigned gen, unsigned a0, unsigned a1, unsigned a2, int r)
{
    tr *t = &g_tr[g_ntr++ % TRN];
    t->it = g_iter; t->k = k; t->type = type; t->handle = handle; t->gen = gen; t->a0 = a0; t->a1 = a1; t->a2 = a2; t->r = r;
}
static void trace_dump(unsigned handle)
{
    unsigned i, n = g_ntr < TRN ? g_ntr : TRN;
    for (i = 0; i < n; i++) {
        const tr *t = &g_tr[(g_ntr - n + i) % TRN];
        if (t->handle == handle || t->k == 'X') printf("   it %lu %c type %x h %u gen %u a0 %u a1 %u a2 %u r %d\n", t->it, t->k, t->type, t->handle, t->gen, t->a0, t->a1, t->a2, t->r);
    }
}
static unsigned g_errcode[256];
static ns_stats g_sum;
static void sum_stats(void)
{
    uint32_t *a = (uint32_t *)&g_sum; const uint32_t *b = (const uint32_t *)&g_ns.st;
    size_t i;
    for (i = 0; i < sizeof(ns_stats) / 4; i++) a[i] += b[i];
}

static uint32_t rnd(void)
{
    rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
    return (uint32_t)(rs >> 16);
}
static uint32_t rn(uint32_t n) { return n ? rnd() % n : 0; }

static void viol(const char *what, const ns_event *ev)
{
    g_viol++;
    printf("VIOLATION at iteration %lu: %s", g_iter, what);
    if (ev) printf(" (event type %x handle %u gen %u a0 %u a1 %u len %u)", (unsigned)ev->h.type, (unsigned)ev->h.handle, (unsigned)ev->h.gen,
                   (unsigned)ev->h.a0, (unsigned)ev->h.a1, (unsigned)ev->h.len);
    printf("\n");
    if (ev) trace_dump(ev->h.handle);
    exit(1);
}

static unsigned badsum(void)
{
    const ns_stats *s = &g_ns.st;
    return s->bad_len + s->bad_abi + s->bad_epoch + s->bad_type + s->bad_handle + s->bad_gen + s->bad_owner + s->bad_state + s->bad_arg + s->again;
}

/* This fuzzer covers the endpoint API.  The network requests (IFACE_*, SET_ADDR, LINK, DNS_QUERY, PING, SUSPEND, RESUME, FRAME_IN)
 * change global state of the Ethernet side and have their own fuzzer (ns_netfuzz.c): here they are turned into an unassigned type
 * number (15), which must be rejected as before. */
static int fsubmit(const ns_msg *m0, size_t len)
{
    ns_msg tmp;
    const ns_msg *m = m0;
    unsigned b0 = badsum(), d0 = g_ns.st.dispatched, q0 = g_ns.st.quota_hits, tot0;
    unsigned tot_before_events = g_ns.evq_n;
    int r;
    (void)tot_before_events;
    tot0 = 0;
    if (m0->h.type >= NS_REQ_IFACE_GET && m0->h.type <= NS_REQ_LAST_NET) { memcpy(&tmp, m0, sizeof tmp); tmp.h.type = 15; m = &tmp; }
    r = ns_submit(&g_ns, m, len);
    if (badsum() != b0) {
        if (badsum() != b0 + 1 || g_ns.st.dispatched != d0) viol("a rejected message was counted twice or reached a handler", NULL);
        if (r >= 0) viol("a counted rejection returned success", NULL);
    } else if (r == 0 && g_ns.st.dispatched != d0 + 1) viol("an accepted message did not pass through dispatch exactly once", NULL);
    (void)q0; (void)tot0;
    trace('R', m->h.type, m->h.handle, m->h.gen, m->h.a0, m->h.a1, (m->h.handle >= 1 && m->h.handle <= NS_MAX_HANDLES) ? g_ns.h[m->h.handle].state : 99u, r);
    if (m->h.type == NS_REQ_ACCEPT) trace('R', 0xA000u, m->h.a0, m->h.a1, m->h.handle, m->h.seq, 0, r);
    if (r == 0) {
        const ns_hdr *h = &m->h;                       /* track what the stack accepted, whoever built the message */
        g_nsubmit_ok++;
        if (h->handle >= 1 && h->handle <= NS_MAX_HANDLES && E[h->handle].active && E[h->handle].gen == h->gen) {
            if (h->type == NS_REQ_CLOSE) E[h->handle].closed = 1;
            else if (h->type == NS_REQ_SEND) E[h->handle].sent += h->len;
            else if (h->type == NS_REQ_CONSUME) E[h->handle].consumed = h->a0;   /* accepted = valid, whoever built it */
        }
    } else g_nsubmit_rej++;
    memcpy(&g_last[g_nlast % LASTN], m, len > sizeof(ns_msg) ? sizeof(ns_msg) : len);
    g_lastlen[g_nlast % LASTN] = len;
    g_nlast++;
    return r;
}

/* ---------- module side: events ---------- */
static void consume_now(unsigned idx)
{
    fe *e = &E[idx];
    if (e->consumed != e->off) {
        ns_msg m;
        memset(&m, 0, sizeof m.h);
        m.h.abi = NS_ABI_VERSION; m.h.type = NS_REQ_CONSUME; m.h.epoch = g_ns.epoch; m.h.gen = (uint16_t)e->gen; m.h.handle = idx; m.h.owner = e->owner;
        m.h.a0 = e->off; m.h.seq = ++g_seq;
        if (fsubmit(&m, sizeof(ns_hdr)) == 0) e->consumed = e->off;
    }
}

static void fuzz_event(const ns_event *ev)
{
    unsigned idx = ev->h.handle;
    fe *e;
    g_nevents++;
    trace('E', ev->h.type, ev->h.handle, ev->h.gen, ev->h.a0, ev->h.a1, ev->h.handle <= NS_MAX_HANDLES ? g_ns.h[ev->h.handle].state : 99u, 0);
    g_evtype[ev->h.type & 0xFF]++;
    if (ev->h.abi != NS_ABI_VERSION || ev->h.epoch != g_ns.epoch) viol("event with wrong abi/epoch", ev);
    if (ev->h.len > NS_MAX_PAYLOAD) viol("event payload too long", ev);
    if (ev->h.type == NS_EV_STOPPED) return;
    if (ev->h.type == NS_EV_ERROR) {
        if (ev->h.len != 0) viol("ERROR with payload", ev);
        g_errcode[ev->h.a0 & 255]++;
        return;                                    /* handle may be anything the request named */
    }
    if (idx == 0 || idx > NS_MAX_HANDLES) viol("event for an impossible handle", ev);
    e = &E[idx];
    switch (ev->h.type) {
    case NS_EV_OPENED:
        /* the OPENED of a handle the module guessed and CLOSEd before this event was read (the event queue is FIFO):
         * legal, the module never knew the handle; it must not re-arm the shadow */
        if (g_ns.h[idx].state == NS_S_FREE || g_ns.h[idx].gen != ev->h.gen) { memset(e, 0, sizeof *e); e->closed = 1; break; }
        if (e->active && !e->closed) viol("OPENED for a slot the module still holds", ev);
        memset(e, 0, sizeof *e);
        e->active = 1; e->gen = ev->h.gen; e->owner = ev->h.owner; e->kind = (int)ev->h.a0;
        break;
    case NS_EV_BOUND:     if (!e->active || e->gen != ev->h.gen) viol("BOUND for an unknown handle", ev); e->bound = 1; break;
    case NS_EV_LISTENING: if (!e->active || e->gen != ev->h.gen) viol("LISTENING for an unknown handle", ev); e->listening = 1; break;
    case NS_EV_ADDRS:     break;
    case NS_EV_CONNECTED:
        if (!e->active || e->gen != ev->h.gen) viol("CONNECTED for an unknown handle", ev);
        e->connected = 1; e->credit = e->sent = e->off = e->consumed = e->devents = 0; e->ordrel = e->disc = 0;
        break;
    case NS_EV_CONN_IND:
        if (!e->active || e->gen != ev->h.gen || !e->listening) viol("CONN_IND for a non-listener", ev);
        if (e->nci < 8) e->ci[e->nci++].seq = ev->h.seq;
        break;
    case NS_EV_CONN_CANCEL: break;
    case NS_EV_DATA_IND: case NS_EV_DATA_FROM: {
        uint32_t offs = (ev->h.type == NS_EV_DATA_IND) ? ev->h.a0 : ev->h.a2;
        if (!e->active || e->gen != ev->h.gen) viol("data for an unknown handle", ev);
        if (ev->h.len == 0) viol("empty data event", ev);
        if (offs != e->off) viol("data offset not continuous", ev);
        if (ev->h.type == NS_EV_DATA_IND && (e->ordrel || e->disc)) viol("data after ORDREL_IND or DISCONNECTED", ev);
        if (e->off - e->consumed > 2u * NS_MAX_PAYLOAD) viol("more than 2 events of unconsumed data in flight", ev);
        e->off += ev->h.len; e->devents++;
        if (rn(100) < 75) consume_now(idx);
        break;
    }
    case NS_EV_ORDREL_IND:
        if (!e->active || e->gen != ev->h.gen) viol("ORDREL for an unknown handle", ev);
        if (e->ordrel) viol("second ORDREL_IND", ev);
        if (ev->h.a0 != e->devents) viol("ORDREL count differs from data events delivered", ev);
        e->ordrel = 1;
        break;
    case NS_EV_SEND_CREDIT:
        if (!e->active || e->gen != ev->h.gen) viol("SEND_CREDIT for an unknown handle", ev);
        if ((int32_t)(ev->h.a0 - e->credit) < 0) viol("credit went backwards", ev);
        e->credit = ev->h.a0;
        break;
    case NS_EV_DISCONNECTED:
        if (!e->active || e->gen != ev->h.gen) viol("DISCONNECTED for an unknown handle", ev);
        if (e->disc && ev->h.a0 == 0) viol("second graceful DISCONNECTED", ev);
        e->disc = 1; e->connected = 0;
        break;
    default: viol("unknown event type", ev);
    }
}

static void drain(unsigned max)
{
    ns_event ev;
    unsigned n = 0;
    while (n++ < max && ns_poll(&g_ns, &ev, 0) == 0) fuzz_event(&ev);
}

/* ---------- module side: requests ---------- */
static uint32_t pick_ip(void)
{
    uint32_t r = rn(100);
    if (r < 85) return IP_LO;
    if (r < 90) return 0;
    if (r < 95) return 0x7F000002u;
    return rnd();
}
static uint32_t pick_port(void)
{
    uint32_t r = rn(100);
    if (r < 80) return 7000u + rn(6);
    if (r < 86) return 0;
    if (r < 92) return rn(65536);
    if (r < 96) return 65536u + rn(100);
    return rnd();
}

static void make_hdr(ns_msg *m, uint16_t type, unsigned idx, const fe *e)
{
    memset(&m->h, 0, sizeof m->h);
    m->h.abi = NS_ABI_VERSION; m->h.type = type; m->h.epoch = g_ns.epoch; m->h.seq = ++g_seq;
    m->h.handle = idx;
    if (e) { m->h.gen = (uint16_t)e->gen; m->h.owner = e->owner; }
}

static unsigned pick_entry(int want_active)
{
    unsigned t, idx;
    for (t = 0; t < 8; t++) {
        idx = 1u + rn(NS_MAX_HANDLES);
        if (!want_active || (E[idx].active && !E[idx].closed)) return idx;
    }
    return 1u + rn(NS_MAX_HANDLES);
}

static void adversarial(void)
{
    ns_msg m;
    unsigned idx;
    fe *e;
    uint32_t op = rn(100);
    size_t len = sizeof(ns_hdr);
    memset(&m, 0, sizeof m);
    if (op < 14) {                                              /* OPEN */
        make_hdr(&m, NS_REQ_OPEN, 0, NULL);
        m.h.owner = 1u + rn(3); m.h.a0 = rn(10) ? ((rn(4) == 0) ? NS_KIND_UDP : NS_KIND_TCP) : rnd();
        (void)fsubmit(&m, len);
        return;
    }
    idx = pick_entry(rn(10) != 0);
    e = &E[idx];
    if (rn(12) == 0) { e = &E[pick_entry(0)]; }                 /* stale/unknown handle or owner */
    make_hdr(&m, NS_REQ_CLOSE, idx, e);
    if (rn(25) == 0) m.h.owner = rnd() & 7u;
    if (rn(25) == 0) m.h.gen = (uint16_t)(m.h.gen + 1u + rn(3));
    if (op < 24) { m.h.type = NS_REQ_BIND; m.h.a0 = pick_ip(); m.h.a1 = pick_port(); }
    else if (op < 32) { m.h.type = NS_REQ_LISTEN; m.h.a0 = rn(5) ? rn(4) : rnd(); }
    else if (op < 44) { m.h.type = NS_REQ_CONNECT; m.h.a0 = pick_ip(); m.h.a1 = pick_port(); }
    else if (op < 52) {                                         /* ACCEPT / REJECT of a connection the module was told about */
        fe *l = &E[idx];
        m.h.type = (rn(5) == 0) ? NS_REQ_REJECT : NS_REQ_ACCEPT;
        if (l->nci > 0) {
            unsigned k = rn((uint32_t)l->nci);
            m.h.seq = l->ci[k].seq;
            if (rn(8)) { memmove(&l->ci[k], &l->ci[k + 1], (size_t)(l->nci - k - 1) * sizeof l->ci[0]); l->nci--; }
        } else m.h.seq = rn(5);
        {
            unsigned r = pick_entry(1);
            m.h.a0 = (rn(10) ? r : rnd()); m.h.a1 = (rn(10) ? E[r].gen : rnd());
            if (rn(3) != 0) m.h.owner = l->owner;   /* usually the right owner for the listener: the response endpoint is checked inside */
        }
    }
    else if (op < 67) {                                         /* SEND */
        uint32_t n = rn(4) == 0 ? 1u + rn(NS_MAX_PAYLOAD) : 1u + rn(200);
        uint32_t avail = e->credit - e->sent;
        unsigned i;
        m.h.type = NS_REQ_SEND;
        if (rn(10) && (int32_t)avail >= 0 && n > avail) n = avail;
        if (n == 0) n = 1;
        for (i = 0; i < n; i++) m.payload[i] = (uint8_t)(rnd() >> 3);
        m.h.len = n; len = sizeof(ns_hdr) + n;
        (void)fsubmit(&m, len);
        return;
    }
    else if (op < 72) {                                         /* SEND_TO */
        uint32_t n = 1u + rn(rn(2) ? 1460u : 100u);
        unsigned i;
        m.h.type = NS_REQ_SEND_TO; m.h.a0 = pick_ip(); m.h.a1 = pick_port();
        for (i = 0; i < n; i++) m.payload[i] = (uint8_t)rnd();
        m.h.len = n; len = sizeof(ns_hdr) + n;
    }
    else if (op < 76) m.h.type = NS_REQ_SHUTDOWN_TX;
    else if (op < 79) m.h.type = NS_REQ_DISCONNECT;
    else if (op < 86) { m.h.type = NS_REQ_CLOSE; (void)fsubmit(&m, len); return; }
    else if (op < 94) { m.h.type = NS_REQ_CONSUME; m.h.a0 = rn(8) ? e->off - rn(3) * rn(2) : rnd(); if (rn(3) == 0) m.h.a0 = e->consumed + rn(5000); }
    else if (op < 98) m.h.type = NS_REQ_GET_ADDRS;
    else if (op < 99) m.h.type = (uint16_t)(1 + rn(40));          /* any type incl. reserved */
    else { m.h.type = (rn(30) == 0) ? NS_REQ_STOP : NS_REQ_GET_ADDRS; }
    (void)fsubmit(&m, len);
}

/* a request the module believes legal for an endpoint it knows */
static void guided(void)
{
    ns_msg m;
    unsigned idx = 0, t, nact = 0;
    fe *e;
    size_t len = sizeof(ns_hdr);
    memset(&m, 0, sizeof m);
    for (t = 1; t <= NS_MAX_HANDLES; t++) if (E[t].active && !E[t].closed) nact++;
    if (nact == 0 || rn(100) < 14) {
        make_hdr(&m, NS_REQ_OPEN, 0, NULL);
        m.h.owner = 1u + rn(3); m.h.a0 = (rn(5) == 0) ? NS_KIND_UDP : NS_KIND_TCP;
        (void)fsubmit(&m, len);
        return;
    }
    for (t = 0; t < 16; t++) { idx = 1u + rn(NS_MAX_HANDLES); if (E[idx].active && !E[idx].closed) break; }
    e = &E[idx];
    if (!(e->active && !e->closed)) return;
    make_hdr(&m, NS_REQ_CLOSE, idx, e);
    if (e->kind == (int)NS_KIND_UDP) {
        uint32_t r = rn(100);
        if (!e->bound) { m.h.type = NS_REQ_BIND; m.h.a0 = rn(2) ? 0 : IP_LO; m.h.a1 = rn(2) ? 0 : 7000u + rn(6); }
        else if (r < 60) {
            uint32_t n = 1u + rn(rn(2) ? 1460u : 100u);
            unsigned i;
            m.h.type = NS_REQ_SEND_TO; m.h.a0 = IP_LO; m.h.a1 = 7000u + rn(6);
            for (i = 0; i < n; i++) m.payload[i] = (uint8_t)rnd();
            m.h.len = n; len = sizeof(ns_hdr) + n;
        }
        else if (r < 80) { m.h.type = NS_REQ_CONSUME; m.h.a0 = e->off; }
        else if (r < 90) m.h.type = NS_REQ_GET_ADDRS;
        else m.h.type = NS_REQ_CLOSE;
        (void)fsubmit(&m, len);
        return;
    }
    {
        uint32_t r = rn(100);
        if (e->listening) {
            if (e->nci > 0 && r < 70) {
                unsigned k = rn((uint32_t)e->nci), q, resp = 0;
                for (q = 1; q <= NS_MAX_HANDLES; q++)
                    if (q != idx && E[q].active && !E[q].closed && E[q].kind == (int)NS_KIND_TCP && E[q].owner == e->owner && !E[q].connected && !E[q].listening) { resp = q; break; }
                if (resp == 0) return;
                m.h.type = NS_REQ_ACCEPT; m.h.seq = e->ci[k].seq; m.h.a0 = resp; m.h.a1 = E[resp].gen;
                memmove(&e->ci[k], &e->ci[k + 1], (size_t)(e->nci - k - 1) * sizeof e->ci[0]); e->nci--;
            } else if (e->nci > 0 && r < 82) {
                m.h.type = NS_REQ_REJECT; m.h.seq = e->ci[0].seq;
                memmove(&e->ci[0], &e->ci[1], (size_t)(e->nci - 1) * sizeof e->ci[0]); e->nci--;
            } else if (r < 90) m.h.type = NS_REQ_GET_ADDRS;
            else m.h.type = NS_REQ_CLOSE;
        } else if (e->connected) {
            if (r < 45) {
                uint32_t avail = e->credit - e->sent, n = 1u + rn(rn(3) ? 1460u : 60u);
                unsigned i;
                if ((int32_t)avail <= 0) return;
                if (n > avail) n = avail;
                m.h.type = NS_REQ_SEND;
                for (i = 0; i < n; i++) m.payload[i] = (uint8_t)(rnd() >> 4);
                m.h.len = n; len = sizeof(ns_hdr) + n;
            } else if (r < 55) m.h.type = NS_REQ_SHUTDOWN_TX;
            else if (r < 60) m.h.type = NS_REQ_DISCONNECT;
            else if (r < 75) { m.h.type = NS_REQ_CONSUME; m.h.a0 = e->off; }
            else if (r < 85) m.h.type = NS_REQ_GET_ADDRS;
            else m.h.type = NS_REQ_CLOSE;
        } else if (!e->bound) {
            if (r < 50) { m.h.type = NS_REQ_BIND; m.h.a0 = rn(2) ? 0 : IP_LO; m.h.a1 = rn(3) ? 7000u + rn(6) : 0; }
            else if (r < 85) { m.h.type = NS_REQ_CONNECT; m.h.a0 = IP_LO; m.h.a1 = 7000u + rn(6); e->bound = 0; }
            else m.h.type = NS_REQ_CLOSE;
        } else {
            if (r < 45) { m.h.type = NS_REQ_LISTEN; m.h.a0 = 1u + rn(3); }
            else if (r < 85) { m.h.type = NS_REQ_CONNECT; m.h.a0 = IP_LO; m.h.a1 = 7000u + rn(6); }
            else m.h.type = NS_REQ_CLOSE;
        }
    }
    (void)fsubmit(&m, len);
}

static void structured(void)
{
    if (rn(100) < 75) guided(); else adversarial();
}

static void mutate(void)
{
    ns_msg m;
    size_t len;
    unsigned k, nm = 1 + rn(4);
    unsigned src;
    uint8_t *b = (uint8_t *)&m;
    if (g_nlast == 0) return;
    src = rn(g_nlast < LASTN ? g_nlast : LASTN);
    memset(&m, 0, sizeof m);
    memcpy(&m, &g_last[src], sizeof m);
    len = g_lastlen[src];
    for (k = 0; k < nm; k++) {
        switch (rn(9)) {
        case 0: b[rn(sizeof(ns_hdr))] ^= (uint8_t)(1u << rn(8)); break;
        case 1: b[rn(sizeof(ns_hdr))] = (uint8_t)rnd(); break;
        case 2: m.h.len = rn(2) ? rnd() : (uint32_t)rn(NS_MAX_PAYLOAD + 40); break;
        case 3: len = rn((uint32_t)(sizeof(ns_msg) + 16)); break;                   /* truncated or oversize length argument */
        case 4: m.h.epoch = (uint16_t)(g_ns.epoch + rn(3)); break;
        case 5: m.h.abi = (uint16_t)(rn(2) ? 0 : rnd()); break;
        case 6: m.h.type = (uint16_t)(rn(2) ? rn(70) : rnd()); break;
        case 7: m.h.handle = rn(2) ? rn(NS_MAX_HANDLES + 3) : rnd(); break;
        default: { uint32_t *f = &m.h.a0; f[rn(4)] = rn(3) ? 0xFFFFFFFFu : rnd(); break; }
        }
    }
    if (len > sizeof(ns_msg)) len = sizeof(ns_msg) + rn(2) * 3;                      /* pass a length past the buffer; ns_submit must not read */
    {   /* ns_submit may be given len > sizeof(ns_msg) only if it rejects before reading: the buffer here is exactly sizeof */
        (void)fsubmit(&m, len);
    }
}

static void garbage(void)
{
    ns_msg m;
    size_t n = rn(3) == 0 ? rn(sizeof(ns_hdr) + 8) : rn(sizeof(ns_msg) + 1);
    size_t i;
    for (i = 0; i < sizeof m; i++) ((uint8_t *)&m)[i] = (uint8_t)rnd();
    if (rn(100) < 40) { m.h.abi = NS_ABI_VERSION; m.h.epoch = g_ns.epoch; }
    if (rn(100) < 30) m.h.type = (uint16_t)(1 + rn(14));
    if (rn(100) < 30) m.h.len = rn(2) ? 0 : rn(NS_MAX_PAYLOAD + 5);
    (void)fsubmit(&m, n);
}

static void restart(memsnap *base)
{
    memsnap now;
    ns_msg m;
    unsigned i;
    /* STOP: everything after it is rejected until the instance is re-created */
    memset(&m, 0, sizeof m);
    make_hdr(&m, NS_REQ_STOP, 0, NULL);
    m.h.owner = 1;
    if (!g_ns.stopped && fsubmit(&m, sizeof(ns_hdr)) != 0) { drain(100000); (void)fsubmit(&m, sizeof(ns_hdr)); }
    for (i = 0; i < 20; i++) structured();                       /* all rejected: stopped */
    drain(100000);
    if (ns_check(&g_ns) != 0) viol("ns_check after STOP", NULL);
    sum_stats();
    ns_destroy(&g_ns);
    tdrv_settle_raw(130000);
    snap(&now);
    if (!snap_same(base, &now, "after destroy")) viol("lwIP memory differs from the start after destroy", NULL);
    {
        uint16_t ep = (uint16_t)(g_ns.epoch + 1u);
        memset(E, 0, sizeof E);
        if (ns_create(&g_ns, ep) != 0) viol("ns_create after destroy failed", NULL);
        ns_set_idle_hook(&g_ns, tdrv_idle, NULL);
    }
    g_restarts++;
}

int main(int argc, char **argv)
{
    unsigned long n = 200000, it;
    unsigned seed = 1;
    memsnap base, end;
    unsigned drains_since = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc > 1) seed = (unsigned)atoi(argv[1]);
    if (argc > 2) n = (unsigned long)atol(argv[2]);
    rs = 0x9E3779B97F4A7C15ull ^ ((uint64_t)seed * 0xD1B54A32D192ED03ull);
    if (rs == 0) rs = 1;
    printf("ns_fuzz seed %u, %lu iterations\n", seed, n);
    if (tdrv_start((uint16_t)(100 + seed)) != 0) { printf("ns_create failed\n"); return 2; }
    tdrv_settle_raw(1000);
    snap(&base);
    for (it = 0; it < n; it++) {
        uint32_t r = rn(100);
        g_iter = it;
        if (r < 34) structured();
        else if (r < 50) mutate();
        else if (r < 56) garbage();
        else if (r < 90) { ns_event ev; if (ns_poll(&g_ns, &ev, 0) == 0) fuzz_event(&ev); drains_since++; }
        else if (r < 97) net_port_host_time_advance_ms(rn(60));
        else if (r < 99) net_port_host_time_advance_ms(rn(15000));
        else drain(64);
        if (g_ns.evq_n >= NS_EVQ - 2) drain(NS_EVQ);              /* keep room for replies; the module may also stall (EAGAIN is legal) */
        if ((it & 255) == 255) {
            int c = ns_check(&g_ns);
            if (c) { printf("ns_check() = %d at iteration %lu\n", c, it); return 1; }
        }
        if (g_ns.stopped && rn(40) == 0) restart(&base);
        else if (it % 3000 == 2999 && rn(2) == 0) restart(&base);
    }
    restart(&base);                                             /* final: STOP, destroy, memory equals the start */
    snap(&end);
    printf("  submitted: %u accepted, %u rejected; events: %u; restarts: %u (each ends with the memory check)\n",
           g_nsubmit_ok, g_nsubmit_rej, g_nevents, g_restarts);
    printf("  event types: opened %u bound %u listening %u connected %u conn_ind %u cancel %u data %u dgram %u ordrel %u credit %u disc %u error %u addrs %u\n",
           g_evtype[NS_EV_OPENED], g_evtype[NS_EV_BOUND], g_evtype[NS_EV_LISTENING], g_evtype[NS_EV_CONNECTED], g_evtype[NS_EV_CONN_IND],
           g_evtype[NS_EV_CONN_CANCEL], g_evtype[NS_EV_DATA_IND], g_evtype[NS_EV_DATA_FROM], g_evtype[NS_EV_ORDREL_IND], g_evtype[NS_EV_SEND_CREDIT],
           g_evtype[NS_EV_DISCONNECTED], g_evtype[NS_EV_ERROR], g_evtype[NS_EV_ADDRS]);
    printf("  stack counters (all instances): dispatched %u bad_len %u abi %u epoch %u type %u handle %u gen %u owner %u state %u arg %u again %u quota %u no_credit %u handler_err %u write_mem %u\n"
           "                                  pend_timeouts %u pend_drops %u udp_drops %u ring_refusals %u loop_budget_hits %u\n",
           g_sum.dispatched, g_sum.bad_len, g_sum.bad_abi, g_sum.bad_epoch, g_sum.bad_type, g_sum.bad_handle, g_sum.bad_gen, g_sum.bad_owner, g_sum.bad_state,
           g_sum.bad_arg, g_sum.again, g_sum.quota_hits, g_sum.no_credit, g_sum.handler_err, g_sum.write_mem, g_sum.pending_timeouts, g_sum.pending_drops, g_sum.udp_drops, g_sum.ring_refusals, g_sum.loop_budget_hits);
    printf("  ERROR events by code: BADF %u NOMEM %u ACCES %u INVAL %u NOSYS %u PROTO %u NETDOWN %u NOBUFS %u NOTCONN %u ADDRINUSE %u DQUOT %u other %u\n",
           g_errcode[NS_E_BADF], g_errcode[NS_E_NOMEM], g_errcode[NS_E_ACCES], g_errcode[NS_E_INVAL], g_errcode[NS_E_NOSYS], g_errcode[NS_E_PROTO], g_errcode[NS_E_NETDOWN],
           g_errcode[NS_E_NOBUFS], g_errcode[NS_E_NOTCONN], g_errcode[NS_E_ADDRINUSE], g_errcode[NS_E_DQUOT],
           g_nevents - 0u);
    if (!snap_same(&base, &end, "end")) { printf("FAIL: memory differs from the start\n"); return 1; }
    (void)drains_since;
    printf("ns_fuzz seed %u: ok (no violation, memory counters equal the start)\n", seed);
    return 0;
}
