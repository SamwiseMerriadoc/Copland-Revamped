/*
 * be_ns.c -- NetStack on a BIG-ENDIAN PowerPC (qemu-ppc-static, freestanding, no libc but be_libc.c).
 * Minimal module driver (not tdrv.h: that one wants malloc/snprintf): TCP listen/connect/ACCEPT, 20000-byte echo with
 * half-close both ways, byte-exact verification, then UDP with addresses, then ns_check().  Header fields are native
 * (big-endian here), so this checks that the stack never depends on host byte order except through lwIP's own macros.
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#include "stdio.h"
#include "net_port.h"
#include "ns.h"

#define N 20000u
static ns_t     g_ns;
static uint32_t g_seq;
static int      g_fail;
static uint8_t  g_buf[N], g_back[N];

#define CHECK(c, w) do { if (c) printf("  ok   %s\n", w); else { g_fail++; printf("  FAIL %s (line %d)\n", w, __LINE__); } } while (0)

typedef struct { uint32_t h, gen, credit, sent, off, got; int connected, ordrel, disc, bound; } ep;
static ep L, C, S, U1, U2;
static uint32_t ci_seq, ci_h, ci_gen;
static int      have_ci;
static int      udp_got;
static uint32_t udp_ip, udp_port;
static uint8_t  udp_data[64];
static unsigned udp_len;
static int      nerr;

static void rq(uint16_t type, const ep *e, uint32_t owner, uint32_t a0, uint32_t a1, const void *pl, uint32_t n)
{
    static ns_msg m;
    memset(&m.h, 0, sizeof m.h);
    m.h.abi = NS_ABI_VERSION; m.h.type = type; m.h.epoch = g_ns.epoch; m.h.seq = ++g_seq;
    m.h.handle = e ? e->h : 0; m.h.gen = e ? (uint16_t)e->gen : 0; m.h.owner = owner;
    m.h.a0 = a0; m.h.a1 = a1; m.h.len = n;
    if (n) memcpy(m.payload, pl, n);
    if (ns_submit(&g_ns, &m, sizeof(ns_hdr) + n) != 0) { g_fail++; printf("  FAIL submit type %u\n", (unsigned)type); }
}

static ep *by(uint32_t h)
{
    ep *all[5]; int i;
    all[0] = &L; all[1] = &C; all[2] = &S; all[3] = &U1; all[4] = &U2;
    for (i = 0; i < 5; i++) if (all[i]->h == h && h != 0) return all[i];
    return NULL;
}

static ep *g_open_target;
static void ev_one(const ns_event *ev)
{
    ep *e = by(ev->h.handle);
    switch (ev->h.type) {
    case NS_EV_OPENED: if (g_open_target) { g_open_target->h = ev->h.handle; g_open_target->gen = ev->h.gen; g_open_target = NULL; } break;
    case NS_EV_BOUND: if (e) e->bound = 1; break;
    case NS_EV_CONN_IND: have_ci = 1; ci_seq = ev->h.seq; ci_h = ev->h.a0; ci_gen = ev->h.a1; break;
    case NS_EV_CONNECTED: if (e) { e->connected = 1; e->credit = e->sent = 0; } break;
    case NS_EV_SEND_CREDIT: if (e) e->credit = ev->h.a0; break;
    case NS_EV_DATA_IND:
        if (e) {
            uint8_t *dst = (e == &S) ? g_buf : g_back;
            if (ev->h.a0 != e->off || e->got + ev->h.len > N) { g_fail++; printf("  FAIL data offset/len\n"); break; }
            memcpy(dst + e->got, ev->payload, ev->h.len);
            e->got += ev->h.len; e->off += ev->h.len;
            rq(NS_REQ_CONSUME, e, 1, e->off, 0, NULL, 0);
        }
        break;
    case NS_EV_ORDREL_IND: if (e) e->ordrel = 1; break;
    case NS_EV_DISCONNECTED: if (e) e->disc = 1; break;
    case NS_EV_DATA_FROM:
        udp_got++; udp_ip = ev->h.a0; udp_port = ev->h.a1; udp_len = ev->h.len;
        memcpy(udp_data, ev->payload, ev->h.len > sizeof udp_data ? sizeof udp_data : ev->h.len);
        if (e) rq(NS_REQ_CONSUME, e, 1, ev->h.a2 + ev->h.len, 0, NULL, 0);
        break;
    case NS_EV_ERROR: nerr++; printf("  (ERROR event %u)\n", (unsigned)ev->h.a0); break;
    default: break;
    }
}

static void pump(unsigned rounds)
{
    ns_event ev;
    unsigned i;
    for (i = 0; i < rounds; i++) {
        int any = 0;
        while (ns_poll(&g_ns, &ev, 0) == 0) { ev_one(&ev); any = 1; }
        if (!any) net_port_host_time_advance_ms(10);
    }
}

static void do_open(ep *e, uint32_t kind)
{
    g_open_target = e;
    rq(NS_REQ_OPEN, NULL, 1, kind, 0, NULL, 0);
    pump(2);
}

static void send_all(ep *from, const uint8_t *src, uint32_t total)
{
    unsigned guard;
    for (guard = 0; guard < 100000 && from->sent < total; guard++) {
        uint32_t avail = from->credit - from->sent, n = total - from->sent;
        if (avail > 0) {
            if (n > avail) n = avail;
            if (n > NS_MAX_PAYLOAD) n = NS_MAX_PAYLOAD;
            rq(NS_REQ_SEND, from, 1, 0, 0, src + from->sent, n);
            from->sent += n;
        }
        pump(1);
    }
}

int main(void)
{
    uint32_t i;
    int r;
    printf("be_ns: NetStack on big-endian PowerPC, ABI 0x%x\n", (unsigned)NS_ABI_VERSION);
    r = ns_create(&g_ns, 9);
    CHECK(r == 0, "ns_create");
    for (i = 0; i < N; i++) g_buf[i] = (uint8_t)((i * 131u) ^ (i >> 5));
    memcpy(g_back, g_buf, N);                       /* keep the pattern; g_buf receives at the server, g_back at the client */
    {
        static uint8_t pat[N];
        unsigned guard;
        memcpy(pat, g_buf, N);
        memset(g_buf, 0, N); memset(g_back, 0, N);

        do_open(&L, NS_KIND_TCP); do_open(&C, NS_KIND_TCP); do_open(&S, NS_KIND_TCP);
        CHECK(L.h && C.h && S.h && L.h != C.h, "three TCP handles opened");
        rq(NS_REQ_BIND, &L, 1, 0x7F000001u, 7000, NULL, 0); pump(2);
        rq(NS_REQ_LISTEN, &L, 1, 1, 0, NULL, 0); pump(2);
        rq(NS_REQ_CONNECT, &C, 1, 0x7F000001u, 7000, NULL, 0);
        for (guard = 0; guard < 200 && !have_ci; guard++) pump(1);
        CHECK(have_ci, "CONN_IND arrived");
        /* ACCEPT carries the connection seq in the header */
        {
            ns_msg m;
            memset(&m.h, 0, sizeof m.h);
            m.h.abi = NS_ABI_VERSION; m.h.type = NS_REQ_ACCEPT; m.h.epoch = g_ns.epoch; m.h.seq = ci_seq;
            m.h.handle = L.h; m.h.gen = (uint16_t)L.gen; m.h.owner = 1; m.h.a0 = S.h; m.h.a1 = S.gen;
            (void)ns_submit(&g_ns, &m, sizeof(ns_hdr));
        }
        for (guard = 0; guard < 200 && !(C.connected && S.connected); guard++) pump(1);
        CHECK(C.connected && S.connected, "both ends CONNECTED");
        send_all(&C, pat, N);
        rq(NS_REQ_SHUTDOWN_TX, &C, 1, 0, 0, NULL, 0);
        for (guard = 0; guard < 2000 && !(S.got == N && S.ordrel); guard++) pump(1);
        CHECK(S.got == N && S.ordrel, "server got all bytes, then ORDREL_IND");
        CHECK(memcmp(g_buf, pat, N) == 0, "server bytes exact");
        memcpy(pat, g_buf, N);
        send_all(&S, pat, N);                      /* echo back */
        rq(NS_REQ_SHUTDOWN_TX, &S, 1, 0, 0, NULL, 0);
        for (guard = 0; guard < 2000 && !(C.got == N && C.ordrel); guard++) pump(1);
        CHECK(C.got == N && C.ordrel, "client got the echo, then ORDREL_IND");
        CHECK(memcmp(g_back, pat, N) == 0, "echo byte-exact");
        for (guard = 0; guard < 400 && !(C.disc && S.disc); guard++) pump(1);
        CHECK(C.disc && S.disc, "both DISCONNECTED (graceful)");
    }
    /* UDP with addresses */
    do_open(&U1, NS_KIND_UDP); do_open(&U2, NS_KIND_UDP);
    rq(NS_REQ_BIND, &U1, 1, 0x7F000001u, 7100, NULL, 0); pump(2);
    rq(NS_REQ_BIND, &U2, 1, 0x7F000001u, 7101, NULL, 0); pump(2);
    {
        static const uint8_t d[5] = { 1, 2, 3, 4, 5 };
        rq(NS_REQ_SEND_TO, &U1, 1, 0x7F000001u, 7101, d, 5);
        for (i = 0; i < 50 && !udp_got; i++) pump(1);
        CHECK(udp_got == 1 && udp_ip == 0x7F000001u && udp_port == 7100 && udp_len == 5 && memcmp(udp_data, d, 5) == 0,
              "UDP datagram with source address 127.0.0.1:7100");
    }
    CHECK(nerr == 0, "no ERROR events");
    CHECK(ns_check(&g_ns) == 0, "ns_check");
    rq(NS_REQ_CLOSE, &C, 1, 0, 0, NULL, 0); rq(NS_REQ_CLOSE, &S, 1, 0, 0, NULL, 0); rq(NS_REQ_CLOSE, &L, 1, 0, 0, NULL, 0);
    rq(NS_REQ_CLOSE, &U1, 1, 0, 0, NULL, 0); rq(NS_REQ_CLOSE, &U2, 1, 0, 0, NULL, 0);
    pump(10);
    CHECK(ns_check(&g_ns) == 0, "ns_check after close");
    ns_destroy(&g_ns);
    printf("be_ns: %s\n", g_fail ? "FAILED" : "all passed");
    return g_fail ? 1 : 0;
}
