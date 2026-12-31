/*
 * toy_stack.c -- tiny reference plug-in: ARP + ICMP echo + UDP sockets.
 *
 * Purpose: prove that the netconf runner CAN pass.  It is NOT a product and
 * not a design to copy: no TCP, no DNS, no DHCP, no IP forwarding, no
 * fragment reassembly.  Everything is bounded (32 queued frames, 16 ARP
 * entries, 8 sockets x 8 datagrams, 4 datagrams waiting for ARP) and every
 * read is bounds-checked.  Unknown protocols are dropped silently.
 */
#include <stdlib.h>
#include <string.h>
#include "netstack_ops.h"

#define TXQ_MAX 32
#define ARP_MAX 16
#define SOCK_MAX 8
#define DGRAM_MAX 8
#define PEND_MAX 4
#define ARP_TTL_MS 60000u
#define FRAME_MAX 1600

typedef struct txent { uint8_t *d; size_t n; } txent;
typedef struct arpent { int used; uint32_t ip; uint8_t mac[6]; uint32_t age; } arpent;
typedef struct dgram { uint8_t *d; size_t n; uint32_t ip; uint16_t port; } dgram;
typedef struct sock { int used; uint16_t port; dgram q[DGRAM_MAX]; int nq; } sock;
typedef struct pend {
    int used;
    uint32_t nexthop, dst;
    uint16_t sport, dport;
    uint8_t *d;
    size_t n;
    int owner;          /* sends the ARP requests for this next hop */
    unsigned tries;
    uint32_t next;      /* time of the next request */
} pend;

typedef struct stack {
    ns_config cfg;
    uint32_t now;
    uint16_t ipid, ephemeral;
    size_t mem;
    txent txq[TXQ_MAX];
    int tx_head, tx_n;
    arpent arp[ARP_MAX];
    sock socks[SOCK_MAX];
    pend pend[PEND_MAX];
} stack;

static unsigned rd16(const uint8_t *p) { return (unsigned)(p[0] << 8 | p[1]); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static void wr16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void wr32(uint8_t *p, uint32_t v) { wr16(p, v >> 16); wr16(p + 2, v & 0xFFFF); }

static void *t_alloc(stack *s, size_t n) {
    void *p = malloc(n ? n : 1);
    if (p) s->mem += n;
    return p;
}
static void t_free(stack *s, void *p, size_t n) {
    if (p) { free(p); s->mem -= n; }
}

static uint16_t csum(const uint8_t *p, size_t n, uint32_t init) {
    uint32_t sum = init;
    while (n > 1) { sum += (uint32_t)(p[0] << 8 | p[1]); p += 2; n -= 2; }
    if (n) sum += (uint32_t)(p[0] << 8);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)~sum;
}
static uint16_t l4csum(uint32_t src, uint32_t dst, unsigned proto, const uint8_t *seg, size_t n) {
    uint32_t init = (src >> 16) + (src & 0xFFFF) + (dst >> 16) + (dst & 0xFFFF) + proto + (uint32_t)n;
    size_t i;
    uint32_t sum = init;
    for (i = 0; i + 1 < n; i += 2) sum += (uint32_t)(seg[i] << 8 | seg[i + 1]);
    if (n & 1) sum += (uint32_t)(seg[n - 1] << 8);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)~sum;
}

static void txq_push(stack *s, const uint8_t *d, size_t n) {
    txent *e;
    if (s->tx_n >= TXQ_MAX || n > FRAME_MAX) return; /* bounded: drop */
    e = &s->txq[(s->tx_head + s->tx_n) % TXQ_MAX];
    e->d = t_alloc(s, n);
    if (!e->d) return;
    memcpy(e->d, d, n);
    e->n = n;
    s->tx_n++;
}

static int is_bcast(const stack *s, uint32_t ip) {
    uint32_t b = s->cfg.mask ? (s->cfg.ip | ~s->cfg.mask) : 0xFFFFFFFFu;
    return ip == 0xFFFFFFFFu || ip == b;
}

/* ---- ARP cache ---- */
static arpent *arp_find(stack *s, uint32_t ip) {
    int i;
    for (i = 0; i < ARP_MAX; i++)
        if (s->arp[i].used && s->arp[i].ip == ip) return &s->arp[i];
    return NULL;
}
static void arp_learn(stack *s, uint32_t ip, const uint8_t *mac) {
    arpent *e = arp_find(s, ip);
    int i, oldest = 0;
    if (!e) {
        for (i = 0; i < ARP_MAX; i++) {
            if (!s->arp[i].used) { e = &s->arp[i]; break; }
            if (s->arp[i].age > s->arp[oldest].age) oldest = i;
        }
        if (!e) e = &s->arp[oldest];
    }
    e->used = 1;
    e->ip = ip;
    memcpy(e->mac, mac, 6);
    e->age = 0;
}

static void send_ip(stack *s, const uint8_t *dmac, uint32_t src, uint32_t dst, unsigned proto, unsigned ttl,
                    const uint8_t *pl, size_t n) {
    uint8_t f[FRAME_MAX];
    if (14 + 20 + n > sizeof f) return;
    memcpy(f, dmac, 6);
    memcpy(f + 6, s->cfg.mac, 6);
    wr16(f + 12, 0x0800);
    memset(f + 14, 0, 20);
    f[14] = 0x45;
    wr16(f + 16, (unsigned)(20 + n));
    wr16(f + 18, ++s->ipid);
    f[22] = (uint8_t)ttl;
    f[23] = (uint8_t)proto;
    wr32(f + 26, src);
    wr32(f + 30, dst);
    wr16(f + 24, csum(f + 14, 20, 0));
    memcpy(f + 34, pl, n);
    txq_push(s, f, 34 + n);
}

static void send_arp(stack *s, unsigned op, const uint8_t *dmac, const uint8_t *tha, uint32_t tpa) {
    uint8_t f[60];
    memset(f, 0, sizeof f);
    memcpy(f, dmac, 6);
    memcpy(f + 6, s->cfg.mac, 6);
    wr16(f + 12, 0x0806);
    wr16(f + 14, 1);
    wr16(f + 16, 0x0800);
    f[18] = 6;
    f[19] = 4;
    wr16(f + 20, op);
    memcpy(f + 22, s->cfg.mac, 6);
    wr32(f + 28, s->cfg.ip);
    memcpy(f + 32, tha, 6);
    wr32(f + 38, tpa);
    txq_push(s, f, 60);
}

static void send_arp_request(stack *s, uint32_t target) {
    static const uint8_t bc[6] = {255, 255, 255, 255, 255, 255}, zero[6] = {0};
    send_arp(s, 1, bc, zero, target);
}

/* build and send a UDP datagram to a resolved MAC */
static void udp_emit(stack *s, const uint8_t *dmac, uint32_t dst, uint16_t sport, uint16_t dport, const uint8_t *d, size_t n) {
    uint8_t seg[FRAME_MAX];
    uint16_t c;
    if (n + 8 > 1480) return;
    wr16(seg, sport);
    wr16(seg + 2, dport);
    wr16(seg + 4, (unsigned)(8 + n));
    wr16(seg + 6, 0);
    memcpy(seg + 8, d, n);
    c = l4csum(s->cfg.ip, dst, 17, seg, 8 + n);
    wr16(seg + 6, c ? c : 0xFFFF);
    send_ip(s, dmac, s->cfg.ip, dst, 17, 64, seg, 8 + n);
}

static void pend_flush(stack *s, uint32_t nexthop, const uint8_t *mac) {
    int i;
    for (i = 0; i < PEND_MAX; i++)
        if (s->pend[i].used && s->pend[i].nexthop == nexthop) {
            udp_emit(s, mac, s->pend[i].dst, s->pend[i].sport, s->pend[i].dport, s->pend[i].d, s->pend[i].n);
            t_free(s, s->pend[i].d, s->pend[i].n);
            s->pend[i].d = NULL;
            s->pend[i].used = 0;
        }
}

/* ---- ICMP errors ---- */
static void icmp_unreach_port(stack *s, const uint8_t *srcmac, const uint8_t *ip, size_t avail) {
    uint8_t m[8 + 60 + 8];
    size_t hl = (size_t)(ip[0] & 15) * 4, q;
    q = hl + 8 <= avail ? hl + 8 : avail;
    memset(m, 0, 8);
    m[0] = 3;
    m[1] = 3;
    memcpy(m + 8, ip, q);
    wr16(m + 2, csum(m, 8 + q, 0));
    send_ip(s, srcmac, s->cfg.ip, rd32(ip + 12), 1, 64, m, 8 + q);
}

/* ---- receive ---- */
static void rx_icmp(stack *s, const uint8_t *eth, const uint8_t *ip, size_t hl, size_t tot) {
    const uint8_t *m = ip + hl;
    size_t n = tot - hl;
    uint32_t dst = rd32(ip + 16), src = rd32(ip + 12);
    uint8_t r[FRAME_MAX];
    if (n < 8 || csum(m, n, 0) != 0) return;
    if (m[0] != 8 || m[1] != 0) return;                         /* only echo request */
    if (is_bcast(s, dst) && !s->cfg.policy_bcast_echo) return;   /* policy: strict */
    if (n > sizeof r) return;
    memcpy(r, m, n);
    r[0] = 0;
    wr16(r + 2, 0);
    wr16(r + 2, csum(r, n, 0));
    send_ip(s, eth + 6, is_bcast(s, dst) ? s->cfg.ip : dst, src, 1, 64, r, n);
}

static void rx_udp(stack *s, const uint8_t *eth, const uint8_t *ip, size_t hl, size_t tot) {
    const uint8_t *u = ip + hl;
    size_t n = tot - hl, ulen, i;
    uint32_t src = rd32(ip + 12), dst = rd32(ip + 16);
    unsigned dport;
    if (n < 8) return;
    ulen = rd16(u + 4);
    if (ulen < 8 || ulen > n) return;                            /* truncated or impossible length */
    if (rd16(u + 6) != 0 && l4csum(src, dst, 17, u, ulen) != 0) return;
    dport = rd16(u + 2);
    for (i = 0; i < SOCK_MAX; i++) {
        sock *k = &s->socks[i];
        if (k->used && k->port == dport) {
            dgram *g;
            if (k->nq >= DGRAM_MAX) return;
            g = &k->q[k->nq];
            g->d = t_alloc(s, ulen - 8);
            if (!g->d) return;
            memcpy(g->d, u + 8, ulen - 8);
            g->n = ulen - 8;
            g->ip = src;
            g->port = (uint16_t)rd16(u);
            k->nq++;
            return;
        }
    }
    if (!is_bcast(s, dst) && dst == s->cfg.ip) {
        /* no error for UDP with a bad checksum was already handled above */
        icmp_unreach_port(s, eth + 6, ip, tot);
    }
}

static void rx_ip(stack *s, const uint8_t *f, size_t len) {
    const uint8_t *ip = f + 14;
    size_t avail = len - 14, hl, tot;
    uint32_t dst;
    if (avail < 20 || (ip[0] >> 4) != 4) return;
    hl = (size_t)(ip[0] & 15) * 4;
    if (hl < 20 || hl > avail) return;
    tot = rd16(ip + 2);
    if (tot < hl || tot > avail) return;
    if (csum(ip, hl, 0) != 0) return;
    if ((rd16(ip + 6) & 0x3FFF) != 0) return;                    /* fragments: dropped (policy) */
    dst = rd32(ip + 16);
    if (dst != s->cfg.ip && !is_bcast(s, dst)) return;           /* not for us; hosts do not forward */
    if (ip[9] == 1) rx_icmp(s, f, ip, hl, tot);
    else if (ip[9] == 17) rx_udp(s, f, ip, hl, tot);
}

static void rx_arp(stack *s, const uint8_t *f, size_t len) {
    const uint8_t *a = f + 14;
    uint32_t spa, tpa;
    int merged = 0;
    arpent *e;
    unsigned op;
    if (len < 14 + 28) return;
    if (rd16(a) != 1 || rd16(a + 2) != 0x0800 || a[4] != 6 || a[5] != 4) return;
    op = rd16(a + 6);
    if (op != 1 && op != 2) return;
    spa = rd32(a + 14);
    tpa = rd32(a + 24);
    if (spa == 0 || (a[8] & 1)) {                                 /* probe or multicast/broadcast sender: no learning */
        if (op == 1 && tpa == s->cfg.ip && spa == 0 && !(a[8] & 1)) send_arp(s, 2, a + 8, a + 8, 0);
        return;
    }
    e = arp_find(s, spa);
    if (e) { memcpy(e->mac, a + 8, 6); e->age = 0; merged = 1; }
    if (tpa == s->cfg.ip) {
        if (!merged) arp_learn(s, spa, a + 8);
        if (op == 1) {
            send_arp(s, 2, a + 8, a + 8, spa);
        }
    }
    if (merged || tpa == s->cfg.ip) pend_flush(s, spa, a + 8);
}

static int t_rx(void *sv, const uint8_t *f, size_t len) {
    stack *s = sv;
    unsigned et;
    static const uint8_t bc[6] = {255, 255, 255, 255, 255, 255};
    if (len < 14) return 0;
    if (memcmp(f, s->cfg.mac, 6) != 0 && memcmp(f, bc, 6) != 0) return 0;
    et = rd16(f + 12);
    if (et == 0x0806) rx_arp(s, f, len);
    else if (et == 0x0800) rx_ip(s, f, len);
    return 0;
}

static int t_tx(void *sv, uint8_t *buf, size_t cap, size_t *len) {
    stack *s = sv;
    txent *e;
    if (s->tx_n == 0) return 0;
    e = &s->txq[s->tx_head];
    *len = e->n < cap ? e->n : cap;
    memcpy(buf, e->d, *len);
    t_free(s, e->d, e->n);
    e->d = NULL;
    s->tx_head = (s->tx_head + 1) % TXQ_MAX;
    s->tx_n--;
    return 1;
}

static void t_tick(void *sv, uint32_t ms) {
    stack *s = sv;
    int i;
    s->now += ms;
    for (i = 0; i < ARP_MAX; i++)
        if (s->arp[i].used) {
            s->arp[i].age += ms;
            if (s->arp[i].age >= ARP_TTL_MS) s->arp[i].used = 0;
        }
    for (i = 0; i < PEND_MAX; i++) {
        pend *p = &s->pend[i];
        if (!p->used || !p->owner || s->now < p->next) continue;
        if (p->tries >= 4) {                       /* give up: drop everything for this next hop */
            int j;
            uint32_t nh = p->nexthop;
            for (j = 0; j < PEND_MAX; j++)
                if (s->pend[j].used && s->pend[j].nexthop == nh) {
                    t_free(s, s->pend[j].d, s->pend[j].n);
                    s->pend[j].d = NULL;
                    s->pend[j].used = 0;
                }
            continue;
        }
        send_arp_request(s, p->nexthop);
        p->next = s->now + (1000u << p->tries);    /* 1 s, 2 s, 4 s, 8 s */
        p->tries++;
    }
}

/* ---- creation ---- */
static void *t_create(const ns_config *cfg) {
    stack *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->cfg = *cfg;
    s->mem = sizeof *s;
    s->ephemeral = 49152;
    if (cfg->use_dhcp) { s->cfg.ip = 0; }          /* the toy has no DHCP client: stays unconfigured */
    return s;
}

static void t_destroy(void *sv) {
    stack *s = sv;
    int i, j;
    for (i = 0; i < TXQ_MAX; i++) free(s->txq[i].d);
    for (i = 0; i < SOCK_MAX; i++)
        for (j = 0; j < s->socks[i].nq; j++) free(s->socks[i].q[j].d);
    for (i = 0; i < PEND_MAX; i++) free(s->pend[i].d);
    free(s);
}

/* ---- application API ---- */
static int t_udp_open(void *sv, uint16_t port) {
    stack *s = sv;
    int i, slot = -1;
    if (port == 0) port = s->ephemeral++;
    for (i = 0; i < SOCK_MAX; i++) {
        if (s->socks[i].used && s->socks[i].port == port) return -1;
        if (!s->socks[i].used && slot < 0) slot = i;
    }
    if (slot < 0) return -1;
    memset(&s->socks[slot], 0, sizeof s->socks[slot]);
    s->socks[slot].used = 1;
    s->socks[slot].port = port;
    return slot;
}

static int t_udp_sendto(void *sv, int h, uint32_t ip, uint16_t port, const uint8_t *d, size_t n) {
    stack *s = sv;
    uint32_t nh;
    arpent *e;
    int i;
    static const uint8_t bc[6] = {255, 255, 255, 255, 255, 255};
    if (h < 0 || h >= SOCK_MAX || !s->socks[h].used || n > 1400 || s->cfg.ip == 0) return -1;
    if (is_bcast(s, ip)) { udp_emit(s, bc, ip, s->socks[h].port, port, d, n); return (int)n; }
    if (s->cfg.mask && (ip & s->cfg.mask) == (s->cfg.ip & s->cfg.mask)) nh = ip;
    else if (s->cfg.gateway) nh = s->cfg.gateway;
    else return -1;
    e = arp_find(s, nh);
    if (e) { udp_emit(s, e->mac, ip, s->socks[h].port, port, d, n); return (int)n; }
    for (i = 0; i < PEND_MAX; i++)
        if (!s->pend[i].used) {
            pend *p = &s->pend[i];
            int j, owner = 1;
            for (j = 0; j < PEND_MAX; j++)
                if (s->pend[j].used && s->pend[j].nexthop == nh) owner = 0;
            p->d = t_alloc(s, n);
            if (!p->d) return -1;
            memcpy(p->d, d, n);
            p->n = n;
            p->used = 1;
            p->nexthop = nh;
            p->dst = ip;
            p->sport = s->socks[h].port;
            p->dport = port;
            p->owner = owner;
            p->tries = 0;
            p->next = s->now;
            if (owner) {
                send_arp_request(s, nh);
                p->next = s->now + 1000u;
                p->tries = 1;
            }
            return (int)n;
        }
    return -1;
}

static int t_udp_recv(void *sv, int h, uint8_t *buf, size_t cap, uint32_t *ip, uint16_t *port) {
    stack *s = sv;
    sock *k;
    dgram *g;
    size_t n;
    int i;
    if (h < 0 || h >= SOCK_MAX || !s->socks[h].used) return -1;
    k = &s->socks[h];
    if (k->nq == 0) return NS_NODATA;
    g = &k->q[0];
    n = g->n < cap ? g->n : cap;
    memcpy(buf, g->d, n);
    if (ip) *ip = g->ip;
    if (port) *port = g->port;
    t_free(s, g->d, g->n);
    for (i = 1; i < k->nq; i++) k->q[i - 1] = k->q[i];
    k->nq--;
    return (int)n;
}

static size_t t_mem(void *sv) { return ((stack *)sv)->mem; }
static uint32_t t_getip(void *sv) { return ((stack *)sv)->cfg.ip; }

static const ns_ops OPS = {
    "toy_stack", NS_ABI_VERSION, t_create, t_destroy, t_rx, t_tx, t_tick,
    t_udp_open, t_udp_sendto, t_udp_recv, 0, 0, 0, 0, 0, 0, 0, 0, t_mem, t_getip
};

const ns_ops *ns_plugin_ops(void) { return &OPS; }
