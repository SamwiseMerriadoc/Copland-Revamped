/*
 * smoke.c -- smoke test of lwIP 2.2.1 + our port files on the host. Not the real test suite.
 *
 * lwIP keeps process-global state (heap, pools, timers, netif list), so two stacks cannot talk to
 * each other inside one process: a TCP connect/transfer/close between two netifs is NOT possible
 * here. This test therefore only sends hand-built frames IN through ethernet_input() and checks
 * the frames that come OUT of the netif's linkoutput callback:
 *   ARP request for our IP        -> ARP reply
 *   ICMP echo request             -> echo reply (same payload, valid checksums)
 *   UDP to a closed port          -> ICMP destination unreachable / port unreachable
 *   TCP SYN to a closed port      -> RST|ACK;  TCP SYN to a listening port -> SYN|ACK
 *   bad IP checksum, fragment, runt ARP frame, bad ICMP checksum -> no answer, no crash
 * No sockets, no network, no raw sockets: frames are byte arrays in memory.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lwip/etharp.h"
#include "lwip/init.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/tcp.h"
#include "lwip/timeouts.h"
#include "net_port.h"
#include "netif/ethernet.h"

static int g_fail, g_pass;
#define CHECK(cond, what)                                                                          \
    do {                                                                                           \
        if (cond) { g_pass++; printf("  ok   %s\n", what); }                                      \
        else      { g_fail++; printf("  FAIL %s  (%s:%d)\n", what, __FILE__, __LINE__); }         \
    } while (0)

/* ---------------- captured output ---------------- */
#define MAXOUT 16
#define MAXFRAME 1600
static struct { uint16_t len; uint8_t d[MAXFRAME]; } g_out[MAXOUT];
static int g_nout;

static err_t out_cb(struct netif *n, struct pbuf *p)
{
    (void)n;
    if (g_nout < MAXOUT && p->tot_len <= MAXFRAME) {
        pbuf_copy_partial(p, g_out[g_nout].d, p->tot_len, 0);
        g_out[g_nout].len = p->tot_len;
        g_nout++;
    }
    return ERR_OK;
}

static err_t if_init(struct netif *n)
{
    n->name[0] = 't'; n->name[1] = 't';
    n->hwaddr_len = 6;
    n->hwaddr[0] = 0x02; n->hwaddr[1] = 0; n->hwaddr[2] = 0; n->hwaddr[3] = 0xc0; n->hwaddr[4] = 0x1a; n->hwaddr[5] = 0x02;
    n->mtu = 1500;
    n->output = etharp_output;
    n->linkoutput = out_cb;
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET | NETIF_FLAG_LINK_UP;
    return ERR_OK;
}

static const uint8_t OUR_MAC[6]  = {0x02, 0x00, 0x00, 0xc0, 0x1a, 0x02};
static const uint8_t PEER_MAC[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x50};
static const uint8_t OUR_IP[4]   = {192, 168, 7, 2};
static const uint8_t PEER_IP[4]  = {192, 168, 7, 50};
static struct netif g_if;

/* ---------------- frame building ---------------- */
static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static unsigned get16(const uint8_t *p) { return ((unsigned)p[0] << 8) | p[1]; }
static uint32_t get32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static void put32(uint8_t *p, uint32_t v) { put16(p, v >> 16); put16(p + 2, v & 0xffff); }

/* ones-complement sum of len bytes, folded, NOT inverted (so a valid block sums to 0xffff) */
static unsigned sum16(const uint8_t *p, size_t len, uint32_t acc)
{
    size_t i;
    for (i = 0; i + 1 < len; i += 2) acc += get16(p + i);
    if (len & 1) acc += (unsigned)p[len - 1] << 8;
    while (acc >> 16) acc = (acc & 0xffff) + (acc >> 16);
    return (unsigned)acc;
}
static unsigned l4_sum(const uint8_t *ip, const uint8_t *l4, size_t l4len, unsigned proto)
{
    uint32_t acc = sum16(ip + 12, 8, 0) + proto + (uint32_t)l4len;
    return sum16(l4, l4len, acc);
}

static size_t eth(uint8_t *f, const uint8_t *dst, const uint8_t *src, unsigned type)
{
    memcpy(f, dst, 6); memcpy(f + 6, src, 6); put16(f + 12, type);
    return 14;
}

static size_t ip_hdr(uint8_t *f, size_t payload_len, unsigned id, unsigned flags_frag, unsigned proto,
                     const uint8_t *src, const uint8_t *dst)
{
    f[0] = 0x45; f[1] = 0; put16(f + 2, 20 + payload_len); put16(f + 4, id); put16(f + 6, flags_frag);
    f[8] = 64; f[9] = (uint8_t)proto; put16(f + 10, 0); memcpy(f + 12, src, 4); memcpy(f + 16, dst, 4);
    put16(f + 10, (~sum16(f, 20, 0)) & 0xffff);
    return 20;
}

/* feed one frame to the stack as if the driver had received it */
static void inject(const uint8_t *f, size_t len)
{
    struct pbuf *p = pbuf_alloc(PBUF_RAW, (u16_t)len, PBUF_POOL);
    if (!p) { printf("  pbuf_alloc failed\n"); g_fail++; return; }
    pbuf_take(p, f, (u16_t)len);
    net_port_entropy_rx_frame(f, len);
    if (g_if.input(p, &g_if) != ERR_OK) pbuf_free(p);
    sys_check_timeouts();
}

static void clear_out(void) { g_nout = 0; }

/* ---------------- tests ---------------- */
static size_t build_arp_req(uint8_t *f)
{
    static const uint8_t bc[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    static const uint8_t z[6] = {0};
    size_t n = eth(f, bc, PEER_MAC, 0x0806);
    put16(f + n, 1); put16(f + n + 2, 0x0800); f[n + 4] = 6; f[n + 5] = 4; put16(f + n + 6, 1);
    memcpy(f + n + 8, PEER_MAC, 6); memcpy(f + n + 14, PEER_IP, 4); memcpy(f + n + 18, z, 6); memcpy(f + n + 24, OUR_IP, 4);
    return n + 28;
}

static void test_arp(void)
{
    uint8_t f[64]; size_t n = build_arp_req(f);
    printf("ARP\n");
    clear_out(); inject(f, n);
    CHECK(g_nout == 1, "one frame out for an ARP request for our address");
    if (g_nout >= 1) {
        const uint8_t *r = g_out[0].d;
        CHECK(g_out[0].len >= 42, "reply is at least 42 bytes");
        CHECK(memcmp(r, PEER_MAC, 6) == 0 && memcmp(r + 6, OUR_MAC, 6) == 0, "reply is unicast to the asker, from our MAC");
        CHECK(get16(r + 12) == 0x0806 && get16(r + 20) == 2, "ethertype ARP, opcode 2 (reply)");
        CHECK(memcmp(r + 22, OUR_MAC, 6) == 0 && memcmp(r + 28, OUR_IP, 4) == 0, "sender = our MAC and IP");
        CHECK(memcmp(r + 32, PEER_MAC, 6) == 0 && memcmp(r + 38, PEER_IP, 4) == 0, "target = the asker");
    }
    /* request for somebody else's address: no answer */
    f[14 + 24 + 3] = 99;
    clear_out(); inject(f, n);
    CHECK(g_nout == 0, "no answer to an ARP request for another host");
    /* runt: Ethernet header + 10 bytes of ARP (lwIP 2.2.1 reads 28; upstream fix dc08cf7 is later) */
    {
        uint8_t runt[24]; size_t k = eth(runt, (const uint8_t[6]){0xff,0xff,0xff,0xff,0xff,0xff}, PEER_MAC, 0x0806);
        memset(runt + k, 0, sizeof runt - k);
        clear_out(); inject(runt, sizeof runt);
        CHECK(g_nout == 0, "a truncated ARP frame is dropped");
    }
}

static size_t build_icmp_echo(uint8_t *f, unsigned id, unsigned seq, size_t datalen, unsigned flags_frag)
{
    size_t n = eth(f, OUR_MAC, PEER_MAC, 0x0800), i;
    uint8_t *ip = f + n, *ic = ip + 20;
    ic[0] = 8; ic[1] = 0; put16(ic + 2, 0); put16(ic + 4, id); put16(ic + 6, seq);
    for (i = 0; i < datalen; i++) ic[8 + i] = (uint8_t)(0x40 + i);
    put16(ic + 2, (~sum16(ic, 8 + datalen, 0)) & 0xffff);
    ip_hdr(ip, 8 + datalen, 0x1234, flags_frag, 1, PEER_IP, OUR_IP);
    return n + 20 + 8 + datalen;
}

static void test_ping(void)
{
    uint8_t f[200]; size_t n;
    printf("ICMP echo\n");
    n = build_icmp_echo(f, 0x4242, 7, 32, 0);
    clear_out(); inject(f, n);
    CHECK(g_nout == 1, "one frame out for an echo request");
    if (g_nout >= 1) {
        const uint8_t *r = g_out[0].d, *ip = r + 14, *ic = ip + 20;
        CHECK(memcmp(r, PEER_MAC, 6) == 0 && get16(r + 12) == 0x0800, "to the peer, ethertype IPv4");
        CHECK(sum16(ip, 20, 0) == 0xffff, "IP header checksum valid");
        CHECK(ip[9] == 1 && memcmp(ip + 12, OUR_IP, 4) == 0 && memcmp(ip + 16, PEER_IP, 4) == 0, "ICMP from us to the peer");
        CHECK(ic[0] == 0 && ic[1] == 0, "type 0 (echo reply)");
        CHECK(get16(ic + 4) == 0x4242 && get16(ic + 6) == 7, "identifier and sequence echoed");
        CHECK(get16(ip + 2) == 20 + 8 + 32 && memcmp(ic + 8, f + 14 + 28, 32) == 0, "payload echoed unchanged");
        CHECK(sum16(ic, 8 + 32, 0) == 0xffff, "ICMP checksum valid");
    }
    /* bad IP header checksum */
    n = build_icmp_echo(f, 1, 1, 8, 0); f[14 + 10] ^= 0x55;
    clear_out(); inject(f, n);
    CHECK(g_nout == 0, "echo request with a bad IP checksum is dropped");
    /* bad ICMP checksum */
    n = build_icmp_echo(f, 1, 2, 8, 0); f[14 + 20 + 2] ^= 0x01;
    clear_out(); inject(f, n);
    CHECK(g_nout == 0, "echo request with a bad ICMP checksum is dropped");
    /* first fragment (MF set): IP_REASSEMBLY=0 -> dropped, no answer, no reassembly timer */
    n = build_icmp_echo(f, 1, 3, 8, 0x2000);
    clear_out(); inject(f, n);
    CHECK(g_nout == 0, "a fragment is dropped (policy: no reassembly)");
    /* broadcast ping: LWIP_BROADCAST_PING=0 */
    n = build_icmp_echo(f, 1, 4, 8, 0);
    memcpy(f, (const uint8_t[6]){0xff,0xff,0xff,0xff,0xff,0xff}, 6);
    {   static const uint8_t bcip[4] = {192, 168, 7, 255};
        memcpy(f + 14 + 16, bcip, 4); put16(f + 14 + 10, 0); put16(f + 14 + 10, (~sum16(f + 14, 20, 0)) & 0xffff); }
    clear_out(); inject(f, n);
    CHECK(g_nout == 0, "echo request to the broadcast address is not answered");
}

static void test_udp_closed(void)
{
    uint8_t f[100]; size_t n = eth(f, OUR_MAC, PEER_MAC, 0x0800), i;
    uint8_t *ip = f + n, *u = ip + 20;
    printf("UDP to a closed port\n");
    put16(u, 4000); put16(u + 2, 9999); put16(u + 4, 8 + 4); put16(u + 6, 0);
    for (i = 0; i < 4; i++) u[8 + i] = (uint8_t)i;
    ip_hdr(ip, 12, 0x2222, 0, 17, PEER_IP, OUR_IP);
    put16(u + 6, 0);
    { unsigned c = (~l4_sum(ip, u, 12, 17)) & 0xffff; put16(u + 6, c ? c : 0xffff); }
    clear_out(); inject(f, n + 20 + 12);
    CHECK(g_nout == 1, "one frame out");
    if (g_nout >= 1) {
        const uint8_t *r = g_out[0].d, *oip = r + 14, *ic = oip + 20;
        CHECK(oip[9] == 1 && memcmp(oip + 16, PEER_IP, 4) == 0, "ICMP to the sender");
        CHECK(ic[0] == 3 && ic[1] == 3, "ICMP type 3 code 3 (port unreachable)");
        CHECK(sum16(ic, get16(oip + 2) - 20, 0) == 0xffff, "ICMP checksum valid");
        CHECK(memcmp(ic + 8, ip, 20) == 0 && memcmp(ic + 28, u, 8) == 0, "quotes the offending IP header + 8 bytes");
    }
    /* UDP checksum wrong -> dropped silently */
    u[6] ^= 0x10;
    clear_out(); inject(f, n + 20 + 12);
    CHECK(g_nout == 0, "UDP datagram with a bad checksum is dropped without ICMP");
}

static size_t build_tcp(uint8_t *f, unsigned sport, unsigned dport, uint32_t seq, uint32_t ack, unsigned flags)
{
    size_t n = eth(f, OUR_MAC, PEER_MAC, 0x0800);
    uint8_t *ip = f + n, *t = ip + 20;
    put16(t, sport); put16(t + 2, dport); put32(t + 4, seq); put32(t + 8, ack);
    t[12] = 5 << 4; t[13] = (uint8_t)flags; put16(t + 14, 4096); put16(t + 16, 0); put16(t + 18, 0);
    ip_hdr(ip, 20, 0x3333, 0, 6, PEER_IP, OUR_IP);
    put16(t + 16, (~l4_sum(ip, t, 20, 6)) & 0xffff);
    return n + 40;
}

static uint32_t g_isn[4];

static void test_tcp(void)
{
    uint8_t f[80]; size_t n;
    struct tcp_pcb *pcb, *lpcb;
    printf("TCP\n");
    n = build_tcp(f, 5000, 80, 1000, 0, 0x02);
    clear_out(); inject(f, n);
    CHECK(g_nout == 1, "SYN to a closed port: one frame out");
    if (g_nout >= 1) {
        const uint8_t *t = g_out[0].d + 14 + 20;
        CHECK((t[13] & 0x14) == 0x14, "RST|ACK");
        CHECK(get32(t + 8) == 1001 && get32(t + 4) == 0, "ack = seq+1, seq = 0");
        CHECK(sum16(g_out[0].d + 14, 20, 0) == 0xffff && l4_sum(g_out[0].d + 14, t, 20, 6) == 0xffff, "IP and TCP checksums valid");
    }
    pcb = tcp_new();
    CHECK(pcb != NULL && tcp_bind(pcb, IP_ADDR_ANY, 7) == ERR_OK, "bind a pcb to port 7");
    lpcb = tcp_listen(pcb);
    CHECK(lpcb != NULL, "listen");
    {
        int i;
        for (i = 0; i < 3; i++) {
            n = build_tcp(f, (unsigned)(5001 + (i == 2 ? 0 : i)), 7, 2000, 0, 0x02);
            clear_out(); inject(f, n);
            CHECK(g_nout == 1, "SYN to the listening port: one frame out");
            if (g_nout >= 1) {
                const uint8_t *t = g_out[0].d + 14 + 20;
                CHECK((t[13] & 0x12) == 0x12 && get32(t + 8) == 2001, "SYN|ACK with ack = seq+1");
                g_isn[i] = get32(t + 4);
            }
            net_port_host_time_advance_ms(1);
            /* reset the half-open connection so the pool is clean */
            n = build_tcp(f, (unsigned)(5001 + (i == 2 ? 0 : i)), 7, 2001, g_isn[i] + 1, 0x14);
            clear_out(); inject(f, n);
        }
        CHECK(g_isn[0] != g_isn[1], "ISN differs between two connections (different remote port)");
        CHECK(g_isn[0] != g_isn[2], "ISN differs for the same 4-tuple at a later time (clock part moved)");
        printf("  ISNs: %08x %08x %08x\n", (unsigned)g_isn[0], (unsigned)g_isn[1], (unsigned)g_isn[2]);
    }
    tcp_close(lpcb);
}

static void test_rand(void)
{
    uint32_t a, b, c;
    printf("random source\n");
    CHECK(net_port_rand_selftest() == 0, "SipHash-2-4 reference vectors (key 00..0f; empty and 15-byte message)");
    net_port_host_seed_fixed(1);  a = net_port_rand32(); b = net_port_rand32();
    net_port_host_seed_fixed(1);  c = net_port_rand32();
    CHECK(a == c && a != b, "same seed gives the same sequence; consecutive values differ");
    net_port_host_seed_fixed(2);  c = net_port_rand32();
    CHECK(a != c, "different seed gives a different value");
    net_port_rand_reset();
    CHECK(!net_port_entropy_ready(), "an unseeded pool is not ready");
    (void)net_port_rand32();
    CHECK(net_port_rand_unready_draws() == 1, "a draw before ready is counted");
    net_port_entropy_mix_credit("x", 1, 64);
    CHECK(net_port_entropy_ready(), "64 credited bits make the pool ready");
    net_port_host_seed_fixed(5);
}

int main(void)
{
    ip4_addr_t ip, mask, gw;
    printf("lwIP %d.%d.%d smoke test (host, byte order %s)\n", LWIP_VERSION_MAJOR, LWIP_VERSION_MINOR, LWIP_VERSION_REVISION,
           BYTE_ORDER == BIG_ENDIAN ? "big" : "little");
    net_port_host_seed_fixed(0xC0FFEE);
    net_port_host_time_set_us(1000000);
    lwip_init();
    IP4_ADDR(&ip, 192, 168, 7, 2); IP4_ADDR(&mask, 255, 255, 255, 0); IP4_ADDR(&gw, 192, 168, 7, 1);
    if (!netif_add(&g_if, &ip, &mask, &gw, NULL, if_init, ethernet_input)) { printf("netif_add failed\n"); return 2; }
    netif_set_default(&g_if); netif_set_up(&g_if); netif_set_link_up(&g_if);

    test_arp();
    net_port_host_time_advance_ms(250);
    test_ping();
    net_port_host_time_advance_ms(250);
    test_udp_closed();
    net_port_host_time_advance_ms(250);
    test_tcp();
    CHECK(net_port_rand_unready_draws() == 0, "no random number was handed out before the pool was ready (seeded at start)");
    test_rand();
    printf("\n%d checks passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
