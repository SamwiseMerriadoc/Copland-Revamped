/*
 * ns_efuzz.c -- frame fuzzer for the Ethernet side of the NetStack.
 *
 *   ns_efuzz <seed> <iterations> [--lowmem]
 *
 * Deterministic (xorshift64 from the seed, virtual clock).  The fake module of ethdrv.h plays the NIC; frames reach the stack
 * through FRAME_IN from four sources:
 *   - generated frames: Ethernet (runts, 1514 bytes, VLAN, multicast/broadcast/own addresses), ARP (bad hardware/protocol types and
 *     lengths), IPv4 (bad version, IHL, total length, options, fragments, TTL, bad checksums), ICMP, UDP (DHCP client port, our
 *     UDP endpoint, the source port of our DNS queries, bad lengths and checksums), TCP (bad flags, sequence numbers, option bytes,
 *     bad data offset) and DHCP / DNS messages;
 *   - the replies of the in-memory peer (netpeer.h: DHCP, DNS with its BAD answers, ICMP, ARP), each one mutated with probability 1/3;
 *   - a small TCP peer that answers the stack's own SYN / data / FIN so connections really open (in both directions), mutated likewise;
 *   - mutated copies of earlier frames (bit flips, special bytes, truncation, extension, splices, 16-bit special values),
 *     with the IP / transport checksums repaired in half of the cases so the damage reaches the protocol code.
 * Between frames the module issues requests (PING, DNS_QUERY, LINK, SUSPEND/RESUME, IFACE_DOWN/UP, SET_ADDR, TCP/UDP endpoint calls),
 * the clock jumps (milliseconds up to two hours) so timers, leases and retransmissions fire, and the peer's behaviour changes.
 * The run is cut into 8 cycles; each ends with ns_destroy and the lwIP heap/pools must equal their values at the start of the cycle.
 *
 * Checked: no crash or sanitizer report (ASan + UBSan builds), ns_check() == 0 every 128 iterations, every FRAME_OUT is well formed
 * (14..1514 bytes, our source MAC, valid IPv4 header and header checksum), every event type is known, no protocol violation seen by
 * the fake module (offsets, credits, order), the lwIP counters return to the start values.
 */
#include <stdint.h>

#include "ethdrv.h"
#include "lwip/stats.h"

static uint64_t rs;
static uint32_t R(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 11); }
static uint32_t rn(uint32_t n) { return n ? R() % n : 0; }
static int      pr(unsigned pct) { return (int)(rn(100) < pct); }

#define US_IP  NP_IP(10, 0, 0, 9)
static const uint8_t PEER_OTHER[6] = { 0x02, 0, 0, 0, 0x77, 0x01 };
static uint32_t g_us_ip = US_IP;                   /* address we believe we have (DHCP: the offer) */

/* ------------------------------------------------------------------------------------------------ statistics */
static unsigned long g_iter;
static unsigned long g_calm_until;                /* start of a cycle: no disturbing requests, no ARP naming our address, so the DHCP handshake can finish (BOUND is reached) */
static unsigned long st_gen[16], st_mut, st_injected, st_accepted, st_rejected, st_out, st_out_bad, st_events[256];
static unsigned st_tcp_syn_ack, st_tcp_data, st_cycles, st_restart_bad;
static unsigned g_viol, st_bound, st_dnsok, st_pingok, st_dnsres;
#define VIOL(msg) do { g_viol++; g_fail++; printf("  VIOLATION it %lu: %s\n", g_iter, msg); } while (0)

/* ------------------------------------------------------------------------------------------------ TCP peer */
typedef struct tconn { int used; uint16_t us_port, th_port; uint32_t th_next, us_next; int th_syn_done; } tconn;
static tconn tc[8];
static unsigned tc_next;
static struct { uint16_t len; uint8_t d[1520]; } g_resp[64]; static unsigned g_nresp;       /* responses prepared by the sink, injected at the next opportunity */

static size_t build_tcp(uint8_t *f, const uint8_t *dmac, const uint8_t *smac, uint32_t sip, uint32_t dip, unsigned sp, unsigned dp,
                        uint32_t seq, uint32_t ack, unsigned flags, unsigned win, const uint8_t *data, size_t dn, unsigned optwords, int good_sum)
{
    uint8_t t[1600];
    uint8_t ph[12];
    uint32_t s;
    size_t i, o, hl = 20u + 4u * optwords;
    np_w16(t, sp); np_w16(t + 2, dp); np_w32(t + 4, seq); np_w32(t + 8, ack);
    t[12] = (uint8_t)((hl / 4u) << 4); t[13] = (uint8_t)flags; np_w16(t + 14, win); np_w16(t + 16, 0); np_w16(t + 18, 0);
    for (i = 20; i < hl; i++) t[i] = (uint8_t)R();
    if (dn) memcpy(t + hl, data, dn);
    np_w32(ph, sip); np_w32(ph + 4, dip); ph[8] = 0; ph[9] = 6; np_w16(ph + 10, (unsigned)(hl + dn));
    s = np_sum(ph, 12, 0); s = np_sum(t, hl + dn, s);
    np_w16(t + 16, (unsigned)(~s & 0xFFFFu) ^ (good_sum ? 0u : 0x0100u));
    o = np_eth(f, dmac, smac, NP_ETH_IP);
    return o + np_ip(f + o, 6, sip, dip, t, hl + dn, (unsigned)R() & 0xFFFFu, 0, 0);
}

static tconn *tc_find(unsigned us_port, unsigned th_port, int create)
{
    unsigned i;
    for (i = 0; i < 8; i++) if (tc[i].used && tc[i].us_port == us_port && tc[i].th_port == th_port) return &tc[i];
    if (!create) return NULL;
    tc_next = (tc_next + 1u) & 7u;
    memset(&tc[tc_next], 0, sizeof tc[0]);
    tc[tc_next].used = 1; tc[tc_next].us_port = (uint16_t)us_port; tc[tc_next].th_port = (uint16_t)th_port;
    return &tc[tc_next];
}

static void resp_add(const uint8_t *f, size_t n)
{
    if (g_nresp < 64 && n <= 1514) { memcpy(g_resp[g_nresp].d, f, n); g_resp[g_nresp].len = (uint16_t)n; g_nresp++; }
}

/* a TCP segment of ours to the peer's address: remember the connection and answer it */
static void tcp_peer_rx(const uint8_t *f, size_t n)
{
    unsigned hl = (unsigned)(f[14] & 15) * 4u, th, flags, sp, dp, dn;
    uint32_t seq, ack, sip = np_r32(f + 26), dip = np_r32(f + 30);
    const uint8_t *t = f + 14 + hl;
    tconn *c;
    uint8_t r[1600];
    size_t k;
    if (n < 14 + hl + 20 || hl < 20) return;
    th = (unsigned)(t[12] >> 4) * 4u;
    if (th < 20 || 14 + hl + th > n) return;
    sp = np_r16(t); dp = np_r16(t + 2); seq = np_r32(t + 4); ack = np_r32(t + 8); flags = t[13];
    dn = (unsigned)(n - 14 - hl - th);
    c = tc_find(sp, dp, 1);
    (void)ack;
    if (flags & 0x04) { c->used = 0; return; }                                       /* RST: forget */
    if ((flags & 0x12) == 0x02) {                                                    /* our SYN: SYN+ACK */
        c->th_next = R() | 1u; c->us_next = seq + 1u;
        k = build_tcp(r, f + 6, PEER_OTHER, dip, sip, dp, sp, c->th_next, c->us_next, 0x12, 4096, NULL, 0, 0, 1);
        c->th_next++; c->th_syn_done = 1; st_tcp_syn_ack++;
        memcpy(r, f + 6, 6);
        resp_add(r, k);
        return;
    }
    if (flags & 0x10) c->th_syn_done = 1;
    c->us_next = seq + dn + ((flags & 0x03) ? 1u : 0u);
    if ((dn || (flags & 0x01)) && c->th_syn_done) {                                  /* data or FIN of ours: ACK it (sometimes with data / FIN back) */
        uint8_t d[600];
        unsigned back = pr(25) ? rn(600) : 0, i;
        for (i = 0; i < back; i++) d[i] = (uint8_t)R();
        k = build_tcp(r, f + 6, PEER_OTHER, dip, sip, dp, sp, c->th_next, c->us_next, 0x10 | (back && pr(10) ? 0x08 : 0) | (pr(8) ? 0x01 : 0), 4096, d, back, 0, 1);
        c->th_next += back; st_tcp_data++;
        memcpy(r, f + 6, 6);
        resp_add(r, k);
    }
}

/* ------------------------------------------------------------------------------------------------ frame sink */
static unsigned sink_check(const uint8_t *f, unsigned n)
{
    if (n < 14 || n > 1514) { VIOL("FRAME_OUT length"); return 0; }
    if (memcmp(f + 6, US_MAC, 6) != 0) { VIOL("FRAME_OUT source MAC is not ours"); return 0; }
    if (f[12] == 0x08 && f[13] == 0x00) {
        unsigned hl, tot;
        if (n < 34) { VIOL("FRAME_OUT IPv4 frame shorter than a header"); return 0; }
        hl = (unsigned)(f[14] & 15) * 4u; tot = np_r16(f + 16);
        if ((f[14] >> 4) != 4 || hl < 20 || 14 + hl > n || tot < hl || 14 + tot > n) { VIOL("FRAME_OUT IPv4 header fields"); return 0; }
        if (np_csum(f + 14, hl) != 0) { VIOL("FRAME_OUT IPv4 header checksum"); return 0; }
        if ((np_r16(f + 20) & 0x3FFF) != 0) { VIOL("FRAME_OUT IPv4 fragment (IP_FRAG is off)"); return 0; }
    }
    return 1;
}

static void fz_sink(const uint8_t *f, unsigned n)
{
    st_out++;
    if (!sink_check(f, n)) { st_out_bad++; return; }
    peer_rx(&P, f, n);
    if (n >= 54 && f[12] == 0x08 && f[13] == 0x00 && f[23] == 6 && (f[14] & 15) == 5) tcp_peer_rx(f, n);
}

/* ------------------------------------------------------------------------------------------------ mutation */
static void fix_sums(uint8_t *f, size_t n)
{
    unsigned hl, tot;
    if (n < 34 || f[12] != 0x08 || f[13] != 0x00 || (f[14] >> 4) != 4) return;
    hl = (unsigned)(f[14] & 15) * 4u; tot = np_r16(f + 16);
    if (hl < 20 || 14 + hl > n || tot < hl || 14 + tot > n) return;
    np_w16(f + 24, 0); np_w16(f + 24, np_csum(f + 14, hl));
    if (np_r16(f + 20) & 0x3FFF) return;
    if (f[23] == 1 && tot >= hl + 4) { np_w16(f + 14 + hl + 2, 0); np_w16(f + 14 + hl + 2, np_csum(f + 14 + hl, tot - hl)); }
    else if (f[23] == 17 && tot >= hl + 8) {
        uint8_t ph[12]; uint32_t s; unsigned c;
        np_w16(f + 14 + hl + 6, 0);
        np_w32(ph, np_r32(f + 26)); np_w32(ph + 4, np_r32(f + 30)); ph[8] = 0; ph[9] = 17; np_w16(ph + 10, tot - hl);
        s = np_sum(ph, 12, 0); s = np_sum(f + 14 + hl, tot - hl, s); c = (unsigned)(~s & 0xFFFFu); if (!c) c = 0xFFFF;
        np_w16(f + 14 + hl + 6, c);
    } else if (f[23] == 6 && tot >= hl + 20) {
        uint8_t ph[12]; uint32_t s;
        np_w16(f + 14 + hl + 16, 0);
        np_w32(ph, np_r32(f + 26)); np_w32(ph + 4, np_r32(f + 30)); ph[8] = 0; ph[9] = 6; np_w16(ph + 10, tot - hl);
        s = np_sum(ph, 12, 0); s = np_sum(f + 14 + hl, tot - hl, s);
        np_w16(f + 14 + hl + 16, (unsigned)(~s & 0xFFFFu));
    }
}

static const uint16_t SPEC16[] = { 0, 1, 0x7FFF, 0x8000, 0xFFFF, 0x00FF, 0xFF00, 0x0100, 0x05DC, 0x0800, 0x0806, 0x8100 };
static const uint8_t  SPEC8[]  = { 0, 1, 0x7F, 0x80, 0xFF, 0x3F, 0x40, 0xC0, 0x45, 0x0F };

static void mutate(uint8_t *f, size_t *np)
{
    size_t n = *np;
    unsigned k, ops = 1u + rn(4);
    st_mut++;
    for (k = 0; k < ops; k++) {
        switch (rn(9)) {
        case 0: if (n) { unsigned b, nb = 1u + rn(8); for (b = 0; b < nb; b++) f[rn((uint32_t)n)] ^= (uint8_t)(1u << rn(8)); } break;
        case 1: if (n) f[rn((uint32_t)n)] = SPEC8[rn(sizeof SPEC8)]; break;
        case 2: if (n) f[rn((uint32_t)n)] = (uint8_t)R(); break;
        case 3: if (n > 1) n = rn((uint32_t)n + 1u); break;                                   /* truncate (also to 0..13) */
        case 4: { size_t add = rn(80); size_t i; if (n + add <= 1514) { for (i = 0; i < add; i++) f[n + i] = (uint8_t)R(); n += add; } } break;
        case 5: if (n > 4) { size_t a = rn((uint32_t)n - 1u), b = rn((uint32_t)n - 1u), l = 1u + rn(16); if (a + l > n) l = n - a; if (b + l > n) l = n - b; memmove(f + b, f + a, l); } break;
        case 6: if (n > 3) { size_t o = rn((uint32_t)n - 1u); uint16_t v = SPEC16[rn(sizeof SPEC16 / sizeof SPEC16[0])]; f[o] = (uint8_t)(v >> 8); f[o + 1] = (uint8_t)v; } break;
        case 7: if (n > 20) { size_t o = 14u + rn(20); if (o < n) f[o] = SPEC8[rn(sizeof SPEC8)]; } break;       /* the IP header region */
        default: if (n > 2) { size_t a = rn((uint32_t)n), b = rn((uint32_t)n); uint8_t t = f[a]; f[a] = f[b]; f[b] = t; } break;
        }
    }
    if (pr(50)) fix_sums(f, n);
    *np = n;
}

static void deliver_filter(uint8_t *f, size_t *n)
{
    int dhcp_reply = (*n > 44 && f[12] == 0x08 && f[13] == 0 && f[23] == 17 && np_r16(f + 34) == 67);   /* mutated less often: the handshake needs four good frames in a row */
    if (pr(dhcp_reply ? 8 : 33)) mutate(f, n);
    if (pr(2)) *n = 0;                                                                        /* the cable loses it */
}

/* ------------------------------------------------------------------------------------------------ generators */
static const uint8_t *pick_dmac(void)
{
    static const uint8_t mc[6] = { 0x01, 0x00, 0x5E, 0x00, 0x00, 0x01 }, other[6] = { 0x02, 0, 0, 0, 0x55, 0x66 }, v6[6] = { 0x33, 0x33, 0, 0, 0, 1 };
    switch (rn(10)) {
    case 0: case 1: return NP_BCAST;
    case 2: return mc;
    case 3: return other;
    case 4: return v6;
    default: return US_MAC;
    }
}
static const uint8_t *pick_smac(void)
{
    static const uint8_t mc[6] = { 0x03, 0, 0, 0, 0, 1 }, zero[6] = { 0 }, z2[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    switch (rn(14)) {
    case 0: return mc;
    case 1: return US_MAC;
    case 2: return zero;
    case 3: return z2;
    case 4: case 5: return PEER_OTHER;
    default: return P.mac;
    }
}
static uint32_t pick_ip(int ours_bias)
{
    switch (rn(ours_bias ? 6 : 10)) {
    case 0: return g_us_ip;
    case 1: return g_us_ip;
    case 2: return ours_bias ? g_us_ip : P.srv_ip;
    case 3: return 0xFFFFFFFFu;
    case 4: return NP_IP(10, 0, 0, 255);
    case 5: return ours_bias ? g_us_ip : 0;
    case 6: return NP_IP(127, 0, 0, 1);
    case 7: return NP_IP(224, 0, 0, 251);
    case 8: return R();
    default: return P.srv_ip;
    }
}

static size_t gen_arp(uint8_t *f)
{
    if (g_iter < g_calm_until) { uint8_t sha2[6]; size_t k; memcpy(sha2, PEER_OTHER, 6); return np_frame_arp(f, NP_BCAST, sha2, 1, PEER_OTHER, NP_IP(10, 0, 0, 20 + rn(200)), NP_BCAST, NP_IP(10, 0, 0, 20 + rn(200))) + (k = 0); }
    uint8_t sha[6], tha[6];
    size_t n;
    memcpy(sha, pick_smac(), 6); memcpy(tha, pr(50) ? US_MAC : (const uint8_t *)NP_BCAST, 6);
    n = np_frame_arp(f, pr(60) ? NP_BCAST : pick_dmac(), sha, pr(65) ? 1 : pr(70) ? 2 : rn(6), pr(80) ? sha : PEER_OTHER, pr(30) ? 0 : (pr(93) ? (pr(60) ? P.srv_ip : NP_IP(10, 0, 0, 20 + rn(200))) : pick_ip(0)), tha, pr(25) ? g_us_ip : pick_ip(0));
    if (pr(20)) np_w16(f + 14, rn(4));                       /* hardware type */
    if (pr(20)) np_w16(f + 16, SPEC16[rn(sizeof SPEC16 / sizeof SPEC16[0])]);
    if (pr(10)) f[18] = (uint8_t)rn(9);
    if (pr(10)) f[19] = (uint8_t)rn(9);
    if (pr(15)) n = rn(64) + 1;
    return n;
}

static size_t gen_ip_wrap(uint8_t *f, unsigned proto, const uint8_t *pl, size_t pn)
{
    size_t o = np_eth(f, pick_dmac(), pick_smac(), pr(97) ? NP_ETH_IP : SPEC16[rn(sizeof SPEC16 / sizeof SPEC16[0])]), n;
    unsigned extra = pr(80) ? 0 : rn(11), frag = 0;
    uint32_t src = pick_ip(0), dst = pick_ip(1);
    if (pr(80)) src = P.srv_ip;
    if (pr(8)) frag = pr(50) ? 0x2000u : (rn(0x2000u) | (pr(50) ? 0x2000u : 0u));
    else if (pr(10)) frag = 0x4000u;
    n = o + np_ip(f + o, proto, src, dst, pl, pn, R() & 0xFFFFu, frag, extra);
    if (extra && pr(60)) { size_t i; for (i = 0; i < extra * 4u; i++) f[o + 20 + i] = (uint8_t)R(); }        /* random option bytes */
    if (pr(6)) f[o] = (uint8_t)((R() & 0xF0u) | (f[o] & 0x0Fu));                                              /* version */
    if (pr(6)) f[o] = (uint8_t)((f[o] & 0xF0u) | rn(16));                                                     /* IHL 0..15 */
    if (pr(6)) f[o + 8] = (uint8_t)rn(3);                                                                     /* TTL 0..2 */
    if (pr(8)) np_w16(f + o + 2, rn(1600));                                                                   /* total length */
    if (pr(4)) { size_t pad = rn(40), i; if (n + pad <= 1514) { for (i = 0; i < pad; i++) f[n + i] = (uint8_t)R(); n += pad; } }   /* Ethernet padding */
    if (pr(20)) np_w16(f + o + 10, R() & 0xFFFFu);                                                            /* bad header checksum */
    else if (pr(70)) np_w16(f + o + 10, 0), np_w16(f + o + 10, np_csum(f + o, (size_t)(f[o] & 15) * 4u));   /* repair after the edits above */
    return n;
}

static size_t gen_icmp(uint8_t *f)
{
    uint8_t ic[1480];
    size_t dn = pr(70) ? rn(100) : rn(1450), i, n;
    static const uint8_t types[] = { 8, 8, 8, 0, 0, 3, 11, 5, 13, 17, 4, 30, 9, 10 };
    ic[0] = pr(85) ? types[rn(sizeof types)] : (uint8_t)R(); ic[1] = (uint8_t)(pr(70) ? 0 : rn(16)); np_w16(ic + 2, 0);
    np_w16(ic + 4, pr(60) ? 0x4E00u + rn(2) : R() & 0xFFFFu); np_w16(ic + 6, pr(60) ? 1u + rn(20) : R() & 0xFFFFu);
    for (i = 0; i < dn; i++) ic[8 + i] = pr(80) ? (uint8_t)(0x41u + i) : (uint8_t)R();
    n = 8 + dn;
    if (pr(10)) n = rn(10);
    np_w16(ic + 2, n >= 4 ? (unsigned)(np_csum(ic, n) ^ (pr(15) ? 0x0101u : 0u)) : 0u);
    return gen_ip_wrap(f, 1, ic, n);
}

static size_t gen_udp(uint8_t *f)
{
    uint8_t u[1500], pl[1480];
    size_t pn = 0, i, un;
    unsigned sport, dport;
    uint32_t src = pr(70) ? P.srv_ip : pick_ip(0), dst = g_us_ip;
    unsigned uk = rn(6);
    if (uk == 0 && g_iter < g_calm_until) uk = 2;
    switch (uk) {
    case 0: sport = 67; dport = 68; { size_t k = np_dhcp_msg(&P, pl, pr(80) ? 2u + rn(2) : rn(10), US_MAC, pr(60) ? P.xid : R(), pr(60) ? P.offer_ip : R(), pr(10) ? R() : 0); pn = k; }
            if (pr(40) && pn > 240) { unsigned m = 1u + rn(4); while (m--) pl[240 + rn((uint32_t)pn - 240u)] = (uint8_t)R(); }
            if (pr(15)) pn = rn(pn + 1u);
            break;
    case 1: sport = 53; dport = P.last_dns_sport ? P.last_dns_sport : 1024u + rn(60000); pn = rn(120); for (i = 0; i < pn; i++) pl[i] = (uint8_t)R();
            if (pn >= 12) { np_w16(pl, P.last_dns_id); pl[2] = (uint8_t)(0x80u | (pr(30) ? rn(256) : 0u)); np_w16(pl + 4, pr(70) ? 1u : rn(4)); np_w16(pl + 6, rn(5)); np_w16(pl + 8, 0); np_w16(pl + 10, 0); }
            if (pn > 12 && pr(70)) { pl[12] = 0; if (pn > 17) { np_w16(pl + 13, 1); np_w16(pl + 15, 1); } }
            break;
    case 2: sport = 1024u + rn(60000); dport = 7001; pn = rn(1400); for (i = 0; i < pn; i++) pl[i] = (uint8_t)R(); break;
    case 3: sport = 1024u + rn(60000); dport = pr(50) ? 7001u : 7u + rn(100); pn = rn(40); for (i = 0; i < pn; i++) pl[i] = (uint8_t)R(); break;
    default: sport = pr(50) ? 53u : R() & 0xFFFFu; dport = R() & 0xFFFFu; pn = rn(300); for (i = 0; i < pn; i++) pl[i] = (uint8_t)R(); break;
    }
    un = np_udp(u, sport, dport, pl, pn, src, dst);
    if (pr(12)) np_w16(u + 4, rn(1500));                                                         /* UDP length */
    if (pr(10)) np_w16(u + 6, 0);                                                                /* no checksum */
    else if (pr(15)) np_w16(u + 6, R() & 0xFFFFu);                                               /* bad checksum */
    {
        size_t k = gen_ip_wrap(f, 17, u, un);
        if (pr(75)) { memcpy(f + 6, P.mac, 6); memcpy(f, US_MAC, 6); np_w32(f + 26, src); np_w32(f + 30, dst); fix_sums(f, k); if (pr(10)) np_w16(f + 14 + 20 + 6, 0); }
        return k;
    }
}

static size_t gen_tcp(uint8_t *f)
{
    uint8_t d[1480];
    unsigned i, flags, dn = pr(60) ? 0 : rn(1400), th_port, us_port, ow = pr(85) ? 0 : rn(11);
    uint32_t seq, ack;
    unsigned ti = rn(8);
    tconn *c = tc[ti].used ? &tc[ti] : NULL;
    size_t n;
    for (i = 0; i < dn; i++) d[i] = (uint8_t)R();
    flags = pr(25) ? 0x02u : pr(60) ? 0x10u : (R() & 0x3Fu);
    if (pr(50)) { th_port = 1024u + rn(4); us_port = 7000; seq = R(); ack = R(); }        /* a new connection to our listener */
    else if (c) { th_port = c->th_port; us_port = c->us_port; seq = pr(80) ? c->th_next + (pr(20) ? rn(100000) : 0u) : R(); ack = pr(80) ? c->us_next + (pr(20) ? rn(3000) : 0u) : R(); }
    else { th_port = 1024u + rn(60000); us_port = rn(10000); seq = R(); ack = R(); }
    if (pr(10)) us_port = R() & 0xFFFFu;
    n = build_tcp(f, US_MAC, pr(90) ? P.mac : pick_smac(), pr(85) ? P.srv_ip : pick_ip(0), pr(90) ? g_us_ip : pick_ip(1), th_port, us_port, seq, ack, flags,
                  pr(80) ? 4096u : R() & 0xFFFFu, d, dn, ow, !pr(15));
    if (pr(8)) f[14 + 20 + 12] = (uint8_t)(rn(16) << 4);                                      /* data offset 0..15 */
    if (pr(8)) { size_t i2; for (i2 = 14 + 20 + 20; i2 < n && i2 < 14 + 20 + 20 + 40; i2++) f[i2] = (uint8_t)R(); }   /* option bytes: kinds, lengths */
    if (pr(10)) fix_sums(f, n);
    if (c && pr(30)) { c->th_next += dn; }
    return n;
}

static size_t gen_dhcp_frame(uint8_t *f)
{
    uint8_t b[400];
    size_t k = np_dhcp_msg(&P, b, 1u + rn(7), US_MAC, pr(70) ? P.xid : R(), pr(70) ? P.offer_ip : R(), pr(20) ? g_us_ip : 0u), o;
    if (pr(30) && k > 240) { unsigned m = 1u + rn(6); while (m--) b[236 + rn((uint32_t)k - 236u)] = (uint8_t)R(); }
    o = np_frame_udp(f, pr(50) ? NP_BCAST : US_MAC, P.mac, P.srv_ip, pr(50) ? 0xFFFFFFFFu : g_us_ip, 67, 68, b, k);
    return o;
}

static uint8_t g_last[16][1600]; static size_t g_lastn[16]; static unsigned g_nlast;

static size_t gen_frame(uint8_t *f)
{
    size_t n = 0;
    unsigned kind = rn(100);
    if (g_iter < g_calm_until) kind = 10 + rn(50);                                /* calm start: only ICMP, UDP, TCP */
    if      (kind < 12) { n = gen_arp(f); st_gen[0]++; }
    else if (kind < 22) { n = gen_icmp(f); st_gen[1]++; }
    else if (kind < 38) { n = gen_udp(f); st_gen[2]++; }
    else if (kind < 60) { n = gen_tcp(f); st_gen[3]++; }
    else if (kind < 68) { n = gen_dhcp_frame(f); st_gen[4]++; }
    else if (kind < 74) { unsigned i; n = rn(1515); for (i = 0; i < n; i++) f[i] = (uint8_t)R(); st_gen[5]++; }       /* random bytes (runt .. oversize) */
    else if (kind < 78) { n = 14 + rn(60); memset(f, 0, n); memcpy(f, pr(70) ? US_MAC : NP_BCAST, 6); memcpy(f + 6, P.mac, 6); np_w16(f + 12, SPEC16[rn(sizeof SPEC16 / sizeof SPEC16[0])]); st_gen[6]++; }
    else if (kind < 90 && g_nlast) {                                                              /* mutated copy of an earlier frame */
        unsigned i = rn(g_nlast < 16 ? g_nlast : 16);
        n = g_lastn[i]; memcpy(f, g_last[i], n); mutate(f, &n); st_gen[7]++;
    } else { n = gen_arp(f); st_gen[0]++; }
    if (n > 1514) n = 1514;
    if (n > 40) { unsigned i = g_nlast++ & 15u; memcpy(g_last[i], f, n); g_lastn[i] = n; }
    return n;
}

/* ------------------------------------------------------------------------------------------------ module side */
static tep *g_eps[6];
static unsigned g_neps;

static void module_op(void)
{
    unsigned k = rn(12);
    uint32_t ip;
    switch (k) {
    case 0: {                                                                 /* new endpoint */
        tep *e;
        if (g_neps >= 6) break;
        e = tdrv_open(OWN, pr(70) ? NS_KIND_TCP : NS_KIND_UDP);
        if (e) g_eps[g_neps++] = e;
    } break;
    case 1: case 2: if (g_neps) { tep *e = g_eps[rn(g_neps)]; (void)tdrv_rq(e, NS_REQ_BIND, 0, pr(60) ? (e->kind == NS_KIND_TCP ? 7000u : 7001u) : rn(65536), 0, 0, NULL, 0); } break;
    case 3: if (g_neps) { tep *e = g_eps[rn(g_neps)]; (void)tdrv_rq(e, NS_REQ_LISTEN, 1 + rn(3), 0, 0, 0, NULL, 0); } break;
    case 4: case 5: if (g_neps) {
            tep *e = g_eps[rn(g_neps)];
            ip = pr(80) ? P.srv_ip : pick_ip(0);
            (void)tdrv_rq(e, NS_REQ_CONNECT, ip, pr(50) ? 80u : rn(65536), 0, 0, NULL, 0);
            if (e->kind == NS_KIND_TCP) { static uint8_t tx[4000]; unsigned i; if (!e->tx) { for (i = 0; i < sizeof tx; i++) tx[i] = (uint8_t)i; e->tx = tx; e->txlen = (size_t)(500 + rn(3500)); e->shut_when_done = pr(50); } }
        } break;
    case 6: if (g_neps) {                                                    /* accept the first announced connection */
            tep *l = g_eps[rn(g_neps)];
            if (l->nci > 0 && g_neps < 6) { tep *r = tdrv_open(OWN, NS_KIND_TCP); if (r) { g_eps[g_neps++] = r; if (pr(70)) (void)tdrv_accept(l, 0, r); else l->nci = 0; if (pr(50)) r->echo = 1; } }
        } break;
    case 7: if (g_neps) { tep *e = g_eps[rn(g_neps)]; (void)tdrv_rq(e, NS_REQ_SEND_TO, pr(70) ? P.srv_ip : pick_ip(0), 1u + rn(65535), 0, 0, "abcdefgh", 8); } break;
    case 8: if (g_neps) { tep *e = g_eps[rn(g_neps)]; switch (rn(4)) { case 0: (void)tdrv_rq(e, NS_REQ_SHUTDOWN_TX, 0, 0, 0, 0, NULL, 0); break; case 1: (void)tdrv_rq(e, NS_REQ_DISCONNECT, 0, 0, 0, 0, NULL, 0); break;
                                          default: if (tdrv_rq(e, NS_REQ_CLOSE, 0, 0, 0, 0, NULL, 0) == 0) { unsigned i; e->used = 0; for (i = 0; i < g_neps; i++) if (g_eps[i] == e) { g_eps[i] = g_eps[--g_neps]; break; } } break; } } break;
    default: break;
    }
}

static unsigned long g_restore_at;     /* iteration at which the interface is put right again after the disturbing requests */
static void restore_state(void)
{
    (void)eth_rq(NS_REQ_RESUME, pr(50) ? rn(30) : rn(5000), 0, 0, 0, NULL, 0);
    (void)eth_rq(NS_REQ_LINK, 1, 0, 0, 0, NULL, 0);
    (void)eth_rq(NS_REQ_IFACE_UP, pr(70) ? NS_IF_DHCP : 0u, 0, 0, 0, NULL, 0);
    g_restore_at = 0;
}

static void net_op(void)
{
    static const char *names[] = { "www.example.com", "nx.example.com", "a.b.c.d.e", "host", "10.0.0.5", "localhost", "x_y-z.example.org", "", ".bad", "a..b" };
    unsigned nc = rn(30);
    if (g_iter < g_calm_until && nc >= 4 && !(nc >= 14 && nc <= 17)) nc = 9;      /* calm start of a cycle: only pings, DNS queries, IFACE_GET */
    switch (nc) {
    case 0: case 1: case 14: case 15: (void)eth_rq(NS_REQ_PING, pr(70) ? P.srv_ip : pick_ip(0), rn(1450), pr(50) ? 0u : 50u + rn(2000), 0, NULL, 0); break;
    case 2: case 3: case 16: case 17: { const char *nm = names[rn(sizeof names / sizeof names[0])]; (void)eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, nm, strlen(nm)); } break;
    case 4: (void)eth_rq(NS_REQ_LINK, rn(2), 0, 0, 0, NULL, 0); if (!g_restore_at) g_restore_at = g_iter + 1 + rn(60); break;
    case 5: (void)eth_rq(NS_REQ_SUSPEND, 0, 0, 0, 0, NULL, 0); if (!g_restore_at) g_restore_at = g_iter + 1 + rn(60); break;
    case 6: (void)eth_rq(NS_REQ_RESUME, pr(50) ? rn(60) : rn(8000), 0, 0, 0, NULL, 0); break;
    case 7: if (pr(60)) { unsigned rel = rn(2); (void)eth_rq(NS_REQ_IFACE_DOWN, rel, 0, 0, 0, NULL, 0); if (!g_restore_at) g_restore_at = g_iter + 1 + rn(60); } else { (void)eth_rq(NS_REQ_IFACE_UP, pr(70) ? NS_IF_DHCP : 0u, 0, 0, 0, NULL, 0); } break;
    case 8: {
        uint32_t d1 = P.dns2;
        if (pr(50)) { (void)eth_rq(NS_REQ_SET_ADDR, 0, 0, 0, 0, NULL, 0); g_us_ip = P.offer_ip; }
        else { uint32_t ip = pr(80) ? NP_IP(10, 0, 0, 9) : R(); int two = pr(30); (void)eth_rq(NS_REQ_SET_ADDR, ip, pr(90) ? P.mask : R(), pr(70) ? P.router : R(), pr(70) ? P.dns1 : R(), two ? &d1 : NULL, two ? 4 : 0); if (pr(80)) g_us_ip = NP_IP(10, 0, 0, 9); }
    } break;
    case 9: (void)eth_rq(NS_REQ_IFACE_GET, 0, 0, 0, 0, NULL, 0); break;
    case 10: case 18: case 19: P.dhcp_mode = pr(60) ? NPD_NORMAL : rn(3); P.nak_count = pr(80) ? 0 : rn(3); P.conflict = pr(93) ? 0 : (int)rn(3); break;
    case 11: case 20: P.dns_mode = rn(NPS_COUNT); P.dns_bad = rn(NPB_COUNT); P.dns_then_good = pr(50); P.dns_fz = (uint32_t)R() | 1u; P.icmp_mode = rn(9); P.arp_quiet = pr(15); break;
    default: break;
    }
}

static unsigned st_bound_seen, st_checks, st_dh[16];
static void checks(void)
{
    st_checks++;
    { unsigned ds = ns_dhcp_state(); st_dh[ds & 15u]++; if (ds == NS_DHCP_BOUND) st_bound_seen++; }
    int r = ns_check(&g_ns);
    unsigned h;
    if (r) { printf("  ns_check() = %d at iteration %lu\n", r, g_iter); VIOL("ns_check"); }
    if (g_ns.net.tx_n > NS_TXQ) VIOL("txq bound");
    for (h = 1; h <= NS_MAX_HANDLES; h++) if (g_ep[h].used && (g_ep[h].seq_err || g_ep[h].order_err)) { g_ep[h].seq_err = g_ep[h].order_err = 0; VIOL("module saw a protocol violation (offset / credit / order)"); }
    if (g_unexpected) { g_unexpected = 0; VIOL("unexpected event"); }
    if (g_ev_unknown) { g_ev_unknown = 0; VIOL("unknown network event type"); }
}

static void clock_op(void)
{
    uint32_t r = rn(1000);
    if (r < 700) { net_port_host_time_advance_ms(rn(20)); }
    else if (r < 960) { net_port_host_time_advance_ms(20 + rn(2000)); }
    else if (r < 995) { net_port_host_time_advance_ms(rn(130000)); }
    else { net_port_host_time_advance_ms(1000u * (1u + rn(7500))); }
}

static int run_cycle(unsigned long iters, unsigned cyc)
{
    unsigned long i;
    uint8_t f[1600];
    int dhcp = pr(70);
    if (eth_boot((uint16_t)(200 + cyc), dhcp, pr(50)) != 0) { VIOL("eth_boot"); return 1; }
    g_neps = 0; g_nresp = 0; g_restore_at = 0; g_calm_until = g_iter + iters / 12u; memset(tc, 0, sizeof tc); g_nlast = 0;
    g_us_ip = dhcp ? P.offer_ip : NP_IP(10, 0, 0, 9);
    if (!dhcp) (void)eth_rq(NS_REQ_SET_ADDR, NP_IP(10, 0, 0, 9), P.mask, P.router, P.dns1, NULL, 0);
    g_frame_sink = fz_sink; g_deliver_filter = deliver_filter;
    {   /* the two endpoints that frames can hit */
        tep *l = tdrv_open(OWN, NS_KIND_TCP), *u = tdrv_open(OWN, NS_KIND_UDP);
        if (l) { (void)tdrv_bind(l, 0, 7000); (void)tdrv_listen(l, 2); g_eps[g_neps++] = l; }
        if (u) { (void)tdrv_bind(u, 0, 7001); g_eps[g_neps++] = u; }
    }
    for (i = 0; i < iters; i++) {
        unsigned op = rn(1000);
        g_iter++;
        if (g_restore_at && g_iter >= g_restore_at) restore_state();
        if (g_iter < g_calm_until && op < 550 && pr(50)) op = 950;               /* calm start: time passes between the frames */
        if (op < 550) {
            size_t n = gen_frame(f);
            int r = eth_frame_in(f, n);
            st_injected++;
            if (r == 0) st_accepted++; else { st_rejected++; if (r == -NS_E_AGAIN) eth_pump(); }
        } else if (op < 630) {
            while (g_nresp) { size_t n = g_resp[--g_nresp].len; memcpy(f, g_resp[g_nresp].d, n); if (pr(33)) mutate(f, &n); (void)eth_frame_in(f, n); }
            eth_pump();
        } else if (op < 720) { eth_pump(); }
        else if (op < 840) { module_op(); eth_pump(); }
        else if (op < 910) { net_op(); eth_pump(); }
        else { clock_op(); eth_pump(); }
        if ((i & 127u) == 0) checks();
        if ((i & 2047u) == 0) {
            st_bound += ife_count(NS_IFE_DHCP, NS_DHCP_BOUND); st_dnsok += 0; { unsigned q; for (q = 0; q < g_npingr; q++) if (g_pingr[q].err == 0) st_pingok++; for (q = 0; q < g_ndnsr; q++) if (g_dnsr[q].err == 0) st_dnsres++; }
            eth_clear_logs(); g_npingr = g_ndnsr = 0;
            { unsigned h; for (h = 1; h <= NS_MAX_HANDLES; h++) if (g_ep[h].used && g_ep[h].rx_total > 0 && !g_ep[h].rx) { /* counters only */ } }
        }
        if (g_fail) return 1;
    }
    /* end of the cycle: bring everything down and compare memory */
    g_frame_sink = NULL; g_deliver_filter = NULL;
    checks();
    {
        memsnap s1;
        int ok;
        char what[32];
        ns_destroy(&g_ns);
        tdrv_settle_raw(130000);
        snap(&s1);
        snprintf(what, sizeof what, "cycle %u", cyc);
        ok = snap_same(&g_s0, &s1, what);
        if (!ok) { VIOL("lwIP heap / pools differ from the start values after ns_destroy"); return 1; }
    }
    st_cycles++;
    return 0;
}

int main(int argc, char **argv)
{
    unsigned long iters, per;
    unsigned seed, cyc;
    int rc = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 3) { printf("usage: ns_efuzz seed iterations\n"); return 2; }
    seed = (unsigned)atoi(argv[1]); iters = strtoul(argv[2], NULL, 10);
    rs = 0x9E3779B97F4A7C15ull * (seed + 7u);
    g_tdrv_other = eth_event;
    per = iters / 8u;
    for (cyc = 0; cyc < 8u && !rc; cyc++) rc = run_cycle(per, cyc);
    printf("ns_efuzz seed %u: %lu iterations in %u cycles; frames injected %lu (accepted %lu, refused %lu), mutated %lu; generated: arp %lu icmp %lu udp %lu tcp %lu dhcp %lu raw %lu eth %lu mutcopy %lu\n",
           seed, g_iter, st_cycles, st_injected, st_accepted, st_rejected, st_mut, st_gen[0], st_gen[1], st_gen[2], st_gen[3], st_gen[4], st_gen[5], st_gen[6], st_gen[7]);
    printf("  stack: frames out %lu (bad %lu), tcp peer SYN+ACK %u data replies %u; lwIP: ip recv %u drop %u chkerr %u lenerr %u proterr %u, tcp recv %u drop %u chkerr %u, udp recv %u chkerr %u, icmp recv %u, etharp recv %u drop %u\n",
           st_out, st_out_bad, st_tcp_syn_ack, st_tcp_data, (unsigned)lwip_stats.ip.recv, (unsigned)lwip_stats.ip.drop, (unsigned)lwip_stats.ip.chkerr, (unsigned)lwip_stats.ip.lenerr, (unsigned)lwip_stats.ip.proterr,
           (unsigned)lwip_stats.tcp.recv, (unsigned)lwip_stats.tcp.drop, (unsigned)lwip_stats.tcp.chkerr, (unsigned)lwip_stats.udp.recv, (unsigned)lwip_stats.udp.chkerr, (unsigned)lwip_stats.icmp.recv,
           (unsigned)lwip_stats.etharp.recv, (unsigned)lwip_stats.etharp.drop);
    printf("  ns stats of the last cycle: dns ok %u fail %u filtered %u, ping ok %u timeout %u badsum %u, frames_in drop %u foreign %u nobuf %u, netev drops %u, tx drops %u\n",
           g_ns.st.dns_ok, g_ns.st.dns_fail, g_ns.st.dns_filtered, g_ns.st.ping_ok, g_ns.st.ping_timeouts, g_ns.st.ping_badsum, g_ns.st.frames_in_drop, g_ns.st.frames_in_foreign,
           g_ns.st.frames_in_nobuf, g_ns.st.netev_drops, g_ns.net.tx_dropped);
    printf("  module side: connections established %u, announced %u, data events %u; DHCP BOUND at %u of %u checks, ping replies %u, DNS answers %u\n", g_nconnected, g_nconn_ind, g_ndata_ev, st_bound_seen, st_checks, st_pingok, st_dnsres);
    { unsigned q; printf("  DHCP states at checks:"); for (q = 0; q < 16; q++) if (st_dh[q]) printf(" %u:%u", q, st_dh[q]); printf("\n"); }
    printf("ns_efuzz: %s (violations %u)\n", (rc == 0 && g_viol == 0 && g_fail == 0) ? "ok" : "FAILED", g_viol);
    return (rc == 0 && g_viol == 0 && g_fail == 0) ? 0 : 1;
}
