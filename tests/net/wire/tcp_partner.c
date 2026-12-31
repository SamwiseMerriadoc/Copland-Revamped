/*
 * tcp_partner.c -- the TCP/UDP partner of the closed test network (round 8).  TEST CODE, C99.
 *
 * ONE program, ONE AF_UNIX datagram socket (partner_io.c; one datagram = one Ethernet frame without CRC), the same lwIP/NetStack code as the guest:
 *   - netpeer.h answers what a LAN gives a host: ARP/ICMP for 10.0.0.1/.2/.53, DHCP (lease 10.0.0.50), DNS (every name -> --dns-answer, default the partner);
 *   - a NetStack instance (10.0.0.3, MAC 02:00:00:00:00:30) is the TCP/UDP host: TCP port 7 and UDP port 7 echo, plus the modes below.
 * Frames go to one or the other by what they ask for (ARP target, DHCP, DNS, destination IP).
 * Deterministic: loss / duplicate / reorder come from a seeded generator in frame order; the log has one line per frame and per connection.
 * Log text (tcp_partner_v3): every log line of the partner process starts with "T=<ms> " (milliseconds since the partner started serving; --no-stamp turns it off),
 * a DNS query of the guest is named by an extra line "DNS query <name>", a TCP SYN frame line ends with " seq=<n>".  The frames and the behaviour are unchanged.
 *
 *   tcp_partner --peer PATH --emu PATH [--seconds N] [--mode echo|slow|slow2|reset|sink] [--slow-bytes N --slow-ms N] [--reset-after N] [--silent-after N]
 *               [--loss P --dup P --reorder P --seed S] [--dns-answer a.b.c.d] [--no-stamp]
 *   tcp_partner --selftest DIR       the scenarios below: a client NetStack (10.0.0.4) in a second process against a partner process per scenario
 *
 * Wall 1 of the closed network: only AF_UNIX sockets (all socket code is in partner_io.c); runs under `unshare -rn` like everything else.
 */
#include <stdarg.h>
#include "../stack/ethdrv.h"
#include "dhcp_scan.h"
#include "partner_io.h"
#include "../../../source/copland/net/otmod/netbye_logic.h"      /* nb_byte(): the pattern of NetBye, so the scenario sends exactly what the judged program sends */

#define PARTNER_IP NP_IP(10, 0, 0, 3)
#define CLIENT_IP  NP_IP(10, 0, 0, 4)
#define ECHO_PORT  7u
#define MAXC       4
#define RXCAP      (1024u * 1024u)       /* round 58: was 64 KB; NetBye sends 393216 bytes to the echo (the echo read past the buffer: bad bytes from offset 65536) */

static const uint8_t PARTNER_MAC[6] = { 0x02, 0, 0, 0, 0, 0x30 };
static const uint8_t CLIENT_MAC[6]  = { 0x02, 0, 0, 0, 0, 0x40 };

typedef struct {
    const char *peer_path, *emu_path;
    int  fd, mode_slow, mode_slow2, mode_reset, mode_sink, client, dhcp;
    int  stamp;
    unsigned echo_cap, seconds, slow_bytes, slow_ms, reset_after, silent_after, loss, dup, reorder;
    uint32_t seed, dns_a, ip;
    const uint8_t *mac; uint16_t epoch;
} cfg_t;
static cfg_t C;

/* ------------------------------------------------------------------------------------------ log */
static uint64_t g_t0;                      /* serve() start, for the T= prefix */
/* one log line of the partner process: "T=<ms> " in front (unless --no-stamp / the self-test client); the format must hold exactly one line */
static void plog(const char *fmt, ...)
{
    va_list ap;
    if (C.stamp && !C.client) printf("T=%llu ", (unsigned long long)(pio_now_ms() - g_t0));
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}
/* the judges below read the partner log: a line may start with "T=<ms> ", which is skipped in place */
static void unstamp(char *line)
{
    if (line[0] == 'T' && line[1] == '=') { char *q = line + 2; while (*q >= '0' && *q <= '9') q++; if (*q == ' ') memmove(line, q + 1, strlen(q + 1) + 1); }
}
static unsigned g_nin, g_nout, g_nlost, g_ndup, g_nheld, g_nsupp;
static char g_desc[160];
static const char *describe(const uint8_t *f, unsigned n)
{
    unsigned et;
    if (n < 14) { snprintf(g_desc, sizeof g_desc, "runt"); return g_desc; }
    et = np_r16(f + 12);
    if (et == NP_ETH_ARP && n >= 42) snprintf(g_desc, sizeof g_desc, "ARP op=%u %u.%u.%u.%u -> %u.%u.%u.%u", np_r16(f + 20), f[28], f[29], f[30], f[31], f[38], f[39], f[40], f[41]);
    else if (et == NP_ETH_IP && n >= 34) {
        unsigned hl = (unsigned)(f[14] & 15) * 4, pr = f[23];
        const uint8_t *t = f + 14 + hl;
        if (hl >= 20 && n >= 14 + hl + 8 && pr == 17) snprintf(g_desc, sizeof g_desc, "UDP %u.%u.%u.%u:%u > %u.%u.%u.%u:%u len=%u", f[26], f[27], f[28], f[29], np_r16(t), f[30], f[31], f[32], f[33], np_r16(t + 2), np_r16(t + 4) - 8);
        else if (hl >= 20 && n >= 14 + hl + 20 && pr == 6) snprintf(g_desc, sizeof g_desc, "TCP %u.%u.%u.%u:%u > %u.%u.%u.%u:%u fl=%02x len=%u", f[26], f[27], f[28], f[29], np_r16(t), f[30], f[31], f[32], f[33], np_r16(t + 2), t[13], n - 14 - hl - (unsigned)(t[12] >> 4) * 4);
        else snprintf(g_desc, sizeof g_desc, "IP proto=%u", pr);
    } else snprintf(g_desc, sizeof g_desc, "type=%04x", et);
    if (et == NP_ETH_IP && n >= 34 && f[23] == 6 && (unsigned)(f[14] & 15) * 4 >= 20 && n >= 14 + (unsigned)(f[14] & 15) * 4 + 20) {      /* a SYN names its sequence number */
        const uint8_t *t = f + 14 + (unsigned)(f[14] & 15) * 4;
        if (t[13] & 2u) { size_t k = strlen(g_desc); snprintf(g_desc + k, sizeof g_desc - k, " seq=%u", (unsigned)np_r32(t + 4)); }
    }
    return g_desc;
}
/* mode slow2 (round 55): the receive window of every TCP frame the partner sends is visible in the log, and a CLOSED window and its REOPENING are named:
 *   "WINDOW win=N"            after every TCP frame of the partner (the 16-bit window field; the stack has no window scaling)
 *   "WINDOW zero-advertised"  the partner's first frame with window 0 after a non-zero one
 *   "WINDOW reopened win=N"   the first frame with a non-zero window after a zero one (the window update, or an ACK of a probe)
 * Only TCP frames to the guest's address are looked at (frames of port 7); in other modes nothing is printed. */
static int g_win_zero;
static unsigned g_nzero, g_nreopen;
static void win_event(const char *dir, unsigned idx, const uint8_t *f, unsigned n)
{
    unsigned hl, w;
    const uint8_t *t;
    if (dir[0] != 'o' || n < 14 + 20 + 20 || np_r16(f + 12) != NP_ETH_IP || f[23] != 6) return;
    hl = (unsigned)(f[14] & 15) * 4;
    if (hl < 20 || n < 14 + hl + 20) return;
    t = f + 14 + hl;
    if (np_r16(t) != ECHO_PORT) return;
    w = np_r16(t + 14);
    plog("WINDOW win=%u (F%u)\n", w, idx);
    if (w == 0 && !g_win_zero) { g_win_zero = 1; g_nzero++; plog("WINDOW zero-advertised (F%u)\n", idx); }
    else if (w != 0 && g_win_zero) { g_win_zero = 0; g_nreopen++; plog("WINDOW reopened win=%u (F%u)\n", w, idx); }
}
/* "DNS query <name>" for a DNS question (UDP to port 53, QR = 0) in a frame of the guest; the name is the question's labels joined by dots, unprintable bytes shown as '?' */
static void dns_scan(const uint8_t *f, unsigned n)
{
    unsigned hl, p, o = 0;
    char name[130];
    const uint8_t *u;
    if (n < 14 + 20 + 8 + 12 + 5 || np_r16(f + 12) != NP_ETH_IP || f[23] != 17) return;
    hl = (unsigned)(f[14] & 15) * 4;
    if (hl < 20 || n < 14 + hl + 8 + 12 + 5) return;
    u = f + 14 + hl;
    if (np_r16(u + 2) != 53 || (u[8 + 2] & 0x80u) || np_r16(u + 8 + 4) < 1) return;
    p = 14 + hl + 8 + 12;
    while (p < n && f[p] != 0 && o < sizeof name - 2) {
        unsigned l = f[p++], k;
        if ((l & 0xC0u) || p + l > n) { o = 0; break; }
        if (o) name[o++] = '.';
        for (k = 0; k < l && o < sizeof name - 2; k++) { uint8_t c = f[p + k]; name[o++] = (c >= 0x21 && c < 0x7F) ? (char)c : '?'; }
        p += l;
    }
    name[o] = '\0';
    plog("DNS query %s\n", o ? name : "(unreadable)");
}
static void flog(const char *dir, unsigned idx, const uint8_t *f, unsigned n)
{
    if (C.client) return;
    plog("F%u %s %u %s\n", idx, dir, n, describe(f, n));
    if (C.mode_slow2) win_event(dir, idx, f, n);
    if (dir[0] == 'i') dns_scan(f, n);
    if (dir[0] == 'i') {                      /* round 12: a DHCP message of the client: its type and whether it carries the computer's name */
        int m = dhcp_scan_opts(f, n), t = dhcp_scan_type(f, n);
        if (m >= 0) plog("DHCPCHK type=%d (1 DISCOVER, 3 REQUEST, 4 DECLINE, 7 RELEASE) option12_hostname=%d option81_fqdn=%d option61_clientid=%d %s\n", t, m & 1, (m >> 1) & 1, (m >> 2) & 1, (m & 3) ? "FAIL: the computer's name is sent" : "ok");
    }
}

/* ------------------------------------------------------------------------------------------ impairment, per direction */
typedef struct { uint32_t rng; uint8_t held[1600]; unsigned held_len; int have; } imp_t;
static imp_t IMP[2];
static uint32_t imp_rnd(imp_t *s) { s->rng = s->rng * 1664525u + 1013904223u; return (s->rng >> 8) % 100u; }
typedef void (*emit_fn)(const uint8_t *f, unsigned n);
static void impair(int dir, const uint8_t *f, unsigned n, emit_fn emit)
{
    imp_t *s = &IMP[dir];
    int release_held = s->have;
    if (C.loss && imp_rnd(s) < C.loss) { g_nlost++; if (!C.client) plog("   (lost: %s)\n", describe(f, n)); }
    else if (C.reorder && !s->have && imp_rnd(s) < C.reorder) { memcpy(s->held, f, n); s->held_len = n; s->have = 1; release_held = 0; g_nheld++; if (!C.client) plog("   (held: %s)\n", describe(f, n)); }
    else { emit(f, n); if (C.dup && imp_rnd(s) < C.dup) { g_ndup++; if (!C.client) plog("   (duplicate)\n"); emit(f, n); } }
    if (release_held && s->have) { s->have = 0; emit(s->held, s->held_len); }
}

/* ------------------------------------------------------------------------------------------ the wire */
static void send_wire(const uint8_t *f, unsigned n)
{
    if (C.silent_after && g_nout >= C.silent_after) { g_nsupp++; return; }
    g_nout++;
    flog("out", g_nout, f, n);
    (void)pio_send(C.fd, C.client ? C.peer_path : C.emu_path, f, n);
}
static void sink_from_stack(const uint8_t *f, unsigned n) { impair(1, f, n, send_wire); }

static int goes_to_peer(const uint8_t *f, unsigned n)
{
    unsigned et;
    if (n < 14) return 0;
    et = np_r16(f + 12);
    if (et == NP_ETH_ARP) return n >= 42 && np_r32(f + 38) != PARTNER_IP;
    if (et == NP_ETH_IP && n >= 34) {
        uint32_t dip = np_r32(f + 30);
        unsigned hl = (unsigned)(f[14] & 15) * 4;
        if (f[23] == 17 && hl >= 20 && n >= 14 + hl + 8) {
            unsigned dp = np_r16(f + 14 + hl + 2);
            if (dp == 67 && np_r16(f + 14 + hl) == 68) return 1;
        }
        return peer_owns(&P, dip);
    }
    return 0;
}
static void deliver_in(const uint8_t *f, unsigned n)
{
    if (!C.client && goes_to_peer(f, n)) {
        unsigned i;
        peer_rx(&P, f, n);
        for (i = 0; i < P.nout; i++) send_wire(P.out[i].d, P.out[i].len);
        P.nout = 0;
    } else {
        (void)eth_frame_in(f, n);
    }
}
static void in_frame(const uint8_t *f, unsigned n)
{
    g_nin++;
    flog("in ", g_nin, f, n);
    impair(0, f, n, deliver_in);
}

/* ------------------------------------------------------------------------------------------ server side */
static tep *g_l, *g_u;
static uint8_t *g_rxbuf[MAXC];
static int g_rxbusy[MAXC];
static uint64_t g_t_slow;

static void app_accept(void)
{
    while (g_l && g_l->nci > 0) {
        unsigned k;
        tep *r;
        int s = -1;
        uint32_t ip = g_l->ci[0].ip, port = g_l->ci[0].port;
        for (k = 0; k < MAXC; k++) if (!g_rxbusy[k]) { s = (int)k; break; }
        if (s < 0) { (void)tdrv_rq(g_l, NS_REQ_REJECT, 0, 0, 0, 0, NULL, 0); g_l->nci--; break; }
        r = tdrv_open(OWN, NS_KIND_TCP);
        if (!r) break;
        if (tdrv_accept(g_l, 0, r) != 0) { (void)tdrv_close(r); break; }
        plog("CONN accept from %u.%u.%u.%u:%u\n", (ip >> 24) & 255u, (ip >> 16) & 255u, (ip >> 8) & 255u, ip & 255u, (unsigned)port);
        g_rxbusy[s] = 1; r->rx = g_rxbuf[s]; r->rxcap = C.echo_cap ? C.echo_cap : RXCAP;
        if (C.mode_slow || C.mode_slow2) { r->auto_consume = 0; r->echo = 0; }
        else if (C.mode_sink || C.mode_reset) r->echo = 0;
        else { r->echo = 1; r->shut_when_done = 1; }
        (void)tdrv_round();
    }
}
static void free_slot(tep *e) { unsigned i; for (i = 0; i < MAXC; i++) if (g_rxbusy[i] && e->rx == g_rxbuf[i]) g_rxbusy[i] = 0; }
static void app_conns(void)
{
    unsigned h;
    for (h = 1; h <= NS_MAX_HANDLES; h++) {
        tep *e = &g_ep[h];
        if (!e->used || e == g_l || e == g_u || e->kind != (int)NS_KIND_TCP || !e->rx) continue;
        if ((C.mode_slow || C.mode_slow2) && e->connected && e->consumed < e->rx_total && pio_now_ms() >= g_t_slow) {
            uint32_t nn = e->consumed + C.slow_bytes;
            if (nn > e->rx_total) nn = e->rx_total;
            if (tdrv_rq(e, NS_REQ_CONSUME, nn, 0, 0, 0, NULL, 0) == 0) e->consumed = nn;
            g_t_slow = pio_now_ms() + C.slow_ms;
        }
        if (C.mode_slow2 && !e->shut_when_done && e->got_ordrel && e->consumed >= e->rx_total) {
            /* round 55: the guest ended its side (orderly release) and everything it sent has been read: end ours too (this is what mode slow never did) */
            plog("CONN guest FIN read, rx=%u all consumed: sending our FIN\n", (unsigned)e->rx_total);
            e->shut_when_done = 1;
        }
        if (e->echo && e->echo_overflow && e->connected) {      /* round 58: the echo buffer holds the whole stream; more than that is a NAMED error, never bytes past the buffer */
            plog("CONN error: echo buffer overflow rx_total=%u cap=%u\n", (unsigned)e->rx_total, (unsigned)e->rxcap);
            (void)tdrv_rq(e, NS_REQ_DISCONNECT, 0, 0, 0, 0, NULL, 0);
            free_slot(e); e->rx = NULL; (void)tdrv_close(e);
            continue;
        }
        if (C.mode_reset && e->connected && e->rx_total >= C.reset_after) {
            plog("CONN reset after %u bytes\n", (unsigned)e->rx_total);
            (void)tdrv_rq(e, NS_REQ_DISCONNECT, 0, 0, 0, 0, NULL, 0);
            free_slot(e); e->rx = NULL; (void)tdrv_close(e);
            continue;
        }
        if (e->ndisc > 0 || (e->shut_sent && e->got_ordrel && (C.mode_slow2 || e->txpos >= e->rx_total))) {
            plog("CONN closed rx=%u tx=%u disc_reason=%u ndisc=%d\n", (unsigned)e->rx_total, (unsigned)e->txpos, (unsigned)e->disc_reason, e->ndisc);
            free_slot(e); e->rx = NULL; (void)tdrv_close(e);
        }
    }
}

static void partner_pump(void)       /* eth_pump, plus the UDP echo */
{
    ns_event ev;
    unsigned guard;
    for (guard = 0; guard < 100000; guard++) {
        unsigned n = 0, i;
        while (ns_poll(&g_ns, &ev, 0) == 0) {
            if (ev.h.type == NS_EV_DATA_FROM && g_u && !C.client && ev.h.handle == g_u->h && ev.h.len > 0)
                (void)tdrv_rq(g_u, NS_REQ_SEND_TO, ev.h.a0, ev.h.a1, 0, 0, ev.payload, ev.h.len);
            eth_event(&ev); n++;
        }
        for (i = 1; i <= NS_MAX_HANDLES; i++) if (g_ep[i].used && tdrv_flush_tx(&g_ep[i])) n++;
        if (!n) break;
    }
}

static uint64_t g_last_ms;
static int step(int wait)
{
    uint8_t buf[2048];
    ns_event ev;
    int r = pio_recv(C.fd, buf, sizeof buf, wait);
    uint64_t now = pio_now_ms();
    if (now > g_last_ms) { uint64_t d = now - g_last_ms; net_port_host_time_advance_ms((uint32_t)(d > 1000u ? 1000u : d)); }
    g_last_ms = now;
    if (r > 0) { if (r >= 14 && r <= 1514) in_frame(buf, (unsigned)r); else { g_nlost++; } }
    partner_pump();
    if (ns_poll(&g_ns, &ev, 1) == 0) eth_event(&ev);     /* lets lwIP's timers run */
    partner_pump();
    return r > 0;
}

static int boot(void)
{
    uint8_t pl[6];
    int r;
    unsigned i;
    g_tdrv_other = eth_event;
    g_frame_sink = sink_from_stack;
    peer_init(&P);
    P.dns_a = C.dns_a;
    g_nflog = 0; g_nife = 0; g_ndnsr = 0; g_nfo = 0;
    for (i = 0; i < 2; i++) { IMP[i].rng = C.seed * 2654435761u + i; IMP[i].have = 0; }
    r = tdrv_start(C.epoch);
    if (r) return r;
    net_port_host_time_advance_ms(1000);
    memcpy(pl, C.mac, 6);
    r = eth_rq(NS_REQ_IFACE_SET, 0, 0, 0, 0, pl, 6);                 /* MAC only: no host name */
    if (r) return r;
    r = eth_rq(NS_REQ_IFACE_UP, C.dhcp ? NS_IF_DHCP : 0, 0, 0, 0, NULL, 0);
    if (r) return r;
    r = eth_rq(NS_REQ_LINK, 1, 0, 0, 0, NULL, 0);
    if (r) return r;
    if (!C.dhcp) r = eth_rq(NS_REQ_SET_ADDR, C.ip, NP_IP(255, 255, 255, 0), NP_IP(10, 0, 0, 1), NP_IP(10, 0, 0, 53), NULL, 0);
    partner_pump();
    return r;
}

static int serve(void)
{
    uint64_t last_in = pio_now_ms();
    unsigned i;
    for (i = 0; i < MAXC; i++) g_rxbuf[i] = (uint8_t *)malloc(RXCAP);
    g_last_ms = pio_now_ms();
    g_t0 = g_last_ms;
    if (boot() != 0) { plog("partner: boot failed\n"); return 1; }
    g_l = tdrv_open(OWN, NS_KIND_TCP);
    g_u = tdrv_open(OWN, NS_KIND_UDP);
    if (!g_l || !g_u || tdrv_bind(g_l, 0, ECHO_PORT) != 0 || tdrv_listen(g_l, 4) != 0 || tdrv_bind(g_u, 0, ECHO_PORT) != 0) { plog("partner: setup failed\n"); return 1; }
    plog("PARTNER: ready 10.0.0.3 tcp+udp %u, mode %s\n", ECHO_PORT, C.mode_slow ? "slow" : C.mode_slow2 ? "slow2" : C.mode_reset ? "reset" : C.mode_sink ? "sink" : "echo");
    for (;;) {
        if (step(5)) last_in = pio_now_ms();
        app_accept();
        app_conns();
        partner_pump();
        if (pio_now_ms() - last_in > (uint64_t)C.seconds * 1000u) break;
    }
    if (C.mode_slow2) plog("WINDOW summary: zero-advertised %u, reopened %u\n", g_nzero, g_nreopen);
    plog("PARTNER: done, frames in %u, out %u, lost %u, duplicated %u, held %u, suppressed %u\n", g_nin, g_nout, g_nlost, g_ndup, g_nheld, g_nsupp);
    for (i = 0; i < MAXC; i++) free(g_rxbuf[i]);
    return 0;
}

/* ------------------------------------------------------------------------------------------ the client of the self-test */
static uint8_t g_tx[20000], g_back[RXCAP], g_big[NB_TOTAL], g_back2[NB_TOTAL];

static int wait_ms(int ms, tdrv_cond cond, void *ctx)
{
    uint64_t t0 = pio_now_ms();
    while (pio_now_ms() - t0 < (uint64_t)ms) { (void)step(5); if (cond && cond(ctx)) return 1; }
    return cond ? cond(ctx) : 0;
}
static int c_sent_all(void *p) { tep *e = (tep *)p; return e->sent >= e->txlen; }
static int c_both(void *p) { tep *e = (tep *)p; return e->got_ordrel || e->ndisc > 0; }

static int client_scenario(int which)
{
    tep *c;
    unsigned i, n;
    for (i = 0; i < sizeof g_tx; i++) g_tx[i] = (uint8_t)((i * 31u) ^ (i >> 8));
    for (i = 0; i < NB_TOTAL; i++) g_big[i] = nb_byte(i);
    g_last_ms = pio_now_ms();
    if (boot() != 0) { printf("client: boot failed\n"); return 1; }
    if (C.dhcp) {
        ns_ifinfo inf;
        unsigned k, seen = 0, bad = 0;
        wait_ms(9000, NULL, NULL);
        inf = eth_get_info();
        CHECK(inf.ip == NP_IP(10, 0, 0, 50), "DHCP: the lease 10.0.0.50 came from the peer over the AF_UNIX link");
        for (k = 0; k < g_nflog; k++) { int m = dhcp_scan_opts(g_flog[k].d, g_flog[k].len); if (m >= 0) { seen++; if (m & 3) bad++; } }
        CHECK(seen >= 2, "the client sent at least DISCOVER and REQUEST");
        CHECK(bad == 0, "no DHCP message the client sent carries option 12 (host name) or 81 (FQDN)");
        (void)eth_dns("partner.test");
        wait_ms(3000, NULL, NULL);
        CHECK(g_ndnsr >= 1 && g_dnsr[0].err == 0 && g_dnsr[0].ip0 == PARTNER_IP, "DNS: partner.test -> 10.0.0.3, answered by the peer over the link");
        return g_fail != 0;
    }
    c = tdrv_open(OWN, which == 2 ? NS_KIND_UDP : NS_KIND_TCP);
    if (!c) { printf("client: open failed\n"); return 1; }
    if (which == 2) {
        unsigned sent = 0;
        c->rx = g_back; c->rxcap = RXCAP;
        CHECK(tdrv_bind(c, 0, 4000) == 0, "udp bound");
        for (n = 1; n <= 1400; n += 233) { (void)tdrv_rq(c, NS_REQ_SEND_TO, PARTNER_IP, ECHO_PORT, 0, 0, g_tx, n); sent += n; wait_ms(60, NULL, NULL); }
        wait_ms(1500, NULL, NULL);
        CHECK(c->rx_total == sent && c->ndgram == 7u, "UDP echo: all 7 datagrams came back, same total length");
        CHECK(memcmp(g_back, g_tx, 1) == 0, "UDP echo: the first bytes are equal");
        return g_fail != 0;
    }
    c->rx = g_back; c->rxcap = RXCAP; c->tx = g_tx; c->txlen = which == 3 ? 4000u : which == 4 ? 5000u : sizeof g_tx;
    if (which == 11) { c->rx = g_back2; c->rxcap = NB_TOTAL; c->tx = g_big; c->txlen = NB_TOTAL; }      /* round 58: NetBye's stream (393216 bytes of nb_byte) */
    c->shut_when_done = (which == 0 || which == 11 || which == 12 || which == 5 || which == 9 || which == 10);
    CHECK(tdrv_connect(c, PARTNER_IP, ECHO_PORT) == 0, "connect requested");
    if (!wait_ms(6000, c_connected, c)) { CHECK(0, "connected within 6 s"); return 1; }
    if (which == 8) {                                       /* R3 in the stack: the interface goes down (what the module does when the holder dies) while the connection is established */
        unsigned out0;
        wait_ms(1500, NULL, NULL);
        CHECK(c->sent >= 100u, "R3: data was flowing (sent >= 100 bytes) before the switch-off");
        out0 = g_nfo;
        CHECK(eth_rq(NS_REQ_IFACE_DOWN, 1, 0, 0, 0, NULL, 0) == 0, "R3: IFACE_DOWN (with release) while established");
        wait_ms(4000, NULL, NULL);
        CHECK(c->ndisc > 0 || c->got_ordrel, "R3: the open connection was ended by the switch-off (the program is told)");
        printf("   client: frames out before %u, after %u (the partner log is judged by the parent)\n", out0, g_nfo);
        return g_fail != 0;
    }
    if (which == 6) {                                       /* silence */
        unsigned out0;
        wait_ms(1500, NULL, NULL);
        out0 = g_nfo;
        wait_ms(12000, NULL, NULL);
        CHECK(!c->got_ordrel && c->ndisc == 0, "silence: no end of the connection within 13.5 s (no give-up of our own)");
        CHECK(g_nfo > out0, "silence: the client keeps retransmitting");
        CHECK(tdrv_close(c) == 0, "close goes through while the peer is silent");
        return g_fail != 0;
    }
    if (which == 3) {                                       /* slow reader */
        wait_ms(1500, NULL, NULL);
        CHECK(c->sent < c->txlen || c->rx_total < c->txlen, "slow reader: after 1.5 s the transfer is not finished (flow control stalls it)");
        wait_ms(40000, NULL, NULL);
        CHECK(c->sent == c->txlen, "slow reader: every byte was accepted in the end");
        (void)tdrv_close(c);
        return g_fail != 0;
    }
    if (which == 9) {                                       /* round 55: slow reader that really closes its window (20000 bytes into a 5840-byte window), then ends orderly */
        wait_ms(1500, NULL, NULL);
        CHECK(c->sent < c->txlen, "slow2: after 1.5 s the transfer is not finished (the window closed)");
        wait_ms(60000, c_both, c);
        CHECK(c->sent == c->txlen, "slow2: every byte was accepted in the end");
        CHECK(c->got_ordrel && c->disc_reason == 0, "slow2: the partner ended its side orderly (ORDREL, no abortive disconnect reason) after our FIN");
        wait_ms(2500, NULL, NULL);                          /* let the partner see our ACK of its FIN and log 'CONN closed' */
        (void)tdrv_close(c);
        return g_fail != 0;
    }
    if (which == 10) {                                      /* round 55: the OLD mode slow, same client: it never ends its side after our FIN (the cause of the failed net53slow) */
        wait_ms(40000, c_sent_all, c);
        CHECK(c->sent == c->txlen, "old slow: every byte was accepted");
        wait_ms(8000, c_both, c);
        CHECK(!c->got_ordrel && c->ndisc == 0, "old slow: 8 s after our FIN the partner has NOT ended its side (no FIN, no disconnect): VERIFIED cause of the net53slow failure");
        return g_fail != 0;
    }
    if (which == 4) {                                       /* reset */
        wait_ms(5000, c_both, c);
        CHECK(c->ndisc > 0 && c->disc_reason != 0, "reset: the client gets DISCONNECTED with a reason");
        return g_fail != 0;
    }
    if (which == 11) {                                      /* round 58: an echo stream larger than the partner's 64 KB buffer: every byte back and equal to the NetBye pattern */
        unsigned bad = 0, first = 0;
        wait_ms(120000, c_both, c);
        for (i = 0; i < c->rx_total && i < NB_TOTAL; i++) if (g_back2[i] != g_big[i]) { if (!bad) first = i; bad++; }
        printf("   NetBye echo: sent=%u rx_total=%u bad bytes=%u first bad offset=%u\n", (unsigned)c->sent, (unsigned)c->rx_total, bad, first);
        CHECK(c->rx_total == NB_TOTAL && bad == 0 && c->got_ordrel, "NetBye echo: all 393216 bytes back, equal to nb_byte(i), then the end of the data");
        return g_fail != 0;
    }
    if (which == 12) {                                      /* round 58: more than the partner's echo cap (--echo-cap 8192): a named error, never junk bytes */
        unsigned bad = 0;
        wait_ms(8000, c_both, c);
        for (i = 0; i < c->rx_total && i < sizeof g_tx; i++) if (g_back[i] != g_tx[i]) bad++;
        printf("   echo cap: sent=%u rx_total=%u bad bytes=%u ndisc=%d disc_reason=%u\n", (unsigned)c->sent, (unsigned)c->rx_total, bad, c->ndisc, (unsigned)c->disc_reason);
        CHECK(bad == 0 && c->rx_total <= 8192u, "echo cap: no byte came back that is not the pattern, and at most the cap");
        CHECK(c->ndisc > 0 && c->disc_reason != 0, "echo cap: the partner ended the connection abortively (not an orderly end after junk)");
        return g_fail != 0;
    }
    wait_ms(40000, c_both, c);
    CHECK(c->got_ordrel && c->rx_total == c->txlen && memcmp(g_back, g_tx, c->txlen) == 0, "TCP echo: every byte back and equal, then the end of the data");
    return g_fail != 0;
}

/* ------------------------------------------------------------------------------------------ command line, self-test */
static int parse(int argc, char **argv)
{
    int i;
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--peer") && i + 1 < argc) C.peer_path = argv[++i];
        else if (!strcmp(a, "--emu") && i + 1 < argc) C.emu_path = argv[++i];
        else if (!strcmp(a, "--seconds") && i + 1 < argc) C.seconds = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--mode") && i + 1 < argc) { const char *m = argv[++i]; C.mode_slow = !strcmp(m, "slow"); C.mode_slow2 = !strcmp(m, "slow2"); C.mode_reset = !strcmp(m, "reset"); C.mode_sink = !strcmp(m, "sink"); }
        else if (!strcmp(a, "--no-stamp")) C.stamp = 0;
        else if (!strcmp(a, "--echo-cap") && i + 1 < argc) C.echo_cap = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--slow-bytes") && i + 1 < argc) C.slow_bytes = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--slow-ms") && i + 1 < argc) C.slow_ms = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--reset-after") && i + 1 < argc) C.reset_after = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--silent-after") && i + 1 < argc) C.silent_after = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--loss") && i + 1 < argc) C.loss = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--dup") && i + 1 < argc) C.dup = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--reorder") && i + 1 < argc) C.reorder = (unsigned)atoi(argv[++i]);
        else if (!strcmp(a, "--seed") && i + 1 < argc) C.seed = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(a, "--dns-answer") && i + 1 < argc) { unsigned a1, a2, a3, a4; if (sscanf(argv[++i], "%u.%u.%u.%u", &a1, &a2, &a3, &a4) == 4) C.dns_a = NP_IP(a1, a2, a3, a4); }
        else return -1;
    }
    return 0;
}
static void defaults(void)
{
    memset(&C, 0, sizeof C);
    C.stamp = 1; C.seconds = 600; C.slow_bytes = 100; C.slow_ms = 100; C.dns_a = PARTNER_IP; C.seed = 1; C.mac = PARTNER_MAC; C.ip = PARTNER_IP; C.epoch = 21;
}


/* R3 (parent side): in the partner's log the client's frames of the connection are "F<n> in <len> TCP 10.0.0.4:<p> > 10.0.0.3:7 fl=<hex> len=<n>". After the switch-off the peer must see an RST or a FIN
 * (at most 3 such frames) and NO data frame behind it (fail closed: nothing leaves after the interface went down). */
static int judge_r3(const char *logfile)
{
    FILE *f = fopen(logfile, "r");
    char line[400];
    int last_data = 0, first_end = 0, ends = 0, n = 0, data_after = 0;
    if (!f) { printf("   R3 judge: no partner log\n"); return 1; }
    while (fgets(line, sizeof line, f)) {
        unsigned fl = 0, len = 0;
        char *p;
        n++;
        unstamp(line);
        if (!strstr(line, " in ") || !strstr(line, "TCP 10.0.0.4:") || !(p = strstr(line, " fl="))) continue;
        if (sscanf(p, " fl=%x len=%u", &fl, &len) != 2) continue;
        if (fl & 5u) { if (!first_end) first_end = n; ends++; }
        else if (len > 0) { if (first_end) data_after++; else last_data = n; }
    }
    fclose(f);
    printf("   R3 judge: last data frame at log line %d, first RST/FIN at %d, RST/FIN frames %d, data frames after it %d\n", last_data, first_end, ends, data_after);
    if (!last_data) { printf("   R3 judge: FAIL no data frame of the client at all\n"); return 1; }
    if (!ends || ends > 3) { printf("   R3 judge: FAIL the peer saw %d RST/FIN frames (expected 1..3)\n", ends); return 1; }
    if (data_after) { printf("   R3 judge: FAIL data left after the switch-off\n"); return 1; }
    printf("   R3 judge: PASS\n");
    return 0;
}
/* round 55, slow2 (parent side): the partner log must show a zero window advertised, a LATER reopening, the guest's FIN read after all bytes were consumed, and
 * 'CONN closed rx=<want>' (the orderly close of the partner) AFTER that.  Fail closed: a missing line is a FAIL. */
static int judge_slow2(const char *logfile, unsigned want)
{
    FILE *f = fopen(logfile, "r");
    char line[400];
    int n = 0, zero_at = 0, reopen_at = 0, fin_at = 0, closed_at = 0;
    unsigned rx = 0, dr = 0, tx = 0;
    if (!f) { printf("   slow2 judge: no partner log\n"); return 1; }
    while (fgets(line, sizeof line, f)) {
        n++;
        unstamp(line);
        if (!zero_at && strstr(line, "WINDOW zero-advertised")) zero_at = n;
        else if (zero_at && !reopen_at && strstr(line, "WINDOW reopened")) reopen_at = n;
        else if (!fin_at && strstr(line, "CONN guest FIN read")) fin_at = n;
        else if (!closed_at && sscanf(line, "CONN closed rx=%u tx=%u disc_reason=%u", &rx, &tx, &dr) == 3) closed_at = n;
    }
    fclose(f);
    printf("   slow2 judge: zero window at log line %d, reopening %d, guest FIN read %d, CONN closed %d (rx=%u, wanted %u)\n", zero_at, reopen_at, fin_at, closed_at, rx, want);
    if (!zero_at) { printf("   slow2 judge: FAIL the window never closed (no zero-window advertisement)\n"); return 1; }
    if (!reopen_at) { printf("   slow2 judge: FAIL the closed window never reopened\n"); return 1; }
    if (!fin_at || fin_at < reopen_at) { printf("   slow2 judge: FAIL the guest's FIN was not read after the reopening\n"); return 1; }
    if (!closed_at || closed_at < fin_at) { printf("   slow2 judge: FAIL no orderly close of the partner after the guest's FIN\n"); return 1; }
    if (dr != 0) { printf("   slow2 judge: FAIL the partner closed with disc_reason=%u (an abortive end)\n", dr); return 1; }
    if (rx != want) { printf("   slow2 judge: FAIL the partner received %u bytes, wanted %u\n", rx, want); return 1; }
    printf("   slow2 judge: PASS\n");
    return 0;
}
/* round 58: the partner log of the over-cap scenario must carry the NAMED error line */
static int judge_echo_overflow(const char *logfile)
{
    FILE *f = fopen(logfile, "r");
    char line[400];
    unsigned rx = 0, cap = 0;
    int found = 0;
    if (!f) { printf("   echo judge: no partner log\n"); return 1; }
    while (fgets(line, sizeof line, f)) if (unstamp(line), sscanf(line, "CONN error: echo buffer overflow rx_total=%u cap=%u", &rx, &cap) == 2) found = 1;
    fclose(f);
    printf("   echo judge: %s (rx_total=%u cap=%u)\n", found ? "named error line found" : "FAIL no 'CONN error: echo buffer overflow' line", rx, cap);
    return found && cap == 8192u && rx > cap ? 0 : 1;
}
typedef struct { const char *name; const char *args; int which; int dhcp; } scen_t;
static int selftest(const char *dir)
{
    static const scen_t S[] = {
        { "TCP echo, 20000 bytes",                      "--mode echo", 0, 0 },
        { "UDP echo, 7 datagrams of 1..1400 bytes",     "--mode echo", 2, 0 },
        { "DHCP (no host name) + DNS through the peer", "--mode echo", 7, 1 },
        { "slow reader (100 B / 100 ms)",               "--mode slow --slow-bytes 100 --slow-ms 100", 3, 0 },
        { "reset after 1000 bytes",                     "--mode reset --reset-after 1000", 4, 0 },
        { "silence after 10 frames",                    "--mode echo --silent-after 10", 6, 0 },
        { "loss 5, dup 5, reorder 5 (seed 7), 20000 B", "--mode echo --loss 5 --dup 5 --reorder 5 --seed 7", 5, 0 },
        { "R3: interface down while established",       "--mode sink", 8, 0 },
        { "slow2: closed window, reopening, orderly close", "--mode slow2 --slow-bytes 400 --slow-ms 100", 9, 0 },
        { "round 58: NetBye stream, 393216 bytes echoed (> 64 KB)", "--mode echo", 11, 0 },
        { "round 58: echo over its cap (8192): named error, no junk", "--mode echo --echo-cap 8192", 12, 0 },
        { "old mode slow never closes after the guest's FIN (the slow2 judge must FAIL on its log)", "--mode slow --slow-bytes 400 --slow-ms 100", 10, 0 },
    };
    unsigned i, bad = 0;
    printf("tcp_partner self-test (AF_UNIX datagrams only; a client NetStack at 10.0.0.4 against a partner process per scenario)\n");
    {   /* the R3 judge must itself be able to fail: four synthetic partner logs */
        static const struct { const char *name; const char *text; int expect; } J[] = {
            { "ok: data, one RST, nothing after",  "F1 in 60 TCP 10.0.0.4:5000 > 10.0.0.3:7 fl=18 len=100\nF2 in 54 TCP 10.0.0.4:5000 > 10.0.0.3:7 fl=14 len=0\n", 0 },
            { "no RST/FIN at all (silent drop)",   "F1 in 60 TCP 10.0.0.4:5000 > 10.0.0.3:7 fl=18 len=100\n", 1 },
            { "data after the RST",                "F1 in 60 TCP 10.0.0.4:5000 > 10.0.0.3:7 fl=18 len=100\nF2 in 54 TCP 10.0.0.4:5000 > 10.0.0.3:7 fl=14 len=0\nF3 in 60 TCP 10.0.0.4:5000 > 10.0.0.3:7 fl=18 len=50\n", 1 },
            { "four RST frames",                   "F1 in 60 TCP 10.0.0.4:5000 > 10.0.0.3:7 fl=18 len=100\nF2 in 54 TCP 10.0.0.4:5000 > 10.0.0.3:7 fl=04 len=0\nF3 in 54 TCP 10.0.0.4:5000 > 10.0.0.3:7 fl=04 len=0\nF4 in 54 TCP 10.0.0.4:5000 > 10.0.0.3:7 fl=04 len=0\nF5 in 54 TCP 10.0.0.4:5000 > 10.0.0.3:7 fl=04 len=0\n", 1 },
        };
        unsigned k;
        char jf[300];
        snprintf(jf, sizeof jf, "%s/judge_r3.log", dir);
        for (k = 0; k < sizeof J / sizeof J[0]; k++) {
            FILE *f = fopen(jf, "w");
            int got;
            if (!f) { printf("judge self-check: cannot write %s\n", jf); return 1; }
            fputs(J[k].text, f); fclose(f);
            got = judge_r3(jf) != 0;
            printf("judge self-check %u (%s): %s\n", k + 1, J[k].name, got == J[k].expect ? "as expected" : "WRONG");
            if (got != J[k].expect) return 1;
        }
    }
    {   /* the slow2 judge must itself be able to fail: made-up partner logs */
        static const struct { const char *name; const char *text; int expect; } J[] = {
            { "ok",                           "WINDOW zero-advertised (F9)\nWINDOW reopened win=400 (F12)\nCONN guest FIN read, rx=20000 all consumed: sending our FIN\nCONN closed rx=20000 tx=0 disc_reason=0 ndisc=0\n", 0 },
            { "window never closed",          "CONN guest FIN read, rx=20000 all consumed: sending our FIN\nCONN closed rx=20000 tx=0 disc_reason=0 ndisc=0\n", 1 },
            { "closed, never reopened",       "WINDOW zero-advertised (F9)\nCONN guest FIN read, rx=20000 all consumed: sending our FIN\nCONN closed rx=20000 tx=0 disc_reason=0 ndisc=0\n", 1 },
            { "reopened before it closed",    "WINDOW reopened win=400 (F3)\nWINDOW zero-advertised (F9)\nCONN guest FIN read, rx=20000 all consumed: sending our FIN\nCONN closed rx=20000 tx=0 disc_reason=0 ndisc=0\n", 1 },
            { "no CONN closed (mode slow)",   "WINDOW zero-advertised (F9)\nWINDOW reopened win=400 (F12)\n", 1 },
            { "closed with a reset reason",   "WINDOW zero-advertised (F9)\nWINDOW reopened win=400 (F12)\nCONN guest FIN read, rx=20000 all consumed: sending our FIN\nCONN closed rx=20000 tx=0 disc_reason=3 ndisc=1\n", 1 },
            { "wrong byte count",             "WINDOW zero-advertised (F9)\nWINDOW reopened win=400 (F12)\nCONN guest FIN read, rx=19000 all consumed: sending our FIN\nCONN closed rx=19000 tx=0 disc_reason=0 ndisc=0\n", 1 },
        };
        unsigned k;
        char jf[300];
        snprintf(jf, sizeof jf, "%s/judge_slow2.log", dir);
        for (k = 0; k < sizeof J / sizeof J[0]; k++) {
            FILE *f = fopen(jf, "w");
            int got;
            if (!f) { printf("judge self-check: cannot write %s\n", jf); return 1; }
            fputs(J[k].text, f); fclose(f);
            got = judge_slow2(jf, 20000u) != 0;
            printf("slow2 judge self-check %u (%s): %s\n", k + 1, J[k].name, got == J[k].expect ? "as expected" : "WRONG");
            if (got != J[k].expect) return 1;
        }
    }
    for (i = 0; i < sizeof S / sizeof S[0]; i++) {
        char pp[200], ep[200], lf[200], args[700];
        int ppid, cpid, rc;
        snprintf(pp, sizeof pp, "%s/peer%u.sock", dir, i); snprintf(ep, sizeof ep, "%s/cli%u.sock", dir, i); snprintf(lf, sizeof lf, "%s/partner%u.log", dir, i);
        printf("== scenario %u: %s\n", i + 1, S[i].name);
        ppid = pio_fork();
        if (ppid == 0) {
            char *argv[40];
            int argc = 0;
            char *t;
            defaults();
            snprintf(args, sizeof args, "x --peer %s --emu %s --seconds 20 %s", pp, ep, S[i].args);
            for (t = strtok(args, " "); t && argc < 38; t = strtok(NULL, " ")) argv[argc++] = t;
            if (parse(argc, argv) != 0) pio_exit(2);
            C.fd = pio_open(pp);
            if (C.fd < 0) pio_exit(3);
            if (!freopen(lf, "w", stdout)) pio_exit(4);
            setvbuf(stdout, NULL, _IOLBF, 0);
            pio_exit(serve());
        }
        pio_sleep_ms(300);
        cpid = pio_fork();
        if (cpid == 0) {
            defaults();
            C.peer_path = pp; C.emu_path = ep; C.mac = CLIENT_MAC; C.ip = CLIENT_IP; C.epoch = 22; C.dhcp = S[i].dhcp; C.client = 1;
            C.fd = pio_open(ep);
            if (C.fd < 0) pio_exit(3);
            (void)client_scenario(S[i].which);
            printf("   client: %d checks passed, %d failed\n", g_pass, g_fail);
            pio_exit(g_fail ? 1 : 0);
        }
        rc = pio_wait(cpid);
        pio_kill(ppid); (void)pio_wait(ppid);
        if (S[i].which == 8 && rc == 0) rc = judge_r3(lf);
        if (S[i].which == 9 && rc == 0) rc = judge_slow2(lf, (unsigned)sizeof g_tx);
        if (S[i].which == 12 && rc == 0) rc = judge_echo_overflow(lf);
        if (S[i].which == 10 && rc == 0) rc = judge_slow2(lf, (unsigned)sizeof g_tx) != 0 ? 0 : 1;      /* the old mode's log must NOT satisfy the new judge */
        printf("   -> %s\n", rc == 0 ? "PASS" : "FAIL");
        if (rc != 0) bad++;
    }
    printf("tcp_partner selftest: %u of %u scenarios failed\n", bad, (unsigned)(sizeof S / sizeof S[0]));
    return bad != 0;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc >= 3 && !strcmp(argv[1], "--selftest")) return selftest(argv[2]);
    defaults();
    if (parse(argc, argv) != 0 || !C.peer_path || !C.emu_path) { fprintf(stderr, "usage: tcp_partner --peer PATH --emu PATH [options] | --selftest DIR\n"); return 2; }
    C.fd = pio_open(C.peer_path);
    if (C.fd < 0) return 1;
    return serve();
}
