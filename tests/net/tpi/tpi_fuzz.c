/*
 * tpi_fuzz.c -- randomized driver of the TPI mapping layer against the real host NetStack.  `tpi_fuzz <seed> <iterations>`.
 *
 * Every iteration does one random thing: open / close an endpoint, put a primitive (well formed, with random arguments, or mutated bytes)
 * on an endpoint's write queue, toggle the flow control of the stream head, flush, advance the virtual clock, inject allocation failures,
 * drain what went upstream, restart the NetStack (with or without telling the hub).  After EVERY iteration: tpi_hub_check() == 0, the
 * NetStack has counted no illegal request (bad handle / generation / owner / state / argument, handler error), every upstream message has
 * the shape of a TPI message.  At the end: everything closed, no message block leaked, lwIP heap and pools back to the start values.
 * Violations are counted and the run fails (exit 1); the first ones are printed.
 */
#include "tpi_harness.h"

static uint32_t g_r;
static uint32_t rnd(void) { g_r ^= g_r << 13; g_r ^= g_r >> 17; g_r ^= g_r << 5; return g_r; }
static uint32_t rn(uint32_t n) { return n ? rnd() % n : 0; }
static unsigned g_viol;
#define VIOL(...) do { g_viol++; if (g_viol <= 12) { printf("  VIOLATION @%lu: ", it); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int32_t g_seq_seen[HX_MAXEP];       /* the last T_CONN_IND SEQ_number seen per endpoint */
static unsigned g_ops[16];

static unsigned wq_len(const hep *h) { unsigned n = 0; const tpi_mblk *m; for (m = h->wq_head; m; m = m->b_next) n++; return n; }
static hep *pick_used(void)
{
    unsigned i, n = 0, k;
    for (i = 0; i < HX_MAXEP; i++) if (g_h[i].used) n++;
    if (!n) return NULL;
    k = rn(n);
    for (i = 0; i < HX_MAXEP; i++) if (g_h[i].used && k-- == 0) return &g_h[i];
    return NULL;
}
static uint32_t pick_port(void) { return 9000u + rn(10); }
static uint32_t pick_ip(void) { return (rn(8) == 0) ? 0u : 0x7F000001u; }

static tpi_mblk *rand_prim_any(hep *h);
/* a primitive that is legal in the endpoint's current state most of the time (so that connections really get established and carry data) */
static tpi_mblk *smart_prim(hep *h)
{
    uint8_t buf[2000];
    unsigned i;
    size_t n;
    int st = h->ep.state;
    hep *a = pick_used();
    if (h->ep.dead) return NULL;
    if (h->ep.kind == NS_KIND_UDP) {
        if (st == TS_UNBND) return P_bind(pick_ip(), pick_port(), 0);
        if (st == TS_IDLE) {
            if (rn(30) == 0) return P_unbind();
            n = rn(3) ? 1 + rn(300) : rn(1600);
            for (i = 0; i < n; i++) buf[i] = (uint8_t)(i * 3 + n);
            return P_udata(0x7F000001u, pick_port(), buf, n);
        }
        return P_info();
    }
    switch (st) {
    case TS_UNBND: return P_bind(pick_ip(), pick_port(), (int)rn(4));
    case TS_IDLE:
        if (h->ep.listening) return rn(12) == 0 ? P_unbind() : (rn(2) ? P_info() : P_opt1(TPI_T_CURRENT, TPI_INET_TCP, TPI_TCP_NODELAY, 4, 0, 0));
        return rn(8) == 0 ? P_unbind() : P_conn(0x7F000001u, pick_port());
    case TS_WRES_CIND:
        if (rn(6) == 0) return P_discon(g_seq_seen[h - g_h]);
        return P_conn_res(a ? a->id : 1, g_seq_seen[h - g_h]);
    case TS_DATA_XFER: case TS_WREQ_ORDREL:
        if (rn(60) == 0) return P_discon(-1);
        if (rn(25) == 0) return P_ordrel();
        n = rn(4) ? 1 + rn(1500) : 1 + rn(60000) % 1460;
        for (i = 0; i < n; i++) buf[i] = (uint8_t)(i + n);
        return P_data(buf, n);
    case TS_WIND_ORDREL: return rn(20) == 0 ? P_discon(-1) : P_info();
    case TS_WCON_CREQ: return rn(8) == 0 ? P_discon(-1) : P_info();
    default: return P_info();
    }
}

static tpi_mblk *rand_prim(hep *h)
{
    if (rn(100) < 85) { tpi_mblk *m = smart_prim(h); if (m) return m; }
    return rand_prim_any(h);
}

static tpi_mblk *rand_prim_any(hep *h)
{
    uint8_t buf[2000];
    uint32_t k = rn(40);
    size_t n;
    unsigned i;
    int32_t id;
    switch (k) {
    case 0: case 1: return P_info();
    case 2: case 3: case 4: return P_bind(pick_ip(), rn(4) ? pick_port() : 0, (int)rn(4));
    case 5: return P_bind_noaddr((int)rn(3));
    case 6: case 7: return P_unbind();
    case 8: case 9: case 10: return P_conn(pick_ip() ? pick_ip() : 0x7F000001u, pick_port());
    case 11: case 12: case 13: {
        hep *a = pick_used();
        id = rn(8) == 0 ? (int32_t)rn(40) : (int32_t)(a ? a->id : 1);
        return P_conn_res((uint32_t)id, rn(4) ? g_seq_seen[h - g_h] : (int32_t)rn(6) - 1);
    }
    case 14: case 15: return P_discon(rn(2) ? -1 : g_seq_seen[h - g_h]);
    case 16: case 17: case 18: case 19: case 20: case 21:
        n = 1 + (rn(3) ? rn(200) : rn(2000));
        for (i = 0; i < n; i++) buf[i] = (uint8_t)(i + k);
        return P_data(buf, n);
    case 22: return P_ordrel();
    case 23: return P_exdata("e", 1);
    case 24: case 25: case 26:
        n = rn(3) ? 1 + rn(300) : rn(1600);
        for (i = 0; i < n; i++) buf[i] = (uint8_t)(i * 3);
        return P_udata(0x7F000001u, pick_port(), buf, n);
    case 27: case 28: case 29: {
        static const uint32_t lv[] = { TPI_INET_TCP, TPI_INET_IP, TPI_INET_UDP, TPI_XTI_GENERIC, 0x77 };
        static const uint32_t nm[] = { 1, 2, 3, 4, 8, 0x1001, 0x1002, 0x600, 0x6, 0x7 };
        static const uint32_t fl[] = { TPI_T_NEGOTIATE, TPI_T_CHECK, TPI_T_DEFAULT, TPI_T_CURRENT, 0, 0x55 };
        return P_opt1(fl[rn(6)], lv[rn(5)], nm[rn(10)], rn(3) == 0 ? 8u : (rn(8) == 0 ? 0u : 4u), rn(5), rn(130));
    }
    case 30: return P_flush((uint8_t)rn(4));
    case 31: return P_raw(TPI_M_DATA, NULL, 0, NULL, 0, "raw", 3);
    default: {                                    /* mutated / random bytes */
        n = rn(80);
        for (i = 0; i < n; i++) buf[i] = (uint8_t)rnd();
        if (n >= 4 && rn(4)) { int32_t p = (int32_t)rn(26); memcpy(buf, &p, 4); }
        for (i = 1; i * 4 + 4 <= n; i++) if (rn(2)) { int32_t v = (int32_t)rn(40) - 3; memcpy(buf + 4 * i, &v, 4); }
        return P_raw(rn(10) ? TPI_M_PROTO : (rn(2) ? TPI_M_PCPROTO : TPI_M_DATA), NULL, 0, buf, n, "dd", rn(3) ? 2 : 0);
    }
    }
}

static void drain_check(hep *h, unsigned long it)
{
    tpi_mblk *m;
    int guard = 0;
    while (h->canput && guard++ < 64 && (m = hx_up_pop(h)) != NULL) {
        if (m->db_type == TPI_M_ERROR) { if (tpi_blklen(m) < 1) VIOL("M_ERROR without a code"); }
        else if (m->db_type == TPI_M_FLUSH) { if (tpi_blklen(m) < 1) VIOL("M_FLUSH without flags"); }
        else if (m->db_type == TPI_M_PROTO || m->db_type == TPI_M_PCPROTO) {
            int p = hx_prim_of(m);
            if (tpi_ctllen(m) < 4 || p < T_BIND_ACK || p > T_ADDR_ACK) VIOL("upstream message with a bad primitive %d", p);
            else {
                if (p == T_CONN_IND) g_seq_seen[h - g_h] = F(m, 5);
                if (p == T_ERROR_ACK && tpi_ctllen(m) < 16) VIOL("short T_ERROR_ACK");
                if (p == T_DATA_IND && tpi_datalen(m) == 0) VIOL("empty T_DATA_IND");
                if (p == T_DATA_IND && tpi_datalen(m) > 1460) VIOL("T_DATA_IND above the TIDU");
                if (p == T_ERROR_ACK && F(m, 2) == TPI_TOUTSTATE && 0) VIOL("n/a");
            }
        } else if (m->db_type == TPI_M_DATA) VIOL("bare M_DATA upstream");
        hx_free(m);
    }
}

int main(int argc, char **argv)
{
    unsigned long it, iters = 200000, nrestart = 0;
    unsigned seed = 1, i;
    memsnap s1;
    unsigned stale_no_call = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc > 1) seed = (unsigned)strtoul(argv[1], NULL, 10);
    if (argc > 2) iters = strtoul(argv[2], NULL, 10);
    if (argc > 3) g_trap = (uint32_t)strtoul(argv[3], NULL, 10);     /* optional: abort() at that allocation serial (to find a leak with a debugger) */
    g_r = 0x9E3779B9u ^ (seed * 2654435761u); if (!g_r) g_r = 1;
    g_hrng = g_r ^ 0x55AA55AAu;
    printf("tpi_fuzz: seed %u, %lu iterations\n", seed, iters);
    hx_start(hx_next_epoch());
    for (it = 0; it < iters; it++) {
        uint32_t k = rn(100);
        hep *h;
        g_alloc_fail_pct = (it / 4000) % 5 == 4 ? 5 : 0;      /* every fifth 4000-iteration block: 5% of the allocations fail */
        if ((it % 5000) == 4999) {
            uint16_t e = hx_next_epoch();
            int tell = (int)rn(2);
            ns_destroy(&g_ns); tdrv_settle_raw(130000); g_have_held = 0;
            if (tdrv_start(e) != 0) { printf("FATAL restart\n"); return 2; }
            if (tell) tpi_hub_ns_restart(&g_hub, e); else stale_no_call++;
            nrestart++;
            if (!tell) {                                       /* the hub finds out by itself on the first request: -NS_E_STALE */
                unsigned j;
                for (j = 0; j < 40; j++) { hep *x = pick_used(); if (x && wq_len(x) < 12) { hx_wq(x, P_info()); hx_wq(x, P_data("xx", 2)); } }
                hx_pump();
                tpi_hub_ns_restart(&g_hub, e);                 /* and then the module tells it (idempotent for endpoints already told) */
            }
            g_ops[7]++;
        } else if (k < 6) {
            unsigned owner = 1 + rn(5);
            h = hx_open(rn(3) ? NS_KIND_TCP : NS_KIND_UDP, owner);
            if (h) { g_seq_seen[h - g_h] = -1; g_ops[0]++; }
        } else if (k < 8) {
            h = pick_used(); if (h && (h->ep.dead || rn(3) == 0)) { hx_close(h); g_ops[1]++; }
        } else if (k < 72) {
            h = pick_used();
            if (h && wq_len(h) < 12) { tpi_mblk *m = rand_prim(h); if (m) hx_wq(h, m); g_ops[2]++; }
        } else if (k < 77) {
            h = pick_used(); if (h) { h->canput = rn(3) != 0; if (h->canput) tpi_rsrv(&h->ep); g_ops[3]++; }
        } else if (k < 90) {
            h = pick_used(); if (h) { hx_svc(h); drain_check(h, it); g_ops[4]++; }
        } else if (k < 98) {
            hx_advance(rn(10) == 0 ? 3000 : 50 + 50 * rn(4)); g_ops[5]++;
        } else if (k < 100) {
            h = pick_used(); if (h) { h->canput = 1; g_ops[6]++; }
        } else { hx_pump(); }
        if ((it & 3u) == 0) hx_pump();
        if (tpi_hub_check(&g_hub) != 0) VIOL("tpi_hub_check failed");
        for (i = 0; i < HX_MAXEP; i++) if (g_h[i].used && tpi_ep_check(&g_h[i].ep) != 0) VIOL("tpi_ep_check %d failed, ep %u", tpi_ep_check(&g_h[i].ep), i);
        if (!ns_clean()) { VIOL("the NetStack counted an illegal request: state %u handle %u gen %u owner %u arg %u len %u handler %u", (unsigned)g_ns.st.bad_state, (unsigned)g_ns.st.bad_handle, (unsigned)g_ns.st.bad_gen, (unsigned)g_ns.st.bad_owner, (unsigned)g_ns.st.bad_arg, (unsigned)g_ns.st.bad_len, (unsigned)g_ns.st.handler_err);
            g_ns.st.bad_state = g_ns.st.bad_handle = g_ns.st.bad_gen = g_ns.st.bad_owner = g_ns.st.bad_arg = g_ns.st.bad_len = g_ns.st.handler_err = 0; }
        if ((it & 15u) == 0) { h = pick_used(); if (h) drain_check(h, it); }
        if (g_ns.st.submitted == 0 && it > 1000 && 0) VIOL("n/a");
        if (ns_check(&g_ns) != 0) VIOL("ns_check failed");
        if (g_viol > 200) break;
    }
    g_alloc_fail_pct = 0;
    for (i = 0; i < HX_MAXEP; i++) if (g_h[i].used) { g_h[i].canput = 1; drain_check(&g_h[i], it); }
    hx_close_all(); hx_done_msg(); hx_advance(3000);
    if (g_blocks != 0) { VIOL("%ld message blocks leaked", g_blocks); hx_report_leaks(); }
    if (tpi_hub_check(&g_hub) != 0) VIOL("final hub check");
    ns_destroy(&g_ns); tdrv_settle_raw(130000);
    snap(&s1);
    if (!snap_same(&g_s0_hx, &s1, "end")) VIOL("lwIP heap / pools differ at the end");
    printf("  ops: open %u close %u prim %u flow %u svc %u time %u canput %u restart %u (%lu restarts, %u without telling the hub)\n",
           g_ops[0], g_ops[1], g_ops[2], g_ops[3], g_ops[4], g_ops[5], g_ops[6], g_ops[7], nrestart, stale_no_call);
    printf("  hub: fatal %u restarts %u crossing %u rxq_overflow %u retries credit %u nsbusy %u mem %u; peak blocks %ld; alloc failures injected %u\n",
           (unsigned)g_hub.st.fatal, (unsigned)g_hub.st.restarts, (unsigned)g_hub.st.crossing_drops, (unsigned)g_hub.st.rxq_overflow,
           (unsigned)g_hub.st.retries_credit, (unsigned)g_hub.st.retries_nsbusy, (unsigned)g_hub.st.retries_mem, g_blocks_peak, g_alloc_fails);
    printf("tpi_fuzz: %s (violations %u)\n", g_viol ? "FAILED" : "ok", g_viol);
    return g_viol ? 1 : 0;
}
