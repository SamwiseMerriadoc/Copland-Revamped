/*
 * net_port_rand.c -- random numbers, entropy pool and TCP initial sequence numbers for lwIP.
 *
 * ================================ WHAT ENTROPY A MAC HAS AT START ================================
 * A Power Mac of this era has NO hardware random number generator. Everything below is a guess
 * about what is unpredictable to an attacker on the same network who does NOT have code running
 * on the machine:
 *   - real-time-clock seconds: the attacker usually knows the boot time to within seconds or
 *     minutes (uptime shows up in services, DHCP leases, ping timing). Worth a few bits.
 *   - UpTime() read at several points (before/after slow operations, between device probes):
 *     jitter in the low bits; a few bits per read at best, correlated between reads.
 *   - the MAC address: unique, but public on the wire. It separates machines; it adds NO secrecy
 *     against an attacker on the LAN.
 *   - addresses of heap blocks and of our own objects: depend on what ran before; mostly the same
 *     on every boot of the same system. Worth very little.
 *   - interrupt / packet arrival jitter (net_port_entropy_rx_frame): the low bits of the arrival
 *     time of each received frame. This is the best source and it grows with traffic, but it needs
 *     a fine clock; with a coarse clock it can be 0 bits.
 *   - user input timing (mouse/key event times): good, but not present before the user touches
 *     the machine.
 * A 32-bit counter (tcp_ticks, a frame number, sys_now()) is NOT entropy: it is known.
 *
 * ================================ HOW IT IS MIXED ================================
 * Hash: SipHash-2-4 (net_siphash.c). Chosen over SHA-256 because it has no tables and fits in
 * ~100 lines of C99, is fast on a 32-bit CPU without 64-bit multiplies (add/rotate/xor only), and
 * is a published keyed PRF with 128-bit keys. It is not a cryptographic hash (64-bit output,
 * not collision resistant): we use it only as a keyed PRF and as a mixing step, never as a
 * commitment. SHA-256 is the choice if a later review wants a standard construction; the
 * interface here would not change.
 *   pool state  K (128 bits) and a 64-bit output counter.
 *   stir(data): K' = ( SipHash(K, data), SipHash(K xor c, data) )   -- every sample changes all of K
 *   output:     r  = SipHash(K, counter || "out");  then K is ratcheted (stirred with
 *               "ratchet" || counter) and the counter is incremented, so a later leak of the pool
 *               does not reveal earlier outputs.
 *   ISN key:    drawn once from the pool at the first ISN request and then kept (RFC 6528 needs a
 *               secret that is stable for the boot).
 * Credit: callers say how many bits of real entropy they vouch for; the pool adds them up (cap 256).
 * net_port_entropy_ready() is true at 64 credited bits. These are estimates made by people, not
 * measurements. Plain net_port_entropy_mix() credits 0.
 * Boot seed: the platform calls net_port_entropy_mix_credit() with whatever it has (on the Mac:
 * net_port_copland_seed). Reseed: every received frame stirs in its arrival time (rx_frame).
 *
 * ================================ HONEST SECURITY STATEMENT ================================
 *  - The generator is only as good as its inputs. SipHash cannot create entropy.
 *  - Right after boot, before real jitter has accumulated, outputs are predictable by an
 *    attacker who knows the boot time within seconds and the MAC: source ports, DNS transaction
 *    IDs, DHCP xid and the very first ISNs may be guessable. This is a weakness we have and
 *    state; we do not claim otherwise.
 *  - Mitigations: (1) ISN per RFC 6528 is a keyed hash of the 4-tuple, so it is not predictable
 *    from other connections even when the clock part is known; (2) the platform wrapper should wait
 *    until net_port_entropy_ready() before the first DHCP/DNS/TCP when it can; (3) the counter
 *    net_port_rand_unready_draws() shows how many values were handed out before that.
 *  - lwIP 2.2.1 calls LWIP_RAND() in tcp_init() and udp_init() (lwip_init) to pick the START of
 *    the ephemeral port range, then hands out ports SEQUENTIALLY (+1). So successive local ports
 *    are predictable once one is seen. DNS source ports and transaction IDs are random per query
 *    (dns_alloc_random_port, DNS_RAND_TXID). A per-connection random port (RFC 6056) is done by our
 *    patch 0101 (third_party/lwip/patches).
 *  - The IP identification field in lwIP 2.2.1 is a plain counter starting at 0 (ip4.c, static
 *    ip_id). There is no hook; upstream commit 13d7ac3 (2026-05-12) changes it, but we do NOT
 *    apply it (patches/unused/0014: needs DF, RFC 6864 s4; no path-MTU discovery).
 *  - No claim of cryptographic security for keys: nothing in this stack uses these numbers as keys.
 */
#include <stddef.h>
#include <stdint.h>

#include "lwip/ip_addr.h"
#include "net_port.h"
#include "net_siphash.h"

static struct {
    uint8_t  key[16];
    uint64_t counter;
    unsigned credit;
    uint32_t unready_draws;
    uint32_t last_rx_us;
    int      have_rx;
    unsigned rx_credited;   /* bits earned by received frames: capped at NET_PORT_RX_CAP_BITS (a neighbour on the network chooses and sees these times) */
    int      inited;
    uint8_t  isn_key[16];
    int      isn_have;
    int      isn_weak;      /* the ISN key was drawn while the pool was not ready */
    int      seed_used;     /* round 36: a seed file was already handed to THIS pool (the first call decides; credit once per pool = per boot) */
    uint32_t seed_fp[8];    /* fingerprints of the last exports of THIS pool: a seed it wrote itself is never credited back to it */
    unsigned seed_fp_n;
    struct { uint64_t last_t, last_delta, last_credit_t; int64_t d1, d2; unsigned nd; uint32_t events, credited, refused; int have, have_delta, have_credit; } ev[2];
} g;

static void put64(uint8_t *p, uint64_t v)
{
    int i;
    for (i = 0; i < 8; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

static void stir(const void *data, size_t len)
{
    uint8_t key2[16];
    uint8_t nk[16];
    int i;
    for (i = 0; i < 16; i++)
        key2[i] = (uint8_t)(g.key[i] ^ (uint8_t)(0x5c + i));
    put64(nk, net_siphash24(g.key, data, len));
    put64(nk + 8, net_siphash24(key2, data, len));
    for (i = 0; i < 16; i++)
        g.key[i] = nk[i];
}

static void ensure_init(void)
{
    if (!g.inited) {
        static const char tag[] = "copland-net-pool-v1";
        int i;
        for (i = 0; i < 16; i++)
            g.key[i] = (uint8_t)(0xa5 ^ (17 * i)); /* fixed start; no entropy credited */
        g.inited = 1;
        stir(tag, sizeof tag - 1);
    }
}

void net_port_rand_reset(void)
{
    uint8_t *p = (uint8_t *)&g;
    size_t i;
    for (i = 0; i < sizeof g; i++)
        p[i] = 0;
}

void net_port_entropy_mix(const void *data, size_t len)
{
    ensure_init();
    stir(data, len);
}

void net_port_entropy_mix_credit(const void *data, size_t len, unsigned bits)
{
    net_port_entropy_mix(data, len);
    g.credit += bits;
    if (g.credit > NET_PORT_ENTROPY_MAX_BITS)
        g.credit = NET_PORT_ENTROPY_MAX_BITS;
}

void net_port_entropy_rx_frame(const void *frame, size_t len)
{
    uint8_t buf[4 + 4 + 14];
    uint32_t us = net_port_micros();
    size_t n = len < 14 ? len : 14;
    size_t i;
    buf[0] = (uint8_t)us; buf[1] = (uint8_t)(us >> 8); buf[2] = (uint8_t)(us >> 16); buf[3] = (uint8_t)(us >> 24);
    buf[4] = (uint8_t)len; buf[5] = (uint8_t)(len >> 8); buf[6] = (uint8_t)(len >> 16); buf[7] = (uint8_t)(len >> 24);
    for (i = 0; i < n; i++)
        buf[8 + i] = ((const uint8_t *)frame)[i];
    {   unsigned bits = (g.have_rx && us != g.last_rx_us && g.rx_credited < NET_PORT_RX_CAP_BITS) ? 1u : 0u;
        g.rx_credited += bits;
        net_port_entropy_mix_credit(buf, 8 + n, bits);       /* every frame is mixed; only 8 bits in all can be credited */
    }
    g.last_rx_us = us;
    g.have_rx = 1;
}

/* caps per kind, in bits: a busy source cannot fill the pool alone */
static const uint32_t ev_cap[2] = { 32u, 24u };

static int64_t abs64(int64_t v) { return v < 0 ? -v : v; }

void net_port_entropy_event(unsigned kind, uint64_t t_ns, uint32_t detail)
{
    uint8_t buf[13];
    uint64_t delta = 0;
    unsigned bits = 0;
    int i;
    if (kind >= 2u) return;
    buf[0] = (uint8_t)kind;
    for (i = 0; i < 8; i++) buf[1 + i] = (uint8_t)(t_ns >> (8 * i));
    for (i = 0; i < 4; i++) buf[9 + i] = (uint8_t)(detail >> (8 * i));
    g.ev[kind].events++;
    if (kind == NET_PORT_EV_DISK) {
        /* DISK (round 35e): `t_ns` is the DURATION of one read (start to end of the request), NOT the time of day it ended: evenly spaced reads earn nothing.
         * Credit: 1 bit if the smallest of the absolute first, second and third differences of the durations is at least NET_PORT_EV_DISK_MIN_DIFF_NS; the fourth read is the first that can earn. */
        int64_t x = t_ns > (uint64_t)(INT64_MAX / 4) ? INT64_MAX / 4 : (int64_t)t_ns;
        if (g.ev[kind].have) {
            int64_t dd1 = x - (int64_t)g.ev[kind].last_t;
            int64_t dd2 = g.ev[kind].nd >= 1u ? dd1 - g.ev[kind].d1 : 0;
            int64_t dd3 = g.ev[kind].nd >= 2u ? dd2 - g.ev[kind].d2 : 0;
            if (g.ev[kind].nd >= 2u) {
                int64_t m = abs64(dd1);
                if (abs64(dd2) < m) m = abs64(dd2);
                if (abs64(dd3) < m) m = abs64(dd3);
                if ((uint64_t)m >= NET_PORT_EV_DISK_MIN_DIFF_NS && g.ev[kind].credited < ev_cap[kind]) bits = 1u;
            }
            g.ev[kind].d1 = dd1; g.ev[kind].d2 = dd2;
            if (g.ev[kind].nd < 2u) g.ev[kind].nd++;
        }
        g.ev[kind].last_t = (uint64_t)x; g.ev[kind].have = 1;
        if (bits) g.ev[kind].credited++; else g.ev[kind].refused++;
        net_port_entropy_mix_credit(buf, sizeof buf, bits);
        return;
    }
    if (g.ev[kind].have && t_ns > g.ev[kind].last_t) {
        delta = t_ns - g.ev[kind].last_t;
        if (kind == NET_PORT_EV_INPUT) {
            /* INPUT (round 35d): the smallest of the absolute first, second and third differences of the times must reach NET_PORT_EV_INPUT_MIN_DIFF_NS.
             * A metronome (second difference 0), a metronome with a wobble below the threshold and a held key (repeats at a fixed rate) all end below it;
             * the third difference needs four events, so the first three earn nothing. */
            int64_t d1 = delta > (uint64_t)(INT64_MAX / 4) ? INT64_MAX / 4 : (int64_t)delta;
            int64_t d2 = g.ev[kind].nd >= 1u ? d1 - g.ev[kind].d1 : 0;
            int64_t d3 = g.ev[kind].nd >= 2u ? d2 - g.ev[kind].d2 : 0;
            int64_t m = abs64(d1);
            if (g.ev[kind].nd >= 2u) {
                if (abs64(d2) < m) m = abs64(d2);
                if (abs64(d3) < m) m = abs64(d3);
                if ((uint64_t)m >= NET_PORT_EV_INPUT_MIN_DIFF_NS
                    && (!g.ev[kind].have_credit || t_ns - g.ev[kind].last_credit_t >= NET_PORT_EV_MIN_GAP_NS)
                    && g.ev[kind].credited < ev_cap[kind])
                    bits = 1u;
            }
            g.ev[kind].d1 = d1; g.ev[kind].d2 = d2;
            if (g.ev[kind].nd < 2u) g.ev[kind].nd++;
        }
    }
    if (g.ev[kind].have && t_ns > g.ev[kind].last_t) { g.ev[kind].last_delta = delta; g.ev[kind].have_delta = 1; }
    if (!g.ev[kind].have || t_ns > g.ev[kind].last_t) { g.ev[kind].last_t = t_ns; g.ev[kind].have = 1; }
    if (bits) { g.ev[kind].credited++; g.ev[kind].last_credit_t = t_ns; g.ev[kind].have_credit = 1; }
    else g.ev[kind].refused++;
    net_port_entropy_mix_credit(buf, sizeof buf, bits);
}

void net_port_entropy_event_stats(unsigned kind, uint32_t *events, uint32_t *credited, uint32_t *refused)
{
    if (kind >= 2u) { if (events) *events = 0; if (credited) *credited = 0; if (refused) *refused = 0; return; }
    if (events) *events = g.ev[kind].events;
    if (credited) *credited = g.ev[kind].credited;
    if (refused) *refused = g.ev[kind].refused;
}

unsigned net_port_entropy_credit(void) { return g.credit; }
int      net_port_entropy_ready(void) { return g.credit >= NET_PORT_ENTROPY_READY_BITS; }
uint32_t net_port_rand_unready_draws(void) { return g.unready_draws; }

static uint64_t draw64(void)
{
    uint8_t m[16];
    static const char out_tag[] = "out";
    uint8_t r[16];
    uint64_t v;
    int i;
    ensure_init();
    if (!net_port_entropy_ready())
        g.unready_draws++;
    put64(m, g.counter);
    for (i = 0; i < 3; i++)
        m[8 + i] = (uint8_t)out_tag[i];
    v = net_siphash24(g.key, m, 11);
    /* ratchet: forward secrecy of earlier outputs against a later leak of the pool */
    put64(r, g.counter);
    for (i = 0; i < 7; i++)
        r[8 + i] = (uint8_t)"ratchet"[i];
    stir(r, 15);
    g.counter++;
    return v;
}

/* The seed file (32 bytes), round 35e: bytes 0..23 drawn from the pool, byte 24 = the credit the pool had when it was drawn (at most 32; the next start credits no more than this:
 * honest credit), bytes 25..27 zero, bytes 28..31 = a tag over bytes 0..27 keyed with the machine's own Ethernet address (net_port_set_machine_id). A disk cloned to another machine fails
 * the tag there: the seed is mixed in but earns nothing. The tag is NOT a protection against someone who can write the file (the address is public): it tells a copied disk from the
 * machine's own. A backup restored on the SAME machine cannot be told apart (stated weakness). */
static uint8_t g_mid[6]; static int g_mid_set;
void net_port_set_machine_id(const uint8_t mac[6]) { unsigned i; for (i = 0; i < 6; i++) g_mid[i] = mac[i]; g_mid_set = 1; }
static uint32_t seed_tag(const uint8_t *b28)
{
    uint8_t k[16]; unsigned i;
    for (i = 0; i < 16; i++) k[i] = (uint8_t)(0x3c ^ (i * 29u) ^ (g_mid_set ? g_mid[i % 6] : 0u));
    return (uint32_t)net_siphash24(k, b28, 28);
}

static uint32_t seed_fp32(const uint8_t b[32])
{
    static const uint8_t k[16] = { 0x71, 0x2d, 0x9c, 0x08, 0xe4, 0x53, 0xaa, 0x17, 0x6b, 0xd0, 0x3e, 0x85, 0xf2, 0x49, 0x1c, 0x60 };
    return (uint32_t)net_siphash24(k, b, 32);
}

void net_port_seed_export(uint8_t out[32])
{
    uint32_t keep = g.unready_draws, tag;
    unsigned i, cr = net_port_entropy_credit();
    for (i = 0; i < 3; i++) {
        uint64_t v = draw64();
        put64(out + 8 * i, v);
    }
    out[24] = (uint8_t)(cr > 32u ? 32u : cr); out[25] = out[26] = out[27] = 0;
    tag = seed_tag(out);
    for (i = 0; i < 4; i++) out[28 + i] = (uint8_t)(tag >> (8 * i));
    g.seed_fp[g.seed_fp_n++ & 7u] = seed_fp32(out);         /* remembered: handing this pool its own seed back earns nothing */
    g.unready_draws = keep;
}

unsigned net_port_seed_import(const uint8_t in[32], int rewritten, int time_ok)
{
    static const char tag[] = "seed-file";
    uint8_t buf[sizeof tag - 1 + 32];
    unsigned i, bits = (rewritten != 0 && time_ok != 0) ? 32u : 0u;
    uint32_t t = 0;
    for (i = 0; i < 4; i++) t |= (uint32_t)in[28 + i] << (8 * i);
    if (t != seed_tag(in)) bits = 0;                      /* another machine's file (cloned disk) or a damaged one */
    else if (bits > in[24]) bits = in[24];                /* never more than the pool had when the file was written */
    {   uint32_t fp = seed_fp32(in); unsigned k, own = 0;
        for (k = 0; k < 8u && k < g.seed_fp_n; k++) if (g.seed_fp[k] == fp) own = 1;
        if (own || g.seed_used) bits = 0;                 /* round 36: its own export, or a second hand-over to the same pool (the first one decides, whatever it earned): mixed in, credited 0 */
        g.seed_used = 1; }
    for (i = 0; i < sizeof tag - 1; i++) buf[i] = (uint8_t)tag[i];
    for (i = 0; i < 32; i++) buf[sizeof tag - 1 + i] = in[i];
    net_port_entropy_mix_credit(buf, sizeof buf, bits);
    return bits;
}

uint32_t net_port_rand32(void)
{
    return (uint32_t)draw64();
}

void net_port_rand_bytes(void *out, size_t len)
{
    uint8_t *o = (uint8_t *)out;
    while (len > 0) {
        uint64_t v = draw64();
        size_t n = len < 8 ? len : 8, i;
        for (i = 0; i < n; i++)
            o[i] = (uint8_t)(v >> (8 * i));
        o += n;
        len -= n;
    }
}

/* RFC 6528: ISN = M + F(localip, localport, remoteip, remoteport, secret), M = 4 us counter. */
static size_t put_ip(uint8_t *p, const ip_addr_t *ip)
{
    size_t n = 0;
#if LWIP_IPV6
    if (IP_IS_V6(ip)) {
        const u32_t *a = ip_2_ip6(ip)->addr;
        int i;
        for (i = 0; i < 4; i++) {
            p[n++] = (uint8_t)(a[i] >> 24); p[n++] = (uint8_t)(a[i] >> 16);
            p[n++] = (uint8_t)(a[i] >> 8);  p[n++] = (uint8_t)a[i];
        }
        return n;
    }
#endif
    {
        const ip4_addr_t *a = ip_2_ip4(ip);    /* bytes in network order, independent of CPU byte order */
        p[n++] = (uint8_t)ip4_addr1_16(a); p[n++] = (uint8_t)ip4_addr2_16(a);
        p[n++] = (uint8_t)ip4_addr3_16(a); p[n++] = (uint8_t)ip4_addr4_16(a);
    }
    return n;
}

uint32_t net_port_tcp_isn(const void *local_ip, uint16_t local_port, const void *remote_ip, uint16_t remote_port)
{
    uint8_t m[40];
    size_t n = 0;
    uint32_t f;
    /* The key is drawn at the first ISN even when the pool is not ready (a connection must not wait here; the draw is counted as unready).  If it
     * was weak, it is drawn again exactly once, at the first ISN after the pool became ready.  ISNs already handed out keep their numbers: an open
     * connection does not look at the key again. */
    if (!g.isn_have) {
        g.isn_weak = !net_port_entropy_ready();
        net_port_rand_bytes(g.isn_key, 16);
        g.isn_have = 1;
    } else if (g.isn_weak && net_port_entropy_ready()) {
        net_port_rand_bytes(g.isn_key, 16);
        g.isn_weak = 0;
    }
    n += put_ip(m + n, (const ip_addr_t *)local_ip);
    m[n++] = (uint8_t)(local_port >> 8); m[n++] = (uint8_t)local_port;
    n += put_ip(m + n, (const ip_addr_t *)remote_ip);
    m[n++] = (uint8_t)(remote_port >> 8); m[n++] = (uint8_t)remote_port;
    f = (uint32_t)net_siphash24(g.isn_key, m, n);
    return (uint32_t)(net_port_micros64() / 4u) + f;
}

/* ---- self test ------------------------------------------------------------------------------- */
int net_port_rand_selftest(void)
{
    /* SipHash-2-4 reference vectors: key 00 01 .. 0f; message 00 01 .. (n-1) (from the SipHash paper) */
    uint8_t key[16], msg[15];
    int i;
    for (i = 0; i < 16; i++) key[i] = (uint8_t)i;
    for (i = 0; i < 15; i++) msg[i] = (uint8_t)i;
    if (net_siphash24(key, msg, 0) != 0x726fdb47dd0e0e31ULL) return 1;
    if (net_siphash24(key, msg, 15) != 0xa129ca6149be45e5ULL) return 2;
    /* unaligned input gives the same result */
    {
        uint8_t buf[17];
        for (i = 0; i < 15; i++) buf[1 + i] = msg[i];
        if (net_siphash24(key, buf + 1, 15) != 0xa129ca6149be45e5ULL) return 3;
    }
    return 0;
}
