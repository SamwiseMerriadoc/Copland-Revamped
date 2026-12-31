/*
 * ns_two.c -- two real NetStack instances (two processes, two lwIP stacks) joined by a relay that carries Ethernet frames only.
 *
 *   ns_two [seed] [--lowmem]
 *
 *   parent  = the relay and the clock: for every tick (TICK_MS of virtual time) it hands each child the frames that are due and
 *             tells it to run; the frames a child sends are impaired (drop, duplicate, reorder, delay, one corrupted byte) and
 *             queued for the other child.  Deterministic: the impairments come from a seeded generator, the clocks are virtual.
 *   child A = 10.1.0.1, client; child B = 10.1.0.2, server.  Each child is the fake module of ethdrv.h around its own NetStack.
 *
 * Scenario (the checks are made inside the children and from their reports):
 *   - ICMP: each side pings the other (PING message) until 3 replies came back;
 *   - corruption window: the relay corrupts EVERY IPv4 frame A->B for one second while A sends 20 UDP datagrams: B must not
 *     receive any of them and its lwIP must count them as checksum errors;
 *   - a 256 KB TCP stream A->B and 64 KB B->A at the same time, byte-exact under 5% loss + duplicates + reordering + delay +
 *     2% single-byte corruption, graceful close on both sides;
 *   - UDP: 200 datagrams A->B and 50 datagrams B->A, every datagram that arrives must be intact (loss and duplicates are fine);
 *   - at the end both stacks pass ns_check() and their lwIP heap/pools equal the start values.
 * Only IPv4 frames are corrupted: ARP has no checksum (a flipped byte in an ARP packet is a valid ARP packet).  A corrupted UDP
 * checksum is never turned into 0 (RFC 768: "no checksum", legitimately accepted).
 */
#include "ethdrv.h"

#include "lwip/stats.h"

int  tw_spawn(int (*childmain)(int fd, int role), int role, int *parent_fd);
int  tw_send(int fd, const void *p, unsigned n);
int  tw_recv(int fd, void *p, unsigned cap);
int  tw_wait(int pid);

#define TICK_MS     2u
#define MAX_VIRT_MS 900000u
#define A_IP        NP_IP(10, 1, 0, 1)
#define B_IP        NP_IP(10, 1, 0, 2)
#define TCP_PORT    5000u
#define UDP_B_PORT  6000u
#define UDP_A_PORT  6001u
#define A2B_BYTES   (256u * 1024u)
#define B2A_BYTES   (64u * 1024u)
#define UDP_A_N     200u
#define UDP_B_N     50u
#define WIN_N       20u
#define WIN_IDX0    1000u
#define T_PING      300u
#define T_WIN       1500u
#define T_MAIN      4000u
#define WIN_FROM    1400u
#define WIN_TO      2700u

enum { M_FRAME = 1, M_TICK, M_FOUT, M_DONE, M_QUIT, M_REPORT };
typedef struct tmsg { uint32_t type, a, b; uint8_t data[1536]; } tmsg;
#define TMSG_HDR 12u

typedef struct report {
    uint32_t magic, role, fail, pass;
    uint32_t ping_ok, ping_attempts;
    uint32_t tcp_rx, tcp_bad, tcp_disc_reason, tcp_graceful, tcp_tx_sent;
    uint32_t udp_valid, udp_dup, udp_bad, udp_win, udp_sent;
    uint32_t chkerr, frames_in, frames_out, frames_drop, nobuf;
    uint32_t mem_same;
} report;
#define REPORT_MAGIC 0x52505254u

static uint8_t pat(unsigned salt, uint32_t i) { return (uint8_t)((((i * 2654435761u) >> 11) ^ (i >> 7)) + salt); }
static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

/* ======================================================================================================== child */

static int       c_fd, c_role;
static uint32_t  c_now;                       /* virtual ms since the start */
static unsigned  c_nout;
static struct { uint16_t len; uint8_t d[1520]; } c_out[256];
static struct { uint16_t len; uint8_t d[1520]; } c_in[256];
static unsigned  c_nin;
static uint8_t   c_txbuf[A2B_BYTES], c_rxbuf[A2B_BYTES];
static uint8_t   c_urx[400u * 1500u];
static tep      *c_l, *c_c, *c_u;
static int       c_accepted, c_tcp_closed, c_connect_sent, c_app_done;
static unsigned  pg_ok, pg_attempts, pg_seen, pg_out;
static unsigned  u_next;                      /* next UDP datagram to send */
static uint32_t  u_t_next;
static unsigned  w_next;
static uint32_t  w_t_next;

static void sink(const uint8_t *f, unsigned n)
{
    if (c_nout < 256 && n <= 1514) { memcpy(c_out[c_nout].d, f, n); c_out[c_nout].len = (uint16_t)n; c_nout++; }
}

static uint32_t udp_len(uint32_t idx) { return 20u + (idx * 37u) % 1200u; }
static unsigned udp_build(uint8_t *b, unsigned salt, uint32_t idx)
{
    unsigned n = udp_len(idx), i;
    b[0] = (uint8_t)(idx >> 24); b[1] = (uint8_t)(idx >> 16); b[2] = (uint8_t)(idx >> 8); b[3] = (uint8_t)idx;
    for (i = 4; i < n; i++) b[i] = pat(salt, idx * 7919u + i);
    return n;
}

static uint32_t lwip_rejects(void)
{
    /* a flipped byte in a length or version field is caught before the checksum is looked at (ip.err, ip.lenerr, udp.lenerr ...) */
    return (uint32_t)(lwip_stats.ip.chkerr + lwip_stats.ip.lenerr + lwip_stats.ip.err + lwip_stats.tcp.chkerr + lwip_stats.tcp.lenerr + lwip_stats.tcp.err
                      + lwip_stats.udp.chkerr + lwip_stats.udp.lenerr + lwip_stats.udp.err + lwip_stats.icmp.chkerr + lwip_stats.icmp.lenerr);
}

static int c_setup(void)
{
    uint8_t pl[6 + 8];
    int r;
    uint32_t me = c_role ? B_IP : A_IP;
    memset(pl, 0, sizeof pl);
    pl[0] = 0x02; pl[4] = (uint8_t)(c_role + 1); pl[5] = (uint8_t)(c_role + 1);
    memcpy(pl + 6, c_role ? "host-b" : "host-a", 6);
    g_tdrv_other = eth_event;
    g_frame_sink = sink;
    r = tdrv_start((uint16_t)(7 + c_role));
    if (r) return r;
    snap(&g_s0);
    net_port_host_time_advance_ms(1000);
    if ((r = eth_rq(NS_REQ_IFACE_SET, 0, 0, 0, 0, pl, 12)) != 0) return r;
    if ((r = eth_rq(NS_REQ_LINK, 1, 0, 0, 0, NULL, 0)) != 0) return r;
    if ((r = eth_rq(NS_REQ_IFACE_UP, 0, 0, 0, 0, NULL, 0)) != 0) return r;
    if ((r = eth_rq(NS_REQ_SET_ADDR, me, NP_IP(255, 255, 255, 0), 0, 0, NULL, 0)) != 0) return r;
    eth_pump();
    {   /* the endpoints */
        unsigned i;
        for (i = 0; i < A2B_BYTES; i++) c_txbuf[i] = pat(1, i);
        if (c_role) for (i = 0; i < B2A_BYTES; i++) c_txbuf[i] = pat(2, i);
    }
    c_u = tdrv_open(OWN, NS_KIND_UDP);
    if (c_u == NULL) return -1;
    if (tdrv_bind(c_u, 0, c_role ? UDP_B_PORT : UDP_A_PORT) != 0) return -2;
    c_u->rx = c_urx; c_u->rxcap = sizeof c_urx;
    if (c_role) {
        c_l = tdrv_open(OWN, NS_KIND_TCP);
        if (c_l == NULL || tdrv_bind(c_l, 0, TCP_PORT) != 0 || tdrv_listen(c_l, 1) != 0) return -3;
    }
    return 0;
}

static void c_app(void)
{
    uint32_t peer = c_role ? A_IP : B_IP;
    unsigned i;
    /* ping results */
    for (; pg_seen < g_npingr && pg_seen < 64; pg_seen++) { pg_out = 0; if (g_pingr[pg_seen].err == 0) pg_ok++; }
    if (c_now >= T_PING && !pg_out && pg_ok < 3 && pg_attempts < 40 && g_npingr < 60) {
        if (eth_rq(NS_REQ_PING, peer, 56, 500, 0, NULL, 0) == 0) { pg_out = 1; pg_attempts++; }
    }
    if (c_role == 0) {
        /* corruption window: 20 datagrams with indexes WIN_IDX0.. */
        if (c_now >= T_WIN && w_next < WIN_N && c_now >= w_t_next) {
            uint8_t b[1500];
            unsigned n = udp_build(b, 5, WIN_IDX0 + w_next);
            if (tdrv_rq(c_u, NS_REQ_SEND_TO, B_IP, UDP_B_PORT, 0, 0, b, n) == 0) { w_next++; w_t_next = c_now + 50; }
        }
        if (c_now >= T_MAIN && u_next < UDP_A_N && c_now >= u_t_next) {
            uint8_t b[1500];
            unsigned n = udp_build(b, 3, u_next);
            if (tdrv_rq(c_u, NS_REQ_SEND_TO, B_IP, UDP_B_PORT, 0, 0, b, n) == 0) { u_next++; u_t_next = c_now + 10; }
        }
        if (c_now >= T_MAIN && !c_connect_sent) {
            c_c = tdrv_open(OWN, NS_KIND_TCP);
            if (c_c) {
                c_c->rx = c_rxbuf; c_c->rxcap = B2A_BYTES;
                c_c->tx = c_txbuf; c_c->txlen = A2B_BYTES; c_c->shut_when_done = 1;
                (void)tdrv_connect(c_c, B_IP, TCP_PORT);
                c_connect_sent = 1;
            }
        }
    } else {
        if (c_now >= T_MAIN && u_next < UDP_B_N && c_now >= u_t_next) {
            uint8_t b[1500];
            unsigned n = udp_build(b, 4, u_next);
            if (tdrv_rq(c_u, NS_REQ_SEND_TO, A_IP, UDP_A_PORT, 0, 0, b, n) == 0) { u_next++; u_t_next = c_now + 20; }
        }
        if (c_l && c_l->nci > 0 && !c_accepted) {
            c_c = tdrv_open(OWN, NS_KIND_TCP);
            if (c_c) {
                c_c->rx = c_rxbuf; c_c->rxcap = A2B_BYTES;
                c_c->tx = c_txbuf; c_c->txlen = B2A_BYTES; c_c->shut_when_done = 1;
                if (tdrv_accept(c_l, 0, c_c) == 0) c_accepted = 1;
            }
        }
    }
    if (c_c && !c_tcp_closed && c_c->ndisc > 0 && c_c->got_ordrel) { (void)tdrv_close(c_c); c_tcp_closed = 1; }
    (void)i;
    c_app_done = pg_ok >= 3 && c_tcp_closed &&
                 (c_role == 0 ? (u_next >= UDP_A_N && w_next >= WIN_N) : (u_next >= UDP_B_N));
}

/* every datagram in c_urx: parse with the known length rule; counts valid, duplicates, bad ones */
static void c_udp_audit(report *r)
{
    static uint8_t seen[1100];
    unsigned o = 0, salt = c_role ? 3 : 4, total = c_u->rx_total, i;
    memset(seen, 0, sizeof seen);
    while (o + 4 <= total) {
        uint32_t idx = be32(c_urx + o), n, k, ok = 1;
        if (idx >= WIN_IDX0 + WIN_N || (idx >= (c_role ? UDP_A_N : UDP_B_N) && idx < WIN_IDX0)) { r->udp_bad++; break; }
        n = udp_len(idx);
        if (o + n > total) { r->udp_bad++; break; }
        for (k = 4; k < n; k++) if (c_urx[o + k] != pat(idx >= WIN_IDX0 ? 5 : salt, idx * 7919u + k)) { ok = 0; break; }
        if (!ok) { r->udp_bad++; o += n; continue; }
        if (idx >= WIN_IDX0) r->udp_win++;
        else if (seen[idx]) r->udp_dup++;
        else { seen[idx] = 1; r->udp_valid++; }
        o += n;
    }
    if (o != total && r->udp_bad == 0) r->udp_bad++;                       /* trailing garbage */
    (void)i;
}

static int c_finish(report *r)
{
    unsigned i, bad = 0;
    memset(r, 0, sizeof *r);
    r->magic = REPORT_MAGIC; r->role = (uint32_t)c_role;
    r->ping_ok = pg_ok; r->ping_attempts = pg_attempts;
    if (c_c) {
        unsigned want = c_role ? A2B_BYTES : B2A_BYTES, salt = c_role ? 1 : 2;
        r->tcp_rx = c_c->rx_total;
        for (i = 0; i < r->tcp_rx && i < want; i++) if (c_rxbuf[i] != pat(salt, i)) bad++;
        r->tcp_bad = bad;
        r->tcp_disc_reason = c_c->disc_reason;
        r->tcp_graceful = (c_c->ndisc > 0 && c_c->disc_reason == 0 && c_c->got_ordrel && c_c->rx_total == want);
        r->tcp_tx_sent = c_c->sent;
    }
    c_udp_audit(r);
    r->udp_sent = u_next + w_next;
    r->chkerr = lwip_rejects();
    r->frames_in = g_ns.st.frames_in; r->frames_out = g_ns.st.frames_out; r->frames_drop = g_ns.st.frames_in_drop + g_ns.st.frames_in_nobuf;
    r->nobuf = g_ns.st.frames_in_nobuf;
    CHECK(ns_check(&g_ns) == 0, "invariants hold at the end");
    ns_destroy(&g_ns);
    tdrv_settle_raw(130000);
    {
        memsnap s1;
        snap(&s1);
        r->mem_same = snap_same(&g_s0, &s1, "ns_two child") ? 1u : 0u;
        CHECK(r->mem_same, "lwIP heap and pools equal the start values after destroy");
    }
    CHECK(g_unexpected == 0, "no unexpected event");
    r->fail = (uint32_t)g_fail; r->pass = (uint32_t)g_pass;
    return g_fail ? 1 : 0;
}

static int child_main(int fd, int role)
{
    static tmsg m;
    report rep;
    int rc;
    c_fd = fd; c_role = role;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if ((rc = c_setup()) != 0) { printf("child %d: setup failed %d\n", role, rc); return 2; }
    for (;;) {
        int n = tw_recv(c_fd, &m, sizeof m);
        if (n < (int)TMSG_HDR) return 3;
        if (m.type == M_FRAME) {
            if (c_nin < 256 && m.a <= 1514) { memcpy(c_in[c_nin].d, m.data, m.a); c_in[c_nin].len = (uint16_t)m.a; c_nin++; }
        } else if (m.type == M_TICK) {
            unsigned i;
            c_nout = 0;
            for (i = 0; i < c_nin; i++) {
                int r;
                while ((r = eth_frame_in(c_in[i].d, c_in[i].len)) == -NS_E_AGAIN) eth_pump();
            }
            c_nin = 0;
            eth_run_ms(m.a);
            c_now += m.a;
            c_app();
            eth_pump();
            for (i = 0; i < c_nout; i++) {
                m.type = M_FOUT; m.a = c_out[i].len; m.b = 0; memcpy(m.data, c_out[i].d, c_out[i].len);
                if (tw_send(c_fd, &m, TMSG_HDR + c_out[i].len) != 0) return 4;
            }
            m.type = M_DONE; m.a = (uint32_t)c_app_done; m.b = c_now;
            if (tw_send(c_fd, &m, TMSG_HDR) != 0) return 4;
        } else if (m.type == M_QUIT) {
            rc = c_finish(&rep);
            m.type = M_REPORT; m.a = sizeof rep; memcpy(m.data, &rep, sizeof rep);
            (void)tw_send(c_fd, &m, TMSG_HDR + sizeof rep);
            printf("child %d: %d checks passed, %d failed\n", role, g_pass, g_fail);
            return rc;
        }
    }
}

/* ======================================================================================================== relay */

typedef struct qf { uint32_t due, order; uint16_t len; uint8_t d[1514]; } qf;
#define QCAP 512
static qf        g_q[2][QCAP];                /* g_q[x] = frames waiting for child x */
static unsigned  g_nq[2];
static uint32_t  g_order;
static uint64_t  g_rs;
static unsigned  st_in[2], st_drop[2], st_dup[2], st_reorder[2], st_delay[2], st_corrupt[2], st_corrupt_delivered[2], st_win[2];
static unsigned  g_drop_pm = 50, g_dup_pm = 20, g_reorder_pm = 30, g_corrupt_pm = 20;      /* per mille */

static uint32_t rnd(void)
{
    g_rs ^= g_rs << 13; g_rs ^= g_rs >> 7; g_rs ^= g_rs << 17;
    return (uint32_t)(g_rs >> 16);
}

static void corrupt(uint8_t *f, unsigned len)
{
    unsigned pos;
    uint8_t x;
    for (;;) {
        pos = 14u + rnd() % (len - 14u);
        x = (uint8_t)(1u + rnd() % 255u);
        f[pos] ^= x;
        /* a UDP checksum field that became 0 would mean "no checksum": undo and try again */
        if (f[23] == 17 && (f[14] & 15) == 5 && len >= 14u + 20u + 8u && f[14 + 20 + 6] == 0 && f[14 + 20 + 7] == 0) { f[pos] ^= x; continue; }
        break;
    }
}

static void enqueue(unsigned to, const uint8_t *f, unsigned len, uint32_t due)
{
    qf *q;
    if (g_nq[to] >= QCAP) return;
    q = &g_q[to][g_nq[to]++];
    q->due = due; q->order = g_order++; q->len = (uint16_t)len; memcpy(q->d, f, len);
}

static void relay_frame(unsigned from, const uint8_t *f, unsigned len, uint32_t tick)
{
    unsigned to = from ^ 1u;
    uint8_t c[1514];
    uint32_t delay = 1u + rnd() % 3u;                       /* 1..3 ticks: a little jitter reorders neighbours */
    int is_ip = (len > 34 && f[12] == 0x08 && f[13] == 0x00 && (f[14] >> 4) == 4);
    uint32_t ms = tick * TICK_MS;
    int was_corrupt = 0;
    /* lwIP verifies the ICMP checksum only of echo REQUESTS (icmp_input); a corrupted echo reply is dropped without a count.  Such frames are
     * corrupted but left out of the accounting (ns_eth_tests group 4 proves a reply with a bad checksum is never accepted). */
    int icmp_reply = (is_ip && len > 34 && f[23] == 1 && f[14 + (f[14] & 15) * 4] == 0);
    int win = (from == 0 && ms >= WIN_FROM && ms < WIN_TO);
    st_in[from]++;
    if (!win && rnd() % 1000u < g_drop_pm) { st_drop[from]++; return; }
    memcpy(c, f, len);
    if (win && is_ip) { corrupt(c, len); st_corrupt[from]++; if (!icmp_reply) st_corrupt_delivered[to]++; st_win[from]++; was_corrupt = !icmp_reply; }
    else if (is_ip && rnd() % 1000u < g_corrupt_pm) { corrupt(c, len); st_corrupt[from]++; if (!icmp_reply) st_corrupt_delivered[to]++; was_corrupt = !icmp_reply; }
    if (rnd() % 1000u < g_reorder_pm) { delay += 2u + rnd() % 4u; st_reorder[from]++; }
    if (delay > 1u) st_delay[from]++;
    enqueue(to, c, len, tick + delay);
    if (!win && rnd() % 1000u < g_dup_pm) { enqueue(to, c, len, tick + 1u + rnd() % 3u); st_dup[from]++; if (was_corrupt) st_corrupt_delivered[to]++; }
}

static int q_cmp_pick(unsigned to, uint32_t tick)
{
    unsigned i;
    int best = -1;
    for (i = 0; i < g_nq[to]; i++) {
        const qf *q = &g_q[to][i];
        if (q->due > tick) continue;
        if (best < 0 || q->due < g_q[to][best].due || (q->due == g_q[to][best].due && q->order < g_q[to][best].order)) best = (int)i;
    }
    return best;
}

int main(int argc, char **argv)
{
    static tmsg m;
    int fd[2], pid[2], i, a;
    uint32_t seed = 1, tick = 0, done_at = 0;
    report rep[2];
    int ok = 1, got[2] = { 0, 0 };
    setvbuf(stdout, NULL, _IOLBF, 0);
    for (a = 1; a < argc; a++) {
        if (strcmp(argv[a], "--lowmem") == 0) { /* profile chosen at build time */ }
        else if (strcmp(argv[a], "--heavy") == 0) { g_drop_pm = 150; g_dup_pm = 60; g_reorder_pm = 120; g_corrupt_pm = 60; }
        else seed = (uint32_t)atoi(argv[a]);
    }
    g_rs = 0x9E3779B97F4A7C15ull * (seed + 1u);
    printf("ns_two: seed %u, tick %u ms, drop %u/1000 dup %u reorder %u corrupt %u, 256 KB TCP A->B, 64 KB B->A\n", seed, TICK_MS, g_drop_pm, g_dup_pm, g_reorder_pm, g_corrupt_pm);
    for (i = 0; i < 2; i++) {
        pid[i] = tw_spawn(child_main, i, &fd[i]);
        CHECK(pid[i] > 0, "child started");
    }
    for (;;) {
        int fin[2] = { 0, 0 };
        for (i = 0; i < 2; i++) {
            int k;
            /* frames due for child i, oldest first */
            while ((k = q_cmp_pick((unsigned)i, tick)) >= 0) {
                m.type = M_FRAME; m.a = g_q[i][k].len; m.b = 0; memcpy(m.data, g_q[i][k].d, g_q[i][k].len);
                (void)tw_send(fd[i], &m, TMSG_HDR + g_q[i][k].len);
                g_q[i][k] = g_q[i][--g_nq[i]];
            }
            m.type = M_TICK; m.a = TICK_MS; m.b = 0;
            if (tw_send(fd[i], &m, TMSG_HDR) != 0) { ok = 0; break; }
            for (;;) {
                int n = tw_recv(fd[i], &m, sizeof m);
                if (n < (int)TMSG_HDR) { printf("child %d vanished\n", i); ok = 0; break; }
                if (m.type == M_FOUT) relay_frame((unsigned)i, m.data, m.a, tick);
                else if (m.type == M_DONE) { fin[i] = (int)m.a; break; }
            }
            if (!ok) break;
        }
        tick++;
        if (!ok) break;
        if (fin[0] && fin[1]) { if (!done_at) done_at = tick; if (tick - done_at > 2000u / TICK_MS) break; }
        else done_at = 0;
        if (tick * TICK_MS > MAX_VIRT_MS) { printf("  virtual time limit reached\n"); ok = 0; break; }
    }
    CHECK(ok, "both applications finished within the time limit");
    printf("  virtual time %u ms\n", tick * TICK_MS);
    for (i = 0; i < 2; i++) {
        m.type = M_QUIT; m.a = 0; m.b = 0;
        (void)tw_send(fd[i], &m, TMSG_HDR);
        for (;;) {
            int n = tw_recv(fd[i], &m, sizeof m);
            if (n < (int)TMSG_HDR) break;
            if (m.type == M_REPORT && m.a == sizeof(report)) { memcpy(&rep[i], m.data, sizeof(report)); got[i] = 1; break; }
        }
    }
    for (i = 0; i < 2; i++) {
        int rc = tw_wait(pid[i]);
        CHECK(rc == 0, i ? "child B exited 0 (its own checks, sanitizers, leak check)" : "child A exited 0 (its own checks, sanitizers, leak check)");
    }
    printf("  relay A->B: %u frames, dropped %u, duplicated %u, reordered %u, delayed %u, corrupted %u (window %u)\n", st_in[0], st_drop[0], st_dup[0], st_reorder[0], st_delay[0], st_corrupt[0], st_win[0]);
    printf("  relay B->A: %u frames, dropped %u, duplicated %u, reordered %u, delayed %u, corrupted %u\n", st_in[1], st_drop[1], st_dup[1], st_reorder[1], st_delay[1], st_corrupt[1]);
    CHECK(got[0] && got[1], "both children reported");
    if (got[0] && got[1]) {
        const report *A = &rep[0], *B = &rep[1];
        printf("  A: ping %u ok in %u, tcp rx %u bad %u graceful %u, udp valid %u dup %u bad %u win %u, lwIP checksum errors %u\n", A->ping_ok, A->ping_attempts, A->tcp_rx, A->tcp_bad, A->tcp_graceful, A->udp_valid, A->udp_dup, A->udp_bad, A->udp_win, A->chkerr);
        printf("  B: ping %u ok in %u, tcp rx %u bad %u graceful %u, udp valid %u dup %u bad %u win %u, lwIP checksum errors %u\n", B->ping_ok, B->ping_attempts, B->tcp_rx, B->tcp_bad, B->tcp_graceful, B->udp_valid, B->udp_dup, B->udp_bad, B->udp_win, B->chkerr);
        CHECK(A->ping_ok >= 3 && B->ping_ok >= 3, "ICMP echo works in both directions (3 replies each, retries allowed)");
        CHECK(B->tcp_rx == A2B_BYTES && B->tcp_bad == 0, "256 KB A->B arrived, byte-exact");
        CHECK(A->tcp_rx == B2A_BYTES && A->tcp_bad == 0, "64 KB B->A arrived, byte-exact");
        CHECK(A->tcp_graceful && B->tcp_graceful, "both connections closed gracefully (FIN both ways, no reset)");
        CHECK(A->tcp_tx_sent == A2B_BYTES && B->tcp_tx_sent == B2A_BYTES, "every byte was accepted by the sender's stack");
        CHECK(A->udp_bad == 0 && B->udp_bad == 0, "no corrupted UDP datagram was delivered");
        CHECK(B->udp_win == 0, "none of the 20 datagrams sent through the corruption window reached the module");
        CHECK(B->udp_valid >= UDP_A_N * 70u / 100u, "at least 70% of the 200 UDP datagrams A->B arrived");
        CHECK(A->udp_valid >= UDP_B_N * 60u / 100u, "at least 60% of the 50 UDP datagrams B->A arrived");
        CHECK(B->chkerr >= WIN_N, "B's lwIP counted at least the 20 window datagrams as checksum errors");
        printf("  corrupted frames delivered to A %u to B %u; lwIP rejects A %u B %u; frames lost to buffer shortage A %u B %u\n", st_corrupt_delivered[0], st_corrupt_delivered[1], A->chkerr, B->chkerr, A->nobuf, B->nobuf);
        CHECK(A->chkerr >= st_corrupt_delivered[0] && B->chkerr >= st_corrupt_delivered[1], "every corrupted frame that was delivered (duplicates included) was counted by lwIP as a checksum error");
        CHECK(st_drop[0] > 0 && st_dup[0] > 0 && st_reorder[0] > 0 && st_delay[0] > 0 && st_corrupt[0] > 20, "the relay really impaired the traffic (drop, duplicate, reorder, delay, corrupt)");
        CHECK(A->mem_same && B->mem_same, "both stacks: lwIP heap and pools equal the start values after destroy");
        CHECK(A->fail == 0 && B->fail == 0, "no failed check inside the children");
    }
    printf("\nns_two: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
