/*
 * ns_tests.c -- NetStack tests 1-4, 6-10 (test 5 is ns_many.c, the fuzzer is ns_fuzz.c).
 * The fake module (tdrv.h) talks to the stack only through ns_submit / ns_poll, with a virtual clock.
 *   ns_tests            run everything
 *   ns_tests --child N  (internal) the fresh-process restart test: a new process with epoch N
 */
#include <stdint.h>
#include <string.h>

#include "tdrv.h"
#include "../../../source/copland/net/stack/ns_priv.h"
#include "lwip/ip_addr.h"

#define MB (1024u * 1024u)

static void fill_pattern(uint8_t *p, size_t n, uint32_t seed)
{
    size_t i;
    uint32_t x = seed * 2654435761u + 12345u;
    for (i = 0; i < n; i++) { x = x * 1664525u + 1013904223u; p[i] = (uint8_t)(x >> 24); }
}

static void expect_clean(const char *what)
{
    int r = ns_check(&g_ns);
    char b[96];
    snprintf(b, sizeof b, "%s: ns_check() == 0 (got %d)", what, r);
    CHECK(r == 0, b);
    CHECK(g_unexpected == 0, "no unexpected event");
}

/* ---- common: one connected pair (client C owner 1 -> listener L owner 2 -> server S owner 2) ---- */
typedef struct pair { tep *L, *C, *S; } pair;

static int make_pair(pair *p, uint32_t port, int listen_too)
{
    p->L = p->C = p->S = NULL;
    if (listen_too) {
        p->L = tdrv_open(2, NS_KIND_TCP);
        if (!p->L || tdrv_bind(p->L, IP_LO, port) != 0 || tdrv_listen(p->L, 2) != 0) return -1;
    }
    p->C = tdrv_open(1, NS_KIND_TCP);
    if (!p->C || tdrv_connect(p->C, IP_LO, port) != 0) return -1;
    if (!tdrv_until(c_nci, p->L, 5000)) return -2;
    p->S = tdrv_open(2, NS_KIND_TCP);
    if (!p->S || tdrv_accept(p->L, 0, p->S) != 0) return -3;
    if (!tdrv_until(c_connected, p->S, 5000) || !tdrv_until(c_connected, p->C, 5000)) return -4;
    return 0;
}

/* ================= test 1: 1 MB echo with credits ================= */
static int c_echo_done(void *p) { tep *c = (tep *)p; return c->got_ordrel && c->rx_total >= MB; }

static void test1_echo(void)
{
    pair p;
    uint8_t *src = malloc(MB), *dst = malloc(MB), *srv = malloc(MB);
    uint32_t t0, t1;
    printf("test 1: TCP loopback echo of 1 MB with credits, server accepts onto a second endpoint\n");
    CHECK(tdrv_start(1) == 0, "ns_create(epoch 1)");
    fill_pattern(src, MB, 1);
    CHECK(make_pair(&p, 7000, 1) == 0, "connect, CONN_IND, ACCEPT(resp-handle), both CONNECTED");
    CHECK(p.S->h != p.L->h && p.S->h != p.C->h, "the accepted connection lives on a different endpoint than the listener");
    p.C->tx = src; p.C->txlen = MB; p.C->rx = dst; p.C->rxcap = MB; p.C->shut_when_done = 1;
    p.S->echo = 1; p.S->rx = srv; p.S->rxcap = MB; p.S->shut_when_done = 1;
    t0 = net_port_millis();
    CHECK(tdrv_until(c_echo_done, p.C, 600000), "client received the whole echo and the server's FIN (virtual time limit 600 s)");
    t1 = net_port_millis();
    printf("  virtual time %u ms, data events delivered by the stack: %u, ring refusals: %u\n", (unsigned)(t1 - t0), (unsigned)g_ns.st.data_events_out, (unsigned)g_ns.st.ring_refusals);
    CHECK(p.C->rx_total == MB && memcmp(src, dst, MB) == 0, "echo is byte-for-byte equal to the 1 MB sent");
    CHECK(p.S->rx_total == MB && memcmp(src, srv, MB) == 0, "server received the 1 MB byte-for-byte");
    CHECK(p.C->seq_err == 0 && p.S->seq_err == 0 && p.C->order_err == 0 && p.S->order_err == 0, "offsets continuous, ORDREL after all data");
    CHECK(p.C->nerr == 0 && p.S->nerr == 0, "no ERROR event: SEND never exceeded the granted credit");
    CHECK(p.C->sent == MB && p.S->sent == MB, "credit: exactly 1 MB sent each way");
    CHECK(tdrv_until(c_disc, p.S, 5000) && tdrv_until(c_disc, p.C, 5000), "DISCONNECTED on both ends");
    CHECK(p.C->disc_reason == 0 && p.S->disc_reason == 0, "both DISCONNECTED are graceful (reason 0)");
    CHECK(p.C->disc_count == p.C->data_events && p.S->disc_count == p.S->data_events, "DISCONNECTED carries the data-event count");
    expect_clean("test 1");
    (void)tdrv_close(p.C); (void)tdrv_close(p.S); (void)tdrv_close(p.L);
    tdrv_idle_ms(200);
    expect_clean("test 1 after close");
    ns_destroy(&g_ns);
    free(src); free(dst); free(srv);
}

/* ================= test 2: half-close both ways ================= */
static int c_a_stat(void *p) { (void)p; return 0; }

static void test2_halfclose(void)
{
    pair p;
    uint8_t a[1000], b[5000], ra[5000], rb[1000];
    printf("test 2: half-close both ways\n");
    CHECK(tdrv_start(2) == 0, "ns_create(epoch 2)");
    fill_pattern(a, sizeof a, 21); fill_pattern(b, sizeof b, 22);
    CHECK(make_pair(&p, 7001, 1) == 0, "pair connected");
    p.C->tx = a; p.C->txlen = sizeof a; p.C->shut_when_done = 1;     /* A: send 1000 bytes, then SHUTDOWN_TX */
    p.C->rx = ra; p.C->rxcap = sizeof ra;
    p.S->rx = rb; p.S->rxcap = sizeof rb;
    CHECK(tdrv_until(c_ordrel, p.S, 5000), "B (server) gets ORDREL_IND after A's SHUTDOWN_TX");
    CHECK(p.S->rx_total == sizeof a && memcmp(rb, a, sizeof a) == 0, "B received A's 1000 bytes before the ORDREL");
    CHECK(p.S->ordrel_count == p.S->data_events, "ORDREL_IND count equals the data events delivered");
    CHECK(!p.C->got_ordrel && p.C->ndisc == 0, "A has seen nothing from B yet");
    p.S->tx = b; p.S->txlen = sizeof b; p.S->shut_when_done = 1;    /* B still sends, then closes its direction */
    CHECK(tdrv_until(c_ordrel, p.C, 5000), "A gets B's data and then ORDREL_IND (B sent after A had shut down)");
    CHECK(p.C->rx_total == sizeof b && memcmp(ra, b, sizeof b) == 0, "A received B's 5000 bytes");
    CHECK(tdrv_until(c_disc, p.C, 5000) && tdrv_until(c_disc, p.S, 5000), "DISCONNECTED on both ends once both directions are done");
    CHECK(p.C->disc_reason == 0 && p.S->disc_reason == 0, "both graceful");
    CHECK(p.C->seq_err + p.C->order_err + p.S->seq_err + p.S->order_err == 0, "no ordering violations");
    CHECK(tdrv_rq(p.C, NS_REQ_SEND, 0, 0, 0, 0, a, 10) < 0, "SEND after both directions are closed is rejected");
    (void)tdrv_round();
    CHECK(p.C->nerr > 0 && p.C->last_err == NS_E_PROTO, "with ERROR(PROTO)");
    expect_clean("test 2");
    (void)c_a_stat;
    (void)tdrv_close(p.C); (void)tdrv_close(p.S); (void)tdrv_close(p.L);
    tdrv_idle_ms(200);
    ns_destroy(&g_ns);
}

/* ================= test 3: abort and RST mapping ================= */
static void test3_abort(void)
{
    pair p;
    tep *C0;
    uint8_t d[100];
    printf("test 3: abort and RST mapping\n");
    CHECK(tdrv_start(3) == 0, "ns_create(epoch 3)");
    memset(d, 7, sizeof d);
    C0 = tdrv_open(1, NS_KIND_TCP);
    CHECK(C0 && tdrv_connect(C0, IP_LO, 7999) == 0, "CONNECT to a port nobody listens on is accepted");
    CHECK(tdrv_until(c_disc, C0, 5000), "DISCONNECTED arrives");
    CHECK(C0->disc_reason == NS_E_CONNREFUSED, "reason is ECONNREFUSED (RST in SYN_SENT)");
    CHECK(tdrv_connect(C0, IP_LO, 7999) == 0, "the endpoint is usable again (state IDLE) after a failed connect");
    CHECK(tdrv_until(NULL, NULL, 0) == 0, "(step)");
    tdrv_idle_ms(3000);
    CHECK(C0->ndisc == 2 && C0->disc_reason == NS_E_CONNREFUSED, "second attempt refused too");
    (void)tdrv_close(C0);
    CHECK(make_pair(&p, 7002, 1) == 0, "pair connected");
    CHECK(tdrv_rq(p.C, NS_REQ_SEND, 0, 0, 0, 0, d, sizeof d) == 0, "send 100 bytes");
    p.C->sent += sizeof d;
    CHECK(tdrv_rq(p.C, NS_REQ_DISCONNECT, 0, 0, 0, 0, NULL, 0) == 0, "DISCONNECT (abort) accepted");
    (void)tdrv_round();
    CHECK(p.C->ndisc == 1 && p.C->disc_reason == NS_E_CONNABORTED, "local DISCONNECTED(ECONNABORTED), immediately");
    CHECK(tdrv_until(c_disc, p.S, 5000), "the peer sees the RST");
    CHECK(p.S->disc_reason == NS_E_CONNRESET, "peer reason is ECONNRESET");
    CHECK(tdrv_rq(p.C, NS_REQ_SEND, 0, 0, 0, 0, d, 10) < 0, "SEND on the aborted handle (IDLE) is rejected");
    CHECK(tdrv_rq(p.S, NS_REQ_SEND, 0, 0, 0, 0, d, 10) < 0, "SEND on the reset handle (DEAD) is rejected");
    (void)tdrv_round();
    CHECK(p.C->last_err == NS_E_PROTO && p.S->last_err == NS_E_PROTO, "both with ERROR(PROTO)");
    expect_clean("test 3");
    /* abort flushes: data queued but not yet consumed is dropped, no DATA event after DISCONNECTED */
    (void)tdrv_close(p.C); (void)tdrv_close(p.S); (void)tdrv_close(p.L);
    tdrv_idle_ms(200);
    ns_destroy(&g_ns);
}

/* ================= test 4: 1000 open/close cycles, counters back to the start ================= */
static void test4_cycles(void)
{
    memsnap b0, b1;
    tep *L;
    int i, ok = 1;
    printf("test 4: 1000 open/close cycles; lwIP pools and heap return to the start values\n");
    CHECK(tdrv_start(4) == 0, "ns_create(epoch 4)");
    tdrv_settle_raw(1000);
    snap(&b0);
    for (i = 0; i < 300 && ok; i++) {                           /* idle endpoints: TCP open/bind/close, UDP open/bind/close */
        tep *t = tdrv_open(1, NS_KIND_TCP), *u = tdrv_open(1, NS_KIND_UDP);
        if (!t || !u) { ok = 0; break; }
        if (tdrv_bind(t, IP_LO, 0) != 0 || tdrv_bind(u, 0, 0) != 0) ok = 0;
        (void)tdrv_round();
        if (!t->bound || !u->bound) ok = 0;
        if (tdrv_close(t) != 0 || tdrv_close(u) != 0) ok = 0;
    }
    CHECK(ok, "300 x (TCP open/bind/close + UDP open/bind/close)");
    L = tdrv_open(2, NS_KIND_TCP);
    CHECK(L && tdrv_bind(L, IP_LO, 7004) == 0 && tdrv_listen(L, 2) == 0, "listener");
    ok = 1;
    for (i = 0; i < 400 && ok; i++) {                           /* connections: 200 graceful, 200 aborted */
        tep *c = tdrv_open(1, NS_KIND_TCP), *s;
        uint8_t d[100];
        memset(d, i, sizeof d);
        if (!c || tdrv_connect(c, IP_LO, 7004) != 0 || !tdrv_until(c_nci, L, 5000)) { ok = 0; break; }
        s = tdrv_open(2, NS_KIND_TCP);
        if (!s || tdrv_accept(L, 0, s) != 0 || !tdrv_until(c_connected, c, 5000) || !tdrv_until(c_connected, s, 5000)) { ok = 0; break; }
        s->rx = malloc(100); s->rxcap = 100;
        c->tx = d; c->txlen = sizeof d;
        if (!tdrv_until(NULL, NULL, 20)) { /* time passes */ }
        (void)tdrv_flush_tx(c);
        if (i % 2 == 0) {
            c->shut_when_done = 1;
            if (!tdrv_until(c_ordrel, s, 5000)) { ok = 0; }
            s->shut_when_done = 1; s->tx = NULL;
            (void)tdrv_flush_tx(s);
            if (!tdrv_until(c_disc, c, 5000) || !tdrv_until(c_disc, s, 5000)) ok = 0;
        } else {
            (void)tdrv_rq(c, NS_REQ_DISCONNECT, 0, 0, 0, 0, NULL, 0);
            if (!tdrv_until(c_disc, s, 5000)) ok = 0;
        }
        if (s->rx_total != 100 || memcmp(s->rx, d, 100) != 0) { if (i % 2 == 0) ok = 0; }
        free(s->rx); s->rx = NULL;
        if (tdrv_close(c) != 0 || tdrv_close(s) != 0) ok = 0;
    }
    CHECK(ok, "400 x connection (200 graceful FIN/FIN, 200 abort/RST) with 100 bytes each");
    (void)tdrv_close(L);
    tdrv_idle_ms(130000);                                       /* TIME_WAIT (2 x MSL = 120 s) and the tcp timer expire */
    snap(&b1);
    CHECK(snap_same(&b0, &b1, "after 1000 cycles"), "heap, pcb, pbuf, seg, timer pools equal the start values");
    CHECK(ns_owner_count(&g_ns, 1, 0) == 0 && ns_owner_count(&g_ns, 2, 0) == 0, "no handle left");
    expect_clean("test 4");
    ns_destroy(&g_ns);
}

/* ================= test 6: pending connections ================= */
static void test6_pending(void)
{
    tep *L, *C1, *C2, *C3, *C4, *S1;
    uint8_t d[3000], got[3000];
    unsigned ev0;
    printf("test 6: pending connection rules\n");
    CHECK(tdrv_start(6) == 0, "ns_create(epoch 6)");
    fill_pattern(d, sizeof d, 61);
    L = tdrv_open(2, NS_KIND_TCP);
    CHECK(L && tdrv_bind(L, IP_LO, 7006) == 0 && tdrv_listen(L, 2) == 0, "listener, backlog 2");
    /* (a) data and FIN before ACCEPT are queued, not delivered */
    C1 = tdrv_open(1, NS_KIND_TCP);
    CHECK(tdrv_connect(C1, IP_LO, 7006) == 0 && tdrv_until(c_nci, L, 5000), "connection 1: CONN_IND arrives");
    CHECK(tdrv_until(c_connected, C1, 5000), "the client side is already ESTABLISHED (lwIP completed the handshake)");
    C1->tx = d; C1->txlen = sizeof d; C1->shut_when_done = 1;
    ev0 = g_ns.st.data_events_out;
    tdrv_idle_ms(2000);
    CHECK(C1->sent == sizeof d, "client sent 3000 bytes and its FIN while the connection is pending");
    CHECK(g_ns.st.data_events_out == ev0, "no data event was produced before ACCEPT");
    S1 = tdrv_open(2, NS_KIND_TCP); S1->rx = got; S1->rxcap = sizeof got;
    CHECK(tdrv_accept(L, 0, S1) == 0, "ACCEPT onto a response endpoint");
    CHECK(tdrv_until(c_ordrel, S1, 5000), "after ACCEPT: the queued data, then ORDREL_IND for the queued FIN");
    CHECK(S1->rx_total == sizeof d && memcmp(got, d, sizeof d) == 0 && S1->order_err == 0 && S1->seq_err == 0, "3000 bytes in order, ORDREL after them");
    expect_clean("test 6a");
    /* (b) REJECT */
    C2 = tdrv_open(1, NS_KIND_TCP);
    CHECK(tdrv_connect(C2, IP_LO, 7006) == 0 && tdrv_until(c_nci, L, 5000), "connection 2: CONN_IND");
    {
        ns_hdr *h = &g_m.h;
        memset(h, 0, sizeof *h);
        h->abi = NS_ABI_VERSION; h->type = NS_REQ_REJECT; h->epoch = g_ns.epoch; h->gen = (uint16_t)L->gen; h->handle = L->h; h->seq = L->ci[0].seq; h->owner = L->owner;
        CHECK(ns_submit(&g_ns, &g_m, sizeof *h) == 0, "REJECT(listener, seq)");
        L->nci = 0;
    }
    CHECK(tdrv_until(c_disc, C2, 5000) && C2->disc_reason == NS_E_CONNRESET, "the rejected client sees a reset");
    expect_clean("test 6b");
    /* (c) 10 s timeout: RST and CONN_CANCEL */
    C3 = tdrv_open(1, NS_KIND_TCP);
    CHECK(tdrv_connect(C3, IP_LO, 7006) == 0 && tdrv_until(c_nci, L, 5000), "connection 3: CONN_IND");
    tdrv_idle_ms(9000);
    CHECK(C3->ndisc == 0 && L->ncancel == 0, "still pending after 9 s");
    tdrv_idle_ms(2500);
    CHECK(C3->ndisc == 1 && C3->disc_reason == NS_E_CONNRESET, "after 10 s the client is reset");
    CHECK(L->ncancel == 1 && L->cancel_reason == NS_E_TIMEDOUT, "the listener gets CONN_CANCEL(TIMEDOUT)");
    CHECK(g_ns.st.pending_timeouts == 1, "pending_timeouts == 1");
    L->nci = 0;
    expect_clean("test 6c");
    /* (d) backlog 2: a third connection is held back while two are pending */
    (void)tdrv_close(S1); (void)tdrv_close(C1); (void)tdrv_close(C2); (void)tdrv_close(C3);
    tdrv_idle_ms(100);
    {
        tep *Ca = tdrv_open(3, NS_KIND_TCP), *Cb = tdrv_open(3, NS_KIND_TCP);
        CHECK(tdrv_connect(Ca, IP_LO, 7006) == 0 && tdrv_connect(Cb, IP_LO, 7006) == 0, "two more connections");
        tdrv_idle_ms(200);
        CHECK(L->nci == 2, "two CONN_IND (both held, not accepted)");
        C4 = tdrv_open(3, NS_KIND_TCP);
        CHECK(tdrv_connect(C4, IP_LO, 7006) == 0, "third connection requested");
        tdrv_idle_ms(1500);
        CHECK(L->nci == 2 && !C4->connected && C4->ndisc == 0, "no third CONN_IND and no answer for it (SYN dropped silently by lwIP's backlog)");
        CHECK(g_ns.st.pending_drops == 0, "the limit came from lwIP's backlog, not from our callback");
        {
            tep *Sa = tdrv_open(2, NS_KIND_TCP), *Sb = tdrv_open(2, NS_KIND_TCP);
            CHECK(tdrv_accept(L, 0, Sa) == 0 && tdrv_accept(L, 0, Sb) == 0, "ACCEPT both");
            CHECK(tdrv_until(c_nci, L, 60000), "the third connection gets in once there is room (SYN retransmission)");
            CHECK(tdrv_until(c_connected, C4, 5000), "and is established");
            (void)tdrv_close(Sa); (void)tdrv_close(Sb);
        }
    }
    expect_clean("test 6d");
    {   /* clean up: reject the held one */
        ns_hdr *h = &g_m.h;
        if (L->nci > 0) {
            memset(h, 0, sizeof *h);
            h->abi = NS_ABI_VERSION; h->type = NS_REQ_REJECT; h->epoch = g_ns.epoch; h->gen = (uint16_t)L->gen; h->handle = L->h; h->seq = L->ci[0].seq; h->owner = L->owner;
            (void)ns_submit(&g_ns, &g_m, sizeof *h);
            L->nci = 0;
        }
    }
    tdrv_idle_ms(1000);
    expect_clean("test 6 end");
    ns_destroy(&g_ns);
}

/* ================= test 7: FIN after data, slow consumer ================= */
static void test7_ordering(void)
{
    pair p;
    uint8_t d[6000], got[6000];
    unsigned i;
    int maxflight = 0;
    printf("test 7: FIN after data arrives after the data, slow consumer\n");
    CHECK(tdrv_start(7) == 0, "ns_create(epoch 7)");
    fill_pattern(d, sizeof d, 71);
    CHECK(make_pair(&p, 7007, 1) == 0, "pair connected");
    p.S->auto_consume = 0; p.S->rx = got; p.S->rxcap = sizeof got;
    p.C->tx = d; p.C->txlen = sizeof d; p.C->shut_when_done = 1;
    tdrv_idle_ms(5000);
    CHECK(p.S->rx_total == 2u * NS_MAX_PAYLOAD && p.S->data_events == 2, "a consumer that does not CONSUME gets exactly 2 data events in flight");
    CHECK(!p.S->got_ordrel, "and no ORDREL_IND although the FIN has arrived");
    for (i = 0; i < 100000 && !p.S->got_ordrel; i++) {              /* consume one step at a time */
        int inflight = (int)(p.S->rx_total - p.S->consumed);
        if (inflight > maxflight) maxflight = inflight;
        tdrv_idle_ms(20);
        if (p.S->consumed != p.S->rx_total) {
            uint32_t step = p.S->consumed + 700u < p.S->rx_total ? p.S->consumed + 700u : p.S->rx_total;   /* partial consume */
            if (tdrv_rq(p.S, NS_REQ_CONSUME, step, 0, 0, 0, NULL, 0) == 0) p.S->consumed = step;
        }
    }
    CHECK(p.S->got_ordrel, "ORDREL_IND arrives once the data events are out");
    CHECK(p.S->rx_total == sizeof d && memcmp(got, d, sizeof d) == 0, "all 6000 bytes delivered before it, in order");
    CHECK(p.S->order_err == 0 && p.S->seq_err == 0, "ORDREL count equals the data events delivered; no data after it");
    CHECK(maxflight <= (int)(2u * NS_MAX_PAYLOAD), "never more than 2 events of data in flight");
    expect_clean("test 7");
    (void)tdrv_close(p.C); (void)tdrv_close(p.S); (void)tdrv_close(p.L);
    tdrv_idle_ms(200);
    ns_destroy(&g_ns);
}

/* ================= test 8: rejected messages ================= */
static int lwip_activity(void)
{
    return (int)(lwip_stats.ip.xmit + lwip_stats.ip.recv + lwip_stats.tcp.xmit + lwip_stats.udp.xmit + lwip_stats.link.xmit);
}

static void test8_rejects(void)
{
    tep *E, *F;
    uint32_t oh, og;
    unsigned disp0;
    int act0, r;
    memsnap s0, s1;
    ns_stats st0;
    ns_msg bad;
    printf("test 8: stale handle, wrong epoch/generation/owner, illegal state, malformed: rejected without an lwIP call\n");
    CHECK(tdrv_start(8) == 0, "ns_create(epoch 8)");
    E = tdrv_open(1, NS_KIND_TCP);
    CHECK(E && tdrv_bind(E, IP_LO, 7008) == 0, "endpoint bound");
    oh = E->h; og = E->gen;
    (void)tdrv_close(E);
    F = tdrv_open(1, NS_KIND_TCP);            /* reuses the slot with a new generation */
    CHECK(F && F->h == oh && F->gen != og, "the slot is reused with a different generation");
    tdrv_idle_ms(100);
    snap(&s0); disp0 = g_ns.st.dispatched; act0 = lwip_activity(); st0 = g_ns.st;
#define REJ(expr, field, what) do { unsigned _b = g_ns.st.field; r = (expr); CHECK(r < 0 && g_ns.st.field == _b + 1, what); (void)tdrv_round(); } while (0)
    REJ(tdrv_rq_raw(NS_REQ_BIND, oh, og, 1, IP_LO, 7009, 0, 0, NULL, 0), bad_gen, "old generation: rejected, bad_gen counted");
    REJ(tdrv_rq_raw(NS_REQ_BIND, F->h, F->gen, 99, IP_LO, 7009, 0, 0, NULL, 0), bad_owner, "wrong owner: rejected, bad_owner counted");
    REJ(tdrv_rq_raw(NS_REQ_BIND, 0, 1, 1, IP_LO, 7009, 0, 0, NULL, 0), bad_handle, "handle 0: rejected");
    REJ(tdrv_rq_raw(NS_REQ_BIND, NS_MAX_HANDLES + 1, 1, 1, IP_LO, 7009, 0, 0, NULL, 0), bad_handle, "handle out of range: rejected");
    REJ(tdrv_rq_raw(NS_REQ_BIND, NS_MAX_HANDLES, 1, 1, IP_LO, 7009, 0, 0, NULL, 0), bad_handle, "handle never opened (FREE): rejected");
    REJ(tdrv_rq(F, NS_REQ_SEND, 0, 0, 0, 0, "x", 1), bad_state, "SEND on an IDLE endpoint: bad_state");
    REJ(tdrv_rq(F, NS_REQ_LISTEN, 1, 0, 0, 0, NULL, 0), bad_state, "LISTEN before BIND: bad_state");
    REJ(tdrv_rq(F, NS_REQ_SHUTDOWN_TX, 0, 0, 0, 0, NULL, 0), bad_state, "SHUTDOWN_TX on IDLE: bad_state");
    REJ(tdrv_rq(F, NS_REQ_CONSUME, 1, 0, 0, 0, NULL, 0), bad_state, "CONSUME on IDLE: bad_state");
    REJ(tdrv_rq(F, NS_REQ_SEND_TO, 1, 2, 0, 0, "x", 1), bad_state, "SEND_TO on a TCP endpoint: bad_state");
    REJ(tdrv_rq(F, NS_REQ_ACCEPT, 0, 0, 0, 0, NULL, 0), bad_state, "ACCEPT on a non-listener: bad_state");
    REJ(tdrv_rq(F, NS_REQ_DISCONNECT, 0, 0, 0, 0, NULL, 0), bad_state, "DISCONNECT on IDLE: bad_state");
    REJ(tdrv_rq(F, NS_REQ_OPTION_SET, 0, 0, 0, 0, NULL, 0), bad_type, "reserved type OPTION_SET: ERROR(NOSYS)");
    REJ(tdrv_rq(F, NS_REQ_OPTION_GET, 0, 0, 0, 0, NULL, 0), bad_type, "reserved type OPTION_GET: ERROR(NOSYS)");
    REJ(tdrv_rq(F, 15, 0, 0, 0, 0, NULL, 0), bad_type, "unassigned type 15: ERROR(NOSYS)");
    REJ(tdrv_rq(F, NS_REQ_LAST_NET + 1, 0, 0, 0, 0, NULL, 0), bad_type, "first type past the network requests: ERROR(NOSYS)");
    REJ(tdrv_rq(F, 0, 0, 0, 0, 0, NULL, 0), bad_type, "type 0: rejected");
    REJ(tdrv_rq(F, 999, 0, 0, 0, 0, NULL, 0), bad_type, "type 999: rejected");
    REJ(tdrv_rq(F, NS_REQ_BIND, 1, 2, 0, 0, "abc", 3), bad_len, "payload on a control message: rejected");
    REJ(tdrv_rq(F, NS_EV_DATA_IND, 0, 0, 0, 0, NULL, 0), bad_type, "an event number used as a request: rejected");
    /* malformed envelopes (no ERROR event; counters only) */
    bad = g_m;
    {
        unsigned b;
        memset(&bad, 0, sizeof bad);
        bad.h.abi = NS_ABI_VERSION; bad.h.type = NS_REQ_CLOSE; bad.h.epoch = g_ns.epoch; bad.h.handle = F->h; bad.h.gen = (uint16_t)F->gen; bad.h.owner = 1;
        b = g_ns.st.bad_len; r = ns_submit(&g_ns, &bad, sizeof(ns_hdr) - 1);
        CHECK(r < 0 && g_ns.st.bad_len == b + 1, "shorter than the header: bad_len");
        b = g_ns.st.bad_len; r = ns_submit(&g_ns, &bad, sizeof(ns_msg) + 1);
        CHECK(r < 0 && g_ns.st.bad_len == b + 1, "longer than the largest message: bad_len");
        b = g_ns.st.bad_len; r = ns_submit(&g_ns, NULL, sizeof(ns_hdr));
        CHECK(r < 0 && g_ns.st.bad_len == b + 1, "NULL message: bad_len");
        bad.h.len = 5;
        b = g_ns.st.bad_len; r = ns_submit(&g_ns, &bad, sizeof(ns_hdr));
        CHECK(r < 0 && g_ns.st.bad_len == b + 1, "len field says 5, nothing follows: bad_len");
        bad.h.len = 0xFFFFFFF0u;
        b = g_ns.st.bad_len; r = ns_submit(&g_ns, &bad, sizeof(ns_msg));
        CHECK(r < 0 && g_ns.st.bad_len == b + 1, "oversize len field: bad_len");
        bad.h.len = NS_MAX_PAYLOAD + 1u;
        b = g_ns.st.bad_len; r = ns_submit(&g_ns, &bad, sizeof(ns_msg));
        CHECK(r < 0 && g_ns.st.bad_len == b + 1, "len field 1461: bad_len");
        bad.h.len = 0; bad.h.abi = 2;
        b = g_ns.st.bad_abi; r = ns_submit(&g_ns, &bad, sizeof(ns_hdr));
        CHECK(r < 0 && g_ns.st.bad_abi == b + 1, "wrong ABI version: bad_abi");
        bad.h.abi = NS_ABI_VERSION; bad.h.epoch = (uint16_t)(g_ns.epoch + 1u);
        b = g_ns.st.bad_epoch; r = ns_submit(&g_ns, &bad, sizeof(ns_hdr));
        CHECK(r == -NS_E_STALE && g_ns.st.bad_epoch == b + 1, "wrong epoch: dropped, bad_epoch counted");
        bad.h.epoch = 0;
        b = g_ns.st.bad_epoch; r = ns_submit(&g_ns, &bad, sizeof(ns_hdr));
        CHECK(r == -NS_E_STALE && g_ns.st.bad_epoch == b + 1, "epoch 0: dropped");
    }
    CHECK(g_ns.st.dispatched == disp0, "none of the rejected messages reached a handler (dispatched unchanged)");
    snap(&s1);
    CHECK(snap_same(&s0, &s1, "after rejects"), "lwIP heap and pools unchanged");
    CHECK(lwip_activity() == act0, "no packet counted by lwIP");
    (void)st0;
    expect_clean("test 8");
    CHECK(tdrv_close(F) == 0, "valid CLOSE still works after all that");
    ns_destroy(&g_ns);
#undef REJ
}

/* ================= test 9: restart ================= */
static int child_run(unsigned epoch);
int ns_posix_run_child(const char *self, unsigned epoch);

static void test9_restart(const char *self)
{
    pair p;
    memsnap base, after;
    uint8_t *src = malloc(300000), *srv = malloc(300000);
    ns_msg old;
    ns_t other;
    printf("test 9: restart: ns_destroy + ns_create(epoch+1) mid-transfer\n");
    CHECK(tdrv_start(10) == 0, "ns_create(epoch 10)");
    CHECK(ns_create(&other, 11) == -NS_E_AGAIN, "a second instance while one is live is refused (one per process)");
    tdrv_settle_raw(1000);
    snap(&base);
    fill_pattern(src, 300000, 91);
    CHECK(make_pair(&p, 7010, 1) == 0, "pair connected");
    p.C->tx = src; p.C->txlen = 300000;
    p.S->echo = 1; p.S->rx = srv; p.S->rxcap = 300000;
    while (p.S->rx_total < 100000 && tdrv_step()) { }
    CHECK(p.S->rx_total >= 100000 && p.S->rx_total < 300000, "transfer is in flight (server has 100000+ of 300000 bytes)");
    memset(&old, 0, sizeof old.h);
    old.h.abi = NS_ABI_VERSION; old.h.type = NS_REQ_SEND; old.h.epoch = g_ns.epoch; old.h.gen = (uint16_t)p.C->gen; old.h.handle = p.C->h; old.h.owner = 1; old.h.len = 100;
    ns_destroy(&g_ns);
    tdrv_settle_raw(130000);
    snap(&after);
    CHECK(snap_same(&base, &after, "after destroy"), "after ns_destroy and 130 s of lwIP timers, heap and pools equal the state after the first ns_create");
    CHECK(ns_create(&g_ns, 10) != 0, "ns_create with the same epoch again is refused");
    CHECK(tdrv_start(11) == 0, "ns_create(epoch 11) in the same process (lwIP kept, pcb lists drained)");
    snap(&after);
    CHECK(snap_same(&base, &after, "new instance"), "the new instance starts with the same counters");
    {
        int r = ns_submit(&g_ns, &old, sizeof(ns_hdr) + 100);
        CHECK(r == -NS_E_STALE && g_ns.st.bad_epoch == 1, "a message of the old epoch is dropped and counted");
    }
    free(p.C->rx);
    memset(g_ep, 0, sizeof g_ep);
    CHECK(make_pair(&p, 7010, 1) == 0, "new connection after the restart (same port, handle numbers reused)");
    {
        uint8_t d[20000], got[20000];
        fill_pattern(d, sizeof d, 92);
        p.C->tx = d; p.C->txlen = sizeof d; p.C->shut_when_done = 1;
        p.S->echo = 1; p.S->rx = got; p.S->rxcap = sizeof got; p.S->shut_when_done = 1;
        p.C->rx = srv; p.C->rxcap = 300000;
        CHECK(tdrv_until(c_ordrel, p.C, 60000) && p.C->rx_total == sizeof d && memcmp(srv, d, sizeof d) == 0, "20000 bytes echoed correctly in the new epoch");
        CHECK(p.C->seq_err + p.C->order_err + p.S->seq_err + p.S->order_err == 0, "no ordering violations");
        (void)tdrv_close(p.C); (void)tdrv_close(p.S); (void)tdrv_close(p.L);
        tdrv_idle_ms(200);
    }
    expect_clean("test 9");
    ns_destroy(&g_ns);
    tdrv_settle_raw(130000);
    snap(&after);
    CHECK(snap_same(&base, &after, "second destroy"), "counters clean again after the second destroy");
    free(src); free(srv);
    /* the fresh-process variant: a new process (exec of this binary) with epoch 20 */
    CHECK(ns_posix_run_child(self, 20) == 0, "fork+exec of this binary with epoch 20: its own echo test passes in a fresh process");
}

static int child_run(unsigned epoch)
{
    pair p;
    uint8_t d[5000], got[5000];
    memsnap b0, b1;
    printf("child: fresh process, epoch %u\n", epoch);
    if (tdrv_start((uint16_t)epoch) != 0) return 2;
    snap(&b0);
    fill_pattern(d, sizeof d, 5);
    if (make_pair(&p, 7011, 1) != 0) return 3;
    p.C->tx = d; p.C->txlen = sizeof d; p.C->shut_when_done = 1; p.C->rx = got; p.C->rxcap = sizeof got;
    p.S->echo = 1; p.S->rx = malloc(sizeof d); p.S->rxcap = sizeof d; p.S->shut_when_done = 1;
    if (!tdrv_until(c_ordrel, p.C, 60000) || p.C->rx_total != sizeof d || memcmp(got, d, sizeof d) != 0) return 4;
    (void)tdrv_close(p.C); (void)tdrv_close(p.S); (void)tdrv_close(p.L);
    free(p.S->rx);
    tdrv_idle_ms(200);
    if (ns_check(&g_ns) != 0) return 5;
    ns_destroy(&g_ns);
    tdrv_settle_raw(130000);
    snap(&b1);
    if (!snap_same(&b0, &b1, "child")) return 6;
    printf("child ok\n");
    return 0;
}

/* ================= test 10: UDP ================= */
static void test10_udp(void)
{
    tep *A, *B, *X;
    uint8_t d[1460], got[1460], back[1460];
    uint32_t b;
    printf("test 10: UDP echo with addresses\n");
    CHECK(tdrv_start(12) == 0, "ns_create(epoch 12)");
    fill_pattern(d, sizeof d, 101);
    A = tdrv_open(1, NS_KIND_UDP); B = tdrv_open(2, NS_KIND_UDP);
    CHECK(A && B && tdrv_bind(A, 0, 9000) == 0 && tdrv_bind(B, IP_LO, 0) == 0, "two UDP endpoints bound (9000 and an ephemeral port)");
    CHECK(B->bound_port != 0 && A->bound_port == 9000, "BOUND reports the actual ports");
    A->rx = got; A->rxcap = sizeof got; B->rx = back; B->rxcap = sizeof back; A->auto_consume = 1;
    CHECK(tdrv_rq(B, NS_REQ_SEND_TO, IP_LO, 9000, 0, 0, d, 300) == 0, "B SEND_TO 127.0.0.1:9000, 300 bytes");
    CHECK(tdrv_until(NULL, NULL, 100) == 0 && A->ndgram == 1, "A gets DATA_FROM");
    CHECK(A->from_ip == IP_LO && A->from_port == B->bound_port, "with B's address and port");
    CHECK(A->rx_total == 300 && memcmp(got, d, 300) == 0, "payload intact");
    CHECK(tdrv_rq(A, NS_REQ_SEND_TO, A->from_ip, A->from_port, 0, 0, got, 300) == 0, "A echoes it back");
    tdrv_idle_ms(100);
    CHECK(B->ndgram == 1 && B->from_port == 9000 && B->rx_total == 300 && memcmp(back, d, 300) == 0, "B receives the echo from port 9000");
    B->rx_total = 0; B->consumed = 0;
    CHECK(tdrv_rq(B, NS_REQ_SEND_TO, IP_LO, 9000, 0, 0, d, NS_MAX_PAYLOAD) == 0, "a 1460-byte datagram");
    tdrv_idle_ms(100);
    CHECK(A->ndgram == 2 && A->rx_total == 300 + NS_MAX_PAYLOAD, "arrives whole");
    b = g_ns.st.bad_len;
    CHECK(tdrv_rq(B, NS_REQ_SEND_TO, IP_LO, 9000, 0, 0, d, 0) < 0, "an empty datagram is refused (bad argument)");
    (void)b;
    /* a consumer that does not keep up: datagrams are dropped, counted */
    A->auto_consume = 0;
    {
        int i;
        uint32_t base = A->ndgram, drops = g_ns.st.udp_drops;
        for (i = 0; i < 6; i++) (void)tdrv_rq(B, NS_REQ_SEND_TO, IP_LO, 9000, 0, 0, d, 100);
        tdrv_idle_ms(100);
        CHECK(A->ndgram - base == NS_MAX_INFLIGHT, "without CONSUME only 2 datagram events are delivered");
        CHECK(g_ns.st.udp_drops - drops == 6 - NS_MAX_INFLIGHT, "the other datagrams are dropped and counted");
        (void)tdrv_rq(A, NS_REQ_CONSUME, A->rx_total, 0, 0, 0, NULL, 0);
        A->consumed = A->rx_total;
        (void)tdrv_rq(B, NS_REQ_SEND_TO, IP_LO, 9000, 0, 0, d, 100);
        tdrv_idle_ms(100);
        CHECK(A->ndgram - base == NS_MAX_INFLIGHT + 1, "after CONSUME the next datagram arrives");
    }
    X = tdrv_open(1, NS_KIND_UDP);
    CHECK(tdrv_rq(X, NS_REQ_SEND_TO, IP_LO, 9000, 0, 0, d, 10) < 0, "SEND_TO on an unbound UDP endpoint is rejected");
    (void)tdrv_round();
    CHECK(X->last_err == NS_E_PROTO, "with ERROR(PROTO)");
    {
        tep *Y = tdrv_open(1, NS_KIND_UDP);
        CHECK(tdrv_bind(Y, 0, 9000) < 0, "binding a port that is in use is refused");
        (void)tdrv_round();
        CHECK(Y->last_err == NS_E_ADDRINUSE, "ERROR(EADDRINUSE)");
    }
    expect_clean("test 10");
    ns_destroy(&g_ns);
}

/* ================= test 12: the seed file's 32 bytes (ENTROPY_SEED_DESIGN.md section 3) ================= */
static void test12_seed(void)
{
    uint8_t a[32], b[32], c[32], z[32];
    uint32_t u0;
    unsigned got;
    printf("test 12: seed export / import\n");
    memset(z, 0, sizeof z);
    net_port_rand_reset();
    net_port_entropy_mix_credit("live", 4, 32);          /* round 35e: the file carries the credit the pool had (at most 32) */
    net_port_seed_export(a);
    net_port_seed_export(b);
    CHECK(memcmp(a, b, 32) != 0 && memcmp(a, z, 32) != 0, "two exports differ (the pool ratchets), not zero");
    CHECK(net_port_rand_unready_draws() == 0, "an export is not counted as a value handed out while not ready");
    net_port_rand_reset();
    net_port_entropy_mix_credit("live", 4, 32);
    net_port_seed_export(c);
    CHECK(memcmp(a, c, 32) == 0, "a pool with the same history exports the same first value (deterministic, no hidden source)");
    /* import */
    net_port_rand_reset();
    CHECK(net_port_seed_import(a, 0, 1) == 0 && net_port_entropy_credit() == 0, "file not rewritten afterwards: stirred in, 0 bits credited");
    net_port_rand_reset();
    CHECK(net_port_seed_import(a, 1, 0) == 0 && net_port_entropy_credit() == 0, "file time in the future: 0 bits credited");
    net_port_rand_reset();
    got = net_port_seed_import(a, 1, 1);
    CHECK(got == 32 && net_port_entropy_credit() == 32 && !net_port_entropy_ready(), "rewritten and time fine: 32 bits, not yet ready (64 needed)");
    net_port_entropy_mix_credit("x", 1, 32);
    CHECK(net_port_entropy_ready(), "32 more bits from a live source make the pool ready");
    /* different seeds, different pools */
    net_port_rand_reset(); (void)net_port_seed_import(a, 1, 1); u0 = net_port_rand32();
    net_port_rand_reset(); (void)net_port_seed_import(b, 1, 1);
    CHECK(net_port_rand32() != u0, "another seed gives another random stream");
    net_port_rand_reset(); (void)net_port_seed_import(a, 1, 1);
    CHECK(net_port_rand32() == u0, "the same seed on a fresh pool gives the same stream (why the file is rewritten at once)");
    /* honest credit and the machine's own address (round 35e) */
    net_port_rand_reset(); net_port_entropy_mix_credit("live", 4, 10); net_port_seed_export(a);
    net_port_rand_reset();
    CHECK(net_port_seed_import(a, 1, 1) == 10u && net_port_entropy_credit() == 10u, "a file written when the pool had 10 bits credits 10, not 32");
    net_port_rand_reset(); net_port_entropy_mix_credit("live", 4, 100); net_port_seed_export(a);
    net_port_rand_reset();
    CHECK(net_port_seed_import(a, 1, 1) == 32u, "a pool with more than 32 bits writes 32: the credit never exceeds 32");
    { static const uint8_t macA[6] = { 2, 0, 0, 0, 0, 0xA1 }, macB[6] = { 2, 0, 0, 0, 0, 0xB2 };
      net_port_set_machine_id(macA); net_port_rand_reset(); net_port_entropy_mix_credit("live", 4, 32); net_port_seed_export(a);
      net_port_rand_reset();
      CHECK(net_port_seed_import(a, 1, 1) == 32u, "the machine's own file: 32 bits");
      net_port_set_machine_id(macB); net_port_rand_reset();
      CHECK(net_port_seed_import(a, 1, 1) == 0u && net_port_entropy_credit() == 0u, "the same file on a machine with another Ethernet address (cloned disk): mixed in, 0 bits");
      a[3] ^= 1; net_port_set_machine_id(macA); net_port_rand_reset();
      CHECK(net_port_seed_import(a, 1, 1) == 0u, "a damaged file (one bit changed): 0 bits");
      { uint8_t none[6] = { 0, 0, 0, 0, 0, 0 }; (void)none; }
      /* leave the host default for the other tests: no machine id means the tag uses no address; macA stays set, which only matters for files written after this point */
      net_port_set_machine_id(macA); }
    net_port_rand_reset();
}

/* ================= test 14 (round 13): a new connection for a 4-tuple that is still in TIME_WAIT: what lwIP 2.2.1 does TODAY (a test of present behaviour, no change) ================= */
/* One loopback connection 127.0.0.1:41000 <-> :7100 is closed with `first` (0 = client, 1 = server) sending its FIN first, so that side's pcb stays in TIME_WAIT
 * (2 x MSL = 120 s of virtual time). Then the client opens the SAME 4-tuple again (explicit bind of port 41000 with the reuse option). `back_us` moves the virtual clock
 * back before the new SYN: the ISN is clock/4us + keyed hash, so a lower clock = an ISN below the old connection's numbers, which is what a changed key could produce
 * (only the number relation matters to lwIP, so the clock stands in for the key). */
typedef struct { int bind_plain, bind_reuse, connect_rc, connected, ndisc; uint32_t disc_reason, after_ms; int retry_connected, other_port_connected; } tw_obs;
static int c_settled(void *p) { tep *e = (tep *)p; return e->connected || e->nerr > 0 || e->ndisc > 0; }
static void tw_case(unsigned epoch, int first, uint32_t back_us, tw_obs *o)
{
    tep *L, *C, *S, *C2, *C3;
    uint8_t a[10], b[10], ra[16], rb[16];
    memset(a, 1, sizeof a); memset(b, 2, sizeof b);
    memset(o, 0, sizeof *o);
    CHECK(tdrv_start((uint16_t)epoch) == 0, "ns_create");
    L = tdrv_open(2, NS_KIND_TCP);
    CHECK(L && tdrv_bind(L, IP_LO, 7100) == 0 && tdrv_listen(L, 2) == 0, "listener on 7100");
    C = tdrv_open(1, NS_KIND_TCP);
    CHECK(C && tdrv_bind(C, IP_LO, 41000) == 0 && tdrv_connect(C, IP_LO, 7100) == 0, "client bound to 41000 connects");
    CHECK(tdrv_until(c_nci, L, 5000), "CONN_IND");
    S = tdrv_open(2, NS_KIND_TCP);
    CHECK(S && tdrv_accept(L, 0, S) == 0 && tdrv_until(c_connected, S, 5000) && tdrv_until(c_connected, C, 5000), "connected");
    C->rx = ra; C->rxcap = sizeof ra; S->rx = rb; S->rxcap = sizeof rb;
    if (first == 0) {
        C->tx = a; C->txlen = sizeof a; C->shut_when_done = 1;
        CHECK(tdrv_until(c_ordrel, S, 5000), "server sees the client's FIN first");
        S->tx = b; S->txlen = sizeof b; S->shut_when_done = 1;
    } else {
        S->tx = b; S->txlen = sizeof b; S->shut_when_done = 1;
        CHECK(tdrv_until(c_ordrel, C, 5000), "client sees the server's FIN first");
        C->tx = a; C->txlen = sizeof a; C->shut_when_done = 1;
    }
    CHECK(tdrv_until(c_disc, C, 5000) && tdrv_until(c_disc, S, 5000), "both ends disconnected gracefully");
    (void)tdrv_close(C); (void)tdrv_close(S);
    tdrv_idle_ms(1000);
    if (back_us != 0) net_port_host_time_set_us(net_port_micros64() - back_us);
    C2 = tdrv_open(1, NS_KIND_TCP);
    o->bind_plain = tdrv_rq(C2, NS_REQ_BIND, IP_LO, 41000, 0, 0, NULL, 0);
    (void)tdrv_round();
    o->bind_reuse = 99;                                   /* not needed */
    if (o->bind_plain != 0) {
        (void)tdrv_close(C2); C2 = tdrv_open(1, NS_KIND_TCP);
        o->bind_reuse = tdrv_rq(C2, NS_REQ_BIND, IP_LO, 41000, NS_BIND_REUSE, 0, NULL, 0);
        (void)tdrv_round();
    }
    o->connect_rc = tdrv_connect(C2, IP_LO, 7100);
    if (o->connect_rc == 0) {
        uint32_t t0 = net_port_millis();
        (void)tdrv_until(c_settled, C2, 250000);
        o->after_ms = net_port_millis() - t0;
        o->connected = C2->connected; o->ndisc = C2->ndisc; o->disc_reason = C2->disc_reason;
    }
    printf("  observed: plain bind rc=%d, reuse bind rc=%d, connect rc=%d, settled after %u ms: connected=%d ndisc=%d reason=%u\n",
           o->bind_plain, o->bind_reuse, o->connect_rc, (unsigned)o->after_ms, o->connected, o->ndisc, (unsigned)o->disc_reason);
    /* a connection from ANOTHER local port works at once; the same tuple works again once the TIME_WAIT pcb is gone (120 s after its start) */
    C3 = tdrv_open(1, NS_KIND_TCP);
    if (C3 && tdrv_connect(C3, IP_LO, 7100) == 0) { (void)tdrv_until(c_settled, C3, 5000); o->other_port_connected = C3->connected; }
    (void)tdrv_close(C2);
    C2 = tdrv_open(1, NS_KIND_TCP);
    tdrv_idle_ms(130000);
    if (C2 && tdrv_rq(C2, NS_REQ_BIND, IP_LO, 41000, 0, 0, NULL, 0) == 0 && tdrv_connect(C2, IP_LO, 7100) == 0) { (void)tdrv_until(c_settled, C2, 20000); o->retry_connected = C2->connected; }
    printf("  other local port connected at once: %d; same tuple after 130 s: %d\n", o->other_port_connected, o->retry_connected);
    (void)tdrv_close(C2); (void)tdrv_close(C3); (void)tdrv_close(L);
    tdrv_idle_ms(200);
    ns_destroy(&g_ns);
}
static void test14_timewait(void)
{
    tw_obs o;
    printf("test 14: the same 4-tuple opened again while it is in TIME_WAIT (present behaviour of lwIP 2.2.1 in this stack)\n");
    printf(" case A: AS CLIENT: the client closed first, its own pcb is in TIME_WAIT\n");
    tw_case(14, 0, 0, &o);
    CHECK(o.bind_plain != 0 && o.bind_reuse == 0, "A: a plain bind of the port is refused (ADDRINUSE), the bind with the reuse option works");
    CHECK(o.connect_rc != 0 && o.other_port_connected == 1 && o.retry_connected == 1, "A: CONNECT for the same tuple is refused at once (no hang); another port connects; after TIME_WAIT the tuple works");
    printf(" case B: AS SERVER: the server closed first (TIME_WAIT on its side), the new SYN has a higher ISN\n");
    tw_case(15, 1, 0, &o);
    CHECK(o.connect_rc == 0 && o.connected == 0 && o.ndisc == 1 && o.after_ms < 5000, "B: the connect fails quickly (no hang); the attempt ends in DISCONNECTED, not CONNECTED");
    CHECK(o.other_port_connected == 1 && o.retry_connected == 1, "B: another port connects at once; the same tuple works after TIME_WAIT");
    printf(" case C: AS SERVER, new ISN LOWER than the old numbers (clock set back 30 s: what a changed key could do)\n");
    tw_case(16, 1, 30000000u, &o);
    CHECK(o.connect_rc == 0 && o.connected == 0 && o.ndisc == 1, "C: the connect does not succeed while the server's tuple is in TIME_WAIT");
    printf("   (C ended after %u ms with reason %u: the stack's own give-up, not a hang without end)\n", (unsigned)o.after_ms, (unsigned)o.disc_reason);
    CHECK(o.other_port_connected == 1 && o.retry_connected == 1, "C: another port connects at once; the same tuple works after TIME_WAIT");
    net_port_host_seed_fixed(1);
}

/* ================= test 15 (round 13): the seed file logic of the programs (netseed.c) against the real export/import ================= */
#include "../../../source/copland/net/otmod/netseed.c"
typedef struct { int exists; uint8_t data[64]; size_t len; uint32_t mtime, now; int fail_write, fail_get, writes; } fakefs;
static int ff_read(void *c, uint8_t *buf, size_t cap, size_t *got, uint32_t *mt)
{ fakefs *f = (fakefs *)c; size_t n; if (!f->exists) return -43; n = f->len < cap ? f->len : cap; memcpy(buf, f->data, n); *got = n; *mt = f->mtime; return 0; }
static int ff_write(void *c, const uint8_t *seed) { fakefs *f = (fakefs *)c; if (f->fail_write) return -36; memcpy(f->data, seed, 32); f->len = 32; f->exists = 1; f->mtime = f->now; f->writes++; return 0; }
static int ff_get(void *c, uint8_t *out) { fakefs *f = (fakefs *)c; if (f->fail_get) return -1; net_port_seed_export(out); return 0; }
static int ff_put(void *c, const uint8_t *in, int rw, int tok, unsigned *cr) { (void)c; *cr = net_port_seed_import(in, rw, tok); return 0; }
static uint32_t ff_now(void *c) { return ((fakefs *)c)->now; }
static netseed_io ff_io(fakefs *f) { netseed_io io; io.ctx = f; io.read_file = ff_read; io.write_file = ff_write; io.get = ff_get; io.put = ff_put; io.now = ff_now; return io; }
#define LIVE 30u      /* bits the live sources have earned at every simulated boot (round 35e: the seed file claims no more than the pool had when it was written) */
#define SEEDC 30u
static void boot(const char *live, unsigned n) { net_port_rand_reset(); if (n) net_port_entropy_mix_credit(live, n, LIVE); }

static void test15_seedfile(void)
{
    fakefs f; netseed_io io; unsigned cr; uint8_t keep[64], zero[32];
    netseed_result r;
    printf("test 15: seed file logic (missing, short, long, blank, future, copied, replayed, write failure, no stack)\n");
    memset(&f, 0, sizeof f); memset(zero, 0, sizeof zero); f.now = 1000000u; io = ff_io(&f);
    boot("boot1", 5);
    r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_NO_FILE && cr == 0 && net_port_entropy_credit() == LIVE, "missing file: new file written, 0 bits credited");
    CHECK(f.exists && f.len == 32 && memcmp(f.data, zero, 32) != 0, "the new file has 32 non-zero bytes");
    memcpy(keep, f.data, 32);
    f.now += 100; boot("boot2", 5);
    r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_OK_CREDITED && cr == SEEDC && net_port_entropy_credit() == LIVE + SEEDC, "next start: the old file is credited 32 bits");
    CHECK(memcmp(f.data, keep, 32) != 0, "and the file was rewritten with a NEW value at once");
    CHECK(!net_port_entropy_ready(), "32 bits alone never make the pool ready (64 needed): the seed only adds to live sources");
    /* short / long / blank */
    f.now += 100; f.len = 31; boot("boot3", 5); r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_BAD_SIZE && cr == 0 && net_port_entropy_credit() == LIVE && f.len == 32, "short file (31 bytes): not credited, replaced");
    f.len = 33; boot("boot3", 5); r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_BAD_SIZE && cr == 0 && net_port_entropy_credit() == LIVE && f.len == 32, "long file (33 bytes): not credited, replaced");
    f.len = 0; boot("boot3", 5); r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_BAD_SIZE && cr == 0 && f.len == 32, "empty file: not credited, replaced");
    memset(f.data, 0, 32); f.len = 32; boot("boot3", 5); r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_BLANK && cr == 0 && net_port_entropy_credit() == LIVE && memcmp(f.data, zero, 32) != 0, "all-zero file: not credited, replaced");
    /* future date, unknown time */
    f.mtime = f.now + 5000; boot("boot4", 5); r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_FUTURE && cr == 0 && net_port_entropy_credit() == LIVE, "file dated in the future: not credited");
    f.now += 10; f.mtime = f.now - 1; { uint32_t sv = f.now; f.now = 0; boot("boot4", 5); r = netseed_start(&io, &cr); f.now = sv; }
    CHECK(r == NETSEED_FUTURE && cr == 0, "clock unknown (0): not credited");
    /* rewrite fails: the old bytes must NOT be credited (a restored copy could replay them) */
    f.now += 10; memcpy(keep, f.data, 32); f.mtime = f.now - 1; f.fail_write = 1; boot("boot5", 5); r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_WRITE_FAILED && cr == 0 && net_port_entropy_credit() == LIVE && memcmp(f.data, keep, 32) == 0, "rewrite fails: 0 bits credited, file unchanged");
    f.fail_write = 0;
    /* the stack does not answer: nothing changes */
    f.fail_get = 1; boot("boot6", 5); r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_NO_STACK && cr == 0 && memcmp(f.data, keep, 32) == 0, "no answer from the stack: file untouched, 0 bits");
    f.fail_get = 0;
    /* copied file: machine B gets a copy of A's file; B credits it once, with its own live sources, and rewrites */
    {
        fakefs a, b; netseed_io ia, ib; uint8_t ra[8], rb[8]; uint8_t copy[32];
        memset(&a, 0, sizeof a); a.now = 2000000u; ia = ff_io(&a);
        boot("machineA", 8); (void)netseed_start(&ia, &cr);             /* A creates its file */
        memcpy(copy, a.data, 32);
        memset(&b, 0, sizeof b); b.now = 2000100u; ib = ff_io(&b);
        memcpy(b.data, copy, 32); b.len = 32; b.exists = 1; b.mtime = 2000000u;   /* the clone */
        boot("machineB", 8); r = netseed_start(&ib, &cr);
        CHECK(r == NETSEED_OK_CREDITED && cr == SEEDC, "copied file: credited once on the clone (a copy cannot be told from the original: stated weakness)");
        CHECK(memcmp(b.data, copy, 32) != 0, "the clone rewrote it at once, so the copy is spent on that machine");
        net_port_rand_bytes(rb, 8);
        a.now = 2000100u; boot("machineA", 8); (void)netseed_start(&ia, &cr); net_port_rand_bytes(ra, 8);
        CHECK(memcmp(ra, rb, 8) != 0, "clone and original with different live sources draw different values");
        /* replayed: B's original copy is put back after B has run; the second use credits again (cannot be detected) but never makes the pool ready alone */
        memcpy(b.data, copy, 32); b.len = 32; b.mtime = 2000000u; b.now = 2000200u;
        boot("machineB2", 9); r = netseed_start(&ib, &cr);
        CHECK(r == NETSEED_OK_CREDITED && cr == SEEDC && !net_port_entropy_ready(), "replayed (restored) file: credited again, but 32 bits alone never make the pool ready");
        boot("machineB", 8); (void)netseed_start(&ib, &cr);           /* same boot sources as before, other file bytes */
    }
    /* refresh (every 10 minutes / clean off) */
    memset(&f, 0, sizeof f); f.now = 3000000u; boot("boot7", 5); (void)netseed_start(&io, &cr);
    memcpy(keep, f.data, 32); f.now += 600;
    CHECK(netseed_refresh(&io) == 0 && memcmp(f.data, keep, 32) != 0 && f.mtime == f.now, "refresh writes a new value and a new time");
    f.fail_write = 1; CHECK(netseed_refresh(&io) == 2, "refresh with a write failure reports step 2 and does not stop");
    f.fail_write = 0; f.fail_get = 1; CHECK(netseed_refresh(&io) == 1, "refresh without an answer reports step 1");
    CHECK(strcmp(netseed_result_name(NETSEED_FUTURE), "seed file is dated in the future") == 0, "result names exist for the log");
    net_port_rand_reset();
}


/* ================= test 15b (round 35f): the seed file in the TCP/IP Holder: order of the steps, credit once, power cut, damaged / locked / full ================= */
typedef struct { fakefs f; char log[16]; int nlog; int put_rw; int put_calls; int fail_put; int cut_write; int fail_read; } fk2;
static void lg(fk2 *k, char c) { if (k->nlog < 15) { k->log[k->nlog++] = c; k->log[k->nlog] = 0; } }
static int k2_read(void *c, uint8_t *buf, size_t cap, size_t *got, uint32_t *mt) { fk2 *k = (fk2 *)c; lg(k, 'R'); if (k->fail_read) return -54; return ff_read(&k->f, buf, cap, got, mt); }
static int k2_write(void *c, const uint8_t *seed) { fk2 *k = (fk2 *)c; lg(k, 'W'); if (k->cut_write) return -99; return ff_write(&k->f, seed); }
static int k2_get(void *c, uint8_t *out) { fk2 *k = (fk2 *)c; lg(k, 'G'); return ff_get(&k->f, out); }
static int k2_put(void *c, const uint8_t *in, int rw, int tok, unsigned *cr) { fk2 *k = (fk2 *)c; lg(k, 'P'); k->put_calls++; k->put_rw = rw; if (k->fail_put) return -1; return ff_put(&k->f, in, rw, tok, cr); }
static uint32_t ff_now_k2(void *c) { return ((fk2 *)c)->f.now; }
static netseed_io k2_io(fk2 *k) { netseed_io io; io.ctx = k; io.read_file = k2_read; io.write_file = k2_write; io.get = k2_get; io.put = k2_put; io.now = ff_now_k2; return io; }

#define bootS(s) boot((s), (unsigned)strlen(s))      /* the number of bytes mixed is the length of the text (no read past the literal) */
static void test15b_seedfile_holder(void)
{
    fk2 k; netseed_io io; unsigned cr = 0; netseed_result r; uint8_t old[32], d1[8], d2[8], e[32];
    printf("test 15b: seed file (holder, round 35f): order, credit once, power cut, damaged / locked / full\n");
    memset(&k, 0, sizeof k); k.f.now = 5000000u; io = k2_io(&k);
    bootS("h-first");
    r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_NO_FILE && cr == 0 && strcmp(k.log, "RGW") == 0 && k.put_calls == 0, "first start: read, get, write; nothing handed over, nothing credited");
    memcpy(old, k.f.data, 32);
    CHECK(old[24] == LIVE && old[25] == 0 && old[26] == 0 && old[27] == 0, "the file holds 24 random bytes, the credit byte (what the pool had) and three zero bytes, then the 4-byte tag");
    /* normal start: the overwrite happens BEFORE the credit is used, and the credit is the file's claim */
    k.nlog = 0; k.log[0] = 0; k.f.now += 100; bootS("h-second");
    r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_OK_CREDITED && strcmp(k.log, "RGWP") == 0 && k.put_rw == 1, "order: read, get, WRITE, then put (rewritten 1): the overwrite comes before the credit");
    CHECK(cr == LIVE && cr <= 32u, "credited exactly what the file claimed (the pool had 30 when it was written), never more than 32");
    CHECK(memcmp(k.f.data, old, 32) != 0, "the file was overwritten with new bytes");
    /* export never claims more than 32, also from a full pool */
    bootS("h-full"); net_port_entropy_mix_credit("big", 3, 200u); net_port_seed_export(e);
    CHECK(e[24] == 32u, "a pool with 200 credited bits writes 32 into the file");
    /* the claim bounds the credit: a file written by a pool with 10 credited bits is credited 10, not 32 */
    net_port_rand_reset(); net_port_entropy_mix_credit("ten", 3, 10u); net_port_seed_export(e);
    memset(&k, 0, sizeof k); k.f.now = 5100000u; io = k2_io(&k); memcpy(k.f.data, e, 32); k.f.len = 32; k.f.exists = 1; k.f.mtime = k.f.now - 5;
    bootS("h-ten"); r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_OK_CREDITED && cr == 10u, "a file that says 10 earns 10 bits");
    /* credit once: the same old bytes handed over a second time in one period are not credited again, and the file no longer holds them */
    { uint8_t spent[32]; unsigned c2 = 0;
      memset(&k, 0, sizeof k); k.f.now = 5200000u; io = k2_io(&k); bootS("h-a"); (void)netseed_start(&io, &cr);
      memcpy(spent, k.f.data, 32); k.f.now += 100; bootS("h-b"); r = netseed_start(&io, &cr);
      CHECK(r == NETSEED_OK_CREDITED && cr == LIVE, "second start credits the first file's claim");
      CHECK(memcmp(k.f.data, spent, 32) != 0, "and the file no longer holds the bytes that were credited");
      bootS("h-c"); c2 = net_port_seed_import(spent, 0, 1); CHECK(c2 == 0u, "the same bytes offered with 'not rewritten' earn nothing"); }
    /* power cut between the read and the overwrite: nothing was credited, the file still holds the old bytes, the next start credits them ONCE */
    memset(&k, 0, sizeof k); k.f.now = 5300000u; io = k2_io(&k); bootS("p-a"); (void)netseed_start(&io, &cr);
    memcpy(old, k.f.data, 32); k.f.now += 100; k.cut_write = 1; bootS("p-b");
    r = netseed_start(&io, &cr);                                  /* the power goes at the write: the pool is gone, so is everything after it */
    CHECK(strncmp(k.log, "RGW", 3) == 0 && memcmp(k.f.data, old, 32) == 0, "cut at the overwrite (after read and get): the file is as it was");
    CHECK(r == NETSEED_WRITE_FAILED && cr == 0u && net_port_entropy_credit() == LIVE, "and the old bytes earned nothing (mixed in only)");
    k.cut_write = 0; k.f.now += 100; bootS("p-c"); r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_OK_CREDITED && cr == LIVE && memcmp(k.f.data, old, 32) != 0, "next start: the bytes were never credited before, so they are credited now, once, and replaced");
    bootS("p-d"); { uint8_t cur[32]; memcpy(cur, k.f.data, 32); k.f.now += 100; r = netseed_start(&io, &cr); CHECK(r == NETSEED_OK_CREDITED && memcmp(k.f.data, cur, 32) != 0, "and the start after that uses the NEW file, not the old one"); }
    /* power cut after the overwrite, before the credit: the new file is there, the old bytes are gone and were never credited */
    memset(&k, 0, sizeof k); k.f.now = 5400000u; io = k2_io(&k); bootS("q-a"); (void)netseed_start(&io, &cr);
    memcpy(old, k.f.data, 32); k.f.now += 100; k.fail_put = 1; bootS("q-b"); r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_PUT_FAILED && cr == 0u && memcmp(k.f.data, old, 32) != 0, "cut after the overwrite: the file is new, nothing credited");
    k.fail_put = 0; k.f.now += 100; bootS("q-c"); r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_OK_CREDITED && cr == LIVE, "the next start credits the new file once");
    /* a write that is cut in the middle: half of the new bytes, half of the old ones */
    { uint8_t na[32], nb[32], torn[32];
      bootS("t-1"); net_port_seed_export(na); net_port_rand_reset(); net_port_entropy_mix_credit("t-2", 3, 20u); net_port_seed_export(nb);
      memcpy(torn, na, 32); memcpy(torn + 16, nb + 16, 16);
      memset(&k, 0, sizeof k); k.f.now = 5500000u; io = k2_io(&k); memcpy(k.f.data, torn, 32); k.f.len = 32; k.f.exists = 1; k.f.mtime = k.f.now - 5;
      bootS("t-3"); r = netseed_start(&io, &cr);
      CHECK(cr == 0u && net_port_entropy_credit() == LIVE, "a torn file (two halves) fails its tag: mixed in, 0 bits"); }
    /* damaged: one flipped bit anywhere */
    { unsigned bi, bad = 0;
      memset(&k, 0, sizeof k); k.f.now = 5600000u; io = k2_io(&k); bootS("d-a"); (void)netseed_start(&io, &cr);
      for (bi = 0; bi < 32u * 8u; bi++) { uint8_t dmg[32]; memcpy(dmg, k.f.data, 32); dmg[bi / 8u] ^= (uint8_t)(1u << (bi % 8u)); bootS("d-b"); if (net_port_seed_import(dmg, 1, 1) != 0u) bad++; }
      CHECK(bad == 0u, "no single flipped bit of the file (all 256) is credited"); }
    /* locked or full disk: the overwrite fails: the old bytes are mixed in, credit 0, the start goes on, and the file is untouched */
    memset(&k, 0, sizeof k); k.f.now = 5700000u; io = k2_io(&k); bootS("l-a"); (void)netseed_start(&io, &cr);
    memcpy(old, k.f.data, 32); k.f.now += 100; k.f.fail_write = 1; bootS("same"); r = netseed_start(&io, &cr);
    CHECK(r == NETSEED_WRITE_FAILED && cr == 0u && k.put_rw == 0 && memcmp(k.f.data, old, 32) == 0 && net_port_entropy_credit() == LIVE, "locked / full disk: handed over as 'not rewritten': credited 0, file unchanged");
    net_port_rand_reset(); net_port_entropy_mix_credit("same", 4, LIVE); net_port_rand_bytes(d1, 8);
    bootS("same"); k.f.fail_get = 1; (void)netseed_start(&io, &cr); net_port_rand_bytes(d2, 8);      /* the control: the same boot without any hand-over */
    CHECK(memcmp(d1, d2, 8) == 0, "control: two identical runs without the hand-over draw the same value (the test is not vacuous)");
    k.f.fail_get = 0; bootS("same"); (void)netseed_start(&io, &cr); net_port_rand_bytes(d2, 8);
    CHECK(memcmp(d1, d2, 8) != 0, "a hand-over with credit 0 still changes the pool (the bytes are mixed in)");
    /* everything fails at once: no crash, no hang, nothing credited */
    memset(&k, 0, sizeof k); k.f.now = 5800000u; io = k2_io(&k); k.fail_read = 1; k.f.fail_write = 1; bootS("x");
    r = netseed_start(&io, &cr);
    CHECK(cr == 0u && net_port_entropy_credit() == LIVE && (r == NETSEED_NO_FILE), "unreadable file and unwritable disk: carried on, 0 bits");
    /* the refresh is a plain get + write */
    memset(&k, 0, sizeof k); k.f.now = 5900000u; io = k2_io(&k); bootS("r"); (void)netseed_start(&io, &cr);
    k.nlog = 0; k.log[0] = 0; CHECK(netseed_refresh(&io) == 0 && strcmp(k.log, "GW") == 0, "refresh: get, then write; no read, no hand-over");
    net_port_rand_reset();
}

/* ================= test 15c (round 36): credit counts once PER POOL (per boot): off/on rounds in one boot add nothing; a restart credits again once; every cap is per pool ================= */
static void test15c_seed_once_per_pool(void)
{
    fk2 k; netseed_io io; unsigned cr = 0, total0, total1, r1, rd; uint8_t e1[32], e2[32]; int i;
    printf("test 15c: seed credit once per pool; 20 off/on rounds add nothing; restart credits again once; caps per pool\n");
    /* the file of an earlier boot */
    memset(&k, 0, sizeof k); k.f.now = 7000000u; io = k2_io(&k);
    bootS("c-prev"); (void)netseed_start(&io, &cr);
    CHECK(k.f.data[24] == LIVE, "the earlier boot wrote a file claiming 30");
    /* THIS boot: one pool for the whole test below */
    k.f.now += 100; bootS("c-now"); total0 = net_port_entropy_credit();
    (void)netseed_start(&io, &cr); total1 = net_port_entropy_credit(); r1 = cr;
    CHECK(r1 == 30u && total1 == total0 + 30u, "first start of the boot: the earlier file is credited its claim (30)");
    net_port_seed_export(e1);
    for (i = 0; i < 20; i++) {
        k.f.now += 600; (void)netseed_refresh(&io);            /* clean off: the pool's own seed goes into the file */
        k.f.now += 60;  (void)netseed_start(&io, &cr);         /* the next start reads that file back */
        if (cr != 0u || net_port_entropy_credit() != total1) break;
    }
    CHECK(i == 20, "20 off/on rounds in one boot: every start credits 0 and the pool's total stays exactly the same");
    net_port_seed_export(e2);
    CHECK(e2[24] == e1[24] && e2[24] <= 32u, "and the claim a new file would carry did not grow through the round trips");
    /* the first hand-over of a boot failed: the next start finds the pool's OWN seed in the file: credited 0 */
    memset(&k, 0, sizeof k); k.f.now = 7100000u; io = k2_io(&k); bootS("d-prev"); (void)netseed_start(&io, &cr);
    k.f.now += 100; bootS("d-now"); total0 = net_port_entropy_credit(); k.fail_put = 1; (void)netseed_start(&io, &cr);     /* start 1: written, hand-over lost */
    k.fail_put = 0; k.f.now += 100; (void)netseed_start(&io, &cr);
    CHECK(cr == 0u && net_port_entropy_credit() == total0, "first hand-over lost: the second start finds the pool's own export and credits 0 (the old file is gone)");
    /* a restart (new pool): credited again, once */
    k.f.now += 100; bootS("d-new"); total0 = net_port_entropy_credit(); (void)netseed_start(&io, &cr);
    CHECK(cr > 0u && cr <= 32u && net_port_entropy_credit() == total0 + cr, "restart (the pool starts empty): the file is credited again");
    rd = cr; k.f.now += 100; (void)netseed_start(&io, &cr);
    CHECK(rd > 0u && cr == 0u, "and the start after that, in the same boot, credits 0");
    /* a hand-over of the same OLD bytes twice in one boot: the second earns nothing */
    { uint8_t old[32]; unsigned c1, c2;
      bootS("f-1"); net_port_seed_export(old); bootS("f-2");
      c1 = net_port_seed_import(old, 1, 1); c2 = net_port_seed_import(old, 1, 1);
      CHECK(c1 == LIVE || c1 == 0u, "(the claim of a seed exported from a pool of 30)");
      CHECK(c2 == 0u, "the same bytes handed over twice into one pool: the second earns 0"); }
    /* caps per pool: 20 rounds that REALLY measure things (input, disk reads, frames) stay inside the caps of the pool, not of the round */
    { uint64_t t = 1000000000ull, td = 0; unsigned r, j, base; uint8_t fr[64]; uint32_t seedv = 12345u;
      memset(fr, 0xAB, sizeof fr); bootS("g"); base = net_port_entropy_credit();
      for (r = 0; r < 20u; r++) {
          for (j = 0; j < 60u; j++) { seedv = seedv * 1664525u + 1013904223u; t += 80000000ull + (uint64_t)(seedv >> 12) % 300000000ull; net_port_entropy_event(NET_PORT_EV_INPUT, t, 0); }
          for (j = 0; j < 24u; j++) { seedv = seedv * 1664525u + 1013904223u; td = 3000000ull + (uint64_t)(seedv >> 12) % 15000000ull; net_port_entropy_event(NET_PORT_EV_DISK, td, 0); }
          for (j = 0; j < 100u; j++) { fr[0] = (uint8_t)j; net_port_entropy_rx_frame(fr, sizeof fr); }
      }
      { uint32_t ev, ci, ri, cd, rd2; net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev, &ci, &ri); net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev, &cd, &rd2);
        CHECK(ci <= 32u && cd <= 24u, "input credit <= 32 and disk credit <= 24 in the whole pool after 20 rounds of real measuring");
        CHECK(net_port_entropy_credit() <= base + 32u + 24u + 8u, "the pool's total <= its caps together (input 32 + disk 24 + frames 8 + what it started with)"); } }
    net_port_rand_reset();
}

/* ================= test 13 (round 13): the ISN key is redrawn exactly once when the pool first becomes ready ================= */
static void test13_isn_rekey(void)
{
    ip_addr_t l, r;
    uint32_t a1, a2, a3, a4;
    uint64_t t_keep = net_port_micros64();                /* the clock is set to fixed values below: put it back at the end (later tests use timers) */
    IP_ADDR4(&l, 10, 0, 0, 50); IP_ADDR4(&r, 10, 0, 0, 3);
    printf("test 13: ISN key: used at once while weak, redrawn exactly once when ready() first becomes true\n");
    net_port_rand_reset();
    net_port_host_time_set_us(1000000);
    a1 = net_port_tcp_isn(&l, 40000, &r, 7);
    a2 = net_port_tcp_isn(&l, 40000, &r, 7);
    CHECK(a1 == a2 && !net_port_entropy_ready(), "not ready: an ISN is handed out at once (same clock, same tuple, same key: same number)");
    CHECK(net_port_rand_unready_draws() >= 1u, "the weak draw is counted");
    net_port_entropy_mix_credit("live", 4, 64);
    CHECK(net_port_entropy_ready(), "64 credited bits: ready");
    a3 = net_port_tcp_isn(&l, 40000, &r, 7);
    CHECK(a3 != a1, "the first ISN after ready() uses a NEW key (a different number for the same tuple and clock)");
    a4 = net_port_tcp_isn(&l, 40000, &r, 7);
    CHECK(a4 == a3, "and the key is changed exactly once: the next ISN uses the same new key");
    net_port_entropy_mix_credit("more", 4, 8);
    CHECK(net_port_tcp_isn(&l, 40000, &r, 7) == a3, "more credit later does not redraw it again");
    /* not enough credit: no renewal, however many ISNs are drawn */
    net_port_rand_reset();
    net_port_host_time_set_us(1000000);
    a1 = net_port_tcp_isn(&l, 40002, &r, 7);
    net_port_entropy_mix_credit("some", 4, 40);
    CHECK(!net_port_entropy_ready() && net_port_tcp_isn(&l, 40002, &r, 7) == a1 && net_port_tcp_isn(&l, 40003, &r, 7) != 0u, "40 of 64 bits: not ready, the key stays (no renewal without enough credit)");
    net_port_entropy_mix_credit("rest", 4, 24);
    CHECK(net_port_entropy_ready() && net_port_tcp_isn(&l, 40002, &r, 7) != a1, "the renewal happens at the first ISN once 64 bits are there");
    /* a pool that is ready from the start: the key is drawn once, never redrawn */
    net_port_host_seed_fixed(7);
    net_port_host_time_set_us(1000000);
    a1 = net_port_tcp_isn(&l, 40001, &r, 7);
    net_port_entropy_mix_credit("x", 1, 1);
    CHECK(net_port_tcp_isn(&l, 40001, &r, 7) == a1, "ready at the first ISN: the key is not redrawn later");
    net_port_rand_reset();
    net_port_host_time_set_us(t_keep);
}

/* ================= test 17: a connection made while the pool was weak keeps working when the ISN key is renewed ================= */
static void test17_rekey_live(void)
{
    pair p, q;
    uint8_t a[4000], b[4000], ra[4000], rb[4000];
    printf("test 17: a connection opened with the weak ISN key keeps its numbers valid when the key is renewed in the middle of the transfer\n");
    net_port_rand_reset();                                    /* the pool is empty: tdrv_start seeds it, so reset again after it */
    CHECK(tdrv_start(17) == 0, "ns_create(epoch 17)");
    net_port_rand_reset();
    CHECK(!net_port_entropy_ready(), "the pool is not ready");
    fill_pattern(a, sizeof a, 31); fill_pattern(b, sizeof b, 32);
    CHECK(make_pair(&p, 7017, 1) == 0, "pair connected with the weak key");
    p.C->tx = a; p.C->txlen = 2000; p.C->rx = ra; p.C->rxcap = sizeof ra;
    p.S->tx = b; p.S->txlen = 2000; p.S->rx = rb; p.S->rxcap = sizeof rb;
    tdrv_idle_ms(500);
    net_port_entropy_mix_credit("live", 4, 64);              /* the key is renewed at the next ISN */
    CHECK(net_port_entropy_ready(), "credit arrives: ready");
    CHECK(make_pair(&q, 7018, 1) == 0, "a NEW connection after the renewal also connects (this draws the new key)");
    p.C->tx = a; p.C->txlen = sizeof a; p.S->tx = b; p.S->txlen = sizeof b;
    p.C->shut_when_done = 1; p.S->shut_when_done = 1;
    CHECK(tdrv_until(c_disc, p.C, 20000) && tdrv_until(c_disc, p.S, 20000), "the old connection finishes gracefully after the renewal");
    CHECK(p.C->disc_reason == 0 && p.S->disc_reason == 0 && p.C->nerr == 0 && p.S->nerr == 0, "no error on the old connection");
    (void)tdrv_close(p.C); (void)tdrv_close(p.S); (void)tdrv_close(p.L);
    (void)tdrv_close(q.C); (void)tdrv_close(q.S); (void)tdrv_close(q.L);
    tdrv_idle_ms(200);
    ns_destroy(&g_ns);
}

/* ================= test 18: timing events from the servers (input, disk): the credit rule ================= */
/* credit earned by n input events at the given times (fresh pool), and the events counted */
static unsigned t18_credit(const uint64_t *t, unsigned n)
{
    uint32_t ev, cr, rf; unsigned i;
    net_port_rand_reset();
    for (i = 0; i < n; i++) net_port_entropy_event(NET_PORT_EV_INPUT, t[i], 0);
    net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev, &cr, &rf);
    return (ev == n) ? cr : 9999u;
}
static uint32_t t18_rng(uint32_t *s) { *s = *s * 1664525u + 1013904223u; return *s >> 8; }
static void test18_events(void)
{
    uint32_t ev, cr, rf;
    uint64_t t = 1000000000ull, tt[400];
    unsigned i, c0, k;
    uint32_t seed = 12345u;
    printf("test 18: timing events (input, disk): input credit needs min(|d1|,|d2|,|d3|) >= 8 ms; caps; evenly timed, held key and a wobble earn nothing\n");
    net_port_rand_reset();
    c0 = net_port_entropy_credit();
    net_port_entropy_event(NET_PORT_EV_INPUT, t, 0x00010002u);
    net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev, &cr, &rf);
    CHECK(ev == 1 && cr == 0 && net_port_entropy_credit() == c0, "the first event has no difference: stirred in, no credit");
    /* perfectly even: 200 events 100 ms apart */
    for (i = 0; i < 200; i++) tt[i] = t + (uint64_t)i * 100000000ull;
    CHECK(t18_credit(tt, 200) == 0, "perfectly even typing (a metronome): 0 credit, every event still counted and mixed");
    /* even with a wobble: every time is off by 0..s microseconds. The second difference is at most 2s, so a span s of up to 3.99 ms can never reach 8 ms: 0 credit, for every seed */
    for (k = 1; k <= 3; k++) {
        char msg[96]; unsigned run;
        for (run = 0; run < 5; run++) {
            for (i = 0; i < 200; i++) tt[i] = t + (uint64_t)i * 100000000ull + (uint64_t)(t18_rng(&seed) % (k * 1000u + 1u)) * 1000ull;
            sprintf(msg, "even typing with a wobble of 0..%u ms (run %u): 0 credit", k, run);
            CHECK(t18_credit(tt, 200) == 0, msg);
        }
    }
    for (i = 0; i < 200; i++) tt[i] = t + (uint64_t)i * 100000000ull + (t18_rng(&seed) % 40001u) * 1000ull;       /* a wobble of 0..40 ms is no longer a metronome */
    CHECK(t18_credit(tt, 200) >= 20u, "a 0..40 ms wobble is real jitter: it earns (>= 20 bits of the cap of 32)");
    for (i = 0; i < 200; i++) tt[i] = t + (uint64_t)i * 100000000ull + (uint64_t)(i % 2u) * 1000000ull;      /* alternating 1 ms */
    CHECK(t18_credit(tt, 200) == 0, "even typing with a 1 ms alternation: 0 credit (3rd difference 4 ms < 8 ms)");
    /* held key: repeats every 33 ms (30 per second) with 0..1 ms of scheduling noise, 100 events */
    for (i = 0; i < 100; i++) tt[i] = t + (uint64_t)i * 33333333ull + (t18_rng(&seed) % 1001u) * 1000ull;
    CHECK(t18_credit(tt, 100) == 0, "a held key (fixed repeat rate): 0 credit");
    /* mouse moves at the ADB poll rate (11 ms) */
    for (i = 0; i < 100; i++) tt[i] = t + (uint64_t)i * 11000000ull + (t18_rng(&seed) % 2001u) * 1000ull;
    CHECK(t18_credit(tt, 100) == 0, "mouse moves at the polling rate: 0 credit");
    /* simulated human typing: gaps 80..400 ms (mean about 190 ms) */
    { uint64_t x = t; unsigned c;
      for (i = 0; i < 100; i++) { x += 80000000ull + (uint64_t)(t18_rng(&seed) % 320u) * 1000000ull; tt[i] = x; }
      c = t18_credit(tt, 100);
      CHECK(c >= 20u && c <= 32u, "simulated human typing (random gaps 80..400 ms): a good part of the events earns a bit (>= 20, cap 32)");
      for (i = 0; i < 20; i++) { x += 80000000ull + (uint64_t)(t18_rng(&seed) % 320u) * 1000000ull; tt[i] = x; }
      c = t18_credit(tt, 20);
      CHECK(c >= 8u && c <= 18u, "20 human-like events (the first three cannot earn): 8..17 bits"); }
    /* time stepping back, same time twice */
    { uint64_t x = t; for (i = 0; i < 30; i++) { x += 80000000ull + (uint64_t)(t18_rng(&seed) % 320u) * 1000000ull; tt[i] = x; }
      net_port_rand_reset();
      for (i = 0; i < 30; i++) { net_port_entropy_event(NET_PORT_EV_INPUT, tt[i], 0); if (i % 5 == 4) { net_port_entropy_event(NET_PORT_EV_INPUT, tt[i] - 50000000ull, 0); net_port_entropy_event(NET_PORT_EV_INPUT, tt[i], 0); } }
      net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev, &cr, &rf);
      CHECK(ev == 30u + 12u && cr <= 26u && cr >= 8u, "clock stepping back and the same time twice: those events earn nothing and do not disturb the history");
      net_port_rand_reset();
      net_port_entropy_event(NET_PORT_EV_INPUT, tt[0], 0); net_port_entropy_event(NET_PORT_EV_INPUT, tt[0] - 1000000000ull, 0);
      net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev, &cr, &rf);
      CHECK(ev == 2u && cr == 0u && rf == 2u, "a step back of a full second at the start: nothing credited"); }
    /* wrap of the 64-bit time counter: events around 2^64 ns */
    { uint64_t x = 0xFFFFFFFFFFFFFFFFull - 3000000000ull; unsigned c;
      for (i = 0; i < 40; i++) { x += 80000000ull + (uint64_t)(t18_rng(&seed) % 320u) * 1000000ull; tt[i] = x; }
      c = t18_credit(tt, 40);
      CHECK(c <= 32u && c < 40u, "the counter wraps past 2^64: no crash, no credit above the cap (events after the wrap look like a step back and earn nothing)"); }
    /* the same 25 times as the live judge's host replay (judge_net44.py replay(), computed in Python: 21 bits): the C rule and the replay agree */
    { uint32_t sd = 99u; uint64_t x = 1000000000ull;
      for (i = 0; i < 25; i++) { sd = sd * 1664525u + 1013904223u; x += 80000000ull + (uint64_t)((sd >> 8) % 320u) * 1000000ull; if (i % 7u == 3u) x += 3000000ull; tt[i] = x; }
      CHECK(t18_credit(tt, 25) == 21u, "the C rule earns the same 21 bits on 25 human-like times as the host replay in the live judge"); }
    net_port_rand_reset();
    c0 = net_port_entropy_credit();
    t = 1000000000ull;
    for (i = 0; i < 200; i++) { t += 30000000ull + (uint64_t)((i * 7919u) % 1000u) * 1000000ull; net_port_entropy_event(NET_PORT_EV_INPUT, t, 0); }
    net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev, &cr, &rf);
    CHECK(cr == 32, "input stops at its cap of 32 bits");
    net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev, &cr, &rf);
    CHECK(ev == 0 && cr == 0, "the disk kind has its own counters");
    for (i = 0; i < 200; i++) net_port_entropy_event(NET_PORT_EV_DISK, 3000000ull + (uint64_t)(t18_rng(&seed) % 15000u) * 1000ull, 8);   /* a real disk: 3..18 ms per read */
    net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev, &cr, &rf);
    CHECK(cr == 24, "disk stops at its cap of 24 bits (durations of 3..18 ms)");
    net_port_entropy_event(7, t + 1, 0);
    net_port_entropy_event_stats(7, &ev, &cr, &rf);
    CHECK(ev == 0 && cr == 0 && rf == 0, "an unknown kind is ignored");
    CHECK(net_port_entropy_credit() == c0 + 32u + 24u, "the pool's credit is the sum of what the kinds credited, nothing more");
    /* disk durations (round 35e): the credit is earned by the length of each read, not by the spacing of the reads */
    { unsigned c;
      net_port_rand_reset();
      for (i = 0; i < 24; i++) net_port_entropy_event(NET_PORT_EV_DISK, 1200000ull, 8);
      net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev, &c, &rf);
      CHECK(ev == 24u && c == 0u, "an image file (every read takes exactly the same time): 24 reads, 0 bits, all mixed");
      net_port_rand_reset();
      for (i = 0; i < 24; i++) net_port_entropy_event(NET_PORT_EV_DISK, 1200000ull + (uint64_t)(t18_rng(&seed) % 200u) * 1000ull, 8);     /* 0..0.2 ms of timer noise */
      net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev, &c, &rf);
      CHECK(c == 0u, "reads that differ by at most 0.2 ms (timer noise, a cache hit pattern): 0 bits");
      net_port_rand_reset();
      for (i = 0; i < 24; i++) net_port_entropy_event(NET_PORT_EV_DISK, 1000000ull + (uint64_t)(i % 2u) * 100000ull, 8);
      net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev, &c, &rf);
      CHECK(c == 0u, "reads alternating by 0.1 ms: 0 bits");
      net_port_rand_reset();
      for (i = 0; i < 24; i++) net_port_entropy_event(NET_PORT_EV_DISK, 3000000ull + (uint64_t)(t18_rng(&seed) % 15000u) * 1000ull, 8);   /* a mechanical disk: 3..18 ms */
      net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev, &c, &rf);
      CHECK(c >= 15u && c <= 21u, "24 reads of a mechanical disk (3..18 ms): the first three cannot earn, most of the rest do (15..21 bits)");
      net_port_rand_reset(); net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev, &c, &rf); }
    net_port_rand_reset();
}

/* ================= test 19 (round 35e): received frames credit at most 8 bits; the port counters are drawn again once the pool is ready, only while no endpoint exists ================= */
static void test19_rx_and_ports(void)
{
    ns_event ev; unsigned i; uint8_t frame[60];
    printf("test 19: received frames: at most 8 bits in all; ephemeral port counters redrawn once at the first ready moment, only while no endpoint was created\n");
    memset(frame, 0xA5, sizeof frame);
    net_port_rand_reset();
    for (i = 0; i < 1000; i++) { net_port_host_time_set_us(5000000ull + (uint64_t)i * 977ull + (uint64_t)((i * i) % 13u)); net_port_entropy_rx_frame(frame, sizeof frame); }
    CHECK(net_port_entropy_credit() <= NET_PORT_RX_CAP_BITS && net_port_entropy_credit() >= 1u, "1000 frames with different arrival times earn at most 8 bits (and the first frames do earn)");
    CHECK(!net_port_entropy_ready(), "frames alone never make the pool ready");
    { uint8_t k1[16], k2[16]; net_port_rand_bytes(k1, 16); net_port_entropy_rx_frame(frame, sizeof frame); net_port_rand_bytes(k2, 16);
      CHECK(memcmp(k1, k2, 16) != 0, "frames beyond the cap are still mixed in (the pool's output changes)"); }
    net_port_rand_reset();
    ns_ports_state_reset();
    CHECK(ns_create(&g_ns, 190) == 0, "stack starts with an unready pool");
    (void)ns_poll(&g_ns, &ev, 0); (void)ns_poll(&g_ns, &ev, 0);
    CHECK(ns_ports_redrawn() == 0u, "pool not ready: the port counters are not touched");
    net_port_entropy_mix_credit("ready", 5, 64);
    (void)ns_poll(&g_ns, &ev, 0);
    CHECK(ns_ports_redrawn() == 1u, "first ready moment, no endpoint yet: counters drawn again once");
    (void)ns_poll(&g_ns, &ev, 0); net_port_entropy_mix_credit("more", 4, 8); (void)ns_poll(&g_ns, &ev, 0);
    CHECK(ns_ports_redrawn() == 1u, "never again");
    ns_destroy(&g_ns);
    net_port_rand_reset();
    ns_ports_state_reset();
    g_ns_user_pcbs = 1;                                         /* an endpoint was created before the pool became ready */
    CHECK(ns_create(&g_ns, 191) == 0, "second start");
    net_port_entropy_mix_credit("ready", 5, 64);
    (void)ns_poll(&g_ns, &ev, 0);
    CHECK(ns_ports_redrawn() == 0u, "an endpoint already used the counters: left as they are");
    ns_destroy(&g_ns);
    net_port_rand_reset();
    ns_ports_state_reset();
}

int main(int argc, char **argv)
{
    unsigned i;
    int lowmem;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc >= 3 && strcmp(argv[1], "--child") == 0) return child_run((unsigned)atoi(argv[2]));
    printf("NetStack ns_tests: ABI version %u (DRAFT), MAX_HANDLES %u, RX ring %u bytes, MEMP_NUM_TCP_PCB %u\n",
           (unsigned)NS_ABI_VERSION, (unsigned)NS_MAX_HANDLES, (unsigned)NS_RX_RING, (unsigned)MEMP_NUM_TCP_PCB);
    (void)i;
    /* --lowmem: the low-memory lwIP profile has 4 pcbs, and a loopback connection needs two; the tests that open several
     * connections at once (6, 8, 9) and the UDP test (4 UDP pcbs) do not fit and are skipped there (the fuzzer and the single-connection tests do run). */
    lowmem = (argc >= 2 && strcmp(argv[1], "--lowmem") == 0);
    test1_echo();
    test2_halfclose();
    test3_abort();
    test4_cycles();
    if (!lowmem) test6_pending();
    test7_ordering();
    if (!lowmem) test8_rejects();
    if (!lowmem) test9_restart(argv[0]);
    if (!lowmem) test10_udp();
    test12_seed();
    test13_isn_rekey();
    if (!lowmem) test17_rekey_live();
    test18_events();
    test14_timewait();
    test15_seedfile();
    test15b_seedfile_holder();
    test15c_seed_once_per_pool();
    test19_rx_and_ports();                 /* last: it draws the lwIP port counters again, which would change the ports of the cases above */
    printf("\nns_tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
