/*
 * ptest.h -- shared helpers of the patch tests (host, C99, no sockets): frame builders, one netif that
 * captures what the stack sends, helpers to open a TCP connection by hand, "exact" pbufs whose payload is a
 * heap block of exactly the packet size (so AddressSanitizer sees every read past the end).
 *
 * Exit codes of a test program: 0 pass, 1 a check failed, 3 "cannot be observed here" (said on stdout).
 * Define PT_NO_ALLOC before including for the freestanding big-endian build (no malloc there).
 */
#ifndef PTEST_H
#define PTEST_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifndef PT_NO_ALLOC
#include <stdlib.h>
#endif

#include "lwip/dhcp.h"
#include "lwip/etharp.h"
#include "lwip/init.h"
#include "lwip/ip4.h"
#include "lwip/ip4_addr.h"
#include "lwip/mem.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/prot/dhcp.h"
#include "lwip/priv/tcp_priv.h"
#include "lwip/tcp.h"
#include "lwip/timeouts.h"
#include "net_port.h"
#include "netif/ethernet.h"

static int pt_failed, pt_passed;
#define CHECK(cond, what)                                                                          \
    do {                                                                                           \
        if (cond) { pt_passed++; printf("  ok   %s\n", what); }                                    \
        else      { pt_failed++; printf("  FAIL %s  (%s:%d)\n", what, __FILE__, __LINE__); }       \
    } while (0)

/* ---------------- captured output ---------------- */
#define PT_MAXOUT 16
#define PT_MAXFRAME 1600
static struct { uint16_t len; uint8_t d[PT_MAXFRAME]; } pt_out[PT_MAXOUT];
static int pt_nout;
static void pt_clear_out(void) { pt_nout = 0; }

static err_t pt_out_cb(struct netif *n, struct pbuf *p)
{
    (void)n;
    if (pt_nout < PT_MAXOUT && p->tot_len <= PT_MAXFRAME) {
        pbuf_copy_partial(p, pt_out[pt_nout].d, p->tot_len, 0);
        pt_out[pt_nout].len = p->tot_len;
        pt_nout++;
    }
    return ERR_OK;
}

static err_t pt_if_init(struct netif *n)
{
    n->name[0] = 't'; n->name[1] = 't';
    n->hwaddr_len = 6;
    n->hwaddr[0] = 0x02; n->hwaddr[1] = 0; n->hwaddr[2] = 0; n->hwaddr[3] = 0xc0; n->hwaddr[4] = 0x1a; n->hwaddr[5] = 0x02;
    n->mtu = 1500;
    n->output = etharp_output;
    n->linkoutput = pt_out_cb;
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET | NETIF_FLAG_LINK_UP;
    return ERR_OK;
}

static const uint8_t PT_OUR_MAC[6]  = {0x02, 0x00, 0x00, 0xc0, 0x1a, 0x02};
static const uint8_t PT_PEER_MAC[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x50};
static const uint8_t PT_OUR_IP[4]   = {192, 168, 7, 2};
static const uint8_t PT_PEER_IP[4]  = {192, 168, 7, 50};
static struct netif pt_if;

static void pt_learn_peer(void);
static int pt_init(void)
{
    ip4_addr_t ip, mask, gw;
    net_port_host_seed_fixed(0xC0FFEE);
    net_port_host_time_set_us(1000000);
    lwip_init();
    IP4_ADDR(&ip, 192, 168, 7, 2); IP4_ADDR(&mask, 255, 255, 255, 0); IP4_ADDR(&gw, 192, 168, 7, 1);
    if (!netif_add(&pt_if, &ip, &mask, &gw, NULL, pt_if_init, ethernet_input)) { printf("netif_add failed\n"); return -1; }
    netif_set_default(&pt_if); netif_set_up(&pt_if); netif_set_link_up(&pt_if);
    pt_learn_peer();
    return 0;
}

/* ---------------- frame building ---------------- */
static void pt_put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static unsigned pt_get16(const uint8_t *p) { return ((unsigned)p[0] << 8) | p[1]; }
static uint32_t pt_get32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static void pt_put32(uint8_t *p, uint32_t v) { pt_put16(p, v >> 16); pt_put16(p + 2, v & 0xffff); }

/* ones-complement sum of len bytes, folded, NOT inverted (a valid block sums to 0xffff) */
static unsigned pt_sum16(const uint8_t *p, size_t len, uint32_t acc)
{
    size_t i;
    for (i = 0; i + 1 < len; i += 2) acc += pt_get16(p + i);
    if (len & 1) acc += (unsigned)p[len - 1] << 8;
    while (acc >> 16) acc = (acc & 0xffff) + (acc >> 16);
    return (unsigned)acc;
}
static unsigned pt_l4_sum(const uint8_t *ip, const uint8_t *l4, size_t l4len, unsigned proto)
{
    uint32_t acc = pt_sum16(ip + 12, 8, 0) + proto + (uint32_t)l4len;
    return pt_sum16(l4, l4len, acc);
}

static size_t pt_eth(uint8_t *f, const uint8_t *dst, const uint8_t *src, unsigned type)
{
    memcpy(f, dst, 6); memcpy(f + 6, src, 6); pt_put16(f + 12, type);
    return 14;
}

/* 20-byte IPv4 header at f with a valid header checksum */
static size_t pt_ip_hdr(uint8_t *f, size_t payload_len, unsigned id, unsigned flags_frag, unsigned proto,
                        const uint8_t *src, const uint8_t *dst)
{
    f[0] = 0x45; f[1] = 0; pt_put16(f + 2, (unsigned)(20 + payload_len)); pt_put16(f + 4, id); pt_put16(f + 6, flags_frag);
    f[8] = 64; f[9] = (uint8_t)proto; pt_put16(f + 10, 0); memcpy(f + 12, src, 4); memcpy(f + 16, dst, 4);
    pt_put16(f + 10, (~pt_sum16(f, 20, 0)) & 0xffff);
    return 20;
}

/* Ethernet + IPv4 + TCP frame from the peer to us. optlen must be a multiple of 4. Returns the frame length. */
static size_t pt_tcp(uint8_t *f, unsigned sport, unsigned dport, uint32_t seq, uint32_t ack, unsigned flags,
                     unsigned wnd, const uint8_t *opts, size_t optlen, const uint8_t *data, size_t dlen)
{
    size_t n = pt_eth(f, PT_OUR_MAC, PT_PEER_MAC, 0x0800);
    uint8_t *ip = f + n, *t = ip + 20;
    size_t tlen = 20 + optlen + dlen;
    pt_put16(t, sport); pt_put16(t + 2, dport); pt_put32(t + 4, seq); pt_put32(t + 8, ack);
    t[12] = (uint8_t)(((20 + optlen) / 4) << 4); t[13] = (uint8_t)flags; pt_put16(t + 14, wnd); pt_put16(t + 16, 0); pt_put16(t + 18, 0);
    if (optlen) memcpy(t + 20, opts, optlen);
    if (dlen) memcpy(t + 20 + optlen, data, dlen);
    pt_ip_hdr(ip, tlen, 0x3333, 0, 6, PT_PEER_IP, PT_OUR_IP);
    pt_put16(t + 16, (~pt_l4_sum(ip, t, tlen, 6)) & 0xffff);
    return n + 20 + tlen;
}

/* Ethernet + IPv4 + UDP frame, addressed to dst_ip (our MAC), from src_ip. */
static size_t pt_udp(uint8_t *f, unsigned sport, unsigned dport, const uint8_t *data, size_t dlen,
                     const uint8_t *src_ip, const uint8_t *dst_ip)
{
    size_t n = pt_eth(f, PT_OUR_MAC, PT_PEER_MAC, 0x0800);
    uint8_t *ip = f + n, *u = ip + 20;
    unsigned c;
    pt_put16(u, sport); pt_put16(u + 2, dport); pt_put16(u + 4, (unsigned)(8 + dlen)); pt_put16(u + 6, 0);
    memcpy(u + 8, data, dlen);
    pt_ip_hdr(ip, 8 + dlen, 0x2222, 0, 17, src_ip, dst_ip);
    c = (~pt_l4_sum(ip, u, 8 + dlen, 17)) & 0xffff;
    pt_put16(u + 6, c ? c : 0xffff);
    return n + 20 + 8 + dlen;
}

/* ---------------- feeding frames in ---------------- */
static void pt_inject(const uint8_t *f, size_t len)          /* one pool pbuf (chained if > 1516) */
{
    struct pbuf *p = pbuf_alloc(PBUF_RAW, (u16_t)len, PBUF_POOL);
    if (!p) { printf("  pbuf_alloc failed\n"); pt_failed++; return; }
    pbuf_take(p, f, (u16_t)len);
    if (pt_if.input(p, &pt_if) != ERR_OK) pbuf_free(p);
    sys_check_timeouts();
}

/* an ARP request from the peer: we answer it and keep its MAC in the ARP cache (replies to the peer need it) */
static void pt_learn_peer(void)
{
    uint8_t f[64]; size_t n;
    static const uint8_t bc[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    n = pt_eth(f, bc, PT_PEER_MAC, 0x0806);
    pt_put16(f + n, 1); pt_put16(f + n + 2, 0x0800); f[n + 4] = 6; f[n + 5] = 4; pt_put16(f + n + 6, 1);
    memcpy(f + n + 8, PT_PEER_MAC, 6); memcpy(f + n + 14, PT_PEER_IP, 4); memset(f + n + 18, 0, 6); memcpy(f + n + 24, PT_OUR_IP, 4);
    pt_inject(f, n + 28);
    pt_clear_out();
}

#ifndef PT_NO_ALLOC
/* Blocks handed to REF pbufs stay valid until pt_free_all() (a TCP queue may keep a pbuf for a long time). */
static void *pt_keep_list[256];
static int pt_keep_n;
static void *pt_alloc_exact(const void *src, size_t len)    /* malloc of exactly len bytes, copied from src */
{
    void *m = malloc(len ? len : 1);
    if (!m) { printf("malloc failed\n"); exit(2); }
    if (src && len) memcpy(m, src, len);
    if (pt_keep_n < 256) pt_keep_list[pt_keep_n++] = m;
    return m;
}
static void pt_free_all(void) { while (pt_keep_n > 0) free(pt_keep_list[--pt_keep_n]); }

/* REF pbuf whose payload is a heap block of exactly len bytes */
static struct pbuf *pt_exact_pbuf(const uint8_t *f, size_t len)
{
    struct pbuf *p = pbuf_alloc(PBUF_RAW, 0, PBUF_REF);
    if (!p) { printf("pbuf_alloc(REF) failed\n"); exit(2); }
    p->payload = pt_alloc_exact(f, len);
    p->len = p->tot_len = (u16_t)len;
    return p;
}
/* feed a frame whose buffer ends exactly at its last byte, through the netif's input function */
static void pt_inject_exact(const uint8_t *f, size_t len)
{
    struct pbuf *p = pt_exact_pbuf(f, len);
    if (pt_if.input(p, &pt_if) != ERR_OK) pbuf_free(p);
    sys_check_timeouts();
}
#endif

/* ---------------- a TCP connection opened by hand ---------------- */
static struct tcp_pcb *pt_acc;       /* the accepted connection (server side), NULL until the handshake completed */
static unsigned long pt_rx_bytes;    /* bytes the receive callback was given */
static int pt_got_fin;
static uint32_t pt_peer_next;        /* next sequence number the peer (the test) sends */
static uint32_t pt_our_isn;
static unsigned pt_sport = 5000, pt_dport = 7;

static err_t pt_recv_cb(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    (void)arg; (void)pcb; (void)err;
    if (p == NULL) { pt_got_fin = 1; return ERR_OK; }
    pt_rx_bytes += p->tot_len;
    pbuf_free(p);                    /* tcp_recved() is NOT called: the receive window stays shrunk */
    return ERR_OK;
}
static err_t pt_accept_cb(void *arg, struct tcp_pcb *newpcb, err_t err)
{
    (void)arg; (void)err;
    pt_acc = newpcb;
    tcp_recv(newpcb, pt_recv_cb);
    return ERR_OK;
}
static struct tcp_pcb *pt_listen(unsigned port)
{
    struct tcp_pcb *pcb = tcp_new(), *l;
    if (!pcb || tcp_bind(pcb, IP_ADDR_ANY, (u16_t)port) != ERR_OK) { printf("tcp bind failed\n"); return NULL; }
    l = tcp_listen(pcb);
    if (l) tcp_accept(l, pt_accept_cb);
    return l;
}
static void pt_seg(uint32_t seq, uint32_t ack, unsigned flags, const uint8_t *data, size_t dlen)
{
    uint8_t f[1600]; size_t n = pt_tcp(f, pt_sport, pt_dport, seq, ack, flags, 4096, NULL, 0, data, dlen);
    pt_clear_out(); pt_inject(f, n);
}
/* SYN, read our SYN|ACK, ACK. Returns 0 when pt_acc is set. */
static int pt_open(void)
{
    pt_acc = NULL; pt_rx_bytes = 0; pt_got_fin = 0;
    pt_seg(1000, 0, 0x02, NULL, 0);
    if (pt_nout < 1 || (pt_out[0].d[14 + 20 + 13] & 0x12) != 0x12) { printf("no SYN|ACK\n"); return -1; }
    pt_our_isn = pt_get32(pt_out[0].d + 14 + 20 + 4);
    pt_seg(1001, pt_our_isn + 1, 0x10, NULL, 0);
    pt_peer_next = 1001;
    return pt_acc ? 0 : -1;
}
/* send n bytes in sequence in segments of up to 1000 bytes */
static void pt_send_inseq(size_t n)
{
    uint8_t buf[1000]; memset(buf, 0x61, sizeof buf);
    while (n) {
        size_t k = n > sizeof buf ? sizeof buf : n;
        pt_seg(pt_peer_next, pt_our_isn + 1, 0x10, buf, k);
        pt_peer_next += (uint32_t)k; n -= k;
    }
}

/* ---------------- result ---------------- */
static int pt_done(void)
{
    printf("%d checks passed, %d failed\n", pt_passed, pt_failed);
    return pt_failed ? 1 : 0;
}
#endif /* PTEST_H */
