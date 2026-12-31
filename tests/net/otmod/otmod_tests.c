/*
 * otmod_tests.c -- host tests of the Open Transport glue (source/copland/net/otmod) through the mock OS (os_mock.c) against the real host
 * NetStack + TPI layer.  Nothing here has run inside Open Transport.  See Makefile and source/copland/net/otmod/otmod.h.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef OTMOD_BE
#define SIZE_FMT "lu"
#define SZ(x) ((unsigned long)(x))
#define BIG_N 20000u               /* big-endian PowerPC check: a smaller transfer, the same paths */
#else
#define SIZE_FMT "zu"
#define SZ(x) (x)
#define BIG_N (100u * 1024u)
#endif

#include "net_port.h"
#include "net_cfg_names.h"
#include "otmod_mock.h"
#include "tpi_prim.h"
#include "dlpi.h"
#include "../wire/dhcp_scan.h"
#include "../dlpi/real_driver.h"

static int g_fail, g_checks;
#define CHECK(c, msg) do { g_checks++; if (!(c)) { printf("  FAIL %s (line %d)\n", (msg), __LINE__); g_fail++; } } while (0)
#define LO 0x7F000001u

static void inet_bytes(uint8_t *p, uint32_t ip, uint32_t port)
{
    memset(p, 0, 16);
    p[0] = 0; p[1] = TPI_AF_INET; p[2] = (uint8_t)(port >> 8); p[3] = (uint8_t)port;
    p[4] = (uint8_t)(ip >> 24); p[5] = (uint8_t)(ip >> 16); p[6] = (uint8_t)(ip >> 8); p[7] = (uint8_t)ip;
}
static mblk_t *P_info(void) { int32_t w[1]; w[0] = T_INFO_REQ; return mk_msg(OS_M_PCPROTO, w, 1, NULL, 0, NULL, 0); }
static mblk_t *P_bind(uint32_t ip, uint32_t port, int conind)
{
    int32_t w[4]; uint8_t a[16];
    inet_bytes(a, ip, port);
    w[0] = T_BIND_REQ; w[1] = 16; w[2] = 16; w[3] = conind;
    return mk_msg(OS_M_PROTO, w, 4, a, 16, NULL, 0);
}
static mblk_t *P_unbind(void) { int32_t w[1]; w[0] = T_UNBIND_REQ; return mk_msg(OS_M_PROTO, w, 1, NULL, 0, NULL, 0); }
static mblk_t *P_conn(uint32_t ip, uint32_t port)
{
    int32_t w[5]; uint8_t a[16];
    inet_bytes(a, ip, port);
    w[0] = T_CONN_REQ; w[1] = 16; w[2] = 20; w[3] = 0; w[4] = 0;
    return mk_msg(OS_M_PROTO, w, 5, a, 16, NULL, 0);
}
static mblk_t *P_conn_res(uint32_t acceptor_id, int32_t seq)
{
    int32_t w[5]; w[0] = T_CONN_RES; w[1] = (int32_t)acceptor_id; w[2] = 0; w[3] = 0; w[4] = seq;
    return mk_msg(OS_M_PROTO, w, 5, NULL, 0, NULL, 0);
}
static mblk_t *P_data(const void *d, size_t n) { int32_t w[2]; w[0] = T_DATA_REQ; w[1] = 0; return mk_msg(OS_M_PROTO, w, 2, NULL, 0, d, n); }
static mblk_t *P_ordrel(void) { int32_t w[1]; w[0] = T_ORDREL_REQ; return mk_msg(OS_M_PROTO, w, 1, NULL, 0, NULL, 0); }
static mblk_t *P_udata(uint32_t ip, uint32_t port, const void *d, size_t n)
{
    int32_t w[5]; uint8_t a[16];
    inet_bytes(a, ip, port);
    w[0] = T_UNITDATA_REQ; w[1] = 16; w[2] = 20; w[3] = 0; w[4] = 0;
    return mk_msg(OS_M_PROTO, w, 5, a, 16, d, n);
}
static uint32_t acc_id(mstream *s, int use_wq) { return (uint32_t)(uintptr_t)(use_wq ? ms_wq(s) : ms_rq(s)); }

static void settle(unsigned ms) { mock_run(); mock_advance(ms); }

/* a received message is kept in g_last until the next call */
static mblk_t *g_last;
static void done_msg(void) { if (g_last) { os_freemsg(g_last); g_last = NULL; } }
/* next message of s with a primitive other than T_DATA_IND (data is counted by the caller); settles for up to `ms` ms */
static int next_prim(mstream *s, unsigned ms)
{
    unsigned t;
    done_msg();
    for (t = 0; t <= ms; t += 10u) {
        g_last = ms_recv(s);
        if (g_last) return mprim(g_last) >= 0 ? mprim(g_last) : -2;
        settle(10);
    }
    return -1;
}
static int expect(mstream *s, int prim) { int p = next_prim(s, 600); if (p != prim) { printf("    expected primitive %d, got %d\n", prim, p); return 0; } return 1; }
static int expect_ok(mstream *s, int ackprim)
{
    int p = next_prim(s, 600);
    if (p != T_OK_ACK || mw(g_last, 1) != ackprim) { printf("    expected T_OK_ACK(%d), got %d (%d) tli=%d unix=%d\n", ackprim, p, p >= 0 ? mw(g_last, 1) : 0, p >= 0 ? mw(g_last, 2) : 0, p >= 0 ? mw(g_last, 3) : 0); return 0; }
    return 1;
}
static int expect_err(mstream *s, int reqprim, int tli)
{
    int p = next_prim(s, 600);
    if (p != T_ERROR_ACK || mw(g_last, 1) != reqprim || mw(g_last, 2) != tli) {
        printf("    expected T_ERROR_ACK(%d,%d), got %d (%d,%d)\n", reqprim, tli, p, p >= 0 ? mw(g_last, 1) : 0, p >= 0 ? mw(g_last, 2) : 0);
        return 0;
    }
    return 1;
}
static int do_bind(mstream *s, uint32_t ip, uint32_t port, int conind)
{
    int32_t off;
    uint8_t a[16];
    if (ms_send(s, P_bind(ip, port, conind)) != 0) return -1;
    if (!expect(s, T_BIND_ACK)) return -2;
    off = mw(g_last, 2);
    if (mw(g_last, 1) != 16 || off < 16 || (size_t)(g_last->b_wptr - g_last->b_rptr) < (size_t)off + 16u) return -3;
    memcpy(a, g_last->b_rptr + off, 16);
    return (int)(((unsigned)a[2] << 8) | a[3]);
}
static void drain_all(mstream *s) { mblk_t *m; while ((m = ms_recv(s)) != NULL) os_freemsg(m); }
static void fill_pat(uint8_t *b, size_t n, unsigned seed) { size_t i; for (i = 0; i < n; i++) b[i] = (uint8_t)((i * 131u + seed) ^ (i >> 7)); }

static void drv_reg_clear(void);
static void fresh(void)
{
    done_msg();
    drv_reg_clear();
    net_port_rand_reset();                             /* a test is a fresh fragment: the pool starts empty (the module itself no longer resets it, round 36b) */
    otm_test_reset();
    otm_test_set_require_on(0);                        /* the older tests open endpoints without a control stream (since round 11 the module default is: TCP/IP must be ON) */
    mock_reset();
    net_port_host_time_set_us(1000000);
}
static int leak_check(const char *what)
{
    int bad = 0;
    done_msg();
    if (mock_streams_open() != 0) { printf("    %s: %ld streams still open\n", what, mock_streams_open()); bad = 1; }
    if (mock_blocks() != 0) { printf("    %s: %ld message blocks leaked\n", what, mock_blocks()); bad = 1; }
    if (mock_mem() != 0) { printf("    %s: %ld memory blocks leaked\n", what, mock_mem()); bad = 1; }
    if (otm_test_check() != 0) { printf("    %s: consistency check %d\n", what, otm_test_check()); bad = 1; }
    return !bad;
}

/* ================= test 1: open, info, rawip ================= */
static void test1_open_info(void)
{
    mstream *t, *u, *r;
    printf("test 1: open tcp/udp/rawip, T_INFO_REQ, rawip answers 'not supported'\n");
    fresh();
    t = ms_open(OTM_KIND_TCP); u = ms_open(OTM_KIND_UDP); r = ms_open(OTM_KIND_RAWIP);
    CHECK(t && u && r, "three streams open");
    CHECK(ms_send(t, P_info()) == 0 && expect(t, T_INFO_ACK), "tcp: T_INFO_ACK");
    CHECK(mw(g_last, 9) == TS_UNBND, "tcp: state TS_UNBND in the info ack");
    CHECK(ms_send(u, P_info()) == 0 && expect(u, T_INFO_ACK), "udp: T_INFO_ACK");
    CHECK(ms_send(r, P_info()) == 0 && expect(r, T_INFO_ACK), "rawip: T_INFO_ACK");
    CHECK(ms_send(r, P_bind(LO, 0, 0)) == 0 && expect_err(r, T_BIND_REQ, TPI_TNOTSUPPORT), "rawip: T_BIND_REQ -> T_ERROR_ACK TNOTSUPPORT");
    CHECK(ms_send(r, P_data("x", 1)) == 0 && expect_err(r, T_DATA_REQ, TPI_TNOTSUPPORT), "rawip: T_DATA_REQ -> T_ERROR_ACK TNOTSUPPORT");
    CHECK(otm_get_stats()->raw_refused == 2, "two refusals counted");
    ms_close(t); ms_close(u); ms_close(r);
    CHECK(leak_check("test 1"), "nothing leaked");
    CHECK(mock_log_percent == 0, "no log line contains a percent character");
}

/* ================= test 2: tcp over 127.0.0.1 ================= */
typedef struct side { mstream *s; size_t sent, rcvd; uint64_t sum_out, sum_in; int ordrel_in; int discon; } side;
static void pump_side(side *a, const uint8_t *src, size_t total, unsigned chunk)
{
    uint8_t *rb;
    mblk_t *m;
    rb = (uint8_t *)malloc(65536);
    while ((m = ms_recv(a->s)) != NULL) {
        int p = mprim(m);
        if (p == T_DATA_IND) {
            size_t n = mdatalen(m), got = 0;
            while (got < n) { size_t k = mcopy_data(m, got, rb, 65536); size_t i; for (i = 0; i < k; i++) a->sum_in += rb[i]; got += k; if (k == 0) break; }
            a->rcvd += n;
        } else if (p == T_ORDREL_IND) a->ordrel_in++;
        else if (p == T_DISCON_IND) a->discon++;
        os_freemsg(m);
    }
    free(rb);
    while (a->sent < total) {
        size_t n = total - a->sent < chunk ? total - a->sent : chunk;
        size_t i;
        mblk_t *mp = P_data(src + a->sent, n);
        if (ms_send(a->s, mp) != 0) { os_freemsg(mp); break; }
        for (i = 0; i < n; i++) a->sum_out += src[a->sent + i];
        a->sent += n;
    }
}
static int connect_pair(mstream **L, mstream **A, mstream **C, uint32_t port, int use_wq_acceptor)
{
    int32_t seq;
    *L = ms_open(OTM_KIND_TCP); *A = ms_open(OTM_KIND_TCP); *C = ms_open(OTM_KIND_TCP);
    if (!*L || !*A || !*C) return -1;
    if (do_bind(*L, LO, port, 1) != (int)port) return -2;
    if (do_bind(*A, 0, 0, 0) <= 0) return -3;
    if (do_bind(*C, 0, 0, 0) <= 0) return -4;
    if (ms_send(*C, P_conn(LO, port)) != 0 || !expect_ok(*C, T_CONN_REQ)) return -5;
    if (!expect(*L, T_CONN_IND)) return -6;
    seq = mw(g_last, 5);
    if (ms_send(*L, P_conn_res(acc_id(*A, use_wq_acceptor), seq)) != 0 || !expect_ok(*L, T_CONN_RES)) return -7;
    if (!expect(*C, T_CONN_CON)) return -8;
    return 0;
}
static void test2_tcp_loopback(int use_wq)
{
    mstream *L, *A, *C;
    side a, c;
    uint8_t *x, *y;
    const size_t N = BIG_N;
    unsigned t;
    int r;
    printf("test 2%s: tcp 127.0.0.1, listen/connect/accept, %lu bytes both ways, orderly release, close\n", use_wq ? "b (acceptor id = write queue)" : "a (acceptor id = read queue)", (unsigned long)N);
    fresh();
    r = connect_pair(&L, &A, &C, 4711, use_wq);
    CHECK(r == 0, "connection established through T_CONN_REQ / T_CONN_IND / T_CONN_RES / T_CONN_CON");
    if (r != 0) { printf("    connect_pair = %d\n", r); return; }
    x = (uint8_t *)malloc(N); y = (uint8_t *)malloc(N);
    fill_pat(x, N, 3); fill_pat(y, N, 77);
    memset(&a, 0, sizeof a); memset(&c, 0, sizeof c);
    a.s = A; c.s = C;
    for (t = 0; t < 20000 && (a.sent < N || c.sent < N || a.rcvd < N || c.rcvd < N); t += 10) {
        pump_side(&a, y, N, 3000); pump_side(&c, x, N, 1460);
        settle(10);
    }
    pump_side(&a, y, N, 3000); pump_side(&c, x, N, 1460);
    CHECK(a.sent == N && c.sent == N, "all bytes accepted by the write side");
    CHECK(c.rcvd == N && a.rcvd == N, "all bytes arrived on both sides");
    { uint64_t sx = 0, sy = 0; size_t i; for (i = 0; i < N; i++) { sx += x[i]; sy += y[i]; }
      CHECK(a.sum_in == sx && c.sum_in == sy, "byte sums match (data intact)"); }
    /* orderly release: C first, then A */
    CHECK(ms_send(C, P_ordrel()) == 0, "C: T_ORDREL_REQ");
    for (t = 0; t < 600 && !a.ordrel_in; t += 10) { pump_side(&a, y, 0, 1); settle(10); }
    CHECK(a.ordrel_in == 1, "A: T_ORDREL_IND");
    CHECK(ms_send(A, P_ordrel()) == 0, "A: T_ORDREL_REQ");
    for (t = 0; t < 600 && !c.ordrel_in; t += 10) { pump_side(&c, x, 0, 1); settle(10); }
    CHECK(c.ordrel_in == 1, "C: T_ORDREL_IND");
    CHECK(a.discon == 0 && c.discon == 0, "no T_DISCON_IND");
    settle(500);
    CHECK(otm_get_stats()->ticks >= 5, "the timer ticked while the connection lived");
    CHECK(ms_send(C, P_unbind()) == 0 && next_prim(C, 300) == T_OK_ACK, "C: T_UNBIND_REQ ok");
    CHECK(ms_send(L, P_unbind()) == 0 && next_prim(L, 300) == T_OK_ACK, "L: T_UNBIND_REQ ok");
    ms_close(C); ms_close(A); ms_close(L);
    settle(300);
    CHECK(leak_check("test 2"), "nothing leaked");
    CHECK(otm_get_stats()->ns_submit_err == 0, "no ns_submit error: the re-bind of an endpoint whose connection ended takes its port again (SO_REUSEADDR; live loop2: rc -98 once)");
    printf("    ticks=%u ns_submits=%u events=%u retries=%u bufcalls=%u held=%u wsrvs=%u rsrvs=%u\n", otm_get_stats()->ticks, otm_get_stats()->ns_submits,
           otm_get_stats()->ev_in, otm_get_stats()->retries, otm_get_stats()->bufcalls, otm_get_stats()->held_events, otm_get_stats()->wsrvs, otm_get_stats()->rsrvs);
    free(x); free(y);
}

/* ================= test 3: udp ================= */
static void test3_udp(void)
{
    mstream *a, *b;
    uint8_t buf[600], got[600];
    int pa, pb, p;
    printf("test 3: udp unitdata 127.0.0.1\n");
    fresh();
    a = ms_open(OTM_KIND_UDP); b = ms_open(OTM_KIND_UDP);
    CHECK(a && b, "two udp streams");
    pa = do_bind(a, LO, 5001, 0); pb = do_bind(b, LO, 0, 0);
    CHECK(pa == 5001 && pb > 0, "bind (fixed and ephemeral port)");
    fill_pat(buf, sizeof buf, 9);
    CHECK(ms_send(b, P_udata(LO, 5001, buf, sizeof buf)) == 0, "T_UNITDATA_REQ");
    p = next_prim(a, 600);
    CHECK(p == T_UNITDATA_IND, "T_UNITDATA_IND arrives");
    if (p == T_UNITDATA_IND) {
        CHECK(mdatalen(g_last) == sizeof buf, "length 600");
        memset(got, 0, sizeof got); mcopy_data(g_last, 0, got, sizeof got);
        CHECK(memcmp(got, buf, sizeof buf) == 0, "payload intact");
        CHECK(((unsigned)g_last->b_rptr[mw(g_last, 2) + 2] << 8 | g_last->b_rptr[mw(g_last, 2) + 3]) == (unsigned)pb, "source port = the sender's bound port");
    }
    ms_close(a); ms_close(b);
    settle(100);
    CHECK(leak_check("test 3"), "nothing leaked");
}

/* ================= test 4: error paths ================= */
static void test4_errors(void)
{
    mstream *a, *b;
    mblk_t *io;
    int32_t w[8];
    int i;
    printf("test 4: error paths\n");
    fresh();
    a = ms_open(OTM_KIND_TCP);
    CHECK(a != NULL, "open");
    /* M_IOCTL is refused with M_IOCNAK */
    memset(w, 0, sizeof w); w[0] = 0x5401;
    io = mk_msg(OS_M_IOCTL, w, 5, NULL, 0, NULL, 0);
    ms_send(a, io);
    done_msg(); g_last = ms_recv(a);
    CHECK(g_last != NULL && g_last->b_datap->db_type == OS_M_IOCNAK, "M_IOCTL answered M_IOCNAK");
    CHECK(otm_get_stats()->ioctl_nak == 1, "counted");
    /* data before bind, unbind in the wrong state, bad primitive */
    CHECK(ms_send(a, P_data("abc", 3)) == 0, "T_DATA_REQ before connect");
    done_msg(); settle(50); g_last = ms_recv(a);
    CHECK(g_last != NULL && g_last->b_datap->db_type == 0x8Au, "T_DATA_REQ in the wrong state: M_ERROR (the endpoint is dead, as the TPI layer defines)");
    drain_all(a);
    w[0] = 4242;
    ms_send(a, mk_msg(OS_M_PROTO, w, 1, NULL, 0, NULL, 0)); settle(50);
    drain_all(a);
    /* a runt M_PROTO (3 bytes) */
    ms_send(a, mk_msg(OS_M_PROTO, w, 0, "abc", 3, NULL, 0)); settle(50);
    drain_all(a);
    /* a flush message passes through */
    { uint8_t f = 0x03; ms_send(a, mk_msg(OS_M_FLUSH, NULL, 0, &f, 1, NULL, 0)); settle(20); drain_all(a); }
    ms_close(a);
    a = ms_open(OTM_KIND_TCP);
    CHECK(a && ms_send(a, P_info()) == 0 && expect(a, T_INFO_ACK), "a new endpoint works after these");
    /* T_CONN_RES with an unknown acceptor id */
    b = ms_open(OTM_KIND_TCP);
    CHECK(do_bind(b, LO, 4799, 1) == 4799, "listener");
    { mstream *c = ms_open(OTM_KIND_TCP); int32_t seq;
      CHECK(do_bind(c, 0, 0, 0) > 0, "client bind");
      ms_send(c, P_conn(LO, 4799)); expect_ok(c, T_CONN_REQ);
      CHECK(expect(b, T_CONN_IND), "T_CONN_IND");
      seq = mw(g_last, 5);
      ms_send(b, P_conn_res(0xDEAD0000u, seq));
      CHECK(next_prim(b, 300) == T_ERROR_ACK, "T_CONN_RES with an unresolvable acceptor id: T_ERROR_ACK");
      CHECK(otm_get_stats()->conres_unresolved == 1, "counted as unresolved");
      /* close with an unanswered connection indication, a connected client and a pending queue */
      ms_close(c);
    }
    ms_close(b);
    ms_close(a);
    settle(300);
    CHECK(leak_check("test 4 close"), "nothing leaked (close with pending connection indication)");
    /* allocation failure injection: opens and a transfer still end without leak or crash */
    for (i = 1; i <= 6; i++) {
        mstream *x;
        mock_fail_allocb_in((unsigned)i);
        x = ms_open(OTM_KIND_TCP);
        if (x) { ms_send(x, P_info()); settle(30); drain_all(x); ms_close(x); }
        mock_fail_allocb_in(0);
    }
    for (i = 1; i <= 4; i++) {
        mstream *x;
        mock_fail_mem_in((unsigned)i);
        x = ms_open(OTM_KIND_TCP);
        if (x) { ms_send(x, P_info()); settle(30); drain_all(x); ms_close(x); }
        mock_fail_mem_in(0);
    }
    settle(100);
    CHECK(leak_check("test 4 injection"), "nothing leaked after allocation failures at open");
}

/* ================= test 5: memory pressure and flow control on the read side ================= */
static void test5_pressure(void)
{
    mstream *L, *A, *C;
    side a, c;
    uint8_t *x;
    const size_t N = 40u * 1024u;
    unsigned t;
    int r;
    printf("test 5: random allocation failures (5 percent) and a 3-message read inbox (back-enable)\n");
    fresh();
    r = connect_pair(&L, &A, &C, 4720, 0);
    CHECK(r == 0, "connected");
    if (r != 0) return;
    x = (uint8_t *)malloc(N); fill_pat(x, N, 5);
    memset(&a, 0, sizeof a); memset(&c, 0, sizeof c); a.s = A; c.s = C;
    mock_set_inbox_limit(A, 3);
    mock_fail_allocb_pct(5);
    for (t = 0; t < 60000 && (c.sent < N || a.rcvd < N); t += 10) {
        /* the receiver reads slowly: one message per step */
        mblk_t *m = ms_recv(A);
        if (m) { if (mprim(m) == T_DATA_IND) { size_t n = mdatalen(m), i; uint8_t tmp[2000]; size_t k = mcopy_data(m, 0, tmp, sizeof tmp); for (i = 0; i < k; i++) a.sum_in += tmp[i]; a.rcvd += n; } os_freemsg(m); }
        pump_side(&c, x, N, 1460);
        settle(10);
    }
    mock_fail_allocb_pct(0);
    for (t = 0; t < 3000 && a.rcvd < N; t += 10) {
        mblk_t *m = ms_recv(A);
        if (m) { if (mprim(m) == T_DATA_IND) { size_t n = mdatalen(m), i; uint8_t tmp[2000]; size_t k = mcopy_data(m, 0, tmp, sizeof tmp); for (i = 0; i < k; i++) a.sum_in += tmp[i]; a.rcvd += n; } os_freemsg(m); }
        settle(10);
    }
    { uint64_t sx = 0; size_t i; for (i = 0; i < N; i++) sx += x[i];
      CHECK(c.sent == N && a.rcvd == N && a.sum_in == sx, "40 KB arrived intact under failures and a slow reader"); }
    CHECK(otm_get_stats()->retries > 0, "some write retries happened (write-side flow control exercised)");
    ms_close(C); ms_close(A); ms_close(L);
    settle(300);
    CHECK(leak_check("test 5"), "nothing leaked");
    printf("    retries=%u bufcalls=%u alloc_fail=%u held=%u\n", otm_get_stats()->retries, otm_get_stats()->bufcalls, otm_get_stats()->alloc_fail, otm_get_stats()->held_events);
    free(x);
}

/* ================= test 6: tick source, timer ownership, deferred task, restart ================= */
static void test6_timer(void)
{
    mstream *a, *b;
    unsigned t0;
    printf("test 6: Mentat timer, timer owner closes, direct-put timer mode, deferred task probe, module restart\n");
    fresh();
    a = ms_open(OTM_KIND_TCP); b = ms_open(OTM_KIND_UDP);
    CHECK(otm_get_stats()->timer_mode == 1, "timer allocated");
    mock_advance(1000);
    t0 = otm_get_stats()->ticks;
    CHECK(t0 >= 8 && t0 <= 11, "about 10 ticks per second (100 ms)");
    CHECK(mock_dt_runs == 1, "the deferred task probe ran once");
    CHECK(mock_dt_foreign == 0, "the deferred task procedure given to OT is the vetted transition-vector entry (loop1 crash: plain code address)");
    ms_close(a);
    mock_advance(1000);
    CHECK(otm_get_stats()->ticks - t0 >= 8, "ticks continue on the second stream after the owner closed");
    ms_close(b);
    mock_advance(500);
    t0 = otm_get_stats()->ticks;
    mock_advance(500);
    CHECK(otm_get_stats()->ticks == t0, "no stream open: no timer");
    /* timer message delivered by put instead of service */
    mock_timer_mode = 1;
    a = ms_open(OTM_KIND_TCP);
    t0 = otm_get_stats()->ticks;
    mock_advance(500);
    CHECK(otm_get_stats()->ticks - t0 >= 4, "ticks with direct put delivery");
    ms_close(a);
    leak_check("test 6");
    otm_term_module("tcp");
    CHECK(mock_mem() == 0, "term_module frees the timer");
    /* restart: a fresh instance works */
    mock_timer_mode = 0;
    a = ms_open(OTM_KIND_TCP);
    CHECK(a && ms_send(a, P_info()) == 0 && expect(a, T_INFO_ACK), "after TerminateStreamModule a new open works (new epoch)");
    ms_close(a);
    CHECK(leak_check("test 6 restart"), "nothing leaked");
    CHECK(otm_get_stats()->stack_min_remaining == 0, "(stack probe is off without a stack size)");
    mock_set_stack(7000);
    a = ms_open(OTM_KIND_TCP); ms_send(a, P_info()); settle(20); drain_all(a);
    CHECK(otm_get_stats()->stack_min_remaining == 7000, "stack remaining recorded");
    ms_close(a);
}


/* ================= test 7 (ROUND 3): the live phase-2 order (listener first = timer owner, acceptor is another stream, close C, A, L), proof of stopped ticks ================= */
static void test7_close_order(void)
{
    mstream *L, *A, *C;
    unsigned t0;
    int r;
    printf("test 7: close order of live phase 2 (C, worker, listener last), the timer stops with the last close, close lines\n");
    fresh();
    mock_log_clear();
    r = connect_pair(&L, &A, &C, 4730, 0);
    CHECK(r == 0, "connected (listener first = timer owner, acceptor a separate stream)");
    if (r != 0) return;
    settle(300);
    CHECK(ms_send(C, P_ordrel()) == 0, "C: T_ORDREL_REQ");
    settle(100);
    CHECK(expect(A, T_ORDREL_IND), "A: T_ORDREL_IND");
    CHECK(ms_send(A, P_ordrel()) == 0, "A: T_ORDREL_REQ");
    settle(100);
    CHECK(expect(C, T_ORDREL_IND), "C: T_ORDREL_IND");
    CHECK(ms_send(C, P_unbind()) == 0 && next_prim(C, 300) == T_OK_ACK, "C unbind");
    CHECK(ms_send(A, P_unbind()) == 0 && next_prim(A, 300) == T_OK_ACK, "A unbind");
    CHECK(ms_send(L, P_unbind()) == 0 && next_prim(L, 300) == T_OK_ACK, "L unbind");
    ms_close(C);
    CHECK(otm_get_stats()->streams_now == 2u, "streams_now 2 after the first close");
    ms_close(A);
    CHECK(otm_get_stats()->streams_now == 1u, "streams_now 1 after the second close");
    mock_advance(300);
    CHECK(otm_get_stats()->ticks_stray == 0u, "no stray tick while the listener (timer owner) is open");
    ms_close(L);
    CHECK(otm_get_stats()->streams_now == 0u, "streams_now 0 after the last close");
    CHECK(mock_log_count("close enter") == 3u, "three 'close enter' lines (one per close, unconditional)");
    CHECK(mock_log_count("close serial=1 streams_left=0") == 1u, "the last close logs 'close serial=1 streams_left=0'");
    CHECK(mock_log_count("last stream closed") == 1u && mock_log_count("freed (no more ticks expected)") == 1u, "'last stream closed ... freed' once");
    CHECK(mock_log_count("mi_close_comm=0") == 3u, "mi_close_comm result logged for every close");
    t0 = otm_get_stats()->ticks;
    CHECK(otm_get_stats()->ticks_at_last_close == t0, "tick count recorded at the last close");
    mock_advance(5000);
    CHECK(otm_get_stats()->ticks == t0, "PROOF: no tick in the 5 s after the last close (the timer was freed)");
    CHECK(mock_mem() == 0, "no memory held");
    otm_term_module("tcp");
    CHECK(leak_check("test 7"), "nothing leaked");
    CHECK(mock_log_percent == 0, "no percent character in any log line");
}

/* ================= test 8 (ROUND 3): unknown stack value, idle watchdog, entropy honesty ================= */
static void test8_probes(void)
{
    mstream *a, *b;
    unsigned i;
    unsigned c0;
    printf("test 8: implausible stack value is 'unknown', idle watchdog dump, entropy credit stays honest\n");
    fresh();
    mock_log_clear();
    mock_set_stack(0xFFF8FC30u);                       /* live: RemainingStackSpace = -459728 in wput */
    a = ms_open(OTM_KIND_TCP);
    ms_send(a, P_info()); settle(30); drain_all(a);
    CHECK(otm_get_stats()->stack_unknown > 0u, "implausible values counted");
    CHECK(otm_get_stats()->stack_min_remaining == 0u, "an implausible value never becomes the minimum");
    CHECK(mock_log_count("stack_remaining=unknown") == 1u, "open logs stack_remaining=unknown");
    CHECK(mock_log_count("remaining at entry=-") == 0u && mock_log_count("remaining_stack=-") == 0u && mock_log_count("remaining_stack=4294") == 0u, "no negative or huge remaining-stack number in any line");
    mock_set_stack(7000);
    ms_send(a, P_info()); settle(30); drain_all(a);
    CHECK(otm_get_stats()->stack_min_remaining == 7000u, "a plausible value is recorded");
    /* idle watchdog */
    b = ms_open(OTM_KIND_UDP);
    mock_log_clear();
    mock_advance(4000);
    CHECK(otm_get_stats()->idle_dumps == 0u, "no dump before 5 s of idleness");
    mock_advance(2000);
    CHECK(otm_get_stats()->idle_dumps == 1u, "one dump after 5 s of idleness");
    CHECK(mock_log_count("  stream serial=") == 2u && mock_log_count("OWNS-TIMER") == 1u, "the dump names both streams and the timer owner");
    mock_advance(20000);
    CHECK(otm_get_stats()->idle_dumps == 1u, "one dump per idle period");
    ms_send(a, P_info()); settle(30); drain_all(a);
    mock_advance(6000);
    CHECK(otm_get_stats()->idle_dumps == 2u, "activity re-arms the watchdog");
    ms_close(a); ms_close(b);
    settle(100);
    CHECK(leak_check("test 8 a"), "nothing leaked");
    otm_term_module("tcp");
    /* entropy: a deterministic clock (every tick delta equal) credits nothing; a jittery clock credits at most the cap; the pool is never `ready` from ticks alone */
    fresh();
    mock_set_stack(0);
    a = ms_open(OTM_KIND_TCP);
    mock_advance(3000);
    c0 = net_port_entropy_credit();
    CHECK(c0 <= 8u + 2u, "deterministic clock: (almost) nothing credited beyond the machine seed");
    {   /* the jitter must be irregular: the earlier multiplicative sequence was a near-linear ramp and the rule rightly credits ramps nothing */
        uint32_t lcg = 12345u;
        for (i = 0; i < 200u; i++) {
            lcg = lcg * 1664525u + 1013904223u;
            net_port_host_time_advance_us((lcg >> 8) % 997u);
            mock_advance(100);
        }
    }
    CHECK(net_port_entropy_credit() > c0, "jitter on the tick clock adds credit");
    CHECK(net_port_entropy_credit() <= 8u + 16u + 2u, "open + tick jitter credit is capped at ONE cap of 16 bits (the open samples have no cap of their own)");
    CHECK(!net_port_entropy_ready(), "the pool is not ready from ticks alone (needs 64): loopback stays honest");
    ms_close(a);
    settle(100);
    CHECK(leak_check("test 8 b"), "nothing leaked");
    otm_term_module("tcp");
}

/* ================= test 9 (ROUND 3): re-bind of an explicit port after the connection ended (TIME_WAIT on that port), no ns_submit error ================= */
static void test9_rebind(void)
{
    mstream *L, *C;
    int32_t seq;
    printf("test 9: the listener accepts onto itself and closes first (TIME_WAIT holds its port): the re-bind takes the SAME port, no error\n");
    fresh();
    L = ms_open(OTM_KIND_TCP); C = ms_open(OTM_KIND_TCP);
    CHECK(do_bind(L, LO, 4741, 1) == 4741, "listener bound 4741");
    CHECK(do_bind(C, 0, 0, 0) > 0, "client bound (ephemeral)");
    CHECK(ms_send(C, P_conn(LO, 4741)) == 0 && expect_ok(C, T_CONN_REQ), "T_CONN_REQ");
    CHECK(expect(L, T_CONN_IND), "T_CONN_IND");
    seq = mw(g_last, 5);
    CHECK(ms_send(L, P_conn_res(acc_id(L, 0), seq)) == 0 && expect_ok(L, T_CONN_RES), "T_CONN_RES onto the listener itself");
    CHECK(expect(C, T_CONN_CON), "T_CONN_CON");
    CHECK(ms_send(L, P_ordrel()) == 0, "L closes first: T_ORDREL_REQ");
    settle(100);
    CHECK(expect(C, T_ORDREL_IND), "C: T_ORDREL_IND");
    CHECK(ms_send(C, P_ordrel()) == 0, "C: T_ORDREL_REQ");
    settle(300);
    CHECK(expect(L, T_ORDREL_IND), "L: T_ORDREL_IND");
    settle(300);
    CHECK(otm_get_stats()->ns_submit_err == 0, "no ns_submit error: the port held by TIME_WAIT is bound again (SO_REUSEADDR semantics for the re-bind)");
    CHECK(ms_send(L, P_info()) == 0 && expect(L, T_INFO_ACK) && mw(g_last, 9) == TS_IDLE, "L is TS_IDLE (bound again)");
    ms_close(C); ms_close(L);
    settle(300);
    CHECK(leak_check("test 9"), "nothing leaked");
}

/* ================= ROUND 3 tests 10-16: bulk, several connections, refused, abort, close with pending data, 50x open/close, udp sizes ================= */
#ifndef OTMOD_BE
#include "lwip/stats.h"
#include "lwip/memp.h"
#include "lwip/tcp.h"
#endif

typedef struct xpair { mstream *L, *A, *C; side a, c; uint8_t *x, *y; size_t n; } xpair;

static int xpair_open(xpair *p, uint32_t port, size_t n, unsigned sx, unsigned sy, int conind_hint)
{
    int r;
    (void)conind_hint;
    memset(p, 0, sizeof *p);
    r = connect_pair(&p->L, &p->A, &p->C, port, 0);
    if (r != 0) return r;
    p->n = n;
    p->x = (uint8_t *)malloc(n); p->y = (uint8_t *)malloc(n);
    fill_pat(p->x, n, sx); fill_pat(p->y, n, sy);
    p->a.s = p->A; p->c.s = p->C;
    return 0;
}
static int xpair_done(const xpair *p) { return p->a.sent >= p->n && p->c.sent >= p->n && p->a.rcvd >= p->n && p->c.rcvd >= p->n; }
static void xpair_step(xpair *p) { pump_side(&p->a, p->y, p->n, 4000); pump_side(&p->c, p->x, p->n, 1460); }
static int xpair_check(const xpair *p)
{
    uint64_t sx = 0, sy = 0; size_t i;
    for (i = 0; i < p->n; i++) { sx += p->x[i]; sy += p->y[i]; }
    return p->c.rcvd == p->n && p->a.rcvd == p->n && p->a.sum_in == sx && p->c.sum_in == sy;
}
static void xpair_free(xpair *p) { free(p->x); free(p->y); }

static void test10_bulk(void)
{
    xpair p;
    unsigned t;
    const size_t N = 1024u * 1024u;
    printf("test 10: 1 MiB each way at once on one connection (flow control, byte-exact), then orderly release\n");
    fresh();
    if (xpair_open(&p, 4750, N, 11, 22, 0) != 0) { CHECK(0, "connected"); return; }
    for (t = 0; t < 900000u && !xpair_done(&p); t += 10u) { xpair_step(&p); settle(10); }
    xpair_step(&p);
    CHECK(p.a.sent == N && p.c.sent == N, "1 MiB accepted by the write side in both directions");
    CHECK(xpair_check(&p), "1 MiB arrived byte-exact (sum) in both directions");
    CHECK(otm_get_stats()->retries > 0u, "the write side had to wait (flow control exercised)");
    printf("    virtual time %u ms, retries=%u bufcalls=%u wsrvs=%u\n", t, otm_get_stats()->retries, otm_get_stats()->bufcalls, otm_get_stats()->wsrvs);
    CHECK(ms_send(p.C, P_ordrel()) == 0, "C: T_ORDREL_REQ");
    for (t = 0; t < 2000u && !p.a.ordrel_in; t += 10u) { pump_side(&p.a, p.y, 0, 1); settle(10); }
    CHECK(p.a.ordrel_in == 1, "A: T_ORDREL_IND");
    CHECK(ms_send(p.A, P_ordrel()) == 0, "A: T_ORDREL_REQ");
    for (t = 0; t < 2000u && !p.c.ordrel_in; t += 10u) { pump_side(&p.c, p.x, 0, 1); settle(10); }
    CHECK(p.c.ordrel_in == 1, "C: T_ORDREL_IND");
    ms_close(p.C); ms_close(p.A); ms_close(p.L);
    settle(300);
    CHECK(leak_check("test 10"), "nothing leaked");
    xpair_free(&p);
}

static void test11_many(void)
{
    enum { NP = 4, NX = 1 };
    xpair p[NP + NX];
    unsigned t, i;
    int ok = 1, r;
    const size_t N = 96u * 1024u;
    printf("test 11: %d connections at once (each its own port), interleaved, %lu bytes each way; then the 5th pair exceeds the owner quota (12 TCP endpoints)\n", (int)NP, (unsigned long)N);
    fresh();
    memset(p, 0, sizeof p);
    for (i = 0; i < NP; i++) { int rr = xpair_open(&p[i], 4760u + i, N, 31u + i, 61u + i, 0); if (rr != 0) { printf("    pair %u: connect_pair=%d\n", i, rr); ok = 0; } }
    CHECK(ok, "four connections established");
    if (ok) {
        for (t = 0; t < 600000u; t += 10u) {
            int all = 1;
            for (i = 0; i < NP; i++) { xpair_step(&p[i]); if (!xpair_done(&p[i])) all = 0; }
            if (all) break;
            settle(10);
        }
        for (i = 0; i < NP; i++) { xpair_step(&p[i]); CHECK(xpair_check(&p[i]), "connection byte-exact in both directions"); }
        for (i = NP; i < NP + NX; i++) {
            r = xpair_open(&p[i], 4760u + i, 1000, 1, 2, 0);
            printf("    extra pair %u: connect_pair=%d\n", i, r);
            CHECK(r != 0, "the 5th pair (endpoints 13..15) exceeds the owner quota of 12 TCP endpoints: it fails cleanly, the others stay intact");
        }
        CHECK(ms_send(p[0].C, P_info()) == 0, "the first pair still answers");
        settle(50);
    }
    for (i = 0; i < NP + NX; i++) {
        mblk_t *m;
        if (p[i].C) { while ((m = ms_recv(p[i].C)) != NULL) os_freemsg(m); ms_close(p[i].C); }
        if (p[i].A) { while ((m = ms_recv(p[i].A)) != NULL) os_freemsg(m); ms_close(p[i].A); }
        if (p[i].L) { while ((m = ms_recv(p[i].L)) != NULL) os_freemsg(m); ms_close(p[i].L); }
        xpair_free(&p[i]);
    }
    settle(300);
    CHECK(leak_check("test 11"), "nothing leaked");
}

static void test12_refused(void)
{
    mstream *C;
    int p, k;
    printf("test 12: connect to a port nobody listens on: T_DISCON_IND (ECONNREFUSED), the endpoint is usable again\n");
    fresh();
    C = ms_open(OTM_KIND_TCP);
    CHECK(do_bind(C, 0, 0, 0) > 0, "bound");
    CHECK(ms_send(C, P_conn(LO, 4799)) == 0, "T_CONN_REQ");
    p = next_prim(C, 3000);
    if (p == T_OK_ACK) p = next_prim(C, 3000);
    CHECK(p == T_DISCON_IND, "T_DISCON_IND arrives");
    if (p == T_DISCON_IND) {
        printf("    T_DISCON_IND reason=%d (ECONNREFUSED=%d) seq=%d\n", (int)mw(g_last, 1), (int)TPI_ECONNREFUSED, (int)mw(g_last, 2));
        CHECK(mw(g_last, 1) == TPI_ECONNREFUSED, "reason = ECONNREFUSED");
    }
    for (k = 0; k < 3; k++) {                      /* the same endpoint tries again */
        CHECK(ms_send(C, P_conn(LO, 4799)) == 0, "T_CONN_REQ again");
        p = next_prim(C, 3000);
        if (p == T_OK_ACK) p = next_prim(C, 3000);
        CHECK(p == T_DISCON_IND && mw(g_last, 1) == TPI_ECONNREFUSED, "refused again");
    }
    CHECK(ms_send(C, P_info()) == 0 && expect(C, T_INFO_ACK) && mw(g_last, 9) == TS_IDLE, "TS_IDLE after the refusals");
    ms_close(C);
    settle(300);
    CHECK(leak_check("test 12"), "nothing leaked");
}

/* next primitive that is not a T_DATA_IND (unread data is expected in some tests) */
static int next_prim_nodata(mstream *s, unsigned ms)
{
    unsigned t;
    done_msg();
    for (t = 0; t <= ms; t += 10u) {
        g_last = ms_recv(s);
        if (g_last) { int p = mprim(g_last); if (p == T_DATA_IND) { done_msg(); continue; } return p >= 0 ? p : -2; }
        settle(10);
    }
    return -1;
}
static int expect_nd(mstream *s, int prim) { int p = next_prim_nodata(s, 600); if (p != prim) { printf("    expected primitive %d, got %d\n", prim, p); return 0; } return 1; }
static mblk_t *P_discon(int32_t seq) { int32_t w[2]; w[0] = T_DISCON_REQ; w[1] = seq; return mk_msg(OS_M_PROTO, w, 2, NULL, 0, NULL, 0); }
static void test13_abort(void)
{
    int dir;
    printf("test 13: abortive disconnect (T_DISCON_REQ) from either side while data is unread\n");
    for (dir = 0; dir < 2; dir++) {
        mstream *L, *A, *C, *x, *y;
        int r, p;
        fresh();
        r = connect_pair(&L, &A, &C, 4770, 0);
        CHECK(r == 0, "connected");
        if (r != 0) return;
        x = dir == 0 ? C : A; y = dir == 0 ? A : C;
        CHECK(ms_send(C, P_data("0123456789", 10)) == 0 && ms_send(A, P_data("abcdefghij", 10)) == 0, "data both ways, unread");
        settle(50);
        CHECK(ms_send(x, P_discon(-1)) == 0 && (expect_nd(x, T_OK_ACK) && mw(g_last, 1) == T_DISCON_REQ), dir == 0 ? "C: T_DISCON_REQ -> T_OK_ACK" : "A: T_DISCON_REQ -> T_OK_ACK");
        p = -1;
        { unsigned t; for (t = 0; t < 2000u; t += 10u) {
            mblk_t *m = ms_recv(y);
            if (m) { int pp = mprim(m); os_freemsg(m); if (pp == T_DISCON_IND) { p = pp; break; } continue; }
            settle(10); } }
        CHECK(p == T_DISCON_IND, "the peer gets T_DISCON_IND");
        CHECK(ms_send(x, P_info()) == 0 && expect_nd(x, T_INFO_ACK) && mw(g_last, 9) == TS_IDLE, "aborting side is TS_IDLE");
        CHECK(ms_send(y, P_info()) == 0, "peer: info");
        settle(50);
        { int found = 0; mblk_t *m; while ((m = ms_recv(y)) != NULL) { if (mprim(m) == T_INFO_ACK) { found = (mw(m, 9) == TS_IDLE); } os_freemsg(m); }
          CHECK(found, "peer is TS_IDLE"); }
        ms_close(L); ms_close(A); ms_close(C);
        settle(300);
        CHECK(leak_check("test 13"), "nothing leaked");
    }
}

static void test14_pending(void)
{
    mstream *L, *A, *C;
    uint8_t big[6000];
    int r;
    unsigned t;
    printf("test 14: close with pending data (unread receive data, unsent data in the write queue), then the module still works\n");
    fresh();
    r = connect_pair(&L, &A, &C, 4780, 0);
    CHECK(r == 0, "connected");
    if (r != 0) return;
    fill_pat(big, sizeof big, 1);
    mock_set_inbox_limit(A, 1);                         /* A reads nothing: C's data piles up in lwIP, A's stream head inbox is full */
    for (t = 0; t < 40u; t++) { mblk_t *mp = P_data(big, sizeof big); if (ms_send(C, mp) != 0) { os_freemsg(mp); break; } settle(10); }
    for (t = 0; t < 10u; t++) { mblk_t *mp = P_data(big, 1000); if (ms_send(A, mp) != 0) { os_freemsg(mp); break; } settle(10); }
    settle(200);
    ms_close(C); ms_close(A); ms_close(L);              /* no unbind, no orderly release */
    settle(500);
    CHECK(leak_check("test 14"), "nothing leaked after closing with pending data in both directions");
    r = connect_pair(&L, &A, &C, 4780, 0);
    CHECK(r == 0, "a new connection on the same port works afterwards");
    if (r == 0) {
        xpair q;
        memset(&q, 0, sizeof q); q.L = L; q.A = A; q.C = C; q.n = 3000; q.x = (uint8_t *)malloc(3000); q.y = (uint8_t *)malloc(3000);
        fill_pat(q.x, 3000, 5); fill_pat(q.y, 3000, 6); q.a.s = A; q.c.s = C;
        for (t = 0; t < 20000u && !xpair_done(&q); t += 10u) { xpair_step(&q); settle(10); }
        xpair_step(&q);
        CHECK(xpair_check(&q), "3000 bytes each way, byte-exact");
        xpair_free(&q);
        ms_close(C); ms_close(A); ms_close(L);
    }
    settle(500);
    CHECK(leak_check("test 14 b"), "nothing leaked");
}

#ifndef OTMOD_BE
typedef struct memsnap { unsigned heap, tcp_pcb, listen, seg, udp_pcb, pbuf, pool; long wrappers; } memsnap;
static memsnap take_snap(void)
{
    memsnap m;
    m.heap = lwip_stats.mem.used; m.tcp_pcb = lwip_stats.memp[MEMP_TCP_PCB]->used; m.listen = lwip_stats.memp[MEMP_TCP_PCB_LISTEN]->used;
    m.seg = lwip_stats.memp[MEMP_TCP_SEG]->used; m.udp_pcb = lwip_stats.memp[MEMP_UDP_PCB]->used; m.pbuf = lwip_stats.memp[MEMP_PBUF]->used;
    m.pool = lwip_stats.memp[MEMP_PBUF_POOL]->used; m.wrappers = (long)otm_get_stats()->mem_allocs - (long)otm_get_stats()->mem_frees;
    return m;
}
static void oc_cycle(unsigned i)
{
    mstream *x, *y;
    x = ms_open(OTM_KIND_TCP); y = ms_open(i % 3u == 2u ? OTM_KIND_UDP : OTM_KIND_TCP);
    if (x && y) {
        if (i % 5u == 0u) {                              /* a small connection */
            mstream *w = ms_open(OTM_KIND_TCP);
            int32_t seq;
            uint32_t port = 4790u + (i % 50u);
            mstream *c = y;
            if (i % 3u == 2u) { c = ms_open(OTM_KIND_TCP); ms_close(y); y = c; }
            if (do_bind(x, LO, port, 1) == (int)port && do_bind(c, 0, 0, 0) > 0 && do_bind(w, 0, 0, 0) > 0) {
                ms_send(c, P_conn(LO, port)); expect_ok(c, T_CONN_REQ);
                if (expect(x, T_CONN_IND)) {
                    seq = mw(g_last, 5);
                    ms_send(x, P_conn_res(acc_id(w, 0), seq)); expect_ok(x, T_CONN_RES); expect(c, T_CONN_CON);
                    ms_send(c, P_data("hello", 5)); settle(50); drain_all(w); ms_send(c, P_ordrel()); settle(50); drain_all(w); ms_send(w, P_ordrel()); settle(50); drain_all(c);
                }
            }
            ms_close(w);
        } else { do_bind(x, LO, 4900u + (i % 50u), 1); do_bind(y, 0, 0, 0); }
    }
    if (y) ms_close(y);
    if (x) ms_close(x);
    settle(10);
}
static void test15_openclose(void)
{
    unsigned i;
    memsnap a, b;
    mstream *keeper;
    printf("test 15: 50x open/bind/close (tcp and udp, every 5th with a connection), memory back to the baseline\n");
    fresh();
    mock_log_clear();
    keeper = ms_open(OTM_KIND_UDP);                    /* keeps the tick timer (and so lwIP's TIME_WAIT clock) running while the cycles open and close */
    for (i = 0; i < 10u; i++) oc_cycle(i);              /* warm-up: first use of every pool */
    mock_advance(300000u);                              /* TIME_WAIT (2 MSL = 120 s) */
    a = take_snap();
    for (i = 0; i < 50u; i++) oc_cycle(i);
    mock_advance(300000u);                              /* 2 MSL = 120 s of lwIP time (slow ticks of 500 ms), with margin */
    b = take_snap();
    ms_close(keeper);
    settle(100);
    printf("    before: heap=%u tcp_pcb=%u listen=%u seg=%u udp=%u pbuf=%u pool=%u wrappers=%ld\n    after:  heap=%u tcp_pcb=%u listen=%u seg=%u udp=%u pbuf=%u pool=%u wrappers=%ld\n",
           a.heap, a.tcp_pcb, a.listen, a.seg, a.udp_pcb, a.pbuf, a.pool, a.wrappers, b.heap, b.tcp_pcb, b.listen, b.seg, b.udp_pcb, b.pbuf, b.pool, b.wrappers);
    CHECK(b.heap == a.heap && b.tcp_pcb == a.tcp_pcb && b.listen == a.listen && b.seg == a.seg && b.udp_pcb == a.udp_pcb && b.pbuf == a.pbuf && b.pool == a.pool,
          "lwIP heap and pools are back to the baseline after 50 more open/close cycles");
    CHECK(b.wrappers == 0 && a.wrappers == 0, "no OT wrapper block held");
    CHECK(otm_get_stats()->streams_now == 0u, "no stream open");
    CHECK(mock_log_count("mem after the last close") > 0u, "the module logged its memory report after the last close");
    CHECK(leak_check("test 15"), "nothing leaked");
}
#endif

static void test16_udp(void)
{
    static const unsigned sizes[] = { 1, 2, 3, 7, 8, 63, 64, 65, 127, 128, 255, 256, 511, 512, 513, 1000, 1023, 1024, 1400, 1459, 1460 };
    mstream *a, *b;
    uint8_t buf[2200], got[2200];
    unsigned i, k, n, okn = 0, miss = 0;
    int pa, pb, p;
    printf("test 16: udp datagrams 1..1460 bytes (NS_MAX_PAYLOAD), 300 in a row, closed port, 1461..2000 bytes = T_UDERROR_IND\n");
    fresh();
    a = ms_open(OTM_KIND_UDP); b = ms_open(OTM_KIND_UDP);
    pa = do_bind(a, LO, 5101, 0); pb = do_bind(b, LO, 0, 0);
    CHECK(pa == 5101 && pb > 0, "bound");
    for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        n = sizes[i];
        fill_pat(buf, n, 40u + i);
        if (ms_send(b, P_udata(LO, 5101, buf, n)) != 0) { miss++; continue; }
        p = next_prim(a, 600);
        if (p != T_UNITDATA_IND || mdatalen(g_last) != n) printf("    size %u: prim=%d len=%u\n", n, p, p == T_UNITDATA_IND ? (unsigned)mdatalen(g_last) : 0u);
        if (p == T_UNITDATA_IND && mdatalen(g_last) == n) { memset(got, 0, n); mcopy_data(g_last, 0, got, n); if (memcmp(got, buf, n) == 0) okn++; else miss++; } else miss++;
    }
    CHECK(okn == sizeof sizes / sizeof sizes[0] && miss == 0, "every tested size 1..1460 arrives intact");
    for (k = 0, okn = 0; k < 300u; k++) {
        int32_t seqv = (int32_t)k;
        uint8_t d[100];
        memset(d, (int)k, sizeof d); memcpy(d, &seqv, 4);
        if (ms_send(b, P_udata(LO, 5101, d, sizeof d)) != 0) { settle(10); k--; continue; }
        if ((k % 20u) == 19u) {
            mblk_t *m; settle(10);
            while ((m = ms_recv(a)) != NULL) { if (mprim(m) == T_UNITDATA_IND && mdatalen(m) == sizeof d) okn++; os_freemsg(m); }
        }
    }
    settle(100);
    { mblk_t *m; while ((m = ms_recv(a)) != NULL) { if (mprim(m) == T_UNITDATA_IND) okn++; os_freemsg(m); } }
    printf("    300 datagrams sent, %u received (UDP: loss is allowed only when the receive ring is full)\n", okn);
    CHECK(okn == 300u, "all 300 datagrams arrived (receiver drained every 20)");
    /* a closed port: lwIP has no way to tell the sender (no raw pcb for ICMP errors): nothing comes back, the sender stays usable */
    { mblk_t *m; while ((m = ms_recv(b)) != NULL) os_freemsg(m); }
    fill_pat(buf, 100, 1);
    CHECK(ms_send(b, P_udata(LO, 5999, buf, 100)) == 0, "datagram to a port nobody uses is accepted");
    settle(300);
    { mblk_t *m = ms_recv(b); int bad = 0; if (m) { bad = 1; printf("    b got primitive %d\n", mprim(m)); os_freemsg(m); }
      CHECK(!bad, "no error indication comes back for a closed port (documented: lwIP has no ICMP error path to the pcb)"); }
    CHECK(ms_send(b, P_udata(LO, 5101, buf, 100)) == 0 && next_prim(a, 600) == T_UNITDATA_IND, "the sender still works afterwards");
    /* oversize (the NetStack message carries at most NS_MAX_PAYLOAD = 1460 bytes; Ethernet allows 1472): refused with T_UDERROR_IND(TBADDATA), nothing delivered */
    {   static const unsigned big[] = { 1461, 1472, 1473, 2000 };
        for (i = 0; i < 4; i++) {
            mblk_t *m; int got_uderr = 0, got_data = 0;
            n = big[i];
            fill_pat(buf, n, 3);
            CHECK(ms_send(b, P_udata(LO, 5101, buf, n)) == 0, "oversize datagram: the put is accepted");
            settle(200);
            while ((m = ms_recv(b)) != NULL) { if (mprim(m) == T_UDERROR_IND) { got_uderr = 1; if (mw(m, 5) != TPI_TBADDATA) got_uderr = 2; } os_freemsg(m); }
            while ((m = ms_recv(a)) != NULL) { got_data++; os_freemsg(m); }
            printf("    %u bytes: T_UDERROR_IND=%d delivered=%d\n", n, got_uderr, got_data);
            CHECK(got_uderr == 1 && got_data == 0, "T_UDERROR_IND(TBADDATA) to the sender, nothing delivered");
        }
    }
    CHECK(ms_send(b, P_udata(LO, 5101, buf, 50)) == 0 && next_prim(a, 600) == T_UNITDATA_IND, "still alive after the oversize datagrams");
    ms_close(a); ms_close(b);
    settle(200);
    CHECK(leak_check("test 16"), "nothing leaked");
}

/* ================= test 17 (round 4): the module sends M_FLUSH(FLUSHR) before the T_DISCON_IND of an abort; none for a graceful end or its own T_DISCON_REQ ================= */
static void test17_abort_flush(void)
{
    mstream *L, *A, *C;
    int r, p;
    unsigned t;
    printf("test 17: peer abort: M_FLUSH(FLUSHR) upstream, the stream head's first message is T_DISCON_IND; graceful end and own abort: no flush; diagnostics lines\n");
    fresh();
    r = connect_pair(&L, &A, &C, 4777, 0);
    CHECK(r == 0, "connected");
    if (r != 0) return;
    CHECK(ms_send(C, P_data("0123456789", 10)) == 0 && ms_send(A, P_data("abcdefghij", 10)) == 0, "data both ways, nobody reads it");
    settle(100);
    CHECK(ms_inbox(A) >= 1 && ms_inbox(C) >= 1, "unread T_DATA_IND sits in both stream heads");
    CHECK(ms_send(C, P_discon(-1)) == 0, "C: T_DISCON_REQ (abort)");
    settle(200);
    CHECK(ms_flushes(C) == 0, "the aborting side gets NO M_FLUSH (its own T_DISCON_REQ)");
    CHECK(ms_flushes(A) == 1 && (ms_flush_last(A) & 1u) != 0 && (ms_flush_last(A) & 2u) == 0, "the peer got exactly one M_FLUSH with FLUSHR only");
    CHECK(ms_flush_dropped(A) >= 1, "the stream head dropped the unread T_DATA_IND");
    done_msg();
    g_last = ms_recv(A);
    p = g_last ? mprim(g_last) : -1;
    CHECK(p == T_DISCON_IND, "the FIRST message in the peer's stream head is T_DISCON_IND");
    CHECK(otm_get_stats()->flush_up == 1, "one flush counted by the module");
    CHECK(mock_log_count("M_FLUSH flags=") >= 1, "the flush is logged");
    drain_all(A); drain_all(C);
    ms_close(A); ms_close(C); ms_close(L);
    settle(100);
    CHECK(mock_log_count("close stream serial=") == 3 && mock_log_count("age_ticks=") >= 3, "three close lines with the stream age and the last event");
    CHECK(mock_log_count("last=u:T_OK_ACK") >= 1 && mock_log_count("last=u:T_DISCON_IND") >= 1, "the last event is recorded: the aborting stream ended with T_OK_ACK upstream, the peer with T_DISCON_IND");
    CHECK(leak_check("test 17a"), "nothing leaked");

    fresh();
    r = connect_pair(&L, &A, &C, 4778, 0);
    CHECK(r == 0, "second connection");
    if (r != 0) return;
    CHECK(ms_send(C, P_data("0123456789", 10)) == 0, "data, then both orderly releases");
    settle(50);
    drain_all(A);
    CHECK(ms_send(C, P_ordrel()) == 0, "C: T_ORDREL_REQ");
    for (t = 0; t < 600 && ms_inbox(A) == 0; t += 10) settle(10);
    drain_all(A);
    CHECK(ms_send(A, P_ordrel()) == 0, "A: T_ORDREL_REQ");
    settle(500);
    CHECK(ms_flushes(A) == 0 && ms_flushes(C) == 0 && ms_flushes(L) == 0, "graceful end: no M_FLUSH on any stream");
    CHECK(otm_get_stats()->flush_up == 0, "none counted");
    drain_all(A); drain_all(C);
    ms_close(C); ms_close(A); ms_close(L);
    settle(100);
    CHECK(otm_get_stats()->flush_up == 0, "none after the closes either");
    CHECK(leak_check("test 17b"), "nothing leaked");
}

/* ================= test 18 (round 4): the configurator picks the STREAMS path from the name inside the configuration ================= */
static void test18_cfg_names(void)
{
    uint8_t cfg[96];
    char nm[NCFG_MAX_NAME + 1];
    int by = 0;
    printf("test 18: configurator path choice (live loop3_quit: every udp open became tcp because the shared object's index was used)\n");
    memset(cfg, 0, sizeof cfg);
    memcpy(cfg + NCFG_NAME_OFFSET, "udp", 4);
    ncfg_read_name(cfg, nm);
    CHECK(strcmp(nm, "udp") == 0, "the name is read from cfg + 52");
    /* the live situation: OT's one shared object was created for the FIRST claim (tcp = index 2); the configuration says udp */
    CHECK(ncfg_path_index(nm, 2u, &by) == 3 && by == NCFG_BY_CFG, "a udp configuration after a tcp claim gives udp (index 3), by the configuration");
    memcpy(cfg + NCFG_NAME_OFFSET, "rawip", 6);
    ncfg_read_name(cfg, nm);
    CHECK(ncfg_path_index(nm, 2u, &by) == 4 && by == NCFG_BY_CFG, "rawip gives index 4");
    memcpy(cfg + NCFG_NAME_OFFSET, "tcp", 4);
    ncfg_read_name(cfg, nm);
    CHECK(ncfg_path_index(nm, 3u, &by) == 2 && by == NCFG_BY_CFG, "tcp gives index 2 whatever the object says");
    memcpy(cfg + NCFG_NAME_OFFSET, "nettest", 8);
    ncfg_read_name(cfg, nm);
    CHECK(ncfg_path_index(nm, 4u, &by) == 1 && by == NCFG_BY_CFG, "nettest gives index 1");
    /* garbage in the object (a self pointer that is not ours) must not matter when the configuration has our name */
    CHECK(ncfg_path_index("udp", 0xDEADBEEFu, &by) == 3 && by == NCFG_BY_CFG, "garbage self index + udp configuration: udp");
    CHECK(ncfg_path_index("udp", 0u, &by) == 3 && ncfg_path_index("tcp", 5u, &by) == 2 && ncfg_path_index("rawip", 0xFFFFFFFFu, &by) == 4, "self 0, 5 and -1 are all ignored");
    /* no usable name: the object's index, else nettest */
    CHECK(ncfg_path_index(NULL, 3u, &by) == 3 && by == NCFG_BY_SELF, "no configuration: the object's index");
    CHECK(ncfg_path_index("ppp", 4u, &by) == 4 && by == NCFG_BY_SELF, "a name that is not ours: the object's index");
    CHECK(ncfg_path_index("ppp", 0xDEADBEEFu, &by) == 1 && by == NCFG_BY_DEFAULT, "nothing usable: nettest, flagged as default");
    CHECK(ncfg_path_index(NULL, 9u, NULL) == 1, "by may be NULL");
    /* the name reader: printable ASCII only, '%' and control bytes become '?', NULL gives "" */
    memset(cfg, 0, sizeof cfg);
    memcpy(cfg + NCFG_NAME_OFFSET, "u%\x01p", 5);
    ncfg_read_name(cfg, nm);
    CHECK(strcmp(nm, "u??p") == 0, "'%' and a control byte are replaced by '?'");
    memset(cfg + NCFG_NAME_OFFSET, 'x', 40);
    ncfg_read_name(cfg, nm);
    CHECK(strlen(nm) == (size_t)NCFG_MAX_NAME, "a name longer than 31 bytes is cut");
    ncfg_read_name(NULL, nm);
    CHECK(nm[0] == '\0', "NULL configuration: empty name");
    CHECK(ncfg_index_of("tcp") == 2 && ncfg_index_of("udp") == 3 && ncfg_index_of("rawip") == 4 && ncfg_index_of("nettest") == 1 &&
          ncfg_index_of("") == 0 && ncfg_index_of("TCP") == 0 && ncfg_index_of("tcpx") == 0 && ncfg_index_of(NULL) == 0, "index_of: exact names only");
}

/* ================= test 19 (round 8): the plain rule for the tick timer -- it moves when ITS OWNER closes, nothing else moves it ================= */
/* Round 8 first tried a 10-second "idle owner" guess (a7d04961, for lost closes). With every close delivered (F-78 repair) the plain rule is enough,
 * so the guess is gone (2026-12-25). What remains to be shown: a quiet stream keeps the timer, closing the owner moves it, closing a
 * non-owner does not, the moved-off timer is freed and cannot tick, and the last close leaves no timer. */
static unsigned ticks_in(unsigned ms)
{
    unsigned t0 = otm_get_stats()->ticks;
    mock_advance(ms);
    return otm_get_stats()->ticks - t0;
}
static void test19_timer_plain_rule(void)
{
    mstream *a, *b, *c;
    unsigned n, i, mode;
    printf("test 19: the timer moves only when its owner closes; a quiet owner keeps it; the freed timer cannot tick\n");
    for (mode = 0; mode < 2; mode++) {                      /* 0: timer message by putq, 1: delivered by rput directly */
        fresh();
        mock_timer_mode = (int)mode;
        a = ms_open(OTM_KIND_TCP);
        b = ms_open(OTM_KIND_UDP);
        c = ms_open(OTM_KIND_TCP);
        n = ticks_in(300000u);                               /* three quiet streams, five minutes */
        CHECK(n >= 2900u && n <= 3100u && mock_timers_live() == 1 && mock_timers_armed() == 1, "three quiet streams for 5 min: one live armed timer, 10 ticks per second");
        for (i = 0; i < 20; i++) { (void)ms_send(c, P_info()); mock_advance(1000); drain_all(c); }
        n = ticks_in(10000u);
        CHECK(n >= 95u && n <= 105u && mock_timers_live() == 1, "activity on another stream does not add or move a timer (100 ticks / 10 s)");
        ms_close(a);                                         /* a = the first stream = the owner */
        CHECK(mock_timers_live() == 1 && mock_timers_armed() == 1, "owner closed: exactly one live armed timer (moved, the old one freed)");
        n = ticks_in(10000u);
        CHECK(n >= 95u && n <= 105u && otm_get_stats()->ticks_stray == 0u, "after the move: 100 ticks per 10 s, no doubled timer, no stray tick");
        ms_close(c);                                         /* may or may not be the new owner: either way one timer remains */
        CHECK(mock_timers_live() == 1 && mock_timers_armed() == 1, "a second close: still exactly one live armed timer (b is left)");
        n = ticks_in(10000u);
        CHECK(n >= 95u && n <= 105u && otm_get_stats()->ticks_stray == 0u, "the last stream gets the ticks");
        ms_close(b);
        CHECK(mock_timers_live() == 0, "last close: no timer");
        n = ticks_in(5000u);
        CHECK(n <= 1u, "and no tick comes after the freed timer (at most the one in flight)");
        CHECK(leak_check("test 19"), "nothing leaked");
    }
    mock_timer_mode = 0;
    /* a lost close (never delivered) is NOT repaired in the module: the stream stays open, the timer stays on it -- that is what the F-78 repair is for */
    fresh();
    a = ms_open(OTM_KIND_TCP);
    b = ms_open(OTM_KIND_UDP);
    (void)a;
    ms_close(b);
    CHECK(mock_timers_live() == 1, "(documented) a stream whose close never arrives keeps the module and its timer alive");
    ms_close(a);
    CHECK(mock_timers_live() == 0 && leak_check("test 19b"), "and everything is freed once its close does arrive");
}


/* ================= tests 21-23 (round 10): the control stream (I_LINK / I_UNLINK), the lower streams, TCP/IP off =================
 * The driver below is a MODEL of an Ethernet DLPI driver (layouts = the assumptions A1-A5 of dlpi.c); the linkblk is the SVR4 one (ASSUMPTION: OT's is the same). */
typedef struct { queue_t *l_qtop, *l_qbot; int32_t l_index; } tlinkblk;
#define E_BUSY 16
#define E_INVAL 22
#define E_NXIO 6
static mblk_t *M_ioctl(uint32_t cmd, const tlinkblk *lb)
{
    int32_t w[6];
    memset(w, 0, sizeof w);
    w[0] = (int32_t)cmd; w[2] = 77;
    return mk_msg(OS_M_IOCTL, w, 6, NULL, 0, lb, lb ? sizeof *lb : 0);
}
/* send an ioctl on `st`; 0 = IOCACK, else the error of the IOCNAK, -1 = no answer, -3 = another message */
static int ioc_blk(mstream *st, uint32_t cmd, const tlinkblk *lb)
{
    mblk_t *r;
    int e;
    if (ms_send(st, M_ioctl(cmd, lb)) != 0) return -2;
    mock_run();
    r = ms_recv(st);
    if (r == NULL) return -1;
    if (r->b_datap->db_type == OS_M_IOCACK) e = 0;
    else if (r->b_datap->db_type == OS_M_IOCNAK) e = mw(r, 4);
    else e = -3;
    os_freemsg(r);
    return e;
}
#include "netpeer.h"
#include "lwip/timeouts.h"
static peer *g_peer;                                           /* when set, every frame the drivers receive is handed to this host (DHCP server, ARP) */
typedef struct { mstream *low; uint32_t sap; int bound; unsigned info, unbinds, unit_out, discover, release, bad, optbad, nmsgs; uint8_t mac[6]; } tdriver;
static void drv_service(tdriver *d);
/* since round 16 an I_UNLINK is answered when the driver acknowledged the unbind: the plain model driver below is serviced by the helper `ioc` while it waits */
#define NDRV 8
static tdriver *g_drvs[NDRV];                                  /* every driver made since fresh() */
static struct { int32_t idx; tdriver *d; } g_linked[NDRV];     /* mux id -> its model driver, for the unlink wait */
static void drv_reg_clear(void) { memset(g_drvs, 0, sizeof g_drvs); memset(g_linked, 0, sizeof g_linked); }
static void drv_new(tdriver *d, uint8_t last)
{
    unsigned i;
    memset(d, 0, sizeof *d);
    d->low = ms_lower_new();
    d->mac[0] = 2; d->mac[5] = last;
    for (i = 0; i < NDRV; i++) if (g_drvs[i] == d) break;
    if (i == NDRV) for (i = 0; i < NDRV; i++) if (g_drvs[i] == NULL) { g_drvs[i] = d; break; }
}
static int ioc(mstream *ctl, uint32_t cmd, mstream *low, int32_t idx)
{
    tlinkblk lb;
    unsigned i;
    int r;
    lb.l_qtop = ms_wq(ctl); lb.l_qbot = low ? ms_wq(low) : NULL; lb.l_index = idx;
    if (cmd == 0x410Du) {                                      /* the reply comes when the model driver has acked the unbind: serve it while waiting (at most 1 s of virtual time) */
        tdriver *d = NULL;
        mblk_t *m;
        unsigned t;
        for (i = 0; i < NDRV; i++) if (g_linked[i].d != NULL && g_linked[i].idx == idx) d = g_linked[i].d;
        if (ms_send(ctl, M_ioctl(cmd, &lb)) != 0) return -2;
        mock_run();
        for (t = 0; t < 1000u; t += 10u) {
            m = ms_recv(ctl);
            if (m != NULL) {
                if (m->b_datap->db_type == OS_M_IOCACK) r = 0;
                else if (m->b_datap->db_type == OS_M_IOCNAK) r = mw(m, 4);
                else r = -3;
                os_freemsg(m);
                if (r == 0) for (i = 0; i < NDRV; i++) if (g_linked[i].idx == idx) g_linked[i].d = NULL;
                return r;
            }
            if (d != NULL) drv_service(d);
            mock_advance(10);
        }
        return -1;
    }
    r = ioc_blk(ctl, cmd, &lb);
    if (cmd == 0x410Cu && r == 0 && low != NULL)
        for (i = 0; i < NDRV; i++) if (g_drvs[i] != NULL && g_drvs[i]->low == low) { unsigned k; for (k = 0; k < NDRV; k++) if (g_linked[k].d == NULL || g_linked[k].idx == idx) { g_linked[k].d = g_drvs[i]; g_linked[k].idx = idx; break; } }
    return r;
}
static void drv_service(tdriver *d)
{
    mblk_t *m;
    while ((m = ms_recv(d->low)) != NULL) {
        const uint8_t *c = m->b_rptr;
        size_t cl = (size_t)(m->b_wptr - m->b_rptr);
        unsigned t = m->b_datap->db_type;
        uint32_t p;
        if ((t != OS_M_PROTO && t != OS_M_PCPROTO) || cl < 4u) { d->bad++; os_freemsg(m); continue; }
        memcpy(&p, c, 4);
        d->nmsgs++;
        if (p == DL_INFO_REQ) {
            int32_t w[19];
            memset(w, 0, sizeof w);
            w[0] = DL_INFO_ACK; w[1] = 1500; w[2] = 46; w[3] = 8; w[4] = DL_ETHER; w[7] = -2; w[8] = DL_CLDLS; w[13] = DL_STYLE1;
            d->info++;
            ms_lower_up(d->low, mk_msg(OS_M_PCPROTO, w, 19, NULL, 0, NULL, 0));
        } else if (p == DL_BIND_REQ && real_bind_errno(c, cl)) {
            int32_t w[4];
            memset(w, 0, sizeof w);
            w[0] = DL_ERROR_ACK; w[1] = DL_BIND_REQ; w[2] = (int32_t)real_bind_errno(c, cl);
            d->bad++;
            ms_lower_up(d->low, mk_msg(OS_M_PCPROTO, w, 4, NULL, 0, NULL, 0));
        } else if (p == DL_BIND_REQ && cl >= 8u) {
            int32_t w[6];
            uint8_t a[8];
            uint32_t sap;
            memcpy(&sap, c + 4, 4);
            d->sap = sap; d->bound = 1;
            memset(w, 0, sizeof w);
            w[0] = DL_BIND_ACK; w[1] = (int32_t)sap; w[2] = 8; w[3] = 24;
            memcpy(a, d->mac, 6); a[6] = (uint8_t)(sap >> 8); a[7] = (uint8_t)sap;
            ms_lower_up(d->low, mk_msg(OS_M_PCPROTO, w, 6, a, 8, NULL, 0));
        } else if (p == DL_UNBIND_REQ) {
            int32_t w[2];
            d->bound = 0; d->unbinds++;
            w[0] = DL_OK_ACK; w[1] = DL_UNBIND_REQ;
            ms_lower_up(d->low, mk_msg(OS_M_PCPROTO, w, 2, NULL, 0, NULL, 0));
        } else if (p == DL_UNITDATA_REQ && cl >= 20u) {
            uint32_t off;
            uint8_t fr[1600];
            size_t n;
            memcpy(&off, c + 8, 4);
            if (off > cl || cl - off < 8u) { d->bad++; os_freemsg(m); continue; }
            memcpy(fr, c + off, 6); memcpy(fr + 6, d->mac, 6); fr[12] = c[off + 6]; fr[13] = c[off + 7];
            n = mcopy_data(m, 0, fr + 14, sizeof fr - 14);
            if (n + 14u < 60u) { memset(fr + 14 + n, 0, 60u - 14u - n); n = 60u - 14u; }
            d->unit_out++;
            if (g_peer) peer_rx(g_peer, fr, n + 14u);
            if (dhcp_scan_opts(fr, (unsigned)n + 14u) >= 0) {
                if (dhcp_scan_opts(fr, (unsigned)n + 14u) & 3) d->optbad++;
                if (dhcp_scan_type(fr, (unsigned)n + 14u) == 1) d->discover++;
                if (dhcp_scan_type(fr, (unsigned)n + 14u) == 7) d->release++;
            }
        }
        os_freemsg(m);
    }
}
static mblk_t *up_frame(const uint8_t *f, size_t n)           /* an Ethernet frame as DL_UNITDATA_IND (class 0, 8-byte addresses) */
{
    int32_t w[6];
    uint8_t tail[16];
    unsigned sap = ((unsigned)f[12] << 8) | f[13];
    w[0] = DL_UNITDATA_IND; w[1] = 8; w[2] = 24; w[3] = 8; w[4] = 32; w[5] = 0;
    memcpy(tail, f, 6); tail[6] = (uint8_t)(sap >> 8); tail[7] = (uint8_t)sap;
    memcpy(tail + 8, f + 6, 6); tail[14] = (uint8_t)(sap >> 8); tail[15] = (uint8_t)sap;
    return mk_msg(OS_M_PROTO, w, 6, tail, 16, f + 14, n - 14u);
}
static void peer_pump(tdriver *a, tdriver *b)
{
    unsigned i;
    if (!g_peer) return;
    for (i = 0; i < g_peer->nout; i++) {
        const npframe *f = &g_peer->out[i];
        tdriver *d = (f->d[12] == 0x08 && f->d[13] == 0x06) ? b : a;
        if (d->bound && f->len > 14u) ms_lower_up(d->low, up_frame(f->d, f->len));
    }
    g_peer->nout = 0;
}
static void svc(tdriver *a, tdriver *b, unsigned ms)
{
    unsigned t;
    for (t = 0; t < ms; t += 10u) { mock_advance(10); drv_service(a); drv_service(b); peer_pump(a, b); }
}
static mblk_t *up_unitdata(const uint8_t *dst, const uint8_t *src, unsigned sap)
{
    int32_t w[6];
    uint8_t tail[16 + 16];
    uint8_t data[46];
    memset(data, 0, sizeof data); memset(tail, 0, sizeof tail);
    w[0] = DL_UNITDATA_IND; w[1] = 8; w[2] = 24; w[3] = 8; w[4] = 32; w[5] = 0;
    memcpy(tail, dst, 6); tail[6] = (uint8_t)(sap >> 8); tail[7] = (uint8_t)sap;
    memcpy(tail + 8, src, 6); tail[14] = (uint8_t)(sap >> 8); tail[15] = (uint8_t)sap;
    return mk_msg(OS_M_PROTO, w, 6, tail, 16, data, sizeof data);
}

static void test21_ilink(void)
{
    mstream *ctl, *t, *c3;
    tdriver A, B, C, A2;
    printf("test 21: I_LINK / I_UNLINK on the control stream; the first lower stream is IP (0x0800), the second ARP (0x0806)\n");
    fresh();
    ctl = ms_open(OTM_KIND_RAWIP);
    CHECK(ctl != NULL, "the control stream opens (a rawip stream)");
    drv_new(&A, 0x51); drv_new(&B, 0x51); drv_new(&C, 0x51);
    CHECK(ioc_blk(ctl, 0x5555u, NULL) == E_INVAL, "an unknown ioctl is NAKed (22)");
    CHECK(ioc_blk(ctl, 0x410Cu, NULL) == E_INVAL, "I_LINK without a linkblk is NAKed (22)");
    CHECK(ioc(ctl, 0x410Cu, NULL, 11) == E_INVAL, "I_LINK with a NULL lower queue is NAKed (22)");
    CHECK(ioc(ctl, 0x410Du, NULL, 99) == E_INVAL, "I_UNLINK of a mux id that was never linked is NAKed (22: 'Mystery I_UNLINK')");
    CHECK(otm_is_on() == 0, "nothing linked yet: TCP/IP is not on");
    CHECK(ioc(ctl, 0x410Cu, A.low, 11) == 0, "I_LINK of the first lower stream is acknowledged");
    CHECK(ioc(ctl, 0x410Cu, B.low, 12) == 0, "I_LINK of the second lower stream is acknowledged");
    CHECK(otm_is_on() == 1 && otm_get_stats()->lowers_linked == 2u, "TCP/IP is on with two lower streams");
    CHECK(ioc(ctl, 0x410Cu, C.low, 13) == E_BUSY, "a third I_LINK is refused (16)");
    CHECK(ioc(ctl, 0x410Cu, A.low, 14) == E_INVAL, "linking the same lower stream twice is refused (22)");
    CHECK(ioc(ctl, 0x4116u, C.low, 15) == E_INVAL, "I_PLINK (persistent link) is refused (22)");
    t = ms_open(OTM_KIND_RAWIP);
    CHECK(t != NULL && ioc(t, 0x410Cu, C.low, 16) == E_BUSY, "I_LINK from another rawip stream while a control stream exists is refused (16): ONE control stream");
    CHECK(t != NULL && ioc(t, 0x410Du, NULL, 11) == E_BUSY, "so is an I_UNLINK from another stream (16)");
    c3 = ms_open(OTM_KIND_TCP);
    CHECK(c3 != NULL && ioc(c3, 0x410Cu, C.low, 17) == E_INVAL, "a TCP stream is never the control stream: I_LINK NAKed (22)");
    ms_close(c3);
    svc(&A, &B, 2000);
    CHECK(A.info == 1 && A.bound && A.sap == 0x0800u, "the first lower stream got DL_INFO_REQ once and is bound to 0x0800");
    CHECK(B.info == 1 && B.bound && B.sap == 0x0806u, "the second lower stream got DL_INFO_REQ once and is bound to 0x0806");
    CHECK(C.nmsgs == 0, "the refused lower stream was never written to");
    svc(&A, &B, 6000);
    CHECK(A.discover >= 1 && B.discover == 0, "a DHCP DISCOVER left through the IP lower stream (no timer owner except the control stream: the TCP stream is idle)");
    CHECK(A.optbad == 0, "the computer's name is in no DHCP message (no option 12, no 81)");
    CHECK(A.bad == 0 && B.bad == 0, "every message to the drivers was well formed");
    CHECK(ioc(ctl, 0x410Du, NULL, 11) == 0, "I_UNLINK of the IP lower stream is acknowledged");
    svc(&A, &B, 200);
    CHECK(A.unbinds == 1 && !A.bound, "the unlinked lower stream got DL_UNBIND_REQ");
    CHECK(ioc(ctl, 0x410Du, NULL, 11) == E_INVAL, "a second I_UNLINK of the same id is NAKed (22)");
    drv_new(&A2, 0x51);
    CHECK(ioc(ctl, 0x410Cu, A2.low, 21) == 0, "a new lower stream can be linked into the free slot");
    svc(&A2, &B, 1500);
    CHECK(A2.bound && A2.sap == 0x0800u, "and it is the IP one again");
    ms_close(t);
    ms_close(ctl);
    svc(&A2, &B, 100);
    CHECK(A2.unbinds == 1 && B.unbinds == 1, "closing the control stream unlinks both: each lower stream got DL_UNBIND_REQ");
    CHECK(otm_is_on() == 0 && otm_get_stats()->lowers_linked == 0u, "TCP/IP is off after the control stream closed");
    ms_lower_free(A.low); ms_lower_free(B.low); ms_lower_free(C.low); ms_lower_free(A2.low);
    CHECK(mock_timers_live() == 0, "no timer left");
    CHECK(leak_check("test 21"), "nothing leaked");
}


/* ROUND 12: the layout of the I_LINK data part is UNKNOWN until a live run: reading A = the SVR4 linkblk (tests above), reading B = the lower stream only (a pointer) */
static int ioc_ptr(mstream *st, uint32_t cmd, void *value, unsigned n)
{
    int32_t w[6];
    mblk_t *r;
    int e;
    memset(w, 0, sizeof w);
    w[0] = (int32_t)cmd; w[2] = 77;
    if (ms_send(st, mk_msg(OS_M_IOCTL, w, 6, NULL, 0, value, n)) != 0) return -2;
    mock_run();
    r = ms_recv(st);
    if (r == NULL) return -1;
    if (r->b_datap->db_type == OS_M_IOCACK) e = 0;
    else if (r->b_datap->db_type == OS_M_IOCNAK) e = mw(r, 4);
    else e = -3;
    os_freemsg(r);
    return e;
}
static void test21c_link_reading_b(void)
{
    mstream *ctl;
    tdriver A, B;
    queue_t *qa, *qb;
    printf("test 21c: I_LINK whose data part is only the lower stream (reading B): linked with an own mux id; a 2-byte data part is refused\n");
    fresh();
    ctl = ms_open(OTM_KIND_RAWIP);
    drv_new(&A, 0x52); drv_new(&B, 0x52);
    qa = ms_wq(A.low); qb = ms_wq(B.low);
    CHECK(ioc_ptr(ctl, 0x410Cu, &qa, 2) == E_INVAL, "a 2-byte data part is refused (22)");
    CHECK(ioc_ptr(ctl, 0x410Cu, &qa, sizeof qa) == 0, "reading B: the first lower stream is linked");
    CHECK(ioc_ptr(ctl, 0x410Cu, &qb, sizeof qb) == 0, "the second too");
    svc(&A, &B, 2500);
    CHECK(A.bound && A.sap == 0x0800u && B.bound && B.sap == 0x0806u, "bound to 0x0800 and 0x0806 as with reading A");
    ms_close(ctl);
    svc(&A, &B, 200);
    CHECK(A.unbinds == 1 && B.unbinds == 1, "closing the control stream unlinks both");
    ms_lower_free(A.low); ms_lower_free(B.low);
    CHECK(leak_check("test 21c"), "nothing leaked");
}
static void test21b_control_kinds(void)
{
    mstream *t, *u, *r;
    printf("test 21b: only a rawip stream can be the control stream (R1 is solved by the shared core: one stack for all three names)\n");
    fresh();
    t = ms_open(OTM_KIND_TCP);
    u = ms_open(OTM_KIND_UDP);
    r = ms_open(OTM_KIND_RAWIP);
    CHECK(ioc_blk(t, 0x4F01u, NULL) == E_INVAL, "a TCP stream cannot switch TCP/IP on (22)");
    CHECK(ioc_blk(u, 0x4F01u, NULL) == E_INVAL, "a UDP stream cannot (22)");
    CHECK(ioc_blk(r, 0x4F01u, NULL) == 0 && otm_is_on() == 1, "a rawip stream can: private ioctl ON (0x4F01), no lower stream needed (loopback only)");
    CHECK(ioc_blk(r, 0x4F01u, NULL) == 0, "ON again from the same stream is harmless");
    ms_close(t); ms_close(u); ms_close(r);
    CHECK(otm_is_on() == 0, "closing the control stream = off");
    CHECK(leak_check("test 21b"), "nothing leaked");
}

static void test22_lower_flow(void)
{
    mstream *ctl;
    tdriver A, B;
    unsigned i, n0;
    printf("test 22: lower streams: flow control towards the driver, messages from the driver, hangup and error from below\n");
    fresh();
    ctl = ms_open(OTM_KIND_RAWIP);
    drv_new(&A, 0x52); drv_new(&B, 0x52);
    mock_set_inbox_limit(A.low, 0);                      /* the driver's queue is full: canputnext says no */
    CHECK(ioc(ctl, 0x410Cu, A.low, 31) == 0 && ioc(ctl, 0x410Cu, B.low, 32) == 0, "both lower streams link");
    svc(&A, &B, 500);
    CHECK(ms_inbox(A.low) == 0 && A.info == 0, "while the driver cannot take a message nothing is put down");
    CHECK(otm_get_stats()->lower_blocked > 0u, "the blocked write was counted");
    mock_set_inbox_limit(A.low, 64);
    svc(&A, &B, 500);
    CHECK(A.info == 1 && A.bound, "after the back-enable the held DL_INFO_REQ came, exactly once, and the bind followed");
    n0 = otm_get_stats()->lower_rx;
    for (i = 0; i < 100u; i++) ms_lower_up(B.low, up_unitdata(B.mac, A.mac, 0x0806u));
    CHECK(otm_get_stats()->lower_rx - n0 == 100u, "100 messages from the driver were all taken (up needs no flow control: they are consumed at once)");
    ms_lower_up(A.low, mk_msg(0x89u /* M_HANGUP */, NULL, 0, NULL, 0, NULL, 0));
    CHECK(otm_get_stats()->lower_hangups == 1u, "M_HANGUP from the IP lower stream was seen");
    {
        uint8_t e[2] = { 5, 5 };
        ms_lower_up(B.low, mk_msg(0x8Au /* M_ERROR */, NULL, 0, e, 2, NULL, 0));
    }
    CHECK(otm_get_stats()->lower_hangups == 2u, "M_ERROR from the ARP lower stream was seen");
    n0 = A.nmsgs;
    svc(&A, &B, 6000);
    CHECK(A.nmsgs == n0 && ms_inbox(A.low) == 0, "nothing is written to a lower stream that hung up");
    CHECK(ioc(ctl, 0x410Du, NULL, 31) == 0, "I_UNLINK of a hung-up lower stream is acknowledged");
    ms_close(ctl);
    svc(&A, &B, 100);
    CHECK(A.bad == 0 && B.bad == 0, "every message to the drivers was well formed");
    ms_lower_free(A.low); ms_lower_free(B.low);
    CHECK(leak_check("test 22"), "nothing leaked");
}

static int saw_error(mstream *s)
{
    mblk_t *m;
    int e = 0;
    while ((m = ms_recv(s)) != NULL) { if (m->b_datap->db_type == 0x8Au) e++; os_freemsg(m); }
    return e;
}
static void test23_off(void)
{
    mstream *ctl, *t, *u, *x;
    tdriver A, B, A2, B2;
    unsigned na, nb;
    printf("test 23: TCP/IP off: endpoints get an error and can be closed; opens fail at once; switching on again starts over\n");
    fresh();
    otm_test_set_require_on(1);
    x = ms_open(OTM_KIND_TCP);
    CHECK(x == NULL && mock_last_open_err == E_NXIO, "TCP/IP never switched on: opening a TCP endpoint fails at once (6)");
    x = ms_open(OTM_KIND_UDP);
    CHECK(x == NULL && mock_last_open_err == E_NXIO && otm_get_stats()->off_refused == 2u, "and a UDP endpoint too; both refusals were counted");
    ctl = ms_open(OTM_KIND_RAWIP);
    CHECK(ctl != NULL, "the control stream itself always opens");
    drv_new(&A, 0x53); drv_new(&B, 0x53);
    CHECK(ioc(ctl, 0x410Cu, A.low, 41) == 0 && ioc(ctl, 0x410Cu, B.low, 42) == 0, "link both");
    svc(&A, &B, 2000);
    CHECK(mock_timers_live() == 1, "the tick timer is owned by the control stream (no TCP stream exists)");
    svc(&A, &B, 6000);
    CHECK(A.discover >= 1, "ticks run with only the control stream open: DHCP DISCOVER left");
    t = ms_open(OTM_KIND_TCP);
    u = ms_open(OTM_KIND_UDP);
    CHECK(t != NULL && u != NULL, "with TCP/IP on, endpoints open");
    CHECK(t && u && do_bind(t, 0, 7000, 1) == 7000 && do_bind(u, 0, 7001, 0) == 7001, "both bind");
    CHECK(mock_timers_live() == 1, "still one timer");
    ms_close(ctl);
    svc(&A, &B, 100);
    CHECK(otm_is_on() == 0, "TCP/IP is off");
    CHECK(A.unbinds == 1 && B.unbinds == 1, "both lower streams were unbound");
    CHECK(otm_get_stats()->off_errors == 2u, "both open endpoints were told");
    CHECK(saw_error(t) == 1 && saw_error(u) == 1, "each got one M_ERROR");
    CHECK(ms_send(t, P_info()) == 0, "a primitive after the error does not hang or crash");
    mock_run();
    drain_all(t); drain_all(u);
    na = A.nmsgs; nb = B.nmsgs;
    svc(&A, &B, 6000);
    CHECK(A.nmsgs == na && B.nmsgs == nb && A.unit_out + B.unit_out >= 1u, "nothing is sent any more after the switch-off");
    CHECK(mock_timers_live() == 1, "the timer moved to an open endpoint stream");
    x = ms_open(OTM_KIND_TCP);
    CHECK(x == NULL && mock_last_open_err == E_NXIO, "opening an endpoint while TCP/IP is off fails at once (6)");
    ms_close(t); ms_close(u);
    CHECK(mock_timers_live() == 0, "closing the endpoints freed the timer");
    ms_lower_free(A.low); ms_lower_free(B.low);
    CHECK(leak_check("test 23a"), "nothing leaked");
    /* on again */
    ctl = ms_open(OTM_KIND_RAWIP);
    drv_new(&A2, 0x53); drv_new(&B2, 0x53);
    CHECK(ioc(ctl, 0x410Cu, A2.low, 51) == 0 && ioc(ctl, 0x410Cu, B2.low, 52) == 0, "link again");
    svc(&A2, &B2, 8000);
    CHECK(A2.bound && B2.bound && A2.discover >= 1, "a new DHCP exchange starts");
    CHECK(A2.release == 0, "no DHCPRELEASE without a lease");
    t = ms_open(OTM_KIND_TCP);
    CHECK(t != NULL && do_bind(t, 0, 7002, 1) == 7002, "endpoints work again");
    ms_close(t);
    ms_close(ctl);
    svc(&A2, &B2, 100);
    ms_lower_free(A2.low); ms_lower_free(B2.low);
    otm_test_set_require_on(0);
    CHECK(leak_check("test 23b"), "nothing leaked");
}

/* ================= test 24: ON without lowers = loopback only; test 25: module life cycle of the three names; test 26: one stack, all close orders ================= */
static void test24_on_loopback(void)
{
    mstream *ctl, *t, *u, *c2;
    printf("test 24: TCP/IP ON without a lower stream (private ioctl): endpoints open and talk over 127.0.0.1; off ends them\\n");
    fresh();
    otm_test_set_require_on(1);
    CHECK(ms_open(OTM_KIND_TCP) == NULL && ms_open(OTM_KIND_UDP) == NULL, "default after the shared core: with TCP/IP off an endpoint open fails at once");
    ctl = ms_open(OTM_KIND_RAWIP);
    c2 = ms_open(OTM_KIND_RAWIP);
    CHECK(ioc_blk(ctl, 0x4F01u, NULL) == 0, "ON");
    CHECK(ioc_blk(c2, 0x4F01u, NULL) == E_BUSY, "a second control stream is refused (16)");
    t = ms_open(OTM_KIND_TCP);
    u = ms_open(OTM_KIND_UDP);
    CHECK(t != NULL && u != NULL, "a TCP and a UDP endpoint open");
    CHECK(t && u && do_bind(t, LO, 7100, 1) == 7100 && do_bind(u, LO, 7101, 0) == 7101, "both bind on 127.0.0.1 in the same stack");
    CHECK(mock_timers_live() == 1, "one timer for the whole module");
    ms_close(ctl);
    CHECK(saw_error(t) == 1 && saw_error(u) == 1, "off: both endpoints get the error");
    CHECK(c2 != NULL && ioc(c2, 0x410Cu, NULL, 5) == E_INVAL, "(the second rawip stream is an ordinary endpoint)");
    ms_close(t); ms_close(u); ms_close(c2);
    CHECK(mock_timers_live() == 0, "timer freed");
    otm_test_set_require_on(0);
    CHECK(leak_check("test 24"), "nothing leaked");
}

static unsigned mask_of(const char *n) { return n[0] == 't' ? 1u : n[0] == 'u' ? 2u : 4u; }
static void test25_lifecycle(void)
{
    static const char *const N[3] = { "tcp", "udp", "rawip" };
    static const unsigned P[6][3] = { {0,1,2}, {0,2,1}, {1,0,2}, {1,2,0}, {2,0,1}, {2,1,0} };
    static const unsigned K[3] = { OTM_KIND_TCP, OTM_KIND_UDP, OTM_KIND_RAWIP };
    unsigned o, i;
    uint32_t creates0;
    printf("test 25: three module names, one core: init per name, terminate in every order; the stack goes with the LAST terminate; reload works\\n");
    fresh();
    creates0 = otm_get_stats()->ns_creates;
    for (o = 0; o < 6u; o++) {
        mstream *s[3];
        unsigned alive = 7u;
        uint32_t d0 = otm_get_stats()->ns_destroys, c0 = otm_get_stats()->ns_creates;
        for (i = 0; i < 3u; i++) CHECK(otm_init_module(N[i]) == 1, "init");
        for (i = 0; i < 3u; i++) { s[i] = ms_open(K[i]); CHECK(s[i] != NULL, "each name opens a stream in the one stack"); }
        CHECK(otm_get_stats()->ns_creates == c0 + 1u, "one NetStack instance for the three names");
        for (i = 0; i < 3u; i++) { if (s[i]) ms_close(s[i]); }
        CHECK(otm_get_stats()->ns_destroys == d0, "closing the last stream of every name does not destroy the stack (only the last terminate does)");
        for (i = 0; i < 3u; i++) {
            unsigned k = P[o][i];
            otm_term_module(N[k]);
            alive &= ~mask_of(N[k]);
            if (alive != 0u) {
                unsigned other = (k + 1u) % 3u, j;
                mstream *x = NULL;
                for (j = 0; j < 3u; j++) if (alive & mask_of(N[j])) { other = j; break; }
                x = ms_open(K[other]);
                CHECK(x != NULL && otm_get_stats()->ns_destroys == d0, "a name that is still loaded keeps working after another name's terminate");
                if (x) ms_close(x);
            }
        }
        CHECK(otm_get_stats()->ns_destroys == d0 + 1u, "the last terminate destroyed the stack, exactly once");
        CHECK(leak_check("test 25"), "nothing leaked");
    }
    CHECK(otm_get_stats()->ns_creates - creates0 == 6u, "every reload created a new stack");
}

static void test26_orders(void)
{
    unsigned perm[24][4], np = 0, a, b, c, d, pi;
    printf("test 26: one stack for tcp, udp and rawip behind one interface; the four streams close in all 24 orders\\n");
    for (a = 0; a < 4u; a++) for (b = 0; b < 4u; b++) for (c = 0; c < 4u; c++) for (d = 0; d < 4u; d++) {
        if (a == b || a == c || a == d || b == c || b == d || c == d) continue;
        perm[np][0] = a; perm[np][1] = b; perm[np][2] = c; perm[np][3] = d; np++;
    }
    for (pi = 0; pi < np; pi++) {
        mstream *s[4];                                      /* 0 control (rawip, two lowers), 1 tcp, 2 udp, 3 rawip endpoint */
        tdriver A, B;
        unsigned i, open_mask = 15u, errs_seen = 0;
        int ok = 1;
        fresh();
        otm_test_set_require_on(1);
        s[0] = ms_open(OTM_KIND_RAWIP);
        drv_new(&A, 0x55); drv_new(&B, 0x55);
        ok &= ioc(s[0], 0x410Cu, A.low, 71) == 0 && ioc(s[0], 0x410Cu, B.low, 72) == 0;
        s[1] = ms_open(OTM_KIND_TCP); s[2] = ms_open(OTM_KIND_UDP); s[3] = ms_open(OTM_KIND_RAWIP);
        ok &= s[1] && s[2] && s[3] && do_bind(s[1], 0, 7200, 1) == 7200 && do_bind(s[2], 0, 7201, 0) == 7201;
        svc(&A, &B, 3000);
        ok &= A.bound && B.bound && A.discover >= 1;
        for (i = 0; i < 4u; i++) {
            unsigned k = perm[pi][i];
            if (k == 0u && (open_mask & 6u)) errs_seen = 1;
            ms_close(s[k]);
            open_mask &= ~(1u << k);
            svc(&A, &B, 50);
            ok &= mock_timers_live() == (((open_mask & 7u) != 0u) ? 1 : 0);     /* the timer lives while the control stream or a tcp/udp stream is open (a rawip endpoint has no timer) */
        }
        (void)errs_seen;
        ok &= A.unbinds == 1 && B.unbinds == 1 && A.bad == 0 && B.bad == 0;
        ms_lower_free(A.low); ms_lower_free(B.low);
        ok &= leak_check("test 26") && mock_timers_live() == 0;
        if (!ok) printf("    order %u%u%u%u failed\\n", perm[pi][0], perm[pi][1], perm[pi][2], perm[pi][3]);
        CHECK(ok, "this close order: everything unlinked, no timer left, nothing leaked");
        otm_test_set_require_on(0);
    }
}

/* ================= test 27 (round 13): seed file messages on the control stream (SEED_GET 0x4F10 / SEED_PUT 0x4F11) ================= */
static mblk_t *seed_msg(uint32_t prim, int has_put, uint32_t rw, uint32_t tok, const uint8_t *seed)
{
    int32_t w[3];
    w[0] = (int32_t)prim; w[1] = (int32_t)rw; w[2] = (int32_t)tok;
    if (!has_put) return mk_msg(OS_M_PROTO, w, 1, NULL, 0, NULL, 0);
    return mk_msg(OS_M_PROTO, w, 3, seed, 32, NULL, 0);
}
static void test27_seed_messages(void)
{
    mstream *r, *t;
    mblk_t *m;
    uint8_t seed[32], got1[32], got2[32];
    uint32_t w[2];
    unsigned i;
    printf("test 27: seed file messages on the control stream (answered only there, only with the exact length)\n");
    fresh();
    for (i = 0; i < 32; i++) seed[i] = (uint8_t)(i + 1);
    r = ms_open(OTM_KIND_RAWIP);
    t = ms_open(OTM_KIND_TCP);
    CHECK(ioc_blk(r, 0x4F01u, NULL) == 0 && otm_is_on() == 1, "TCP/IP on, r is the control stream");
    CHECK(ms_send(r, seed_msg(0x4F10u, 0, 0, 0, NULL)) == 0, "SEED_GET sent");
    mock_run();
    m = ms_recv(r);
    CHECK(m != NULL && m->b_datap->db_type == OS_M_PROTO && (m->b_wptr - m->b_rptr) == 40, "answer: M_PROTO of 40 bytes");
    if (m != NULL && (m->b_wptr - m->b_rptr) == 40) {
        memcpy(w, m->b_rptr, 8); memcpy(got1, m->b_rptr + 8, 32);
        CHECK(w[0] == 0x4F10u && w[1] == 0u, "prim 0x4F10, status 0");
    }
    if (m != NULL) os_freemsg(m);
    CHECK(ms_send(r, seed_msg(0x4F10u, 0, 0, 0, NULL)) == 0, "second GET");
    mock_run();
    m = ms_recv(r);
    if (m != NULL && (m->b_wptr - m->b_rptr) == 40) memcpy(got2, m->b_rptr + 8, 32); else memset(got2, 0, 32);
    if (m != NULL) os_freemsg(m);
    CHECK(memcmp(got1, got2, 32) != 0, "two GETs give two different values (the pool ratchets)");
    CHECK(ms_send(r, seed_msg(0x4F11u, 1, 1, 1, seed)) == 0, "SEED_PUT sent (rewritten 1, time_ok 1)");
    mock_run();
    m = ms_recv(r);
    CHECK(m != NULL && (m->b_wptr - m->b_rptr) == 8, "answer: 8 bytes");
    if (m != NULL && (m->b_wptr - m->b_rptr) == 8) { memcpy(w, m->b_rptr, 8); CHECK(w[0] == 0x4F11u && (w[1] == 32u || w[1] == 0u), "prim 0x4F11 and a credit of 32 (or 0 if the pool was already full)"); }
    if (m != NULL) os_freemsg(m);
    CHECK(ms_send(r, seed_msg(0x4F11u, 1, 0, 1, seed)) == 0, "SEED_PUT not rewritten");
    mock_run();
    m = ms_recv(r);
    if (m != NULL && (m->b_wptr - m->b_rptr) == 8) { memcpy(w, m->b_rptr, 8); CHECK(w[1] == 0u, "not rewritten: 0 bits credited"); } else CHECK(0, "answer of 8 bytes");
    if (m != NULL) os_freemsg(m);
    CHECK(ms_send(t, seed_msg(0x4F10u, 0, 0, 0, NULL)) == 0, "SEED_GET on a TCP endpoint stream");
    mock_run();
    m = ms_recv(t);
    CHECK(m == NULL || !((m->b_wptr - m->b_rptr) == 40 && m->b_datap->db_type == OS_M_PROTO && memcmp(m->b_rptr, "\x10\x4F", 2) == 0), "a stream that is not the control stream gets no seed answer");
    if (m != NULL) os_freemsg(m);
    ms_close(t); ms_close(r);
    CHECK(otm_is_on() == 0, "closing the control stream = off");
    CHECK(leak_check("test 27"), "nothing leaked");
}

/* ================= test 28 (round 15): DHCPRELEASE leaves although the stream head unlinks BEFORE it closes the control stream (live net21 d1) ================= */
static void test28_release_order(void)
{
    mstream *ctl;
    tdriver A, B;
    static peer P;
    printf("test 28: a lease is held; I_UNLINK, I_UNLINK, close (the order seen live): the DHCPRELEASE reaches the driver, once\n");
    fresh();
    otm_test_set_require_on(1);
    peer_init(&P); g_peer = &P;
    ctl = ms_open(OTM_KIND_RAWIP);
    drv_new(&A, 0x53); drv_new(&B, 0x53);
    CHECK(ioc(ctl, 0x410Cu, A.low, 61) == 0 && ioc(ctl, 0x410Cu, B.low, 62) == 0, "link IP then ARP");
    sys_restart_timeouts();                          /* the host test clock restarts with every fresh(); lwIP's cyclic timers (ACD) must follow it. On the target the clock never goes back */
    svc(&A, &B, 15000);
    CHECK(P.n_dhcp[1] >= 1 && P.n_dhcp[3] >= 1, "the peer saw DISCOVER and REQUEST: a lease is held");
    CHECK(A.release == 0 && P.n_dhcp[7] == 0, "no release yet");
    CHECK(ioc(ctl, 0x410Du, NULL, 61) == 0, "I_UNLINK of the IP lower stream (what the stream head does first)");
    svc(&A, &B, 100);
    CHECK(ioc(ctl, 0x410Du, NULL, 62) == 0, "I_UNLINK of the ARP lower stream");
    svc(&A, &B, 100);
    ms_close(ctl);
    svc(&A, &B, 100);
    CHECK(A.release == 1 && P.n_dhcp[7] == 1, "the DHCPRELEASE (type 7) reached the driver and the peer, exactly once");
    CHECK(P.n_opt12 == 0, "no option 12 in any message");
    CHECK(otm_is_on() == 0, "TCP/IP is off");
    g_peer = NULL;
    ms_lower_free(A.low); ms_lower_free(B.low);
    otm_test_set_require_on(0);
    CHECK(leak_check("test 28"), "nothing leaked");
    /* the other order: ARP first, then IP */
    fresh();
    otm_test_set_require_on(1);
    peer_init(&P); g_peer = &P;
    ctl = ms_open(OTM_KIND_RAWIP);
    drv_new(&A, 0x54); drv_new(&B, 0x54);
    (void)ioc(ctl, 0x410Cu, A.low, 71); (void)ioc(ctl, 0x410Cu, B.low, 72);
    sys_restart_timeouts();
    svc(&A, &B, 15000);
    CHECK(ioc(ctl, 0x410Du, NULL, 72) == 0 && (svc(&A, &B, 100), 1) && ioc(ctl, 0x410Du, NULL, 71) == 0, "unlink ARP first, then IP");
    svc(&A, &B, 100);
    ms_close(ctl);
    svc(&A, &B, 100);
    CHECK(A.release == 1 && P.n_dhcp[7] == 1, "release leaves once in this order too");
    g_peer = NULL;
    ms_lower_free(A.low); ms_lower_free(B.low);
    otm_test_set_require_on(0);
    CHECK(leak_check("test 28b"), "nothing leaked");
    /* control: plain close without unlinks (the order the earlier tests use) */
    fresh();
    otm_test_set_require_on(1);
    peer_init(&P); g_peer = &P;
    ctl = ms_open(OTM_KIND_RAWIP);
    drv_new(&A, 0x55); drv_new(&B, 0x55);
    (void)ioc(ctl, 0x410Cu, A.low, 81); (void)ioc(ctl, 0x410Cu, B.low, 82);
    sys_restart_timeouts();
    svc(&A, &B, 15000);
    ms_close(ctl);
    svc(&A, &B, 100);
    CHECK(A.release == 1 && P.n_dhcp[7] == 1, "control: closing the control stream with both lowers still linked releases once (the order of the earlier tests)");
    g_peer = NULL;
    ms_lower_free(A.low); ms_lower_free(B.low);
    otm_test_set_require_on(0);
    CHECK(leak_check("test 28c"), "nothing leaked");
}


/* ================= tests 29-40 (E5): the `dnr` stream (OTModl$dnr).  Design decision, see design note INET_DESIGN section 10.
 * Real stack, real lwIP, the model Ethernet driver of test 21 and the in-memory peer of netpeer.h (DHCP server 10.0.0.1, DNS server 10.0.0.53).  The clock is virtual. ================= */
#include "ns.h"
extern ns_t *ns_g;
#define TC_E_ADDRESS_TEST 3u
#define DNR_IFACE 0x4F20u
#define DNR_LOOKUP 0x4F21u
static tdriver DA, DB;
static peer DP;
static mstream *g_ctl;
static int g_have_net;

static void dnr_begin(void)
{
    fresh(); otm_test_set_require_on(1); peer_init(&DP); g_peer = &DP; g_ctl = NULL; g_have_net = 0;
    DP.ip[3] = DP.dns2; DP.nip = 4;                                  /* the peer answers for both DNS servers it hands out (lwIP asks the second one after an error from the first) */
}
static void dnr_link(unsigned ms)                                  /* control stream + the two lower streams; DHCP runs for `ms` */
{
    g_ctl = ms_open(OTM_KIND_RAWIP);
    drv_new(&DA, 0x53); drv_new(&DB, 0x53);
    g_have_net = 1;
    (void)ioc(g_ctl, 0x410Cu, DA.low, 61);
    (void)ioc(g_ctl, 0x410Cu, DB.low, 62);
    sys_restart_timeouts();                                        /* the host test clock restarts with every fresh() */
    svc(&DA, &DB, ms);
    net_port_host_seed_fixed(0x5EEDu);                              /* the entropy pool is ready (test 39 empties it on purpose): a lookup is not held back */
}
static void dnr_end(const char *what)                              /* every dnr stream must be closed already */
{
    if (g_ctl != NULL) { ms_close(g_ctl); g_ctl = NULL; }
    if (g_have_net) { svc(&DA, &DB, 100); ms_lower_free(DA.low); ms_lower_free(DB.low); }
    g_have_net = 0;
    g_peer = NULL;
    otm_test_set_require_on(0);
    CHECK(leak_check(what), "nothing leaked");
}
static void dsvc(unsigned ms) { if (g_have_net) svc(&DA, &DB, ms); else settle(ms); }

static mblk_t *D_iface(uint32_t cookie) { int32_t w[3]; w[0] = (int32_t)DNR_IFACE; w[1] = (int32_t)cookie; w[2] = 0; return mk_msg(OS_M_PROTO, w, 3, NULL, 0, NULL, 0); }
static mblk_t *D_lookup_n(uint32_t cookie, const void *name, size_t n) { int32_t w[3]; w[0] = (int32_t)DNR_LOOKUP; w[1] = (int32_t)cookie; w[2] = (int32_t)n; return mk_msg(OS_M_PROTO, w, 3, name, n, NULL, 0); }
static mblk_t *D_lookup(uint32_t cookie, const char *name) { return D_lookup_n(cookie, name, strlen(name)); }
static int dsend(mstream *s, mblk_t *m) { int r = ms_send(s, m); mock_run(); return r; }
/* next message of s within `ms`: its length (g_last holds it), -1 = none */
static int dnr_wait(mstream *s, unsigned ms)
{
    unsigned t;
    done_msg();
    for (t = 0; t <= ms; t += 10u) {
        g_last = ms_recv(s);
        if (g_last != NULL) return (int)(g_last->b_wptr - g_last->b_rptr);
        dsvc(10);
    }
    return -1;
}
static uint32_t W(unsigned i) { return (uint32_t)mw(g_last, i); }
static int expect_ans(mstream *s, uint32_t prim, uint32_t cookie, uint32_t status, int len, unsigned ms)
{
    int n = dnr_wait(s, ms);
    if (n != len || W(0) != prim || W(1) != cookie || W(2) != status) {
        printf("    expected prim %x cookie %x status %u len %d, got len %d prim %x cookie %x status %u\n", (unsigned)prim, (unsigned)cookie, (unsigned)status, len, n,
               n > 0 ? (unsigned)W(0) : 0u, n > 4 ? (unsigned)W(1) : 0u, n > 8 ? (unsigned)W(2) : 0u);
        return 0;
    }
    return 1;
}
/* a lookup answer: 32 bytes, n addresses (a0 = the first), the other words 0 */
static int expect_lk(mstream *s, uint32_t cookie, uint32_t status, uint32_t n, uint32_t a0, unsigned ms)
{
    if (!expect_ans(s, DNR_LOOKUP, cookie, status, 32, ms)) return 0;
    if (W(3) != n || W(4) != a0 || W(5) != 0u || W(6) != 0u || W(7) != 0u) { printf("    n %u a0 %x, others %x %x %x\n", (unsigned)W(3), (unsigned)W(4), (unsigned)W(5), (unsigned)W(6), (unsigned)W(7)); return 0; }
    return 1;
}
static int nothing(mstream *s, unsigned ms) { return dnr_wait(s, ms) < 0; }
static unsigned dns_seen(void) { return DP.n_dns; }

/* ---- test 29: a dnr stream while TCP/IP is off ---- */
static void test29_dnr_off(void)
{
    mstream *d;
    const otm_stats *S = otm_get_stats();
    printf("test 29: a dnr stream opens while TCP/IP is off (tcp/udp are refused): IFACE_GET and a lookup answer NETDOWN, nothing is created, nothing is sent\n");
    fresh();
    otm_test_set_require_on(1);
    d = ms_open(OTM_KIND_DNR);
    CHECK(d != NULL && mock_last_open_err == 0, "the dnr stream opens");
    CHECK(ms_open(OTM_KIND_TCP) == NULL && mock_last_open_err == 6 && ms_open(OTM_KIND_UDP) == NULL && mock_last_open_err == 6, "tcp and udp are refused (6) at the same time");
    settle(500);
    CHECK(mock_timers_live() == 0 && mock_dt_runs == 0 && mock_log_count("deferred task created") == 0, "opening it starts nothing: no timer, no deferred task");
    CHECK(S->ns_creates == 0 && S->ns_submits == 0, "no stack was created and nothing was submitted");
    CHECK(dsend(d, D_iface(0xC0DE0001u)) == 0 && expect_ans(d, DNR_IFACE, 0xC0DE0001u, OTM_DNS_NETDOWN, 44, 100), "IFACE_GET: NETDOWN, 44 bytes");
    CHECK(W(3) == 0 && W(4) == 0 && W(5) == 0 && W(6) == 0 && W(7) == 0 && W(8) == 0 && W(9) == 0 && W(10) == 0, "all other words 0");
    CHECK(dsend(d, D_lookup(0xC0DE0002u, "www.example.com")) == 0 && expect_lk(d, 0xC0DE0002u, OTM_DNS_NETDOWN, 0, 0, 100), "lookup: NETDOWN, 32 bytes, no address");
    CHECK(dsend(d, D_lookup(0xC0DE0003u, "10.1.2.3")) == 0 && expect_lk(d, 0xC0DE0003u, OTM_DNS_NETDOWN, 0, 0, 100), "even a dotted literal: NETDOWN (the library answers those itself)");
    CHECK(S->ns_creates == 0 && S->ns_submits == 0 && S->dnr_iface == 1 && S->dnr_lookups == 2, "still no stack, no submit; counters say 1 IFACE_GET, 2 lookups");
    CHECK(mock_log_count("example") == 0 && mock_log_count("10.1.2") == 0 && mock_log_count("down s=") == 0, "no name and no per-message 'down s=' line in the log");
    CHECK(mock_log_percent == 0, "no percent character in any log line");
    ms_close(d);
    otm_test_set_require_on(0);
    CHECK(leak_check("test 29"), "nothing leaked");
}

/* ---- test 30: a dnr stream with TCP/IP on: opening sends no frame; IFACE_GET field by field ---- */
static void test30_dnr_iface(void)
{
    mstream *d;
    const otm_stats *S = otm_get_stats();
    unsigned out0, sub0;
    uint32_t want[11];
    ns_msg *q = (ns_msg *)calloc(1, sizeof(ns_msg)), *ev = (ns_msg *)calloc(1, sizeof(ns_msg));
    ns_ifinfo info;
    int got = 0;
    printf("test 30: TCP/IP on: opening a dnr stream sends no frame and submits nothing; IFACE_GET answers field by field, as the stack's own IFACE_GET does\n");
    dnr_begin();
    dnr_link(300);                                                   /* the link is up, DHCP has only started */
    d = ms_open(OTM_KIND_DNR);
    CHECK(dsend(d, D_iface(0x30u)) == 0 && expect_ans(d, DNR_IFACE, 0x30u, OTM_DNS_NETDOWN, 44, 100), "before the address is there: NETDOWN");
    svc(&DA, &DB, 15000);
    CHECK(DP.n_dhcp[3] >= 1, "the lease is held");
    out0 = DA.unit_out + DB.unit_out; sub0 = S->ns_submits;
    ms_close(d);
    svc(&DA, &DB, 200);
    out0 = DA.unit_out + DB.unit_out; sub0 = S->ns_submits;
    d = ms_open(OTM_KIND_DNR);
    svc(&DA, &DB, 1000);
    CHECK(DA.unit_out + DB.unit_out == out0 && S->ns_submits == sub0 && DP.n_dns == 0, "opening the dnr stream (and 1 s of idling) sent no frame and submitted nothing");
    CHECK(mock_timers_live() == 1, "the only timer is the control stream's");
    CHECK(dsend(d, D_iface(0x5A5A1234u)) == 0 && expect_ans(d, DNR_IFACE, 0x5A5A1234u, OTM_DNS_OK, 44, 100), "IFACE_GET: OK, 44 bytes, the cookie is echoed");
    CHECK(S->ns_submits == sub0, "answered from the cache: no ns_submit");
    /* the stack's own answer to IFACE_GET (the module's pump has nothing queued: the next event is ours) */
    memset(q, 0, sizeof *q);
    q->h.abi = NS_ABI_VERSION; q->h.type = NS_REQ_IFACE_GET; q->h.epoch = ns_g->epoch; q->h.owner = 1; q->h.seq = 0x77;
    CHECK(ns_submit(ns_g, q, sizeof(ns_hdr)) == 0, "the stack accepts its own IFACE_GET");
    memset(&info, 0, sizeof info);
    while (ns_poll(ns_g, ev, 0) == 0)
        if (ev->h.type == NS_EV_IFACE_EVENT && ev->h.a0 == NS_IFE_ADDRS && ev->h.seq == 0x77 && ev->h.len == sizeof info) { memcpy(&info, ev->payload, sizeof info); got = 1; }
    CHECK(got, "the stack's answer was read");
    CHECK(W(3) == info.ip && W(3) == NP_IP(10, 0, 0, 50), "ip = the stack's, 10.0.0.50 (the DHCP offer)");
    CHECK(W(4) == info.mask && W(4) == NP_IP(255, 255, 255, 0), "mask");
    CHECK(W(5) == info.gw && W(5) == NP_IP(10, 0, 0, 1), "gateway");
    CHECK(W(6) == info.dns0 && W(6) == NP_IP(10, 0, 0, 53), "dns0 = the first DNS server");
    CHECK(W(7) == (uint32_t)info.mtu && W(7) == 1500u, "mtu");
    CHECK(W(8) == 1u && (info.flags & NS_IFF_UP) != 0u, "flags: bit 0 = up, nothing else");
    CHECK(info.mac[0] == 0x02 && info.mac[1] == 0 && info.mac[5] == 0x53, "the stack's MAC is the driver's 02:00:00:00:00:53");
    CHECK(W(9) == (((uint32_t)info.mac[0] << 24) | ((uint32_t)info.mac[1] << 16) | ((uint32_t)info.mac[2] << 8) | info.mac[3]), "mac bytes 0..3 as one number, byte 0 in the top byte");
    CHECK(W(10) == (((uint32_t)info.mac[4] << 24) | ((uint32_t)info.mac[5] << 16)), "mac bytes 4..5 in bits 31..16 of the next number, bits 15..0 zero");
    CHECK(W(9) == 0x02000000u && W(10) == 0x00530000u, "exact numbers for 02:00:00:00:00:53");
    memset(want, 0, sizeof want);
    want[0] = DNR_IFACE; want[1] = 0x5A5A1234u; want[2] = 0; want[3] = NP_IP(10, 0, 0, 50); want[4] = NP_IP(255, 255, 255, 0); want[5] = NP_IP(10, 0, 0, 1); want[6] = NP_IP(10, 0, 0, 53);
    want[7] = 1500u; want[8] = 1u; want[9] = 0x02000000u; want[10] = 0x00530000u;
    CHECK(memcmp(g_last->b_rptr, want, 44) == 0, "the 44 bytes are exactly eleven native-order words");
    CHECK(g_last->b_datap->db_type == OS_M_PROTO, "the answer is M_PROTO");
    CHECK(mock_log_count("down s=") == 0, "no 'down s=' line");
    /* the second stream, the same answer; the index word is ignored by the module */
    {
        mstream *d2 = ms_open(OTM_KIND_DNR);
        int32_t w[3];
        w[0] = (int32_t)DNR_IFACE; w[1] = 9; w[2] = 7;
        CHECK(dsend(d2, mk_msg(OS_M_PROTO, w, 3, NULL, 0, NULL, 0)) == 0 && expect_ans(d2, DNR_IFACE, 9u, OTM_DNS_OK, 44, 100) && W(3) == NP_IP(10, 0, 0, 50), "a second stream gets the same answer (index word ignored)");
        ms_close(d2);
    }
    /* TCP/IP off: the stream stays, NETDOWN */
    ms_close(g_ctl); g_ctl = NULL;
    svc(&DA, &DB, 200);
    CHECK(dsend(d, D_iface(0x31u)) == 0 && expect_ans(d, DNR_IFACE, 0x31u, OTM_DNS_NETDOWN, 44, 100) && W(3) == 0 && W(9) == 0, "control stream closed: NETDOWN, the cache is not used any more");
    ms_close(d);
    dnr_end("test 30");
    free(q); free(ev);
}

/* ---- test 31: lookups ---- */
static void test31_dnr_lookup(void)
{
    mstream *d;
    const otm_stats *S = otm_get_stats();
    unsigned n0;
    printf("test 31: lookups: good, cached, dotted literal, NXDOMAIN, SERVFAIL, silent server, no server configured\n");
    dnr_begin();
    dnr_link(15000);
    d = ms_open(OTM_KIND_DNR);
    n0 = dns_seen();
    CHECK(dsend(d, D_lookup(0x101u, "www.example.com")) == 0 && expect_lk(d, 0x101u, OTM_DNS_OK, 1, NP_IP(10, 0, 0, 77), 3000), "good name: 10.0.0.77, n = 1, cookie echoed");
    CHECK(dns_seen() == n0 + 1, "one query on the wire");
    CHECK(mock_log_count("example") == 0 && mock_log_count("www") == 0 && mock_log_count("down s=") == 0, "the name is nowhere in the log, no 'down s=' line");
    CHECK(dsend(d, D_lookup(0x102u, "www.example.com")) == 0 && expect_lk(d, 0x102u, OTM_DNS_OK, 1, NP_IP(10, 0, 0, 77), 3000), "the same name again: answered (lwIP's table; documented behaviour)");
    n0 = dns_seen();
    CHECK(dsend(d, D_lookup(0x103u, "10.9.8.7")) == 0 && expect_lk(d, 0x103u, OTM_DNS_OK, 1, NP_IP(10, 9, 8, 7), 1000) && dns_seen() == n0, "dotted literal: answered by the stack, no packet");
    CHECK(dsend(d, D_lookup(0x104u, "nx.example.com")) == 0 && expect_lk(d, 0x104u, OTM_DNS_FAILED, 0, 0, 3000), "NXDOMAIN: FAILED, no address");
    DP.dns_mode = NPS_SERVFAIL;
    CHECK(dsend(d, D_lookup(0x105u, "sf.example.com")) == 0 && expect_lk(d, 0x105u, OTM_DNS_FAILED, 0, 0, 70000), "SERVFAIL: FAILED");
    DP.dns_mode = NPS_SILENT;
    CHECK(dsend(d, D_lookup(0x106u, "silent.example.com")) == 0 && nothing(d, 2000), "silent server: nothing for 2 s");
    CHECK(expect_lk(d, 0x106u, OTM_DNS_FAILED, 0, 0, 70000), "silent server: FAILED after lwIP's retries");
    DP.dns_mode = NPS_NORMAL;
    CHECK(dsend(d, D_lookup(0x107u, "again.example.com")) == 0 && expect_lk(d, 0x107u, OTM_DNS_OK, 1, NP_IP(10, 0, 0, 77), 3000), "after all that: a normal lookup works (no slot stuck)");
    CHECK(S->dnr_lookups == 7 && S->dnr_answers >= 6, "counters: 7 lookups");
    CHECK(otm_test_check() == 0, "consistent");
    ms_close(d);
    dnr_end("test 31");
    /* no DNS server configured */
    dnr_begin();
    DP.dns1 = DP.dns2 = 0;
    dnr_link(15000);
    d = ms_open(OTM_KIND_DNR);
    CHECK(dsend(d, D_lookup(0x201u, "www.example.org")) == 0 && expect_lk(d, 0x201u, OTM_DNS_NOSERVER, 0, 0, 3000), "no DNS server configured: NOSERVER");
    CHECK(dsend(d, D_lookup(0x202u, "10.4.3.2")) == 0 && expect_lk(d, 0x202u, OTM_DNS_OK, 1, NP_IP(10, 4, 3, 2), 1000), "a dotted literal still works");
    ms_close(d);
    dnr_end("test 31b");
}

/* ---- test 32: parallel lookups, four distinct names, then a fifth ---- */
static void test32_dnr_parallel(void)
{
    mstream *a, *b, *c;
    const otm_stats *S = otm_get_stats();
    printf("test 32: four lookups at once from two streams (four distinct names), a fifth from a third stream is BUSY, the answers reach the right streams\n");
    dnr_begin();
    dnr_link(15000);
    a = ms_open(OTM_KIND_DNR); b = ms_open(OTM_KIND_DNR); c = ms_open(OTM_KIND_DNR);
    CHECK(dsend(a, D_lookup(1u, "p1.example.net")) == 0 && dsend(a, D_lookup(2u, "p2.example.net")) == 0 && dsend(b, D_lookup(1u, "p3.example.net")) == 0 && dsend(b, D_lookup(2u, "p4.example.net")) == 0, "four lookups sent (cookies 1, 2 on both streams: the cookie is per stream)");
    CHECK(nothing(c, 0), "(nothing for c yet)");
    {
        unsigned seen_a = 0, seen_b = 0, i;
        for (i = 0; i < 2; i++) { if (dnr_wait(a, 3000) == 32 && W(2) == OTM_DNS_OK && W(3) == 1 && W(4) == NP_IP(10, 0, 0, 77) && (W(1) == 1u || W(1) == 2u)) seen_a |= 1u << W(1); }
        for (i = 0; i < 2; i++) { if (dnr_wait(b, 3000) == 32 && W(2) == OTM_DNS_OK && W(3) == 1 && W(4) == NP_IP(10, 0, 0, 77) && (W(1) == 1u || W(1) == 2u)) seen_b |= 1u << W(1); }
        CHECK(seen_a == 6u && seen_b == 6u, "each stream got exactly its own two answers (cookies 1 and 2), all OK");
    }
    CHECK(nothing(a, 200) && nothing(b, 200) && nothing(c, 200), "no extra message anywhere");
    /* silent: four pending, the fifth is BUSY at once */
    DP.dns_mode = NPS_SILENT;
    CHECK(dsend(a, D_lookup(11u, "q1.example.net")) == 0 && dsend(a, D_lookup(12u, "q2.example.net")) == 0 && dsend(b, D_lookup(21u, "q3.example.net")) == 0 && dsend(b, D_lookup(22u, "q4.example.net")) == 0, "four lookups pending (silent server)");
    CHECK(dsend(c, D_lookup(31u, "q5.example.net")) == 0 && expect_lk(c, 31u, OTM_DNS_BUSY, 0, 0, 100), "the fifth: BUSY at once (no free slot in the stack)");
    CHECK(S->dnr_submit_err >= 1 && S->dnr_busy >= 1, "counted as a submit error and as BUSY");
    CHECK(otm_test_check() == 0, "consistent with four pending");
    DP.dns_mode = NPS_SILENT;
    {
        unsigned seen = 0, i;
        for (i = 0; i < 2; i++) if (dnr_wait(a, 70000) == 32 && W(2) == OTM_DNS_FAILED && W(3) == 0) seen |= (W(1) == 11u) ? 1u : (W(1) == 12u) ? 2u : 0u;
        for (i = 0; i < 2; i++) if (dnr_wait(b, 70000) == 32 && W(2) == OTM_DNS_FAILED && W(3) == 0) seen |= (W(1) == 21u) ? 4u : (W(1) == 22u) ? 8u : 0u;
        CHECK(seen == 15u, "the four silent lookups end FAILED, each on its own stream with its own cookie");
    }
    DP.dns_mode = NPS_NORMAL;
    CHECK(dsend(c, D_lookup(32u, "q6.example.net")) == 0 && expect_lk(c, 32u, OTM_DNS_OK, 1, NP_IP(10, 0, 0, 77), 3000), "all four slots are free again: a lookup works");
    ms_close(a); ms_close(b); ms_close(c);
    dnr_end("test 32");
}

/* ---- test 33: per-stream cap of 2, duplicate cookie ---- */
static void test33_dnr_caps(void)
{
    mstream *a, *b;
    const otm_stats *S = otm_get_stats();
    unsigned sub0;
    printf("test 33: at most 2 lookups in flight per stream (the third is BUSY without touching the stack); a cookie already pending on the stream is BUSY\n");
    dnr_begin();
    dnr_link(15000);
    DP.dns_mode = NPS_SILENT;
    a = ms_open(OTM_KIND_DNR); b = ms_open(OTM_KIND_DNR);
    CHECK(dsend(a, D_lookup(1u, "a1.cap.net")) == 0 && dsend(a, D_lookup(2u, "a2.cap.net")) == 0, "two lookups pending on a");
    sub0 = S->ns_submits;
    CHECK(dsend(a, D_lookup(3u, "a3.cap.net")) == 0 && expect_lk(a, 3u, OTM_DNS_BUSY, 0, 0, 100) && S->ns_submits == sub0, "the third: BUSY at once, not submitted");
    CHECK(dsend(b, D_lookup(9u, "b1.cap.net")) == 0 && nothing(b, 100), "another stream is not affected");
    { unsigned s1 = S->ns_submits; CHECK(dsend(b, D_lookup(9u, "b2.cap.net")) == 0 && expect_lk(b, 9u, OTM_DNS_BUSY, 0, 0, 100) && S->ns_submits == s1, "the same cookie again on b: BUSY, not submitted"); }
    CHECK(dsend(b, D_lookup(8u, "b2.cap.net")) == 0 && nothing(b, 100), "another cookie on b is fine (second pending)");
    CHECK(dsend(a, D_lookup(1u, "a4.cap.net")) == 0 && expect_lk(a, 1u, OTM_DNS_BUSY, 0, 0, 100), "a: the cookie of a pending lookup again: BUSY");
    CHECK(otm_test_check() == 0, "consistent");
    {
        unsigned i, seen = 0;
        for (i = 0; i < 2; i++) if (dnr_wait(a, 70000) == 32 && W(2) == OTM_DNS_FAILED) seen |= W(1);
        CHECK(seen == 3u, "a: cookies 1 and 2 end FAILED");
        seen = 0;
        for (i = 0; i < 2; i++) if (dnr_wait(b, 70000) == 32 && W(2) == OTM_DNS_FAILED) seen |= W(1);
        CHECK(seen == 9u, "b: cookies 9 and 8 end FAILED");
    }
    DP.dns_mode = NPS_NORMAL;
    CHECK(dsend(a, D_lookup(3u, "a5.cap.net")) == 0 && expect_lk(a, 3u, OTM_DNS_OK, 1, NP_IP(10, 0, 0, 77), 3000), "cookie 3 is usable again");
    ms_close(a); ms_close(b);
    dnr_end("test 33");
}

/* ---- test 34: the ninth open stream is refused ---- */
static void test34_dnr_max_streams(void)
{
    mstream *s[9];
    unsigned i;
    const otm_stats *S = otm_get_stats();
    printf("test 34: at most 8 dnr streams are open at once; the ninth is refused (12), a freed place can be used again\n");
    fresh();
    otm_test_set_require_on(1);
    for (i = 0; i < 8; i++) s[i] = ms_open(OTM_KIND_DNR);
    for (i = 0; i < 8; i++) CHECK(s[i] != NULL, "stream open");
    s[8] = ms_open(OTM_KIND_DNR);
    CHECK(s[8] == NULL && mock_last_open_err == 12 && S->dnr_refused_open == 1, "the ninth: refused with 12, counted");
    ms_close(s[3]);
    s[3] = ms_open(OTM_KIND_DNR);
    CHECK(s[3] != NULL, "after a close the place is free again");
    CHECK(dsend(s[3], D_iface(5u)) == 0 && expect_ans(s[3], DNR_IFACE, 5u, OTM_DNS_NETDOWN, 44, 100), "and works");
    CHECK(otm_test_check() == 0, "consistent");
    for (i = 0; i < 8; i++) ms_close(s[i]);
    otm_test_set_require_on(0);
    CHECK(leak_check("test 34"), "nothing leaked");
}

/* ---- test 35: closing a stream with a pending lookup ---- */
static void test35_dnr_orphan(void)
{
    mstream *a, *b;
    const otm_stats *S = otm_get_stats();
    printf("test 35: a stream closes with a lookup pending: the lookup becomes an orphan, nothing leaks, the late answer is dropped, no other stream sees it\n");
    dnr_begin();
    dnr_link(15000);
    DP.dns_mode = NPS_SILENT;
    a = ms_open(OTM_KIND_DNR); b = ms_open(OTM_KIND_DNR);
    CHECK(dsend(a, D_lookup(1u, "orph1.example.net")) == 0 && dsend(a, D_lookup(2u, "orph2.example.net")) == 0, "two lookups pending on a");
    dsvc(300);
    ms_close(a);
    CHECK(S->dnr_orphaned == 2 && otm_test_check() == 0, "two orphans, consistent");
    DP.dns_mode = NPS_NORMAL;                                       /* the retransmitted queries are answered now */
    CHECK(dsend(b, D_lookup(5u, "live.example.net")) == 0, "b: a lookup of its own (the orphans still hold two of the four stack slots)");
    CHECK(expect_lk(b, 5u, OTM_DNS_OK, 1, NP_IP(10, 0, 0, 77), 70000), "b gets exactly its own answer");
    dsvc(70000);
    CHECK(S->dnr_orphan_dropped == 2, "both late answers were dropped (by sequence number)");
    CHECK(nothing(b, 500), "b saw nothing else");
    CHECK(otm_test_check() == 0, "consistent, table empty");
    CHECK(dsend(b, D_lookup(6u, "x1.example.net")) == 0 && dsend(b, D_lookup(7u, "x2.example.net")) == 0 && expect_lk(b, 6u, OTM_DNS_OK, 1, NP_IP(10, 0, 0, 77), 3000) && expect_lk(b, 7u, OTM_DNS_OK, 1, NP_IP(10, 0, 0, 77), 3000), "two more lookups: no slot is stuck");
    ms_close(b);
    dnr_end("test 35");
}

/* ---- test 36: the control stream closes / the stack stops with lookups pending ---- */
static void test36_dnr_ctl_close(void)
{
    mstream *a, *b, *r;
    const otm_stats *S = otm_get_stats();
    unsigned n0;
    printf("test 36: control stream closes with lookups pending: every one is answered NETDOWN at once, the streams stay usable (NETDOWN), TCP/IP on again works; a stack STOP does the same\n");
    dnr_begin();
    dnr_link(15000);
    DP.dns_mode = NPS_SILENT;
    a = ms_open(OTM_KIND_DNR); b = ms_open(OTM_KIND_DNR);
    CHECK(dsend(a, D_lookup(1u, "c1.example.net")) == 0 && dsend(a, D_lookup(2u, "c2.example.net")) == 0 && dsend(b, D_lookup(3u, "c3.example.net")) == 0, "three lookups pending");
    dsvc(300);
    CHECK(nothing(a, 0) && nothing(b, 0), "nothing yet");
    ms_close(g_ctl); g_ctl = NULL;
    {
        unsigned seen = 0;
        mblk_t *m;
        while ((m = ms_recv(a)) != NULL) { if (mw(m, 0) == (int32_t)DNR_LOOKUP && mw(m, 2) == (int32_t)OTM_DNS_NETDOWN && mw(m, 3) == 0) seen |= (unsigned)mw(m, 1); os_freemsg(m); }
        while ((m = ms_recv(b)) != NULL) { if (mw(m, 0) == (int32_t)DNR_LOOKUP && mw(m, 2) == (int32_t)OTM_DNS_NETDOWN && mw(m, 3) == 0) seen |= (unsigned)mw(m, 1) << 4; os_freemsg(m); }
        CHECK(seen == (3u | (3u << 4)), "at the close itself (no waiting): NETDOWN for cookies 1, 2 on a and 3 on b");
    }
    CHECK(S->dnr_down_answers == 3 && otm_test_check() == 0, "counted; the table is empty");
    svc(&DA, &DB, 200);
    n0 = dns_seen();
    CHECK(dsend(a, D_iface(4u)) == 0 && expect_ans(a, DNR_IFACE, 4u, OTM_DNS_NETDOWN, 44, 100), "IFACE_GET: NETDOWN");
    CHECK(dsend(b, D_lookup(5u, "after.example.net")) == 0 && expect_lk(b, 5u, OTM_DNS_NETDOWN, 0, 0, 100) && dns_seen() == n0, "a lookup: NETDOWN, nothing sent");
    svc(&DA, &DB, 70000);
    CHECK(nothing(a, 0) && nothing(b, 0), "no late answer from the dropped queries");
    /* TCP/IP on again, loopback only */
    r = ms_open(OTM_KIND_RAWIP);
    CHECK(ioc_blk(r, 0x4F01u, NULL) == 0 && otm_is_on() == 1, "TCP/IP on without lower streams");
    CHECK(dsend(a, D_lookup(6u, "10.5.6.7")) == 0 && expect_lk(a, 6u, OTM_DNS_OK, 1, NP_IP(10, 5, 6, 7), 1000), "a dotted literal works again");
    CHECK(dsend(a, D_lookup(7u, "w.example.net")) == 0 && expect_lk(a, 7u, OTM_DNS_NETDOWN, 0, 0, 1000), "a name: NETDOWN (no interface: NETUNREACH of the stack)");
    CHECK(dsend(a, D_iface(8u)) == 0 && expect_ans(a, DNR_IFACE, 8u, OTM_DNS_NETDOWN, 44, 100), "IFACE_GET: no address, NETDOWN");
    ms_close(r);
    ms_close(a); ms_close(b);
    dnr_end("test 36");
    /* a stack STOP (NS_REQ_STOP) with a lookup pending */
    dnr_begin();
    dnr_link(15000);
    DP.dns_mode = NPS_SILENT;
    a = ms_open(OTM_KIND_DNR);
    CHECK(dsend(a, D_lookup(1u, "stop.example.net")) == 0, "a lookup pending");
    dsvc(300);
    {
        ns_msg *q = (ns_msg *)calloc(1, sizeof(ns_msg));
        q->h.abi = NS_ABI_VERSION; q->h.type = NS_REQ_STOP; q->h.epoch = ns_g->epoch; q->h.owner = 1; q->h.seq = 0x99;
        CHECK(ns_submit(ns_g, q, sizeof(ns_hdr)) == 0, "NS_REQ_STOP accepted");
        free(q);
    }
    CHECK(expect_lk(a, 1u, OTM_DNS_NETDOWN, 0, 0, 1000), "the pending lookup is answered NETDOWN when the stack stops");
    CHECK(dsend(a, D_lookup(2u, "stop2.example.net")) == 0 && expect_lk(a, 2u, OTM_DNS_NETDOWN, 0, 0, 1000), "a new lookup: NETDOWN (the stack refuses it)");
    CHECK(otm_test_check() == 0, "consistent");
    ms_close(a);
    dnr_end("test 36b");
}

/* ---- test 37: malformed messages ---- */
static void test37_dnr_messages(void)
{
    mstream *d;
    const otm_stats *S = otm_get_stats();
    uint32_t w[16];
    char big[300];
    printf("test 37: exact lengths: short messages are dropped, unknown primitives and wrong lengths get NOTSUPPORTED, b_cont is freed, odd names are refused\n");
    dnr_begin();
    dnr_link(15000);
    d = ms_open(OTM_KIND_DNR);
    /* shorter than 8 bytes: dropped */
    CHECK(dsend(d, mk_msg(OS_M_PROTO, NULL, 0, "abc", 3, NULL, 0)) == 0 && nothing(d, 100), "3 bytes: dropped");
    { int32_t x[1]; x[0] = (int32_t)DNR_IFACE; CHECK(dsend(d, mk_msg(OS_M_PROTO, x, 1, NULL, 0, NULL, 0)) == 0 && nothing(d, 100), "4 bytes (the primitive only): dropped"); }
    { int32_t x[1]; x[0] = (int32_t)DNR_IFACE; CHECK(dsend(d, mk_msg(OS_M_PROTO, x, 1, "abc", 3, NULL, 0)) == 0 && nothing(d, 100), "7 bytes: dropped"); }
    CHECK(S->dnr_short == 3, "three short messages counted");
    /* unknown primitive with 8 bytes and with 40 */
    w[0] = 0x4F22u; w[1] = 0xABCDu;
    CHECK(dsend(d, mk_msg(OS_M_PROTO, (const int32_t *)w, 2, NULL, 0, NULL, 0)) == 0 && expect_ans(d, 0x4F22u, 0xABCDu, OTM_DNS_NOTSUPPORTED, 12, 100), "unknown primitive, 8 bytes: NOTSUPPORTED, 12 bytes, prim and cookie echoed");
    memset(w, 0, sizeof w); w[0] = 0x1u; w[1] = 0x77u;
    CHECK(dsend(d, mk_msg(OS_M_PROTO, (const int32_t *)w, 10, NULL, 0, NULL, 0)) == 0 && expect_ans(d, 0x1u, 0x77u, OTM_DNS_NOTSUPPORTED, 12, 100), "a TPI primitive (T_CONN_REQ = 0) number on a dnr stream: NOTSUPPORTED");
    /* known primitive, wrong length */
    w[0] = DNR_IFACE; w[1] = 0x55u; w[2] = 0u; w[3] = 0u;
    CHECK(dsend(d, mk_msg(OS_M_PROTO, (const int32_t *)w, 4, NULL, 0, NULL, 0)) == 0 && expect_ans(d, DNR_IFACE, 0x55u, OTM_DNS_NOTSUPPORTED, 12, 100), "IFACE_GET with 16 bytes: NOTSUPPORTED");
    CHECK(dsend(d, mk_msg(OS_M_PROTO, (const int32_t *)w, 2, NULL, 0, NULL, 0)) == 0 && expect_ans(d, DNR_IFACE, 0x55u, OTM_DNS_NOTSUPPORTED, 12, 100), "IFACE_GET with 8 bytes: NOTSUPPORTED");
    w[0] = DNR_LOOKUP;
    CHECK(dsend(d, mk_msg(OS_M_PROTO, (const int32_t *)w, 2, NULL, 0, NULL, 0)) == 0 && expect_ans(d, DNR_LOOKUP, 0x55u, OTM_DNS_NOTSUPPORTED, 12, 100), "A_LOOKUP with 8 bytes: NOTSUPPORTED");
    CHECK(dsend(d, mk_msg(OS_M_PROTO, (const int32_t *)w, 2, "abc", 3, NULL, 0)) == 0 && expect_ans(d, DNR_LOOKUP, 0x55u, OTM_DNS_NOTSUPPORTED, 12, 100), "A_LOOKUP with 11 bytes: NOTSUPPORTED");
    /* namelen / length mismatches, no wrap */
    w[2] = 5u;
    CHECK(dsend(d, mk_msg(OS_M_PROTO, (const int32_t *)w, 3, "abcd", 4, NULL, 0)) == 0 && expect_ans(d, DNR_LOOKUP, 0x55u, OTM_DNS_NOTSUPPORTED, 12, 100), "namelen 5, 4 name bytes: NOTSUPPORTED");
    CHECK(dsend(d, mk_msg(OS_M_PROTO, (const int32_t *)w, 3, "abcdef", 6, NULL, 0)) == 0 && expect_ans(d, DNR_LOOKUP, 0x55u, OTM_DNS_NOTSUPPORTED, 12, 100), "namelen 5, 6 name bytes: NOTSUPPORTED");
    w[2] = 0xFFFFFFFFu;
    CHECK(dsend(d, mk_msg(OS_M_PROTO, (const int32_t *)w, 3, NULL, 0, NULL, 0)) == 0 && expect_ans(d, DNR_LOOKUP, 0x55u, OTM_DNS_NOTSUPPORTED, 12, 100), "namelen 0xFFFFFFFF with no name: NOTSUPPORTED (no wrap)");
    w[2] = 0xFFFFFFF4u;
    CHECK(dsend(d, mk_msg(OS_M_PROTO, (const int32_t *)w, 3, "abcd", 4, NULL, 0)) == 0 && expect_ans(d, DNR_LOOKUP, 0x55u, OTM_DNS_NOTSUPPORTED, 12, 100), "namelen 0xFFFFFFF4: NOTSUPPORTED");
    memset(big, 'a', sizeof big);
    w[2] = 256u;
    CHECK(dsend(d, mk_msg(OS_M_PROTO, (const int32_t *)w, 3, big, 256, NULL, 0)) == 0 && expect_ans(d, DNR_LOOKUP, 0x55u, OTM_DNS_NOTSUPPORTED, 12, 100), "namelen 256 with 256 bytes: NOTSUPPORTED (over 255)");
    w[2] = 0u;
    CHECK(dsend(d, mk_msg(OS_M_PROTO, (const int32_t *)w, 3, NULL, 0, NULL, 0)) == 0 && expect_lk(d, 0x55u, OTM_DNS_BADNAME, 0, 0, 100), "namelen 0, length 12: BADNAME");
    /* names the stack refuses */
    CHECK(dsend(d, D_lookup(0x61u, "a b.example")) == 0 && expect_lk(d, 0x61u, OTM_DNS_BADNAME, 0, 0, 100), "a space in the name: BADNAME");
    CHECK(dsend(d, D_lookup(0x62u, "a..example")) == 0 && expect_lk(d, 0x62u, OTM_DNS_BADNAME, 0, 0, 100), "an empty label: BADNAME");
    CHECK(dsend(d, D_lookup_n(0x63u, "a\0b", 3)) == 0 && expect_lk(d, 0x63u, OTM_DNS_BADNAME, 0, 0, 100), "a NUL byte: BADNAME");
    memset(big, 'a', 255); big[255] = '\0';
    CHECK(dsend(d, D_lookup_n(0x64u, big, 255)) == 0 && expect_lk(d, 0x64u, OTM_DNS_BADNAME, 0, 0, 100), "255 characters in one label: BADNAME");
    memset(big, 'a', 70);
    CHECK(dsend(d, D_lookup_n(0x65u, big, 70)) == 0 && expect_lk(d, 0x65u, OTM_DNS_BADNAME, 0, 0, 100), "a label of 70 characters: BADNAME");
    CHECK(otm_test_check() == 0 && S->dnr_busy == 0, "consistent; none of this used a slot");
    /* a name of 253 characters in labels of 62 is accepted */
    {
        unsigned i, k = 0;
        for (i = 0; i < 253u; i++) { if (k == 62u) { big[i] = '.'; k = 0; } else { big[i] = 'a'; k++; } }
        big[253] = '\0';
        CHECK(dsend(d, D_lookup_n(0x66u, big, 253)) == 0 && expect_lk(d, 0x66u, OTM_DNS_OK, 1, NP_IP(10, 0, 0, 77), 3000), "a long valid name (253 characters): answered");
    }
    /* b_cont: only the first block is read, the rest is freed */
    {
        int32_t x[3];
        long b0;
        x[0] = (int32_t)DNR_IFACE; x[1] = 0x71; x[2] = 0;
        done_msg();
        b0 = mock_blocks();
        CHECK(dsend(d, mk_msg(OS_M_PROTO, x, 3, NULL, 0, "extra bytes in a data block", 27)) == 0 && expect_ans(d, DNR_IFACE, 0x71u, OTM_DNS_OK, 44, 100), "IFACE_GET with a b_cont block: answered from the first block");
        done_msg();
        CHECK(mock_blocks() == b0, "the b_cont block is freed (no block left over)");
        x[0] = (int32_t)DNR_LOOKUP; x[1] = 0x72; x[2] = 15;
        CHECK(dsend(d, mk_msg(OS_M_PROTO, x, 3, "www.", 4, "example.com", 11)) == 0 && expect_ans(d, DNR_LOOKUP, 0x72u, OTM_DNS_NOTSUPPORTED, 12, 100), "a name split over two blocks: the first block is too short: NOTSUPPORTED (only the first block is read)");
        done_msg();
        CHECK(mock_blocks() == b0, "and everything is freed");
    }
    /* M_PCPROTO is accepted, M_DATA is dropped, an unknown ioctl is NAKed */
    { int32_t x[3]; x[0] = (int32_t)DNR_IFACE; x[1] = 0x73; x[2] = 0; CHECK(dsend(d, mk_msg(OS_M_PCPROTO, x, 3, NULL, 0, NULL, 0)) == 0 && expect_ans(d, DNR_IFACE, 0x73u, OTM_DNS_OK, 44, 100), "M_PCPROTO is accepted like M_PROTO"); }
    CHECK(dsend(d, mk_msg(OS_M_DATA, NULL, 0, "hello", 5, NULL, 0)) == 0 && nothing(d, 100), "M_DATA: dropped, no answer");
    CHECK(ioc_blk(d, 0x5555u, NULL) == E_INVAL, "an unknown ioctl is NAKed (22)");
    CHECK(ioc_blk(d, 0x410Cu, NULL) == E_INVAL, "I_LINK on a dnr stream is refused (only a rawip stream can be the control stream)");
    CHECK(ioc_blk(d, 0x4F01u, NULL) == E_INVAL, "the private ON ioctl is refused too");
    CHECK(mock_log_count("down s=") == 0 && mock_log_count("a b.example") == 0 && mock_log_count("aaaa") == 0, "no 'down s=' line, no name in the log");
    ms_close(d);
    dnr_end("test 37");
}

/* ---- test 38: no memory for an answer, a full reader ---- */
static void test38_dnr_pressure(void)
{
    mstream *d;
    const otm_stats *S = otm_get_stats();
    printf("test 38: no block for an answer (the message waits for a bufcall; a result is held and retried), a full reader drops the answer and counts it\n");
    dnr_begin();
    dnr_link(15000);
    d = ms_open(OTM_KIND_DNR);
    /* (a) IFACE_GET: the answer block cannot be allocated */
    {
        mblk_t *m = D_iface(0x81u);
        unsigned af0 = S->alloc_fail;
        mock_fail_allocb_in(1);
        CHECK(ms_send(d, m) == 0, "IFACE_GET sent with the next allocb failing");
        mock_run();
        CHECK(ms_recv(d) == NULL && S->alloc_fail == af0 + 1, "no answer yet, the failure is counted");
        CHECK(expect_ans(d, DNR_IFACE, 0x81u, OTM_DNS_OK, 44, 500) && W(3) == NP_IP(10, 0, 0, 50), "the bufcall fires: the same message is answered, once");
        CHECK(nothing(d, 300), "and only once");
    }
    /* (b) a lookup's result: the answer block cannot be allocated, the event is held and retried */
    {
        unsigned i, h0 = S->held_events, af0 = S->alloc_fail, armed = 0;
        CHECK(dsend(d, D_lookup(0x82u, "hold.example.net")) == 0, "lookup sent");
        for (i = 0; i < 600u && !armed; i++) {
            unsigned k;
            mock_advance(10); drv_service(&DA); drv_service(&DB);
            for (k = 0; k < DP.nout; k++) {
                const npframe *f = &DP.out[k];
                if (f->len > 42u && f->d[12] == 0x08 && f->d[13] == 0x00 && f->d[23] == 17 && np_r16(f->d + 34) == 53u) armed = 1;       /* the DNS answer is the next frame to go up */
            }
            if (armed) { mock_fail_allocb_in(1); }
            peer_pump(&DA, &DB);
        }
        CHECK(armed, "the DNS answer frame was seen");
        CHECK(S->held_events == h0 + 1 && S->alloc_fail == af0 + 1, "the DNS_RESULT event was held (no block for the answer)");
        CHECK(ms_recv(d) == NULL, "nothing delivered yet");
        CHECK(expect_lk(d, 0x82u, OTM_DNS_OK, 1, NP_IP(10, 0, 0, 77), 1000), "retried at the next tick: the answer arrives");
        CHECK(nothing(d, 300) && otm_test_check() == 0, "once; consistent");
    }
    /* (c) the reader is full: the answer is dropped and counted; the entry is gone */
    {
        unsigned f0 = S->dnr_dropped_full;
        mock_set_inbox_limit(d, 0);
        CHECK(dsend(d, D_iface(0x91u)) == 0, "IFACE_GET with a full reader");
        CHECK(S->dnr_dropped_full == f0 + 1 && ms_inbox(d) == 0, "the answer was dropped and counted (canput checked first)");
        CHECK(dsend(d, D_lookup(0x92u, "full1.example.net")) == 0 && dsend(d, D_lookup(0x93u, "full2.example.net")) == 0, "two lookups (the per-stream maximum) while the reader is full");
        dsvc(3000);
        CHECK(S->dnr_dropped_full == f0 + 3 && ms_inbox(d) == 0, "both results were dropped and counted");
        CHECK(otm_test_check() == 0, "consistent");
        mock_set_inbox_limit(d, 64);
        CHECK(dsend(d, D_lookup(0x94u, "full3.example.net")) == 0 && dsend(d, D_lookup(0x95u, "full4.example.net")) == 0, "two new lookups: no slot of the dropped ones is stuck");
        {
            unsigned seen = 0, i;
            for (i = 0; i < 2; i++) if (dnr_wait(d, 3000) == 32 && W(2) == OTM_DNS_OK) seen |= (W(1) == 0x94u) ? 1u : (W(1) == 0x95u) ? 2u : 0u;
            CHECK(seen == 3u, "both answered");
        }
    }
    ms_close(d);
    dnr_end("test 38");
}

/* ---- test 39: the entropy pool is empty ---- */
static void test39_dnr_entropy(void)
{
    mstream *d;
    printf("test 39: no entropy: the stack holds the first lookup of a start back up to NS_DNS_WAIT_MS, then sends it anyway; later lookups go out at once\n");
    dnr_begin();
    dnr_link(15000);
    d = ms_open(OTM_KIND_DNR);
    net_port_rand_reset();
    CHECK(!net_port_entropy_ready(), "the pool is empty");
    CHECK(dsend(d, D_lookup(0xA1u, "ent1.example.net")) == 0 && nothing(d, 5000) && dns_seen() == 0, "5 s: no answer and nothing on the wire");
    CHECK(expect_lk(d, 0xA1u, OTM_DNS_OK, 1, NP_IP(10, 0, 0, 77), 8000) && dns_seen() == 1, "after 10 s it goes out anyway and is answered");
    /* the wait is used once per start: the next lookup with an empty pool goes out at once (counted as weak) */
    net_port_rand_reset();
    CHECK(dsend(d, D_lookup(0xA2u, "ent2.example.net")) == 0 && expect_lk(d, 0xA2u, OTM_DNS_OK, 1, NP_IP(10, 0, 0, 77), 1000) && dns_seen() == 2, "again empty: not held back, the wait of this start is over");
    CHECK(otm_test_check() == 0, "consistent");
    ms_close(d);
    dnr_end("test 39");
}

/* ---- test 40: dnr streams among the others: timers, open/close/off/on, the configurator names ---- */
static void test40_dnr_life(void)
{
    mstream *d, *t, *u, *r;
    const otm_stats *S = otm_get_stats();
    char nm[NCFG_MAX_NAME + 1];
    int by = 0;
    printf("test 40: a dnr stream among the others: the timer follows the endpoint streams only, off/on and closes in any order, the configurator knows the name\n");
    fresh();
    otm_test_set_require_on(1);
    d = ms_open(OTM_KIND_DNR);
    r = ms_open(OTM_KIND_RAWIP);
    CHECK(ioc_blk(r, 0x4F01u, NULL) == 0 && otm_is_on() == 1, "TCP/IP on (loopback)");
    CHECK(mock_timers_live() == 1, "one timer, on the control stream");
    t = ms_open(OTM_KIND_TCP); u = ms_open(OTM_KIND_UDP);
    CHECK(t != NULL && u != NULL, "tcp and udp open next to the dnr stream");
    ms_close(r);                                                       /* TCP/IP off: tcp and udp get M_ERROR, the dnr stream does not */
    CHECK(otm_is_on() == 0 && S->off_errors == 2, "off: two endpoint streams were told, the dnr stream was not");
    CHECK(dsend(d, D_iface(1u)) == 0 && expect_ans(d, DNR_IFACE, 1u, OTM_DNS_NETDOWN, 44, 100), "the dnr stream still answers (NETDOWN)");
    ms_close(t);                                                       /* the timer moves to the next endpoint stream, never to the dnr stream */
    CHECK(mock_timers_live() == 1, "the timer is on the udp stream");
    ms_close(u);
    CHECK(mock_timers_live() == 0 && S->ticks_stray == 0, "with only the dnr stream left there is no timer and there was no stray tick");
    settle(1000);
    CHECK(S->ticks_stray == 0, "still none");
    r = ms_open(OTM_KIND_RAWIP);
    CHECK(ioc_blk(r, 0x4F01u, NULL) == 0 && mock_timers_live() == 1, "TCP/IP on again: the control stream owns a timer");
    CHECK(dsend(d, D_lookup(2u, "10.8.7.6")) == 0 && expect_lk(d, 2u, OTM_DNS_OK, 1, NP_IP(10, 8, 7, 6), 500), "the same dnr stream works again");
    ms_close(d);                                                       /* a dnr stream that closes first */
    ms_close(r);
    CHECK(mock_timers_live() == 0, "last stream closed: no timer");
    otm_test_set_require_on(0);
    CHECK(leak_check("test 40"), "nothing leaked");
    /* open/close cycles with every stream kind, 100 times: the counters stay level */
    fresh();
    {
        unsigned i;
        for (i = 0; i < 100u; i++) { d = ms_open(OTM_KIND_DNR); if (i % 3u == 0) { r = ms_open(OTM_KIND_RAWIP); ms_close(d); ms_close(r); } else ms_close(d); }
    }
    CHECK(leak_check("test 40b") && S->opens == S->closes, "100 open/close cycles: nothing leaked, opens == closes");
    /* the configurator's list of names */
    CHECK(NCFG_NNAMES == 6 && strcmp(ncfg_names[5], "dnr") == 0 && ncfg_index_of("dnr") == 5 && ncfg_index_of("dnrx") == 0 && ncfg_index_of("dn") == 0, "ncfg_names: 'dnr' is index 5, near names are not ours");
    memset(nm, 0, sizeof nm);
    { uint8_t cfg[96]; memset(cfg, 0, sizeof cfg); memcpy(cfg + NCFG_NAME_OFFSET, "dnr", 4); ncfg_read_name(cfg, nm); }
    CHECK(ncfg_path_index(nm, 2u, &by) == 5 && by == NCFG_BY_CFG, "a dnr configuration gives index 5 whatever the object says");
    CHECK(ncfg_path_index(NULL, 5u, &by) == 5 && by == NCFG_BY_SELF, "no configuration: the object's index 5 is valid now");
    CHECK(ncfg_path_index("ppp", 6u, &by) == 1 && by == NCFG_BY_DEFAULT, "index 6 is not");
    CHECK(ncfg_index_of("tcp") == 2 && ncfg_index_of("udp") == 3 && ncfg_index_of("rawip") == 4 && ncfg_index_of("nettest") == 1, "the older names keep their indexes");
}

/* ================= tests 41-48 (round 16): the unlink protocol.  The MODEL DRIVER below keeps the module's upper read queue (the one it was given at link time) until it
 * has RECEIVED DL_UNBIND_REQ and SENT its answer, as a real driver does, and it flags a violation when
 *   v1: the I_UNLINK reply was seen before the unbind was received and answered (or the wait was legally over: error ack, hangup, the 50-tick bound),
 *   v2: it has to deliver a message to the upper queue after the reply was seen (the queue may be gone by then),
 *   v3: DL_UNBIND_REQ never came (checked at the end for a driver that was alive). ================= */
enum { MD_ACK, MD_DELAY, MD_ERR, MD_NEVER, MD_HANGUP };
typedef struct {
    mstream *low, *ctl;
    queue_t *up;                                          /* the upper read queue as given at link time */
    int mode;
    unsigned delay_ms;
    int bound, unbind_rx, acked, errored, hung, reply_seen, expect_unbind;
    unsigned unbind_t, unlink_t, reply_t, act_t;
    int act_pending;                                      /* a delayed ack / hangup is due at act_t */
    int v1, v2, v3;
    uint8_t mac[6];
} mdrv;
static unsigned g_mt;                                     /* model clock, ms */
static mdrv *g_target;                                    /* the driver whose unlink is pending */
static struct { int n; int err[8]; unsigned t[8]; } g_rep; /* replies of the control stream, in order */
static void md_new(mdrv *d, mstream *ctl, int mode, unsigned delay_ms)
{
    memset(d, 0, sizeof *d);
    d->low = ms_lower_new(); d->ctl = ctl; d->up = os_other(ms_wq(d->low));
    d->mode = mode; d->delay_ms = delay_ms; d->expect_unbind = 1;
    d->mac[0] = 2; d->mac[5] = 0x61;
}
static int md_released(const mdrv *d)
{
    if (!d->unbind_rx) return 0;
    if (d->acked || d->errored || d->hung) return 1;
    return d->mode == MD_NEVER && g_mt - d->unlink_t >= 4500u;     /* the bound is 50 ticks = 5 s */
}
static void md_collect(mstream *ctl)
{
    mblk_t *m;
    if (ctl == NULL) return;
    while ((m = ms_recv(ctl)) != NULL) {
        int e = m->b_datap->db_type == OS_M_IOCACK ? 0 : (m->b_datap->db_type == OS_M_IOCNAK ? mw(m, 4) : -3);
        if (g_rep.n < 8) { g_rep.err[g_rep.n] = e; g_rep.t[g_rep.n] = g_mt; g_rep.n++; }
        if (e == 0 && g_target != NULL && !g_target->reply_seen) {
            g_target->reply_seen = 1; g_target->reply_t = g_mt;
            if (g_target->expect_unbind && !md_released(g_target)) g_target->v1++;
        }
        os_freemsg(m);
    }
}
static void md_up(mdrv *d, mblk_t *mp)                    /* the driver delivers to the queue it kept */
{
    if (d->reply_seen || (d->ctl != NULL && ms_inbox(d->ctl) > 0)) d->v2++;
    (void)otm_lrput(d->up, mp);
    mock_run();
}
static void md_process(mdrv *d)
{
    mblk_t *m;
    while ((m = ms_recv(d->low)) != NULL) {
        const uint8_t *c = m->b_rptr;
        size_t cl = (size_t)(m->b_wptr - m->b_rptr);
        uint32_t p = 0xFFFFu;
        if ((m->b_datap->db_type == OS_M_PROTO || m->b_datap->db_type == OS_M_PCPROTO) && cl >= 4u) memcpy(&p, c, 4);
        if (p == DL_INFO_REQ) {
            int32_t w[19];
            memset(w, 0, sizeof w);
            w[0] = DL_INFO_ACK; w[1] = 1500; w[2] = 46; w[3] = 8; w[4] = DL_ETHER; w[7] = -2; w[8] = DL_CLDLS; w[13] = DL_STYLE1;
            md_up(d, mk_msg(OS_M_PCPROTO, w, 19, NULL, 0, NULL, 0));
        } else if (p == DL_BIND_REQ && cl >= 8u) {
            int32_t w[6];
            uint8_t a[8];
            uint32_t sap;
            memcpy(&sap, c + 4, 4);
            d->bound = 1;
            memset(w, 0, sizeof w);
            w[0] = DL_BIND_ACK; w[1] = (int32_t)sap; w[2] = 8; w[3] = 24;
            memcpy(a, d->mac, 6); a[6] = (uint8_t)(sap >> 8); a[7] = (uint8_t)sap;
            md_up(d, mk_msg(OS_M_PCPROTO, w, 6, a, 8, NULL, 0));
        } else if (p == DL_UNBIND_REQ) {
            d->unbind_rx++; d->unbind_t = g_mt; d->bound = 0;
            if (d->mode == MD_ACK) {
                int32_t w[2];
                w[0] = DL_OK_ACK; w[1] = DL_UNBIND_REQ;
                d->acked = 1;
                md_up(d, mk_msg(OS_M_PCPROTO, w, 2, NULL, 0, NULL, 0));
            } else if (d->mode == MD_ERR) {
                int32_t w[4];
                w[0] = DL_ERROR_ACK; w[1] = DL_UNBIND_REQ; w[2] = 3 /* DL_OUTSTATE */; w[3] = 0;
                d->errored = 1;
                md_up(d, mk_msg(OS_M_PCPROTO, w, 4, NULL, 0, NULL, 0));
            } else if (d->mode == MD_DELAY || d->mode == MD_HANGUP) { d->act_pending = 1; d->act_t = g_mt + d->delay_ms; }
        }
        os_freemsg(m);
    }
    if (d->act_pending && g_mt >= d->act_t) {
        d->act_pending = 0;
        if (d->mode == MD_DELAY) {
            int32_t w[2];
            w[0] = DL_OK_ACK; w[1] = DL_UNBIND_REQ;
            d->acked = 1;
            md_up(d, mk_msg(OS_M_PCPROTO, w, 2, NULL, 0, NULL, 0));
        } else if (d->mode == MD_HANGUP) {
            d->hung = 1;
            md_up(d, mk_msg(0x89u /* M_HANGUP */, NULL, 0, NULL, 0, NULL, 0));
        }
    }
}
static void md_step(mdrv **ds, unsigned n, mstream *ctl, unsigned ms)
{
    unsigned t, i;
    for (t = 0; t < ms; t += 10u) {
        mock_advance(10); g_mt += 10u;
        md_collect(ctl);
        for (i = 0; i < n; i++) md_process(ds[i]);
        md_collect(ctl);
    }
}
static void md_close(mstream *ctl, mdrv **ds, unsigned n)   /* close the control stream; the drivers no longer look at it */
{
    unsigned i;
    ms_close(ctl);
    for (i = 0; i < n; i++) ds[i]->ctl = NULL;
    md_step(ds, n, NULL, 100);
}
static void md_begin(void) { g_mt = 0; g_target = NULL; memset(&g_rep, 0, sizeof g_rep); }
static int md_link(mstream *ctl, mdrv *d, int32_t idx)
{
    tlinkblk lb;
    lb.l_qtop = ms_wq(ctl); lb.l_qbot = ms_wq(d->low); lb.l_index = idx;
    return ioc_blk(ctl, 0x410Cu, &lb);
}
/* send I_UNLINK and look at once; the reply, if any, is collected */
static void md_unlink_start(mstream *ctl, mdrv *d, int32_t idx)
{
    tlinkblk lb;
    lb.l_qtop = ms_wq(ctl); lb.l_qbot = NULL; lb.l_index = idx;
    d->unlink_t = g_mt; d->reply_seen = 0; g_target = d;
    (void)ms_send(ctl, M_ioctl(0x410Du, &lb));
    mock_run();
    md_collect(ctl);
}
/* up to `ms` of model time until the target's reply came; returns its time (ms since the start of the unlink) or -1 */
static int md_wait_reply(mdrv **ds, unsigned n, mstream *ctl, mdrv *d, unsigned ms)
{
    unsigned t;
    for (t = 0; t <= ms && !d->reply_seen; t += 10u) md_step(ds, n, ctl, 10);
    return d->reply_seen ? (int)(d->reply_t - d->unlink_t) : -1;
}
static int md_clean(const mdrv *d) { return d->v1 == 0 && d->v2 == 0 && (d->unbind_rx > 0 || !d->expect_unbind); }
static void md_up_link(mstream *ctl, mdrv *a, mdrv *b)    /* link the IP and ARP model drivers and let them bind */
{
    mdrv *ds[2];
    ds[0] = a; ds[1] = b;
    CHECK(md_link(ctl, a, 11) == 0 && md_link(ctl, b, 12) == 0, "both model drivers link");
    md_step(ds, 2, ctl, 600);
    CHECK(a->bound && b->bound, "both are bound");
}

static void test41_unlink_ack(void)
{
    mstream *ctl; mdrv A, B, *ds[2]; int r;
    printf("test 41: I_UNLINK, driver acks the unbind at once: the reply comes only after UNBIND was received and acked\n");
    fresh(); md_begin();
    ctl = ms_open(OTM_KIND_RAWIP);
    md_new(&A, ctl, MD_ACK, 0); md_new(&B, ctl, MD_ACK, 0); ds[0] = &A; ds[1] = &B;
    md_up_link(ctl, &A, &B);
    mock_log_clear();
    md_unlink_start(ctl, &A, 11);
    r = md_wait_reply(ds, 2, ctl, &A, 1000);
    CHECK(r >= 0, "the I_UNLINK is answered");
    CHECK(g_rep.n == 1 && g_rep.err[0] == 0, "with an IOCACK (0)");
    CHECK(A.unbind_rx == 1 && A.acked, "the driver received DL_UNBIND_REQ and acked it");
    CHECK(A.v1 == 0, "violation 1: the reply did not come before the unbind was received and acked");
    CHECK(A.v2 == 0, "violation 2: nothing was delivered to the upper queue after the reply");
    CHECK(mock_log_count("wait ended by ack") == 1u, "one log line says the wait ended by the ack");
    md_step(ds, 2, ctl, 200);
    CHECK(A.v2 == 0 && md_clean(&A), "still no delivery after the reply; the unbind did come (violation 3 absent)");
    g_target = NULL;
    md_close(ctl, ds, 2);
    CHECK(B.unbind_rx == 1 && md_clean(&B), "closing the control stream unbinds the other one, clean");
    ms_lower_free(A.low); ms_lower_free(B.low);
    CHECK(leak_check("test 41"), "nothing leaked");
}
static void test42_unlink_delayed(void)
{
    mstream *ctl; mdrv A, B, *ds[2]; int r;
    printf("test 42: the driver acks the unbind late (700 ms): the reply waits for it\n");
    fresh(); md_begin();
    ctl = ms_open(OTM_KIND_RAWIP);
    md_new(&A, ctl, MD_DELAY, 700); md_new(&B, ctl, MD_ACK, 0); ds[0] = &A; ds[1] = &B;
    md_up_link(ctl, &A, &B);
    md_unlink_start(ctl, &A, 11);
    CHECK(!A.reply_seen, "no reply at once");
    md_step(ds, 2, ctl, 500);
    CHECK(!A.reply_seen && A.unbind_rx == 1 && !A.acked, "after 500 ms: the unbind is at the driver, not acked, and no reply is out");
    r = md_wait_reply(ds, 2, ctl, &A, 2000);
    CHECK(r >= 700 && r <= 900, "the reply came with the ack (about 700 ms)");
    CHECK(A.v1 == 0 && A.v2 == 0 && A.acked, "no violation; the ack came first");
    g_target = NULL;
    md_close(ctl, ds, 2);
    ms_lower_free(A.low); ms_lower_free(B.low);
    CHECK(leak_check("test 42"), "nothing leaked");
}
static void test43_unlink_error_ack(void)
{
    mstream *ctl; mdrv A, B, *ds[2]; int r;
    printf("test 43: the driver answers the unbind with DL_ERROR_ACK: the unlink still completes with 0, at once\n");
    fresh(); md_begin();
    ctl = ms_open(OTM_KIND_RAWIP);
    md_new(&A, ctl, MD_ERR, 0); md_new(&B, ctl, MD_ACK, 0); ds[0] = &A; ds[1] = &B;
    md_up_link(ctl, &A, &B);
    mock_log_clear();
    md_unlink_start(ctl, &A, 11);
    r = md_wait_reply(ds, 2, ctl, &A, 1000);
    CHECK(r >= 0 && r < 500, "answered promptly");
    CHECK(g_rep.n == 1 && g_rep.err[0] == 0, "with 0");
    CHECK(A.errored && A.v1 == 0 && A.v2 == 0, "after the error ack, no violation");
    CHECK(mock_log_count("wait ended by error") == 1u, "one log line says the wait ended by the error ack");
    g_target = NULL;
    md_close(ctl, ds, 2);
    ms_lower_free(A.low); ms_lower_free(B.low);
    CHECK(leak_check("test 43"), "nothing leaked");
}
static void test44_unlink_never(void)
{
    mstream *ctl; mdrv A, B, *ds[2]; int r;
    printf("test 44: the driver never answers: the unlink completes with 0 after the bound of 50 ticks, no hang\n");
    fresh(); md_begin();
    ctl = ms_open(OTM_KIND_RAWIP);
    md_new(&A, ctl, MD_NEVER, 0); md_new(&B, ctl, MD_ACK, 0); ds[0] = &A; ds[1] = &B;
    md_up_link(ctl, &A, &B);
    mock_log_clear();
    md_unlink_start(ctl, &A, 11);
    md_step(ds, 2, ctl, 3000);
    CHECK(!A.reply_seen && A.unbind_rx == 1, "after 3 s: the unbind is at the driver, no reply yet");
    r = md_wait_reply(ds, 2, ctl, &A, 6000);
    CHECK(r >= 4500 && r <= 5600, "the reply came after the bound (about 5 s)");
    CHECK(g_rep.n == 1 && g_rep.err[0] == 0, "with 0");
    CHECK(A.v1 == 0 && A.v2 == 0, "no violation");
    CHECK(mock_log_count("wait ended by timeout") == 1u, "one log line says the wait ended by the timeout");
    g_target = NULL;
    md_close(ctl, ds, 2);
    ms_lower_free(A.low); ms_lower_free(B.low);
    CHECK(mock_timers_live() == 0, "no timer left");
    CHECK(leak_check("test 44"), "nothing leaked");
}
static void test45_unlink_hangup(void)
{
    mstream *ctl; mdrv A, B, *ds[2]; int r;
    printf("test 45: the driver hangs up while the unlink waits: the reply follows the hangup; and an unlink of a driver that was dead already does not wait\n");
    fresh(); md_begin();
    ctl = ms_open(OTM_KIND_RAWIP);
    md_new(&A, ctl, MD_HANGUP, 400); md_new(&B, ctl, MD_ACK, 0); ds[0] = &A; ds[1] = &B;
    md_up_link(ctl, &A, &B);
    mock_log_clear();
    md_unlink_start(ctl, &A, 11);
    r = md_wait_reply(ds, 2, ctl, &A, 3000);
    CHECK(r >= 400 && r <= 600, "the reply came with the hangup (about 400 ms)");
    CHECK(g_rep.n == 1 && g_rep.err[0] == 0 && A.hung, "with 0, after the hangup");
    CHECK(A.v1 == 0 && A.v2 == 0, "no violation");
    CHECK(mock_log_count("wait ended by hangup") == 1u, "one log line says the wait ended by the hangup");
    /* a driver that was dead before the unlink: nothing is waited for */
    md_unlink_start(ctl, &B, 12);
    md_step(ds, 2, ctl, 100);
    g_target = NULL;
    md_close(ctl, ds, 2);
    ms_lower_free(A.low); ms_lower_free(B.low);
    CHECK(leak_check("test 45"), "nothing leaked");
    fresh(); md_begin();
    ctl = ms_open(OTM_KIND_RAWIP);
    md_new(&A, ctl, MD_NEVER, 0); md_new(&B, ctl, MD_ACK, 0); ds[0] = &A; ds[1] = &B;
    md_up_link(ctl, &A, &B);
    mock_log_clear();
    md_up(&A, mk_msg(0x89u, NULL, 0, NULL, 0, NULL, 0));       /* the driver dies before the unlink */
    A.expect_unbind = 0;
    md_unlink_start(ctl, &A, 11);
    md_step(ds, 2, ctl, 50);
    CHECK(A.reply_seen && A.reply_t - A.unlink_t <= 50u && g_rep.n == 1 && g_rep.err[0] == 0, "unlink of a driver that is dead already: answered at once, 0");
    CHECK(mock_log_count("dead driver") == 1u, "one log line says there was no wait (dead driver)");
    g_target = NULL;
    md_close(ctl, ds, 2);
    ms_lower_free(A.low); ms_lower_free(B.low);
    CHECK(leak_check("test 45b"), "nothing leaked");
}
static void test46_second_unlink(void)
{
    mstream *ctl; mdrv A, B, *ds[2]; int r;
    printf("test 46: a second I_UNLINK while one waits is refused with 16 (EBUSY); afterwards it works\n");
    fresh(); md_begin();
    ctl = ms_open(OTM_KIND_RAWIP);
    md_new(&A, ctl, MD_DELAY, 500); md_new(&B, ctl, MD_ACK, 0); ds[0] = &A; ds[1] = &B;
    md_up_link(ctl, &A, &B);
    md_unlink_start(ctl, &A, 11);
    md_step(ds, 2, ctl, 100);
    {
        tlinkblk lb;
        lb.l_qtop = ms_wq(ctl); lb.l_qbot = NULL; lb.l_index = 12;
        (void)ms_send(ctl, M_ioctl(0x410Du, &lb));
        mock_run(); md_collect(ctl);
    }
    CHECK(g_rep.n == 1 && g_rep.err[0] == E_BUSY, "the second I_UNLINK was NAKed with 16 at once");
    CHECK(!A.reply_seen, "the first one still waits");
    r = md_wait_reply(ds, 2, ctl, &A, 2000);
    CHECK(r >= 0 && g_rep.n == 2 && g_rep.err[1] == 0 && A.v1 == 0 && A.v2 == 0, "the first completes with 0 after its ack, no violation");
    md_unlink_start(ctl, &B, 12);
    r = md_wait_reply(ds, 2, ctl, &B, 1000);
    CHECK(r >= 0 && g_rep.n == 3 && g_rep.err[2] == 0 && B.v1 == 0 && B.v2 == 0, "now the unlink of the other one works");
    g_target = NULL;
    md_close(ctl, ds, 2);
    ms_lower_free(A.low); ms_lower_free(B.low);
    CHECK(leak_check("test 46"), "nothing leaked");
}
static void test47_close_while_pending(void)
{
    mstream *ctl; mdrv A, B, *ds[2];
    printf("test 47: the control stream closes while an unlink waits: no reply on the closing stream, no leak, the late ack is taken, nothing hangs\n");
    fresh(); md_begin();
    ctl = ms_open(OTM_KIND_RAWIP);
    md_new(&A, ctl, MD_DELAY, 600); md_new(&B, ctl, MD_ACK, 0); ds[0] = &A; ds[1] = &B;
    md_up_link(ctl, &A, &B);
    md_unlink_start(ctl, &A, 11);
    md_step(ds, 2, ctl, 100);
    CHECK(!A.reply_seen && A.unbind_rx == 1, "the unlink waits");
    mock_log_clear();
    ms_close(ctl);
    A.ctl = B.ctl = NULL;
    CHECK(mock_log_count("control close while an unlink waits") == 1u, "the close ended the wait at once (logged)");
    CHECK(otm_is_on() == 0, "TCP/IP is off");
    A.ctl = NULL;
    md_step(ds, 2, NULL, 1000);
    CHECK(A.acked && A.unbind_rx == 1 && B.unbind_rx == 1, "the drivers got their unbinds; the late ack of the first was taken");
    ms_lower_free(A.low); ms_lower_free(B.low);
    CHECK(mock_timers_live() == 0, "no timer left");
    CHECK(leak_check("test 47"), "nothing leaked");
}
static void test48_relink(void)
{
    mstream *ctl; mdrv A, B, *ds[2]; int r;
    printf("test 48: link, unlink, link again (the same driver stream, then a new one), unlink again: clean each time\n");
    fresh(); md_begin();
    ctl = ms_open(OTM_KIND_RAWIP);
    md_new(&A, ctl, MD_DELAY, 200); md_new(&B, ctl, MD_ACK, 0); ds[0] = &A; ds[1] = &B;
    md_up_link(ctl, &A, &B);
    md_unlink_start(ctl, &A, 11);
    r = md_wait_reply(ds, 2, ctl, &A, 2000);
    CHECK(r >= 200 && A.v1 == 0 && A.v2 == 0 && A.unbind_rx == 1, "first unlink: clean");
    A.reply_seen = 0; A.acked = 0; A.unbind_rx = 0; A.bound = 0; A.mode = MD_ACK; A.v1 = A.v2 = 0;
    CHECK(md_link(ctl, &A, 21) == 0, "the same driver stream links again");
    md_step(ds, 2, ctl, 600);
    CHECK(A.bound, "and binds again");
    md_unlink_start(ctl, &A, 21);
    r = md_wait_reply(ds, 2, ctl, &A, 2000);
    CHECK(r >= 0 && A.v1 == 0 && A.v2 == 0 && A.unbind_rx == 1, "second unlink: clean");
    {
        mdrv C, *dd[2];
        md_new(&C, ctl, MD_ACK, 0); dd[0] = &C; dd[1] = &B;
        CHECK(md_link(ctl, &C, 31) == 0, "a new driver stream links");
        md_step(dd, 2, ctl, 600);
        md_unlink_start(ctl, &C, 31);
        r = md_wait_reply(dd, 2, ctl, &C, 2000);
        CHECK(r >= 0 && C.v1 == 0 && C.v2 == 0 && C.unbind_rx == 1, "third unlink: clean");
        g_target = NULL;
        md_close(ctl, dd, 2); A.ctl = NULL;
        ms_lower_free(C.low);
    }
    ms_lower_free(A.low); ms_lower_free(B.low);
    CHECK(leak_check("test 48"), "nothing leaked");
}


/* ================= tests 49-52: the private calls of the TCP/IP panel and its holder (SET_ADDR, IFACE_DOWN, STATUS_GET) ================= */
static mblk_t *D_words(const uint32_t *w, unsigned n) { int32_t v[80]; unsigned i; for (i = 0; i < n; i++) v[i] = (int32_t)w[i]; return mk_msg(OS_M_PROTO, v, (int)n, NULL, 0, NULL, 0); }
static mblk_t *D_setaddr(uint32_t cookie, uint32_t mode, uint32_t ip, uint32_t mask, uint32_t gw, uint32_t d0, uint32_t d1)
{ uint32_t w[8]; w[0] = OTM_DNR_SET_ADDR; w[1] = cookie; w[2] = mode; w[3] = ip; w[4] = mask; w[5] = gw; w[6] = d0; w[7] = d1; return D_words(w, 8); }
static mblk_t *D_prim3(uint32_t prim, uint32_t cookie, uint32_t arg) { uint32_t w[3]; w[0] = prim; w[1] = cookie; w[2] = arg; return D_words(w, 3); }

/* the client's decoders (dnrcalls.h, the same file the module includes) read the module's real answers */
static int dec_simple(uint32_t prim, uint32_t cookie, uint32_t *st) { return dnrc_dec_simple(g_last->b_rptr, (uint32_t)(g_last->b_wptr - g_last->b_rptr), prim, cookie, st); }

/* ---- test 49: SET_ADDR: only well-formed requests, only while TCP/IP is off; a typed address means no DHCP frame at all ---- */
static void test49_setaddr(void)
{
    mstream *d;
    const otm_stats *S = otm_get_stats();
    uint32_t w[9];
    unsigned n;
    printf("test 49: SET_ADDR is checked with the stack's own rule, refused while on, and a typed address is set without a single DHCP frame\n");
    dnr_begin();
    d = ms_open(OTM_KIND_DNR);
    CHECK(dsend(d, D_setaddr(1, 2, 0, 0, 0, 0, 0)) == 0 && expect_ans(d, OTM_DNR_SET_ADDR, 1, OTM_DNS_BADARG, 12, 100), "mode 2: BADARG");
    { uint32_t st = 99; CHECK(dec_simple(DNRC_SET_ADDR, 1, &st) == DNRC_DEC_OK && st == DNRC_ST_BADARG, "the client decoder reads the BADARG answer"); }
    CHECK(dsend(d, D_setaddr(2, 0, NP_IP(10, 0, 0, 9), 0, 0, 0, 0)) == 0 && expect_ans(d, OTM_DNR_SET_ADDR, 2, OTM_DNS_BADARG, 12, 100), "mode 0 with numbers: BADARG");
    CHECK(dsend(d, D_setaddr(3, 1, 0, 0, 0, 0, 0)) == 0 && expect_ans(d, OTM_DNR_SET_ADDR, 3, OTM_DNS_BADARG, 12, 100), "mode 1 with nothing: BADARG");
    CHECK(dsend(d, D_setaddr(4, 1, NP_IP(10, 0, 0, 9), NP_IP(255, 0, 255, 0), 0, 0, 0)) == 0 && expect_ans(d, OTM_DNR_SET_ADDR, 4, OTM_DNS_BADARG, 12, 100), "bad mask: BADARG");
    CHECK(dsend(d, D_setaddr(5, 1, NP_IP(10, 0, 0, 9), NP_IP(255, 255, 255, 0), NP_IP(10, 0, 1, 1), 0, 0)) == 0 && expect_ans(d, OTM_DNR_SET_ADDR, 5, OTM_DNS_BADARG, 12, 100), "router off the network: BADARG");
    CHECK(dsend(d, D_setaddr(6, 1, NP_IP(10, 0, 0, 9), NP_IP(255, 255, 255, 0), 0, NP_IP(224, 0, 0, 1), 0)) == 0 && expect_ans(d, OTM_DNR_SET_ADDR, 6, OTM_DNS_BADARG, 12, 100), "multicast name server: BADARG");
    { uint32_t sh[7] = { OTM_DNR_SET_ADDR, 7, 1, NP_IP(10, 0, 0, 9), NP_IP(255, 255, 255, 0), 0, 0 };
      CHECK(dsend(d, D_words(sh, 7)) == 0 && expect_ans(d, OTM_DNR_SET_ADDR, 7, OTM_DNS_NOTSUPPORTED, 12, 100), "28 bytes (one word short): NOTSUPPORTED");
      { uint32_t st = 99; CHECK(dec_simple(DNRC_SET_ADDR, 7, &st) == DNRC_DEC_OK && st == DNRC_ST_NOTSUPPORTED, "the client decoder reads the 12-byte NOTSUPPORTED answer"); } }
    { uint32_t lg[9] = { OTM_DNR_SET_ADDR, 8, 1, NP_IP(10, 0, 0, 9), NP_IP(255, 255, 255, 0), 0, 0, 0, 0 };
      CHECK(dsend(d, D_words(lg, 9)) == 0 && expect_ans(d, OTM_DNR_SET_ADDR, 8, OTM_DNS_NOTSUPPORTED, 12, 100), "36 bytes (one word too long): NOTSUPPORTED"); }
    CHECK(S->dnr_cfg_refused == 6 && S->ns_creates == 0 && S->ns_submits == 0, "six refusals counted; no stack was made and nothing was submitted");
    CHECK(dsend(d, D_setaddr(9, 1, NP_IP(10, 0, 0, 77), NP_IP(255, 255, 255, 0), NP_IP(10, 0, 0, 1), NP_IP(10, 0, 0, 53), 0)) == 0 && expect_ans(d, OTM_DNR_SET_ADDR, 9, OTM_DNS_OK, 12, 100), "a good typed address while off: OK");
    CHECK(S->ns_creates == 0 && S->ns_submits == 0, "kept, not sent");
    dnr_link(3000);
    n = DP.n_dhcp[1] + DP.n_dhcp[3] + DP.n_dhcp[7];
    CHECK(n == 0, "typed address: the peer saw no DHCP DISCOVER/REQUEST/RELEASE in 3 s");
    CHECK(dsend(d, D_prim3(OTM_DNR_STATUS_GET, 10, 0)) == 0 && expect_ans(d, OTM_DNR_STATUS_GET, 10, OTM_DNS_OK, DNRC_STATUS_ANS, 100), "STATUS_GET answers 68 bytes");
    { DnrcStatus ds; CHECK(dnrc_dec_status(g_last->b_rptr, DNRC_STATUS_ANS, 10u, &ds) == DNRC_DEC_OK && ds.status == 0u && ds.on == 1u && ds.ip == NP_IP(10, 0, 0, 77) && ds.mask == NP_IP(255, 255, 255, 0) && ds.gateway == NP_IP(10, 0, 0, 1)
                       && ds.dns0 == NP_IP(10, 0, 0, 53) && ds.mtu == 1500u && ds.mac[0] == 0x02 && ds.mac[5] == 0x53 && (ds.flags & NS_IFF_UP) && !(ds.flags & NS_IFF_DHCP), "the client decoder reads STATUS_GET field by field (typed address)"); }
    memcpy(w, g_last->b_rptr, 0);
    CHECK(W(3) == 1u, "on = 1");
    CHECK((W(4) & NS_IFF_UP) != 0u && (W(4) & NS_IFF_LINK) != 0u && (W(4) & NS_IFF_DHCP) == 0u, "flags: up, link, not DHCP");
    CHECK(W(7) == NP_IP(10, 0, 0, 77) && W(8) == NP_IP(255, 255, 255, 0) && W(9) == NP_IP(10, 0, 0, 1) && W(10) == NP_IP(10, 0, 0, 53) && W(11) == 0u, "the typed numbers are what the stack holds");
    CHECK(W(5) == 0u && W(6) == 0u, "no DHCP state, no lease");
    CHECK(dsend(d, D_setaddr(11, 0, 0, 0, 0, 0, 0)) == 0 && expect_ans(d, OTM_DNR_SET_ADDR, 11, OTM_DNS_BADSTATE, 12, 100), "while on: BADSTATE (a change goes through off and on)");
    ms_close(g_ctl); g_ctl = NULL;
    dsvc(300);
    CHECK(dsend(d, D_prim3(OTM_DNR_STATUS_GET, 12, 0)) == 0 && expect_ans(d, OTM_DNR_STATUS_GET, 12, OTM_DNS_OK, DNRC_STATUS_ANS, 100) && W(3) == 0u && W(4) == 0u && W(7) == 0u, "off again: on = 0, everything else 0");
    CHECK(dsend(d, D_setaddr(13, 0, 0, 0, 0, 0, 0)) == 0 && expect_ans(d, OTM_DNR_SET_ADDR, 13, OTM_DNS_OK, 12, 100), "back to automatic while off: OK");
    ms_close(d);
    dnr_end("test 49");
}

/* ---- test 50: after SET_ADDR mode 0 (or no SET_ADDR) a switch-on asks DHCP as before; STATUS_GET shows the DHCP state on the way ---- */
static void test50_status(void)
{
    mstream *d;
    int saw_state = 0, saw_bound = 0, k;
    printf("test 50: STATUS_GET follows a DHCP start (states on the way, then bound with the lease), exact lengths only\n");
    dnr_begin();
    d = ms_open(OTM_KIND_DNR);
    CHECK(dsend(d, D_prim3(OTM_DNR_STATUS_GET, 1, 0)) == 0 && expect_ans(d, OTM_DNR_STATUS_GET, 1, OTM_DNS_OK, DNRC_STATUS_ANS, 100) && W(3) == 0u, "off: OK, on = 0");
    { uint32_t lg[4] = { OTM_DNR_STATUS_GET, 2, 0, 0 };
      CHECK(dsend(d, D_words(lg, 4)) == 0 && expect_ans(d, OTM_DNR_STATUS_GET, 2, OTM_DNS_NOTSUPPORTED, 12, 100), "16 bytes: NOTSUPPORTED"); }
    dnr_link(300);
    for (k = 0; k < 60; k++) {
        if (dsend(d, D_prim3(OTM_DNR_STATUS_GET, 100u + (unsigned)k, 0)) == 0 && dnr_wait(d, 100) == DNRC_STATUS_ANS) {
            if (W(5) != 0u && (W(4) & NS_IFF_UP) == 0u) saw_state = 1;
            if (W(5) == NS_DHCP_BOUND && (W(4) & NS_IFF_UP) != 0u && W(7) == NP_IP(10, 0, 0, 50)) { saw_bound = 1; break; }
        }
        dsvc(250);
    }
    CHECK(saw_state, "a DHCP state was visible before the address was held");
    CHECK(saw_bound, "BOUND with the address and the up flag");
    CHECK((W(4) & NS_IFF_DHCP) != 0u && (W(4) & NS_IFF_LEASE) != 0u && W(6) > 0u && W(12) == 1500u, "DHCP and lease flags, a lease length, mtu 1500");
    CHECK(W(13) == 0x02000000u && W(14) == 0x00530000u, "mac words as in IFACE_GET");
    ms_close(d);
    dnr_end("test 50");
}

/* ---- test 51: IFACE_DOWN releases the lease while the lower streams are still linked, once; then closing the control stream sends no second release ---- */
static void test51_ifdown(void)
{
    mstream *d;
    printf("test 51: IFACE_DOWN: the DHCPRELEASE leaves before the answer, a second call sends nothing, off gives NETDOWN\n");
    dnr_begin();
    d = ms_open(OTM_KIND_DNR);
    CHECK(dsend(d, D_prim3(OTM_DNR_IFACE_DOWN, 1, 1)) == 0 && expect_ans(d, OTM_DNR_IFACE_DOWN, 1, OTM_DNS_NETDOWN, 12, 100), "off: NETDOWN");
    dnr_link(15000);
    CHECK(DP.n_dhcp[3] >= 1 && DP.n_dhcp[7] == 0, "the lease is held, no release yet");
    CHECK(dsend(d, D_prim3(OTM_DNR_IFACE_DOWN, 2, 2)) == 0 && expect_ans(d, OTM_DNR_IFACE_DOWN, 2, OTM_DNS_BADARG, 12, 100) && DP.n_dhcp[7] == 0, "release word 2: BADARG, nothing sent");
    done_msg();
    CHECK(dsend(d, D_prim3(OTM_DNR_IFACE_DOWN, 3, 1)) == 0 && g_have_net && (g_last = ms_recv(d)) != NULL && (unsigned)(g_last->b_wptr - g_last->b_rptr) == 12u && W(2) == OTM_DNS_OK, "IFACE_DOWN: OK, the answer is there at once");
    dsvc(100);
    { uint32_t st = 99; CHECK(dec_simple(DNRC_IFACE_DOWN, 3, &st) == DNRC_DEC_OK && st == 0u, "the client decoder reads the IFACE_DOWN answer"); }
    CHECK(DP.n_dhcp[7] == 1, "the peer has seen exactly one DHCPRELEASE");
    CHECK(dsend(d, D_prim3(OTM_DNR_IFACE_DOWN, 4, 1)) == 0 && expect_ans(d, OTM_DNR_IFACE_DOWN, 4, OTM_DNS_OK, 12, 100), "second call: OK");
    dsvc(500);
    CHECK(DP.n_dhcp[7] == 1, "still one release");
    ms_close(g_ctl); g_ctl = NULL;
    dsvc(500);
    CHECK(DP.n_dhcp[7] == 1, "closing the control stream afterwards sends no second release");
    CHECK(dsend(d, D_prim3(OTM_DNR_IFACE_DOWN, 5, 1)) == 0 && expect_ans(d, OTM_DNR_IFACE_DOWN, 5, OTM_DNS_NETDOWN, 12, 100), "after the close: NETDOWN");
    ms_close(d);
    dnr_end("test 51");
}

/* round 56: DISK_TIMES and ENTROPY_TIMES are honoured only on the stream that owns the live holder state (like SEED_GET / SEED_PUT): a test that plays the holder says so first */
static int claim_holder(mstream *d, uint32_t cookie)
{
    uint32_t w[5]; w[0] = DNRC_HOLDER_STATE; w[1] = cookie; w[2] = DNRC_HS_STARTING; w[3] = 0; w[4] = 0;
    return dsend(d, D_words(w, 5)) == 0 && expect_ans(d, DNRC_HOLDER_STATE, cookie, OTM_DNS_OK, 12, 100);
}

/* ---- test 53: DISK_TIMES hands the holder's measured read DURATIONS (round 35e) to the entropy pool: exact sizes, 1..24 triples, credit only when the smallest of three differences of the durations is >= 0.5 ms ---- */
static void test53_disktimes(void)
{
    mstream *d;
    uint32_t w[3 + 75];
    unsigned k, ev0, cr0, rf0, ev1, cr1, rf1;
    printf("test 53: DISK_TIMES feeds the pool; wrong sizes are refused; durations that are (nearly) equal earn nothing\n");
    fresh();
    otm_test_set_require_on(1);
    d = ms_open(OTM_KIND_DNR);
    CHECK(claim_holder(d, 90), "this stream is the holder (STARTING)");
    net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev0, &cr0, &rf0);
    w[0] = OTM_DNR_DISK_TIMES; w[1] = 1; w[2] = 0;
    CHECK(dsend(d, D_words(w, 3)) == 0 && expect_ans(d, OTM_DNR_DISK_TIMES, 1, OTM_DNS_NOTSUPPORTED, 12, 100), "n = 0: NOTSUPPORTED");
    w[2] = 25;
    for (k = 0; k < 25; k++) { w[3 + 3 * k] = 0; w[4 + 3 * k] = 1000000u * (k + 1); w[5 + 3 * k] = 1; }
    CHECK(dsend(d, D_words(w, 3 + 75)) == 0 && expect_ans(d, OTM_DNR_DISK_TIMES, 1, OTM_DNS_NOTSUPPORTED, 12, 100), "n = 25: NOTSUPPORTED");
    w[2] = 2;
    CHECK(dsend(d, D_words(w, 3 + 5)) == 0 && expect_ans(d, OTM_DNR_DISK_TIMES, 1, OTM_DNS_NOTSUPPORTED, 12, 100), "n = 2 with five words of data: NOTSUPPORTED");
    net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev1, &cr1, &rf1);
    CHECK(ev1 == ev0 && 1, "refused requests change nothing");
    /* 24 reads of a mechanical disk (durations 3..18 ms, uneven): the first three cannot earn; the rule gives 15 of the remaining 21 (host replay of the rule in Python, same numbers) */
    w[2] = 24;
    for (k = 0; k < 24; k++) { w[3 + 3 * k] = 0u; w[4 + 3 * k] = 3000000u + ((k * k * 7919u + k * 131u) % 15u) * 1000000u + (k * 37u % 1000u) * 1000u; w[5 + 3 * k] = 8; }
    CHECK(dsend(d, D_words(w, 3 + 72)) == 0 && expect_ans(d, OTM_DNR_DISK_TIMES, 1, OTM_DNS_OK, 16, 100), "24 triples: OK, 16 bytes");
    { uint32_t st = 99, cr = 0; CHECK(dnrc_dec_disk(g_last->b_rptr, 16u, 1u, &st, &cr) == DNRC_DEC_OK && st == 0u && cr == 15u, "the client decoder reads the DISK_TIMES answer: 15 credited"); }
    net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev1, &cr1, &rf1);
    CHECK(ev1 - ev0 == 24u && W(3) == cr1 && cr1 - cr0 == 15u, "24 events seen; 15 credited (durations of a mechanical disk)");
    CHECK(cr1 - cr0 <= 24u && cr1 < NET_PORT_ENTROPY_READY_BITS, "the disk credit stays at or below its 24 bits, below the 64 that make the pool ready");
    { unsigned c_before = cr1;
      for (k = 0; k < 24; k++) { w[3 + 3 * k] = 0u; w[4 + 3 * k] = 2000000u + (k * k * 31u + k * 7u) % 17u * 1000000u; }      /* varied durations: would earn credit if the pool were asked */
      CHECK(dsend(d, D_words(w, 3 + 72)) == 0 && expect_ans(d, OTM_DNR_DISK_TIMES, 1, OTM_DNS_OK, 16, 100), "a second batch");
      net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev1, &cr1, &rf1);
      CHECK(cr1 == c_before && W(3) == 0u && otm_get_stats()->dnr_disk_uncredited == 24u, "a second call in the same switch-on period: mixed in, credited nothing (24 counted)"); }
    ms_close(d);
    otm_test_set_require_on(0);
    CHECK(leak_check("test 53"), "nothing leaked");
}

/* ---- test 53b (network plan 3b): ENTROPY_TIMES (the TCP/IP Holder passes the time words of driver input events): no answer, only while TCP/IP is on, mixed in under the pool's own rules, a flood costs nothing ---- */
#define OTM_ENT_PRIM ((uint32_t)DNRC_ENTROPY_TIMES)
static void ent_send(mstream *d, unsigned n, uint64_t base_us, uint64_t step_us, unsigned k0)
{
    uint32_t w[3 + 16]; unsigned i;
    w[0] = OTM_ENT_PRIM; w[1] = 0; w[2] = n;
    for (i = 0; i < n; i++) { w[3 + 2 * i] = 5u; w[4 + 2 * i] = 1000u + (k0 + i) * 37u; }
    net_port_host_time_set_us(base_us + step_us * 0);
    (void)dsend(d, D_words(w, 3 + 2 * n));
    (void)step_us;
}
static void test53b_input_events(void)
{
    unsigned ev0, cr0, rf0, ev1, cr1, rf1, k;
    mstream *d;
    printf("test 53b: ENTROPY_TIMES feeds the pool while TCP/IP is on, never answers, is dropped while off, obeys the pool's caps and the 20 ms rule, and a flood is skipped\n");
    dnr_begin();
    d = ms_open(OTM_KIND_DNR);
    CHECK(claim_holder(d, 91), "this stream is the holder (STARTING)");
    net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev0, &cr0, &rf0);
    CHECK(otm_get_stats()->input_events == 0u, "no key ever pressed: nothing counted");
    ent_send(d, 4, 1000000ull, 0, 0);
    CHECK(ms_inbox(d) == 0 && otm_get_stats()->input_events == 0u && otm_get_stats()->input_dropped == 4u, "TCP/IP off: four events dropped, no answer");
    dnr_link(15000);
    net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev1, &cr1, &rf1);
    CHECK(ev1 == ev0 && cr1 == cr0, "starting TCP/IP credits nothing (no key is awaited)");
    for (k = 0; k < 20; k++) { net_port_host_time_set_us(2000000ull + (uint64_t)k * 200000ull + (uint64_t)((k * k * 7u + 3u * k) % 17u) * 9000ull); ent_send(d, 1, 2000000ull + (uint64_t)k * 200000ull + (uint64_t)((k * k * 7u + 3u * k) % 17u) * 9000ull, 0, k); }
    net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev1, &cr1, &rf1);
    CHECK(ms_inbox(d) == 0, "no answer to ENTROPY_TIMES");
    CHECK(otm_get_stats()->input_events == 20u && ev1 - ev0 == 20u, "20 events seen by the pool");
    CHECK(cr1 - cr0 >= 5u && cr1 - cr0 <= 32u, "credited: human-like gaps (56..344 ms, round 35d rule: the smallest of three differences >= 8 ms) earn at least 5 of the 20, never above the input cap of 32 bits");
    { unsigned c1 = cr1, c2;
      for (k = 0; k < 8; k++) { net_port_host_time_set_us(9000000ull + (uint64_t)k * 3000ull); ent_send(d, 8, 9000000ull + (uint64_t)k * 3000ull, 0, k); }       /* 64 events within 24 ms */
      net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev1, &c2, &rf1);
      CHECK(c2 - c1 <= 1u, "64 events 3 ms apart earn at most one bit in all"); }
    { unsigned ev_before; net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev_before, &cr1, &rf1);
      for (k = 0; k < 40; k++) { net_port_host_time_set_us(9100000ull + (uint64_t)k * 1000ull); ent_send(d, 8, 9100000ull + (uint64_t)k * 1000ull, 0, k); }       /* 320 events in 40 ms */
      net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev1, &cr1, &rf1);
      CHECK(ev1 - ev_before <= OTM_ENT_PER_SECOND && otm_get_stats()->input_flooded > 0u, "a flood: at most 64 events a second reach the pool, the rest only counted"); }
    { uint32_t bad[4] = { OTM_ENT_PRIM, 0, 9, 1 }, bad2[3] = { OTM_ENT_PRIM, 0, 0 }; unsigned sh = otm_get_stats()->dnr_short;
      (void)dsend(d, D_words(bad, 4)); (void)dsend(d, D_words(bad2, 3));
      CHECK(otm_get_stats()->dnr_short == sh + 2u && ms_inbox(d) == 0, "n = 9, n = 0 or a wrong length: counted, no answer, nothing mixed"); }
    ms_close(d);
    dnr_end("test 53b");
}

/* ---- test 54: repairs after the review of 948bbbc4: HOLDER_STATE, IFACE_DOWN clears the lease state, NOTSENT, DISK_TIMES applied once ---- */
static void test54_review(void)
{
    mstream *d;
    DnrcStatus ds;
    printf("test 54: HOLDER_STATE is stored and shown; IFACE_DOWN clears the DHCP state; NOTSENT when no release can go\n");
    dnr_begin();
    d = ms_open(OTM_KIND_DNR);
    { uint32_t w[5] = { DNRC_HOLDER_STATE, 1, 5, 0, 0 };
      CHECK(dsend(d, D_words(w, 5)) == 0 && expect_ans(d, DNRC_HOLDER_STATE, 1, OTM_DNS_BADARG, 12, 100), "state 5: BADARG");
      w[2] = 4; w[3] = TC_E_ADDRESS_TEST; w[4] = 7;
      CHECK(dsend(d, D_words(w, 5)) == 0 && expect_ans(d, DNRC_HOLDER_STATE, 1, OTM_DNS_BADARG, 12, 100), "last word not 0: BADARG");
      w[4] = 0;
      CHECK(dsend(d, D_words(w, 5)) == 0 && expect_ans(d, DNRC_HOLDER_STATE, 1, OTM_DNS_OK, 12, 100), "state FAILED with an error: OK");
      { uint32_t sh[4] = { DNRC_HOLDER_STATE, 2, 2, 0 };
        CHECK(dsend(d, D_words(sh, 4)) == 0 && expect_ans(d, DNRC_HOLDER_STATE, 2, OTM_DNS_NOTSUPPORTED, 12, 100), "16 bytes: NOTSUPPORTED"); } }
    CHECK(dsend(d, D_prim3(OTM_DNR_STATUS_GET, 3, 0)) == 0 && expect_ans(d, OTM_DNR_STATUS_GET, 3, OTM_DNS_OK, DNRC_STATUS_ANS, 100), "STATUS_GET while off");
    CHECK(dnrc_dec_status(g_last->b_rptr, DNRC_STATUS_ANS, 3u, &ds) == DNRC_DEC_OK && ds.on == 0u && ds.holder_state == 4u && ds.holder_error == TC_E_ADDRESS_TEST, "the holder's state and error are shown, also while TCP/IP is off");
    dnr_link(15000);
    CHECK(dsend(d, D_prim3(OTM_DNR_STATUS_GET, 5, 0)) == 0 && expect_ans(d, OTM_DNR_STATUS_GET, 5, OTM_DNS_OK, DNRC_STATUS_ANS, 100) && W(5) == NS_DHCP_BOUND, "bound");
    CHECK(dsend(d, D_prim3(OTM_DNR_IFACE_DOWN, 6, 1)) == 0 && expect_ans(d, OTM_DNR_IFACE_DOWN, 6, OTM_DNS_OK, 12, 100), "IFACE_DOWN");
    CHECK(dsend(d, D_prim3(OTM_DNR_STATUS_GET, 7, 0)) == 0 && expect_ans(d, OTM_DNR_STATUS_GET, 7, OTM_DNS_OK, DNRC_STATUS_ANS, 100) && W(5) == 0u && (W(4) & NS_IFF_UP) == 0u, "after IFACE_DOWN: no DHCP state, not up");
    /* a second switch-on: the session starts after the records of the first */
    ms_close(g_ctl); g_ctl = NULL;
    dsvc(300);
    ms_lower_free(DA.low); ms_lower_free(DB.low); g_have_net = 0;
    dnr_link(15000);
    /* NOTSENT: a lower stream is gone while the control stream stays */
    (void)ioc(g_ctl, 0x410Du, DA.low, 61);
    dsvc(300);
    CHECK(dsend(d, D_prim3(OTM_DNR_IFACE_DOWN, 9, 1)) == 0 && expect_ans(d, OTM_DNR_IFACE_DOWN, 9, DNRC_ST_NOTSENT, 12, 100), "one lower stream unlinked: IFACE_DOWN says NOTSENT, not OK");
    { uint32_t st = 99; CHECK(dec_simple(DNRC_IFACE_DOWN, 9, &st) == DNRC_DEC_OK && st == (uint32_t)DNRC_ST_NOTSENT, "the client decoder accepts status 10"); }
    /* DISK_TIMES when the answer block cannot be allocated: the message is retried, its times are applied ONCE */
    { uint32_t w[3 + 6], ev0, cr0, rf0, ev1, cr1, rf1;
      const otm_stats *S = otm_get_stats();
      CHECK(claim_holder(d, 76), "this stream says it is the holder (DISK_TIMES is honoured only from the holder's stream)");
      net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev0, &cr0, &rf0);
      w[0] = DNRC_DISK_TIMES; w[1] = 77; w[2] = 2; w[3] = 5; w[4] = 100000000u; w[5] = 8; w[6] = 5; w[7] = 160000000u; w[8] = 8;
      mock_fail_allocb_in(1);
      CHECK(ms_send(d, D_words(w, 9)) == 0, "DISK_TIMES sent with the next allocb failing");
      mock_run();
      dsvc(300);
      CHECK(expect_ans(d, DNRC_DISK_TIMES, 77, OTM_DNS_OK, DNRC_DISK_ANS, 500), "the retry is answered");
      net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev1, &cr1, &rf1);
      CHECK(ev1 - ev0 == 2u && S->dnr_disk_events % 2u == 0u, "the two times were stirred in once, not twice"); }
    ms_close(d);
    dnr_end("test 54");
}

/* ---- test 55 (round 29): the holder program stops without closing the control stream: TCP/IP goes off by itself (fail closed), the old stream is inert ---- */
static int hs_send(mstream *d, uint32_t cookie, uint32_t state, uint32_t status)
{
    uint32_t w[5]; w[0] = DNRC_HOLDER_STATE; w[1] = cookie; w[2] = state; w[3] = 0; w[4] = 0;
    return dsend(d, D_words(w, 5)) == 0 && expect_ans(d, DNRC_HOLDER_STATE, cookie, status, 12, 100);
}
static int stat_of(mstream *d, uint32_t cookie, DnrcStatus *ds)
{
    return dsend(d, D_prim3(OTM_DNR_STATUS_GET, cookie, 0)) == 0 && expect_ans(d, OTM_DNR_STATUS_GET, cookie, OTM_DNS_OK, DNRC_STATUS_ANS, 100)
        && dnrc_dec_status(g_last->b_rptr, DNRC_STATUS_ANS, cookie, ds) == DNRC_DEC_OK;
}
static void test55_holder_gone(void)
{
    static const uint32_t states[3] = { DNRC_HS_STARTING, DNRC_HS_RUNNING, DNRC_HS_SLEEPING };
    unsigned k;
    mstream *h, *d, *tcp;
    DnrcStatus ds;
    printf("test 55: the holder dies in each state, with an open TCP stream, during DHCP; a late close of the old control stream; two clients; the state from two streams\n");
    for (k = 0; k < 3; k++) {                                          /* A + B: bound lease, one open TCP endpoint, the holder stream closes while the control stream stays open */
        dnr_begin();
        h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
        dnr_link(15000);
        tcp = ms_open(OTM_KIND_TCP);
        CHECK(hs_send(h, 1, states[k], OTM_DNS_OK), "the holder says its state");
        CHECK(stat_of(d, 2, &ds) && ds.on == 1u && ds.holder_state == states[k], "on, the holder's state shown");
        CHECK(DP.n_dhcp[7] == 0, "no release yet");
        ms_close(h);                                                   /* the holder 'is killed': its dnr stream goes, the control stream does NOT */
        dsvc(500);
        CHECK(stat_of(d, 3, &ds) && ds.on == 0u && ds.holder_state == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE, "TCP/IP is OFF by itself; state none, error = helper gone");
        CHECK(DP.n_dhcp[7] == 1, "exactly one DHCPRELEASE reached the peer");
        { mblk_t *m; int err = 0; while ((m = ms_recv(tcp)) != NULL) { if (m->b_datap->db_type == 0x8Au) err = 1; os_freemsg(m); }
          CHECK(err, "the open TCP endpoint got its M_ERROR"); }
        ms_close(tcp);
        CHECK(otm_get_stats()->holder_forced_off == 1u, "counted once");
        ms_close(d);                                                   /* the leaked control stream closes last (dnr_end): it must not switch off or release anything again */
        dnr_end("test 55 A/B");
        CHECK(DP.n_dhcp[7] == 1, "still one release after the late control close");
    }
    /* C: dies during DHCP (no lease yet): off, no crash, no release */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
    dnr_link(150);
    CHECK(hs_send(h, 1, DNRC_HS_STARTING, OTM_DNS_OK), "state starting during DHCP");
    CHECK(DP.n_dhcp[3] == 0 || DP.n_dhcp[7] == 0, "(lease not bound yet or no release)");
    ms_close(h);
    dsvc(300);
    CHECK(stat_of(d, 2, &ds) && ds.on == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE && DP.n_dhcp[7] <= 1u, "off during DHCP, at most one release");
    ms_close(d);
    dnr_end("test 55 C");
    /* D: a second holder is up when the old control stream closes late: the second one's stack stays on */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
    dnr_link(15000);
    CHECK(hs_send(h, 1, DNRC_HS_RUNNING, OTM_DNS_OK), "first holder running");
    { mstream *old = g_ctl, *ctl2, *h2;
      ms_close(h); dsvc(300);
      CHECK(stat_of(d, 2, &ds) && ds.on == 0u, "forced off");
      CHECK(ioc(old, 0x4F01u, NULL, 0) != 0, "the orphan control stream cannot switch TCP/IP on again");
      ctl2 = ms_open(OTM_KIND_RAWIP); h2 = ms_open(OTM_KIND_DNR);
      CHECK(ioc(ctl2, 0x4F01u, NULL, 0) == 0, "the second holder's control stream claims the stack");
      CHECK(hs_send(h2, 5, DNRC_HS_STARTING, OTM_DNS_OK) && hs_send(h2, 6, DNRC_HS_RUNNING, OTM_DNS_OK), "second holder: starting, running");
      ms_close(old); g_ctl = ctl2; dsvc(300);                          /* the late close of the old stream */
      CHECK(stat_of(d, 7, &ds) && ds.on == 1u && ds.holder_state == (uint32_t)DNRC_HS_RUNNING && ds.holder_error == 0u, "the late close left the second holder's stack alone");
      CHECK(otm_get_stats()->holder_forced_off == 1u, "no second forced off");
      ms_close(h2); dsvc(300);
      CHECK(stat_of(d, 8, &ds) && ds.on == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE, "and when the second holder dies, it goes off too"); }
    ms_close(d);
    dnr_end("test 55 D");
    /* E + F: two clients; a non-holder closing changes nothing; a second stream may not speak for a live holder */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
    dnr_link(15000);
    CHECK(hs_send(h, 1, DNRC_HS_RUNNING, OTM_DNS_OK), "holder running");
    CHECK(hs_send(d, 2, DNRC_HS_STARTING, DNRC_ST_BADSTATE), "a second stream setting a state while a holder lives: BADSTATE");
    CHECK(hs_send(d, 3, DNRC_HS_NONE, DNRC_ST_BADSTATE), "and 'none' from it too");
    CHECK(stat_of(d, 4, &ds) && ds.holder_state == (uint32_t)DNRC_HS_RUNNING && ds.on == 1u, "state unchanged");
    ms_close(d); dsvc(300);
    d = ms_open(OTM_KIND_DNR);
    CHECK(stat_of(d, 5, &ds) && ds.on == 1u && ds.holder_state == (uint32_t)DNRC_HS_RUNNING && ds.holder_error == 0u, "a non-holder client closed: nothing happened");
    CHECK(hs_send(h, 6, DNRC_HS_NONE, OTM_DNS_OK), "the holder says none while its control stream is still open: the module switches off (round 29c, A)");
    CHECK(hs_send(d, 7, DNRC_HS_STARTING, OTM_DNS_OK), "now another stream may say starting");
    ms_close(h); dsvc(300);                                            /* the old holder stream closes: it is not the owner any more */
    CHECK(stat_of(d, 8, &ds) && ds.on == 0u && ds.holder_state == (uint32_t)DNRC_HS_STARTING, "the old holder's close does nothing now");
    ms_close(d);                                                       /* the new owner closes while starting: nothing was on, nothing to switch off */
    dsvc(500);
    CHECK(otm_get_stats()->holder_forced_off == 1u && g_have_net, "(only the first one switched off)");
    dnr_end("test 55 E/F");
}

/* ---- test 56 (round 29, after the independent review of afce5c66): timer, close order, sticky record, I_UNLINK of the orphan, DHCP states ---- */
static int hs_send_e(mstream *d, uint32_t cookie, uint32_t state, uint32_t err, uint32_t status)
{
    uint32_t w[5]; w[0] = DNRC_HOLDER_STATE; w[1] = cookie; w[2] = state; w[3] = err; w[4] = 0;
    return dsend(d, D_words(w, 5)) == 0 && expect_ans(d, DNRC_HOLDER_STATE, cookie, status, 12, 100);
}
static void head_close(mstream *ctl, int32_t i1, int32_t i2)       /* what the stream head does: I_UNLINK both lower streams, then close the control stream */
{
    (void)ioc(ctl, 0x410Du, NULL, i1); dsvc(100);
    (void)ioc(ctl, 0x410Du, NULL, i2); dsvc(100);
    ms_close(ctl); dsvc(300);
}
static void test56_review(void)
{
    static const uint32_t states[3] = { DNRC_HS_STARTING, DNRC_HS_RUNNING, DNRC_HS_SLEEPING };
    unsigned k;
    mstream *h, *d;
    DnrcStatus ds;
    printf("test 56: review of afce5c66: ticks after the orphan's late close, both close orders, sticky record, I_UNLINK on the orphan, DHCP states\n");
    /* 1 + 4: holder 2 has linked lower streams; the orphan gets I_UNLINK (must be acknowledged) and closes late; the tick source must keep running (DHCP retries) */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
    dnr_link(15000);
    CHECK(hs_send_e(h, 1, DNRC_HS_RUNNING, 0, OTM_DNS_OK), "holder 1 running");
    { mstream *old = g_ctl, *ctl2, *h2; tdriver X, Y; unsigned d0; uint32_t t0, t1;
      ms_close(h); dsvc(300);
      CHECK(stat_of(d, 2, &ds) && ds.on == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE, "forced off");
      DP.dhcp_mode = NPD_SILENT;                                       /* holder 2 gets no DHCP answer: only the tick source can make it ask again */
      ctl2 = ms_open(OTM_KIND_RAWIP); h2 = ms_open(OTM_KIND_DNR);
      drv_new(&X, 0x53); drv_new(&Y, 0x53);
      CHECK(ioc(ctl2, 0x410Cu, X.low, 71) == 0 && ioc(ctl2, 0x410Cu, Y.low, 72) == 0, "holder 2 links its lower streams");
      CHECK(hs_send_e(h2, 5, DNRC_HS_STARTING, 0, OTM_DNS_OK), "holder 2 starting");
      svc(&X, &Y, 300);
      d0 = DP.n_dhcp[1]; t0 = otm_get_stats()->ticks;
      CHECK(ioc(old, 0x410Du, NULL, 61) == 0 && ioc(old, 0x410Du, NULL, 62) == 0, "the orphan acknowledges the stream head's I_UNLINK (finding 4)");
      ms_close(old); g_ctl = ctl2;
      svc(&X, &Y, 30000);
      t1 = otm_get_stats()->ticks;
      CHECK(t1 - t0 >= 100u, "the tick source still runs after the orphan's late close (finding 1)");
      CHECK(DP.n_dhcp[1] > d0, "DHCP asks again: the retry timers fire in the new session (finding 1)");
      CHECK(stat_of(d, 6, &ds) && ds.on == 1u && ds.holder_state == (uint32_t)DNRC_HS_STARTING, "holder 2's stack is on");
      ms_close(h2); svc(&X, &Y, 300);
      CHECK(stat_of(d, 7, &ds) && ds.on == 0u, "holder 2 dies: off again");
      ms_lower_free(X.low); ms_lower_free(Y.low); }
    ms_close(d);
    dnr_end("test 56 timer");
    /* 2: both close orders in every live state */
    for (k = 0; k < 3; k++) {
        /* (a) the control stream closes first, nobody said why: the holder is gone -> off, helper-gone recorded */
        dnr_begin();
        h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
        dnr_link(15000);
        CHECK(hs_send_e(h, 1, states[k], 0, OTM_DNS_OK), "state set");
        head_close(g_ctl, 61, 62); g_ctl = NULL;
        CHECK(stat_of(d, 2, &ds) && ds.on == 0u && ds.holder_state == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE, "control closed first, unannounced: helper-gone is recorded (finding 2)");
        CHECK(DP.n_dhcp[7] == 1u, "one release");
        ms_close(h); dsvc(100);
        CHECK(stat_of(d, 3, &ds) && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE, "the dnr close afterwards changes nothing");
        ms_close(d);
        dnr_end("test 56 order a");
        /* (b) announced: a normal close of the control stream is not a death */
        dnr_begin();
        h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
        dnr_link(15000);
        CHECK(hs_send_e(h, 1, states[k], 0, OTM_DNS_OK), "state set");
        CHECK(hs_send_e(d, 2, 0, DNRC_HE_CLOSING, DNRC_ST_BADSTATE), "a non-owner cannot announce the close");
        CHECK(hs_send_e(h, 3, 0, DNRC_HE_CLOSING, OTM_DNS_OK), "the owner announces the close");
        CHECK(stat_of(d, 4, &ds) && ds.holder_state == states[k] && ds.on == 1u, "the announcement changes nothing visible");
        head_close(g_ctl, 61, 62); g_ctl = NULL;
        CHECK(stat_of(d, 5, &ds) && ds.on == 0u && ds.holder_error == 0u && ds.holder_state == (states[k] == (uint32_t)DNRC_HS_SLEEPING ? (uint32_t)DNRC_HS_SLEEPING : 0u), "announced close: no helper-gone; state as before (sleeping stays)");
        CHECK(DP.n_dhcp[7] == 1u, "one release");
        ms_close(h); dsvc(100);
        CHECK(stat_of(d, 6, &ds) && ds.holder_error == 0u && ds.holder_state == 0u && otm_get_stats()->holder_forced_off == 0u, "the holder leaves after a normal close: nothing recorded");
        ms_close(d);
        dnr_end("test 56 order b");
    }
    /* 3: the record is sticky until the next holder says it wrote the line */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
    dnr_link(15000);
    CHECK(hs_send_e(h, 1, DNRC_HS_RUNNING, 0, OTM_DNS_OK), "running");
    ms_close(h); dsvc(300);
    h = ms_open(OTM_KIND_DNR);
    CHECK(stat_of(h, 2, &ds) && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE, "the next holder sees helper-gone");
    CHECK(hs_send_e(h, 3, DNRC_HS_STARTING, 0, OTM_DNS_OK) && hs_send_e(h, 4, DNRC_HS_NONE, 0, OTM_DNS_OK), "it starts and stops again without writing the line (settings off, or the disk refused)");
    CHECK(stat_of(d, 5, &ds) && ds.holder_state == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE, "the record is still there (finding 3)");
    CHECK(hs_send_e(d, 6, 0, DNRC_HE_ACK_GONE, DNRC_ST_BADSTATE), "an acknowledgement from a client that is not the live owner is refused");
    CHECK(stat_of(d, 7, &ds) && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE, "and changes nothing");
    CHECK(hs_send_e(h, 8, DNRC_HS_STARTING, 0, OTM_DNS_OK) && hs_send_e(h, 9, 0, DNRC_HE_ACK_GONE, OTM_DNS_OK), "the live owner acknowledges: the line is written");
    CHECK(hs_send_e(h, 10, DNRC_HS_NONE, 0, OTM_DNS_OK) && stat_of(d, 11, &ds) && ds.holder_error == 0u, "the record is gone");
    ms_close(h); ms_close(d);
    dnr_end("test 56 sticky");
    /* minor: an I_UNLINK waits for its acks when the holder dies: the reply is not dropped */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR);
    dnr_link(15000);
    CHECK(hs_send_e(h, 1, DNRC_HS_RUNNING, 0, OTM_DNS_OK), "running");
    { tlinkblk lb; mblk_t *m; int got = 0;
      lb.l_qtop = ms_wq(g_ctl); lb.l_qbot = ms_wq(DA.low); lb.l_index = 61;
      CHECK(ms_send(g_ctl, M_ioctl(0x410Du, &lb)) == 0, "I_UNLINK sent, the driver does not answer yet");
      mock_run();
      ms_close(h); dsvc(300);
      while ((m = ms_recv(g_ctl)) != NULL) { if (m->b_datap->db_type == OS_M_IOCACK) got = 1; os_freemsg(m); }
      CHECK(got, "the pending I_UNLINK was answered when the module switched off by itself"); }
    dnr_end("test 56 pending unlink");
    /* DHCP states: death in DISCOVER and in REQUEST, exact release counts */
    dnr_begin(); DP.dhcp_mode = NPD_SILENT;
    h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
    dnr_link(1500);
    CHECK(hs_send_e(h, 1, DNRC_HS_STARTING, 0, OTM_DNS_OK) && DP.n_dhcp[1] >= 1u && DP.n_dhcp[3] == 0u, "stack is asking (DISCOVER sent, no offer)");
    ms_close(h); dsvc(500);
    CHECK(stat_of(d, 2, &ds) && ds.on == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE && DP.n_dhcp[7] == 0u, "death in DISCOVER: off, no release (no lease)");
    ms_close(d); dnr_end("test 56 discover");
    dnr_begin(); DP.dhcp_mode = NPD_NO_ACK;
    h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
    dnr_link(3000);
    CHECK(hs_send_e(h, 1, DNRC_HS_STARTING, 0, OTM_DNS_OK) && DP.n_dhcp[3] >= 1u, "stack is requesting (REQUEST sent, no ack)");
    ms_close(h); dsvc(500);
    CHECK(stat_of(d, 2, &ds) && ds.on == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE && DP.n_dhcp[7] == 0u, "death in REQUEST: off, no release (no lease yet)");
    ms_close(d); dnr_end("test 56 request");
}

/* ---- test 57 (round 29c, second review of c6487570): the owner leaves while the control stream is still open; FAILED keeps its reason; orphan I_UNLINK is held ---- */
static void test57_review2(void)
{
    mstream *h, *d;
    DnrcStatus ds;
    printf("test 57: owner reports NONE/FAILED while the control stream is open; the orphan's I_UNLINK waits for the unbind\n");
    /* A1: announce, the close never reaches the module, the holder reports NONE */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
    dnr_link(15000);
    CHECK(hs_send_e(h, 1, DNRC_HS_RUNNING, 0, OTM_DNS_OK) && hs_send_e(h, 2, 0, DNRC_HE_CLOSING, OTM_DNS_OK), "running, close announced");
    CHECK(hs_send_e(h, 3, DNRC_HS_NONE, 0, OTM_DNS_OK), "the holder reports NONE although the control stream is still open");
    dsvc(300);
    CHECK(stat_of(d, 4, &ds) && ds.on == 0u && ds.holder_state == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE, "TCP/IP is off (no network without a holder) and the helper-gone record is kept (A)");
    CHECK(DP.n_dhcp[7] == 1u, "one release");
    ms_close(h); ms_close(d);
    dnr_end("test 57 A1");
    /* A1b + B: FAILED with a reason while the control stream is open: off, the reason is kept */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
    dnr_link(15000);
    CHECK(hs_send_e(h, 1, DNRC_HS_RUNNING, 0, OTM_DNS_OK), "running");
    { uint32_t w[5]; w[0] = DNRC_HOLDER_STATE; w[1] = 2; w[2] = DNRC_HS_FAILED; w[3] = 7; w[4] = 0;
      CHECK(dsend(h, D_words(w, 5)) == 0 && expect_ans(h, DNRC_HOLDER_STATE, 2, OTM_DNS_OK, 12, 100), "FAILED, reason 7"); }
    dsvc(300);
    CHECK(stat_of(d, 3, &ds) && ds.on == 0u && ds.holder_state == (uint32_t)DNRC_HS_FAILED && ds.holder_error == 7u, "off; the reason 7 is shown, not replaced by helper-gone (B)");
    ms_close(h); ms_close(d);
    dnr_end("test 57 B");
    /* B alone: a record is kept, the next holder fails with a reason: the reason is shown, the record waits */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
    dnr_link(15000);
    CHECK(hs_send_e(h, 1, DNRC_HS_RUNNING, 0, OTM_DNS_OK), "running");
    ms_close(h); dsvc(300);
    h = ms_open(OTM_KIND_DNR);
    CHECK(hs_send_e(h, 2, DNRC_HS_FAILED, 9, OTM_DNS_OK) && stat_of(d, 3, &ds) && ds.holder_state == (uint32_t)DNRC_HS_FAILED && ds.holder_error == 9u, "FAILED keeps its own reason (B)");
    CHECK(hs_send_e(h, 4, DNRC_HS_NONE, 0, OTM_DNS_OK) && stat_of(d, 5, &ds) && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE, "and the record is still there afterwards");
    ms_close(h); ms_close(d);
    dnr_end("test 57 B alone");
    /* A2: announced, then the holder's own stream closes with the control stream still open */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
    dnr_link(15000);
    CHECK(hs_send_e(h, 1, DNRC_HS_RUNNING, 0, OTM_DNS_OK) && hs_send_e(h, 2, 0, DNRC_HE_CLOSING, OTM_DNS_OK), "running, close announced");
    ms_close(h); dsvc(300);
    CHECK(stat_of(d, 3, &ds) && ds.on == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE, "announced but never closed: off when the holder's stream goes");
    ms_close(d);
    dnr_end("test 57 A2");
    /* C: the orphan's I_UNLINK is answered only when the unbind is done (acked or bounded), once */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR);
    dnr_link(15000);
    CHECK(hs_send_e(h, 1, DNRC_HS_RUNNING, 0, OTM_DNS_OK), "running");
    ms_close(h);                                                       /* off now; the drivers have not answered the UNBINDs yet */
    { tlinkblk lb; mblk_t *m; unsigned n = 0, k;
      lb.l_qtop = ms_wq(g_ctl); lb.l_qbot = ms_wq(DA.low); lb.l_index = 61;
      CHECK(ms_send(g_ctl, M_ioctl(0x410Du, &lb)) == 0, "I_UNLINK on the orphan");
      mock_run();
      while ((m = ms_recv(g_ctl)) != NULL) { if (m->b_datap->db_type == OS_M_IOCACK) n++; os_freemsg(m); }
      CHECK(n == 0u, "not answered while the driver has not acked the unbind (C)");
      dsvc(600);
      for (k = 0; k < 20; k++) { while ((m = ms_recv(g_ctl)) != NULL) { if (m->b_datap->db_type == OS_M_IOCACK) n++; os_freemsg(m); } dsvc(500); }
      CHECK(n == 1u, "answered exactly once after the ack"); }
    dnr_end("test 57 C");
}

/* ---- test 58 (round 35f): SEED_GET / SEED_PUT on a dnr stream: only the live holder, full-size answers, credit once per period, the bytes never come back ---- */
static int seed_put_req(mstream *d, uint32_t cookie, uint32_t rw, uint32_t tok, const uint8_t *seed)
{
    uint32_t w[12]; w[0] = DNRC_SEED_PUT; w[1] = cookie; w[2] = rw; w[3] = tok; memcpy(&w[4], seed, 32);
    return dsend(d, D_words(w, 12)) == 0;
}
static void test58_seed(void)
{
    mstream *h, *o;
    uint8_t seed[32], got[32], zero[32];
    uint32_t st = 99, cr = 99, w3[3];
    unsigned c0;
    printf("test 58: SEED_GET / SEED_PUT: only the live holder; full-size answers; credit once per switch-on period; wrong sizes refused\n");
    memset(zero, 0, sizeof zero);
    dnr_begin();
    h = ms_open(OTM_KIND_DNR); o = ms_open(OTM_KIND_DNR);
    w3[0] = DNRC_SEED_GET; w3[1] = 1; w3[2] = 0;
    CHECK(dsend(h, D_words(w3, 3)) == 0 && expect_ans(h, DNRC_SEED_GET, 1, OTM_DNS_BADSTATE, DNRC_SEED_GET_ANS, 100), "no holder yet: SEED_GET is refused (BADSTATE), full-size answer");
    CHECK(dnrc_dec_seed_get(g_last->b_rptr, DNRC_SEED_GET_ANS, 1u, &st, got) == DNRC_DEC_OK && st == OTM_DNS_BADSTATE, "the client decoder reads the refusal");
    CHECK(seed_put_req(h, 2, 1, 1, zero) && expect_ans(h, DNRC_SEED_PUT, 2, OTM_DNS_BADSTATE, DNRC_SEED_PUT_ANS, 100), "no holder yet: SEED_PUT refused");
    CHECK(hs_send(h, 3, DNRC_HS_STARTING, OTM_DNS_OK), "this stream says it is the holder, starting");
    w3[1] = 4;
    CHECK(dsend(o, D_words(w3, 3)) == 0 && expect_ans(o, DNRC_SEED_GET, 4, OTM_DNS_BADSTATE, DNRC_SEED_GET_ANS, 100), "another program's stream: SEED_GET refused");
    CHECK(seed_put_req(o, 5, 1, 1, zero) && expect_ans(o, DNRC_SEED_PUT, 5, OTM_DNS_BADSTATE, DNRC_SEED_PUT_ANS, 100), "another program's stream: SEED_PUT refused");
    /* sizes */
    { uint32_t sh[4] = { DNRC_SEED_GET, 6, 0, 0 };
      CHECK(dsend(h, D_words(sh, 4)) == 0 && expect_ans(h, DNRC_SEED_GET, 6, OTM_DNS_NOTSUPPORTED, 12, 100), "SEED_GET with 16 bytes: NOTSUPPORTED"); }
    { uint32_t sh[11] = { DNRC_SEED_PUT, 7, 1, 1 };
      CHECK(dsend(h, D_words(sh, 11)) == 0 && expect_ans(h, DNRC_SEED_PUT, 7, OTM_DNS_NOTSUPPORTED, 12, 100), "SEED_PUT with 44 bytes: NOTSUPPORTED"); }
    /* GET */
    net_port_rand_reset(); net_port_entropy_mix_credit("live", 4, 20u);
    w3[1] = 8;
    CHECK(dsend(h, D_words(w3, 3)) == 0 && expect_ans(h, DNRC_SEED_GET, 8, OTM_DNS_OK, DNRC_SEED_GET_ANS, 100), "the holder: SEED_GET answered, 44 bytes");
    CHECK(dnrc_dec_seed_get(g_last->b_rptr, DNRC_SEED_GET_ANS, 8u, &st, seed) == DNRC_DEC_OK && st == 0u && memcmp(seed, zero, 32) != 0 && seed[24] == 20u && seed[25] == 0 && seed[26] == 0 && seed[27] == 0, "32 bytes: random part, credit byte 20, three zeros, tag");
    /* PUT: credit once */
    net_port_rand_reset(); c0 = net_port_entropy_credit();
    CHECK(seed_put_req(h, 9, 1, 1, seed) && expect_ans(h, DNRC_SEED_PUT, 9, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100), "SEED_PUT answered, 16 bytes");
    CHECK(dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 9u, &st, &cr) == DNRC_DEC_OK && st == 0u && cr == 20u && net_port_entropy_credit() == c0 + 20u, "credited exactly the file's claim (20)");
    CHECK(seed_put_req(h, 10, 1, 1, seed) && expect_ans(h, DNRC_SEED_PUT, 10, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100), "a second PUT in the same period: answered");
    CHECK(dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 10u, &st, &cr) == DNRC_DEC_OK && cr == 0u && net_port_entropy_credit() == c0 + 20u, "...and credited 0: once per period");
    { const uint8_t *a = g_last->b_rptr; size_t i, n = (size_t)(g_last->b_wptr - g_last->b_rptr), hit = 0; for (i = 0; i + 8 <= n; i++) if (memcmp(a + i, seed, 8) == 0) hit++; CHECK(hit == 0, "the answer does not echo the seed bytes"); }
    /* the first PUT of a period decides: not rewritten (the overwrite failed) = mixed in, credited 0, and a later good one in the same period earns nothing either */
    ms_close(h); ms_close(o); dsvc(100);
    dnr_end("test 58 part 1");
    dnr_begin();
    h = ms_open(OTM_KIND_DNR);
    CHECK(hs_send(h, 11, DNRC_HS_STARTING, OTM_DNS_OK), "a new switch-on period: the holder starts");
    net_port_rand_reset(); c0 = net_port_entropy_credit();
    CHECK(seed_put_req(h, 12, 0, 1, seed) && expect_ans(h, DNRC_SEED_PUT, 12, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100) && dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 12u, &st, &cr) == DNRC_DEC_OK && cr == 0u && net_port_entropy_credit() == c0, "not rewritten: 0 bits");
    CHECK(seed_put_req(h, 13, 1, 1, seed) && expect_ans(h, DNRC_SEED_PUT, 13, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100) && dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 13u, &st, &cr) == DNRC_DEC_OK && cr == 0u, "a later good one in the same period: 0");
    /* the period ends when the control stream closes: the next holder start may be credited again */
    dnr_link(150);                                        /* the stack starts (a new pool: init resets it) */
    c0 = net_port_entropy_credit();
    CHECK(seed_put_req(h, 14, 1, 1, seed) && expect_ans(h, DNRC_SEED_PUT, 14, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100) && dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 14u, &st, &cr) == DNRC_DEC_OK && cr == 20u, "fresh pool after the stack started: the file is credited (20)");
    c0 = net_port_entropy_credit();
    ms_close(h); dsvc(300);
    ms_close(g_ctl); g_ctl = NULL; dsvc(300);
    h = ms_open(OTM_KIND_DNR);
    CHECK(hs_send(h, 14, DNRC_HS_STARTING, OTM_DNS_OK), "after the control stream closed, a new holder starts");                       /* round 36: the pool is NOT reset: it lives on, so the new period earns nothing (once per pool = per boot) */
    CHECK(seed_put_req(h, 15, 1, 1, seed) && expect_ans(h, DNRC_SEED_PUT, 15, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100) && dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 15u, &st, &cr) == DNRC_DEC_OK && cr == 0u && net_port_entropy_credit() == c0, "new period, same pool: credited 0 (once per boot)");
    c0 = net_port_entropy_credit();
    { int rnd; unsigned ok = 1;                         /* 20 more off/on rounds in the same pool: nothing is ever added */
      for (rnd = 0; rnd < 20; rnd++) {
          ms_close(h); dsvc(100); if (g_ctl != NULL) { ms_close(g_ctl); g_ctl = NULL; } dsvc(300);
          h = ms_open(OTM_KIND_DNR); if (!hs_send(h, 100 + 2 * (uint32_t)rnd, DNRC_HS_STARTING, OTM_DNS_OK)) { ok = 0; break; }
          if (!(seed_put_req(h, 101 + 2 * (uint32_t)rnd, 1, 1, seed) && expect_ans(h, DNRC_SEED_PUT, 101 + 2 * (uint32_t)rnd, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100) && dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 101u + 2u * (uint32_t)rnd, &st, &cr) == DNRC_DEC_OK && cr == 0u && net_port_entropy_credit() == c0)) { ok = 0; break; }
      }
      CHECK(ok, "20 off/on rounds in one boot: every PUT credits 0 and the pool's credit stays the same"); }
    net_port_rand_reset(); c0 = net_port_entropy_credit();   /* a real restart: the pool starts empty */
    ms_close(h); dsvc(100);
    h = ms_open(OTM_KIND_DNR);
    CHECK(hs_send(h, 300, DNRC_HS_STARTING, OTM_DNS_OK), "after a restart the holder starts");
    CHECK(seed_put_req(h, 301, 1, 1, seed) && expect_ans(h, DNRC_SEED_PUT, 301, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100) && dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 301u, &st, &cr) == DNRC_DEC_OK && cr == 20u && net_port_entropy_credit() == c0 + 20u, "restart: credited again (20), once");
    /* a GET answered from a retry after an allocation failure: no harm */
    w3[1] = 16; mock_fail_allocb_in(1);
    CHECK(dsend(h, D_words(w3, 3)) == 0, "SEED_GET sent with the next allocb failing");
    mock_run(); dsvc(300);
    CHECK(expect_ans(h, DNRC_SEED_GET, 16, OTM_DNS_OK, DNRC_SEED_GET_ANS, 500), "the retry is answered");
    ms_close(h);
    dnr_end("test 58");
}


/* ---- test 59 (round 36b): the REAL order of a start: the holder hands in DISK_TIMES, SEED_GET, SEED_PUT, and only then the first raw stream opens (ensure_ns).  Nothing the holder gave may be wiped by that open;
 * the total never falls; a kill + restart of the holder in the same fragment earns nothing again; an unload + reload (a new pool) credits again ---- */
static unsigned t59_u0;
static unsigned t59_disk(mstream *h, uint32_t cookie)
{
    uint32_t w[3 + 72], st = 99, cr = 0; unsigned k;
    w[0] = DNRC_DISK_TIMES; w[1] = cookie; w[2] = 24;
    for (k = 0; k < 24; k++) { w[3 + 3 * k] = 0u; w[4 + 3 * k] = 3000000u + ((k * k * 7919u + k * 131u) % 15u) * 1000000u + (k * 37u % 1000u) * 1000u; w[5 + 3 * k] = 8; }
    if (!(dsend(h, D_words(w, 3 + 72)) == 0 && expect_ans(h, DNRC_DISK_TIMES, cookie, OTM_DNS_OK, 16, 100) && dnrc_dec_disk(g_last->b_rptr, 16u, cookie, &st, &cr) == DNRC_DEC_OK && st == 0u)) return 9999u;
    return cr;
}
static void test59_real_order(void)
{
    mstream *h, *raw; uint8_t file[32], cur[32]; uint32_t st = 0, cr = 0, w3[3] = { DNRC_SEED_GET, 0, 0 };
    unsigned c0, c1, c2, disk_cr, seed_cr, round;
    printf("test 59: real order of a start: DISK_TIMES, SEED_GET, SEED_PUT, then the first raw open keeps everything; kill + restart; unload + reload\n");
    /* the file an earlier boot left: made by a pool that held 40 bits */
    net_port_rand_reset(); net_port_entropy_mix_credit("earlier", 7, 40u); net_port_seed_export(file);
    dnr_begin();                                                    /* fresh(): the fragment is new, the pool is empty */
    h = ms_open(OTM_KIND_DNR);
    CHECK(hs_send(h, 1, DNRC_HS_STARTING, OTM_DNS_OK), "the holder starts");
    disk_cr = t59_disk(h, 2);
    CHECK(disk_cr > 0u && disk_cr <= 24u, "DISK_TIMES: the credit of this call, 1..24");
    w3[1] = 3;
    CHECK(dsend(h, D_words(w3, 3)) == 0 && expect_ans(h, DNRC_SEED_GET, 3, OTM_DNS_OK, DNRC_SEED_GET_ANS, 100) && dnrc_dec_seed_get(g_last->b_rptr, DNRC_SEED_GET_ANS, 3u, &st, cur) == DNRC_DEC_OK, "SEED_GET (the new file's bytes)");
    CHECK(seed_put_req(h, 4, 1, 1, file) && expect_ans(h, DNRC_SEED_PUT, 4, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100) && dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 4u, &st, &cr) == DNRC_DEC_OK, "SEED_PUT (the old file)");
    seed_cr = cr;
    CHECK(seed_cr > 0u && seed_cr <= 32u, "the old file is credited 1..32");
    c0 = net_port_entropy_credit();
    CHECK(c0 >= disk_cr + seed_cr, "before the first raw open the pool holds at least the disk and the seed credit");
    { unsigned u0 = net_port_rand_unready_draws(); (void)u0; t59_u0 = u0; }
    raw = ms_open(OTM_KIND_RAWIP); g_ctl = raw;                      /* the first I_LINK below runs ensure_ns (ns_create) */
    drv_new(&DA, 0x53); drv_new(&DB, 0x53); g_have_net = 1;
    (void)ioc(raw, 0x410Cu, DA.low, 61);
    (void)ioc(raw, 0x410Cu, DB.low, 62);
    sys_restart_timeouts();
    c1 = net_port_entropy_credit();
    CHECK(raw != NULL && c1 >= c0 && c1 >= disk_cr + seed_cr, "after the first raw open (ns_create) the credit is at least disk + seed and has not fallen");
    CHECK(net_port_entropy_credit() >= disk_cr + seed_cr + 8u && net_port_rand_unready_draws() == t59_u0, "the stack was created AFTER the holder's credit was in the pool (disk + seed + the boot seed): the first values drawn by ns_create (ports, sequence numbers, DNS ids) come from that pool, none was drawn unready");
    {   unsigned dk = 0, ev, rf; net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev, &dk, &rf); CHECK(dk == disk_cr, "the disk statistics survived the open (no reset)"); }
    /* kill and restart of the holder in the same fragment: the new holder's start earns nothing again */
    ms_close(h); dsvc(100);
    h = ms_open(OTM_KIND_DNR);
    CHECK(hs_send(h, 11, DNRC_HS_STARTING, OTM_DNS_OK), "a new holder starts (the old one died)");
    CHECK(seed_put_req(h, 12, 1, 1, file) && expect_ans(h, DNRC_SEED_PUT, 12, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100) && dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 12u, &st, &cr) == DNRC_DEC_OK && cr == 0u, "the same file again in this pool: credited 0");
    w3[1] = 13;
    CHECK(dsend(h, D_words(w3, 3)) == 0 && expect_ans(h, DNRC_SEED_GET, 13, OTM_DNS_OK, DNRC_SEED_GET_ANS, 100) && dnrc_dec_seed_get(g_last->b_rptr, DNRC_SEED_GET_ANS, 13u, &st, cur) == DNRC_DEC_OK, "SEED_GET");
    CHECK(seed_put_req(h, 14, 1, 1, cur) && expect_ans(h, DNRC_SEED_PUT, 14, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100) && dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 14u, &st, &cr) == DNRC_DEC_OK && cr == 0u, "the pool's own export handed back: credited 0");
    c2 = net_port_entropy_credit();
    CHECK(c2 >= c1 && c2 <= c1 + 1u, "the total did not fall and did not grow through the restart (+ at most a tick)");
    for (round = 0; round < 20u; round++) {
        ms_close(h); dsvc(50); h = ms_open(OTM_KIND_DNR);
        if (!hs_send(h, 100 + 2 * round, DNRC_HS_STARTING, OTM_DNS_OK) || !(seed_put_req(h, 101 + 2 * round, 1, 1, cur) && expect_ans(h, DNRC_SEED_PUT, 101 + 2 * round, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100) && dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 101u + 2u * round, &st, &cr) == DNRC_DEC_OK && cr == 0u)) break;
    }
    CHECK(round == 20u && net_port_entropy_credit() <= c2 + 20u, "20 more holder restarts: every PUT credits 0 (the total moves only by the ticks)");
    ms_close(h); dsvc(100);
    dnr_end("test 59 part 1");
    /* unload + reload: a new fragment = a new, empty pool: the same file credits again */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR);
    CHECK(hs_send(h, 201, DNRC_HS_STARTING, OTM_DNS_OK), "after a reload the holder starts");
    CHECK(seed_put_req(h, 202, 1, 1, file) && expect_ans(h, DNRC_SEED_PUT, 202, OTM_DNS_OK, DNRC_SEED_PUT_ANS, 100) && dnrc_dec_seed_put(g_last->b_rptr, DNRC_SEED_PUT_ANS, 202u, &st, &cr) == DNRC_DEC_OK && cr == seed_cr, "unload + reload: the file credits again, once");
    ms_close(h); dsvc(100);
    dnr_end("test 59");
}

/* ---- test 60 (round 56): DISK_TIMES and ENTROPY_TIMES only from the stream that owns the live holder state (hs_live && hs_owner == this stream), never from another program.
 * The holder's real order (tcpip_holder.c / th_start): HOLDER_STATE STARTING, DISK_TIMES (control stream NOT yet open), ..., control stream open, HOLDER_STATE RUNNING, ENTROPY_TIMES later on the same stream. ---- */
static int disk_req(mstream *d, uint32_t cookie, uint32_t *st, uint32_t *cr)
{
    uint32_t w[3 + 72]; unsigned k;
    w[0] = DNRC_DISK_TIMES; w[1] = cookie; w[2] = 24;
    for (k = 0; k < 24; k++) { w[3 + 3 * k] = 0u; w[4 + 3 * k] = 3000000u + ((k * k * 7919u + k * 131u) % 15u) * 1000000u + (k * 37u % 1000u) * 1000u; w[5 + 3 * k] = 8; }
    *st = 99; *cr = 0;
    if (dsend(d, D_words(w, 3 + 72)) != 0 || dnr_wait(d, 100) != 16 || !g_last) return 0;
    return dnrc_dec_disk(g_last->b_rptr, 16u, cookie, st, cr) == DNRC_DEC_OK;
}
static void ent_pattern(mstream *d, uint64_t base_us)           /* 20 events with human-like gaps (the pattern of test 53b) */
{
    unsigned k;
    for (k = 0; k < 20; k++) { uint64_t t = base_us + (uint64_t)k * 200000ull + (uint64_t)((k * k * 7u + 3u * k) % 17u) * 9000ull; net_port_host_time_set_us(t); ent_send(d, 1, t, 0, k); }
}
static void test60_owner_check(void)
{
    mstream *h, *o;
    uint32_t st, cr;
    unsigned ev0, cr0, rf0, ev1, cr1, rf1, e0, c0, r0;
    printf("test 60: DISK_TIMES / ENTROPY_TIMES: only the owner of the live holder state earns credit; the holder's own calls (real order) still do\n");
    dnr_begin();
    h = ms_open(OTM_KIND_DNR); o = ms_open(OTM_KIND_DNR);
    net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev0, &cr0, &rf0);
    /* no holder at all: a program that sends times with the right size */
    CHECK(disk_req(o, 1, &st, &cr) && st == OTM_DNS_BADSTATE && cr == 0u, "no holder: DISK_TIMES from a program is refused (BADSTATE), credit 0");
    net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev1, &cr1, &rf1);
    CHECK(ev1 == ev0 && cr1 == cr0 && otm_get_stats()->dnr_disk_events == 0u, "...and no time reached the pool");
    /* the holder starts: its stream owns the state; the other program still earns nothing, and cannot use up the holder's one credit */
    CHECK(hs_send(h, 2, DNRC_HS_STARTING, OTM_DNS_OK), "the holder says STARTING");
    CHECK(disk_req(o, 3, &st, &cr) && st == OTM_DNS_BADSTATE && cr == 0u, "live holder, other stream: DISK_TIMES refused");
    net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev1, &cr1, &rf1);
    CHECK(ev1 == ev0 && cr1 == cr0, "...nothing reached the pool");
    CHECK(disk_req(h, 4, &st, &cr) && st == 0u && cr > 0u && cr <= 24u, "the holder's own DISK_TIMES (control stream not open yet, as in the real order): honoured, credit 1..24");
    net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev1, &cr1, &rf1);
    CHECK(ev1 - ev0 == 24u && cr1 - cr0 == cr, "...24 events, the credit equals the answer");
    CHECK(otm_get_stats()->times_refused == 2u, "two refusals counted");
    /* ENTROPY_TIMES: the control stream opens, the holder says RUNNING; a program sends events: dropped, no answer */
    dnr_link(15000);
    CHECK(hs_send(h, 5, DNRC_HS_RUNNING, OTM_DNS_OK), "the holder says RUNNING");
    net_port_entropy_event_stats(NET_PORT_EV_INPUT, &e0, &c0, &r0);
    ent_pattern(o, 2000000ull);
    net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev1, &cr1, &rf1);
    CHECK(ms_inbox(o) == 0 && ev1 == e0 && cr1 == c0 && otm_get_stats()->input_events == 0u, "ENTROPY_TIMES from another stream: no answer, no event, no credit");
    CHECK(otm_get_stats()->times_refused == 22u, "20 more refusals counted");
    ent_pattern(h, 40000000ull);
    net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev1, &cr1, &rf1);
    CHECK(ev1 - e0 == 20u && cr1 - c0 >= 5u && cr1 - c0 <= 32u, "the holder's own ENTROPY_TIMES (RUNNING, control stream open): 20 events, credit 5..32");
    CHECK(otm_get_stats()->times_refused == 22u, "...none refused");
    /* the holder leaves (NONE): its stream owns nothing any more */
    CHECK(hs_send(h, 6, DNRC_HS_NONE, OTM_DNS_OK), "the holder says NONE");
    net_port_entropy_event_stats(NET_PORT_EV_INPUT, &e0, &c0, &r0);
    ent_pattern(h, 80000000ull);
    net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev1, &cr1, &rf1);
    CHECK(ev1 == e0 && cr1 == c0, "after NONE even the former holder's ENTROPY_TIMES earn nothing");
    CHECK(disk_req(h, 7, &st, &cr) && st == OTM_DNS_BADSTATE && cr == 0u, "...and its DISK_TIMES are refused");
    ms_close(h); ms_close(o);
    dsvc(100);
    dnr_end("test 60");
}

/* ---- test 61: heartbeat timeout for a holder killed without closing its dnr/rawip streams (e.g. DeleteKernelProcess) ---- */
static void test61_holder_heartbeat(void)
{
    mstream *h, *d, *h2;
    DnrcStatus ds;
    printf("test 61: holder heartbeat timeout switches TCP/IP off (fail closed) and records helper gone\n");
    /* 1. Single DNRC_HS_RUNNING (no repeat heartbeat): stays on past 65 s (backward compatibility) */
    dnr_begin();
    h = ms_open(OTM_KIND_DNR); d = ms_open(OTM_KIND_DNR);
    dnr_link(15000);
    CHECK(hs_send_e(h, 1, DNRC_HS_RUNNING, 0, OTM_DNS_OK), "single RUNNING");
    dsvc(65000);
    CHECK(stat_of(d, 2, &ds) && ds.on == 1u && ds.holder_state == (uint32_t)DNRC_HS_RUNNING && otm_get_stats()->holder_forced_off == 0u,
          "single RUNNING stays up without heartbeat");
    /* 2. Repeat DNRC_HS_RUNNING arms heartbeat; keepalives every 12 s keep it up past 72 s */
    CHECK(hs_send_e(h, 3, DNRC_HS_RUNNING, 0, OTM_DNS_OK), "heartbeat armed");
    {
        int i;
        for (i = 0; i < 6; i++) {
            dsvc(12000);
            CHECK(hs_send_e(h, 10u + (uint32_t)i, DNRC_HS_RUNNING, 0, OTM_DNS_OK), "heartbeat refresh");
        }
    }
    CHECK(stat_of(d, 20, &ds) && ds.on == 1u && ds.holder_state == (uint32_t)DNRC_HS_RUNNING && otm_get_stats()->holder_forced_off == 0u,
          "live heartbeats keep TCP/IP up past timeout");
    /* 2b. One-way DNRC_HOLDER_BEAT from owner keeps TCP/IP up past 65 s; wrong owner and bad args are ignored */
    {
        uint32_t bw[3] = { DNRC_HOLDER_BEAT, 0u, 0u };
        uint32_t badw[3] = { DNRC_HOLDER_BEAT, 0u, 1u };
        int i;
        for (i = 0; i < 6; i++) {
            dsvc(12000);
            CHECK(dsend(h, D_words(bw, 3)) == 0, "one-way HOLDER_BEAT sent");
        }
        CHECK(stat_of(d, 200, &ds) && ds.on == 1u && ds.holder_state == (uint32_t)DNRC_HS_RUNNING && otm_get_stats()->holder_forced_off == 0u,
              "one-way HOLDER_BEAT keeps TCP/IP up past timeout");
        /* Wrong owner & bad arg must not refresh the timer */
        dsvc(30000);
        CHECK(dsend(d, D_words(bw, 3)) == 0 && dsend(h, D_words(badw, 3)) == 0, "bad HOLDER_BEATs sent");
        dsvc(31000);
        CHECK(stat_of(d, 202, &ds) && ds.on == 0u && ds.holder_state == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE,
              "wrong-owner and bad-arg HOLDER_BEATs ignored -> timeout fires");
        /* Stale HOLDER_BEAT after fail-closed must also be ignored */
        CHECK(dsend(h, D_words(bw, 3)) == 0, "stale HOLDER_BEAT sent");
        CHECK(stat_of(d, 203, &ds) && ds.on == 0u && ds.holder_state == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE,
              "stale HOLDER_BEAT ignored after fail-closed");
    }
    /* Re-arm fresh holder for step 2c/3 tests */
    {
        mstream *o_ctl = g_ctl, *o_l0 = DA.low, *o_l1 = DB.low;
        dnr_link(15000);
        ms_close(h);
        h = ms_open(OTM_KIND_DNR);
        CHECK(hs_send_e(h, 204, DNRC_HS_STARTING, 0, OTM_DNS_OK) && hs_send_e(h, 205, DNRC_HS_RUNNING, 0, OTM_DNS_OK) &&
              hs_send_e(h, 206, 0, DNRC_HE_ACK_GONE, OTM_DNS_OK) && hs_send_e(h, 207, DNRC_HS_RUNNING, 0, OTM_DNS_OK),
              "fresh holder armed for silence tests");
        ms_close(o_ctl); ms_lower_free(o_l0); ms_lower_free(o_l1);
    }
    /* 2c. Silence of 15 s (past old 12 s, well under 60 s) must NOT false-trigger */
    dsvc(15000);
    CHECK(stat_of(d, 201, &ds) && ds.on == 1u && ds.holder_state == (uint32_t)DNRC_HS_RUNNING && otm_get_stats()->holder_forced_off == 1u,
          "15 s stall does not false-trigger heartbeat timeout");
    /* 3. Silence past 60 s while streams remain open -> fail closed + DHCPRELEASE + helper gone */
    dsvc(46000);
    CHECK(stat_of(d, 21, &ds) && ds.on == 0u && ds.holder_state == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE,
          "silent heartbeating holder: TCP/IP off, helper gone recorded");
    CHECK(otm_get_stats()->holder_forced_off == 2u && DP.n_dhcp[7] == 2u, "forced_off=2 and two DHCPRELEASEs");
    /* 3b. Stale holder resuming with RUNNING after fail-closed (no control stream) must be refused */
    CHECK(hs_send_e(h, 22, DNRC_HS_RUNNING, 0, OTM_DNS_BADSTATE), "stale holder RUNNING refused while gone and ctl=NULL");
    CHECK(stat_of(d, 23, &ds) && ds.on == 0u && ds.holder_state == 0u && ds.holder_error == (uint32_t)DNRC_HE_HELPER_GONE,
          "state remains STOPPED after refused stale RUNNING");
    /* 4. Recovery: a fresh holder starts cleanly while the orphaned old streams remain open */
    {
        mstream *o_ctl = g_ctl, *o_l0 = DA.low, *o_l1 = DB.low;
        dnr_link(15000);
        h2 = ms_open(OTM_KIND_DNR);
        CHECK(hs_send_e(h2, 30, DNRC_HS_STARTING, 0, OTM_DNS_OK) && hs_send_e(h2, 31, DNRC_HS_RUNNING, 0, OTM_DNS_OK) &&
              hs_send_e(h2, 32, 0, DNRC_HE_ACK_GONE, OTM_DNS_OK), "new holder recovers and acks");
        CHECK(stat_of(d, 33, &ds) && ds.on == 1u && ds.holder_state == (uint32_t)DNRC_HS_RUNNING && ds.holder_error == 0u,
              "new holder is up cleanly");
        /* 5. DNRC_HE_CLOSING suppresses heartbeat timeout during normal shutdown */
        CHECK(hs_send_e(h2, 34, DNRC_HS_RUNNING, 0, OTM_DNS_OK) && hs_send_e(h2, 35, 0, DNRC_HE_CLOSING, OTM_DNS_OK),
              "arm heartbeat then announce normal close");
        dsvc(65000);
        CHECK(stat_of(d, 36, &ds) && ds.on == 1u && otm_get_stats()->holder_forced_off == 2u,
              "closing announced suppresses heartbeat timeout");
        ms_close(h); ms_close(h2); ms_close(d);
        ms_close(o_ctl); ms_lower_free(o_l0); ms_lower_free(o_l1);
        dnr_end("test 61");
    }
}

int main(int argc, char **argv)
{
#ifndef OTMOD_BE
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 1 && strcmp(argv[1], "-v") == 0) mock_log_verbose = 1;
#else
    (void)argc; (void)argv;
#endif
    test1_open_info();
    test2_tcp_loopback(0);
    test2_tcp_loopback(1);
    test3_udp();
    test4_errors();
    test6_timer();
    test7_close_order();
    test8_probes();
    test9_rebind();
    test10_bulk();
    test11_many();
    test12_refused();
    test13_abort();
    test14_pending();
#ifndef OTMOD_BE
    test15_openclose();
#endif
    test16_udp();
    test17_abort_flush();
    test18_cfg_names();
    test19_timer_plain_rule();
    test21_ilink();
    test21b_control_kinds();
    test21c_link_reading_b();
    test22_lower_flow();
    test23_off();
    test24_on_loopback();
    test25_lifecycle();
    test26_orders();
    test27_seed_messages();
    test28_release_order();
    test29_dnr_off();
    test30_dnr_iface();
    test31_dnr_lookup();
    test32_dnr_parallel();
    test33_dnr_caps();
    test34_dnr_max_streams();
    test35_dnr_orphan();
    test36_dnr_ctl_close();
    test37_dnr_messages();
    test38_dnr_pressure();
    test39_dnr_entropy();
    test40_dnr_life();
    test41_unlink_ack();
    test42_unlink_delayed();
    test43_unlink_error_ack();
    test44_unlink_never();
    test45_unlink_hangup();
    test46_second_unlink();
    test47_close_while_pending();
    test48_relink();
    test49_setaddr();
    test50_status();
    test51_ifdown();
    test53_disktimes();
    test53b_input_events();
    test54_review();
    test55_holder_gone();
    test56_review();
    test57_review2();
    test58_seed();
    test59_real_order();
    test60_owner_check();
    test61_holder_heartbeat();
#ifndef OTMOD_BE
    test5_pressure();
#endif
    done_msg();
    printf("\n%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
