/*
 * lwip_stack.c -- netconf plug-in that runs the real lwIP 2.2.1 (our port files, lwipopts.h).
 *
 * Build:  make -C tests/netconf PLUGIN=lwip [SAN=1] [LWIPDIR=<tree>]      (see lwip.mk)
 *
 * How it works
 *   lwIP has process-global state (heap, pools, timers, pcb lists, netif list), so the runner and the
 *   stack live in ONE process and the runner plays the other side with hand-built frames.
 *     rx_frame  -> pbuf (PBUF_POOL) -> ethernet_input(); the frame also stirs the entropy pool
 *     tx_frame  <- the netif's linkoutput callback appends a copy to a queue (the "wire")
 *     tick(ms)  -> virtual clock net_port_host_time_advance_ms(); sys_check_timeouts()
 *   The application API of netstack_ops.h is mapped to lwIP's raw callback API (udp_*, tcp_*,
 *   dns_gethostbyname, dhcp_start); callbacks queue ns_events for poll_event().
 *
 * Decisions (also in tests/netconf/EXPECTED_RESULTS_lwip.txt)
 *   * One instance per process: create() after destroy() is refused (returns NULL), because lwIP
 *     cannot be re-initialised in place (timer list, DNS table, pcb lists are static).  The runner
 *     forks one child per script, so this costs nothing; `restart` in a script is not supported.
 *   * Entropy: create() calls net_port_host_seed_fixed(0xC0F1A4D1) BEFORE lwip_init() (lwip_init draws
 *     random numbers for the start of the ephemeral port ranges), crediting the full pool, so
 *     DHCP xid, DNS ids/ports, ISNs are deterministic and the pool is never "unready".
 *     Every received frame is stirred in (net_port_entropy_rx_frame), as a driver would do.
 *   * memory_in_use() = lwIP's own accounting, needs -DNET_LWIP_STATS (lwip.mk sets it):
 *       heap bytes in use (lwip_stats.mem.used) + sum over all memp pools of (used elements x element
 *       size) + bytes of UDP datagrams waiting in this plug-in's socket queues.
 *     The static pools themselves (about 55 KB) are not "in use" until an element is taken.
 *   * Received TCP data stays in the lwIP pbuf chain until tcp_recv() is called; tcp_recved() is called
 *     only for bytes the application has read, so the receive window really is the flow control.
 *   * tcp_close() acknowledges unread data first (tcp_recved), so it sends FIN, not RST.
 *   * UDP receive queues: at most 16 datagrams per socket, the rest is dropped (lwIP's raw API has
 *     no queue of its own).
 *   * policy_reassemble / policy_bcast_echo are compile-time in lwipopts.h (IP_REASSEMBLY 0,
 *     LWIP_BROADCAST_PING 0); the config flags are not honoured.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/etharp.h"
#include "lwip/init.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/priv/memp_priv.h"
#include "lwip/priv/tcp_priv.h"
#include "lwip/stats.h"
#include "lwip/tcp.h"
#include "lwip/timeouts.h"
#include "lwip/udp.h"
#include "net_port.h"
#include "netif/ethernet.h"
#include "netstack_ops.h"

#ifndef NET_LWIP_STATS
#error "lwip_stack.c needs -DNET_LWIP_STATS (lwip.mk sets it) for memory_in_use()"
#endif

#define TXQ_MAX 4096
#define EVQ_MAX 4096
#define SOCK_MAX 128
#define UDPQ_MAX 16
#define SEED_VALUE 0xC0F1A4D1u

enum { K_FREE = 0, K_UDP, K_LISTEN, K_TCP, K_DNS };

typedef struct dgram {
    uint8_t *d;
    size_t n;
    uint32_t ip;
    uint16_t port;
} dgram;

typedef struct sock {
    int kind;
    int h;
    struct udp_pcb *upcb;
    struct tcp_pcb *tpcb;
    dgram uq[UDPQ_MAX];
    int unq;
    struct pbuf *rq; /* received TCP bytes not yet read */
    size_t rq_len;
    int connected;   /* three-way handshake finished */
    int fin;         /* peer FIN seen */
    int fin_reported;
    int app_closed;  /* tcp_close() / tcp_abort() issued */
    int close_pending; /* tcp_close() failed with ERR_MEM, retry on tick */
    int listener_h;
} sock;

typedef struct inst {
    int live, used_once;
    struct netif nif;
    ns_config cfg;
    uint8_t *txq[TXQ_MAX];
    size_t txn[TXQ_MAX];
    int tx_head, tx_cnt;
    ns_event evq[EVQ_MAX];
    int ev_head, ev_cnt;
    sock socks[SOCK_MAX];
    int next_h;
    size_t udp_bytes;
    unsigned nrx;
} inst;

static inst G;

/* ---------------------------------------------------------------- events */
static void ev_push(int type, int handle, int listener, size_t len, uint32_t addr)
{
    ns_event *e;
    if (getenv("NCT_LWIP_TRACE"))
        fprintf(stderr, "[lwip plug-in t=%u ms] event %d handle %d\n", (unsigned)net_port_millis(), type, handle);
    if (G.ev_cnt >= EVQ_MAX) return;
    e = &G.evq[(G.ev_head + G.ev_cnt) % EVQ_MAX];
    e->type = type;
    e->handle = handle;
    e->listener = listener;
    e->len = len;
    e->addr = addr;
    G.ev_cnt++;
}

/* ---------------------------------------------------------------- handles */
static sock *sock_new(int kind)
{
    int i;
    for (i = 0; i < SOCK_MAX; i++) {
        if (G.socks[i].kind == K_FREE) {
            sock *s = &G.socks[i];
            memset(s, 0, sizeof *s);
            s->kind = kind;
            s->h = G.next_h++;
            s->listener_h = -1;
            return s;
        }
    }
    return NULL;
}

static sock *sock_find(int h, int kind)
{
    int i;
    if (h < 0) return NULL;
    for (i = 0; i < SOCK_MAX; i++)
        if (G.socks[i].kind != K_FREE && G.socks[i].h == h && (kind == 0 || G.socks[i].kind == kind))
            return &G.socks[i];
    return NULL;
}

static void udp_flush(sock *s)
{
    int i;
    for (i = 0; i < s->unq; i++) {
        G.udp_bytes -= s->uq[i].n;
        free(s->uq[i].d);
    }
    s->unq = 0;
}

static void sock_free(sock *s)
{
    if (s->rq) pbuf_free(s->rq);
    udp_flush(s);
    memset(s, 0, sizeof *s);
}

static uint32_t ip4_to_host(const ip4_addr_t *a) { return lwip_ntohl(ip4_addr_get_u32(a)); }

/* ---------------------------------------------------------------- TCP callbacks */
static void tcp_maybe_closed(sock *s)
{
    if (s->fin && !s->fin_reported && s->rq_len == 0) {
        s->fin_reported = 1;
        ev_push(NS_EV_CLOSED, s->h, -1, 0, 0);
    }
}

static err_t cb_tcp_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    sock *s = (sock *)arg;
    if (!s) {
        if (p) { tcp_recved(pcb, p->tot_len); pbuf_free(p); }
        return ERR_OK;
    }
    if (err != ERR_OK) {
        if (p) pbuf_free(p);
        return err;
    }
    if (!p) { /* FIN from the peer */
        s->fin = 1;
        tcp_maybe_closed(s);
        return ERR_OK;
    }
    if (s->app_closed) {
        tcp_recved(pcb, p->tot_len);
        pbuf_free(p);
        return ERR_OK;
    }
    s->rq_len += p->tot_len;
    if (s->rq) pbuf_cat(s->rq, p); else s->rq = p;
    ev_push(NS_EV_DATA, s->h, -1, s->rq_len, 0);
    return ERR_OK;
}

static void cb_tcp_err(void *arg, err_t err)
{
    sock *s = (sock *)arg; /* the pcb is already freed by lwIP */
    if (!s) return;
    s->tpcb = NULL;
    if (!s->app_closed) {
        if (err == ERR_RST && s->connected) ev_push(NS_EV_RESET, s->h, -1, 0, 0);
        else ev_push(NS_EV_ERROR, s->h, -1, 0, 0);
    }
    sock_free(s);
}

static err_t cb_tcp_connected(void *arg, struct tcp_pcb *pcb, err_t err)
{
    sock *s = (sock *)arg;
    (void)pcb;
    if (!s || err != ERR_OK) return err;
    s->connected = 1;
    ev_push(NS_EV_CONNECTED, s->h, -1, 0, 0);
    return ERR_OK;
}

static err_t cb_tcp_accept(void *arg, struct tcp_pcb *newpcb, err_t err)
{
    sock *l = (sock *)arg, *c;
    if (err != ERR_OK || !newpcb) return ERR_VAL;
    c = sock_new(K_TCP);
    if (!c) { tcp_abort(newpcb); return ERR_ABRT; }
    c->tpcb = newpcb;
    c->connected = 1;
    c->listener_h = l ? l->h : -1;
    tcp_arg(newpcb, c);
    tcp_recv(newpcb, cb_tcp_recv);
    tcp_err(newpcb, cb_tcp_err);
    ev_push(NS_EV_ACCEPT, c->h, c->listener_h, 0, 0);
    return ERR_OK;
}

/* ---------------------------------------------------------------- UDP / DNS callbacks */
static void cb_udp_recv(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    sock *s = (sock *)arg;
    (void)pcb;
    if (s && s->unq < UDPQ_MAX) {
        dgram *d = &s->uq[s->unq];
        d->d = (uint8_t *)malloc(p->tot_len ? p->tot_len : 1);
        if (d->d) {
            pbuf_copy_partial(p, d->d, p->tot_len, 0);
            d->n = p->tot_len;
            d->ip = ip4_to_host(ip_2_ip4(addr));
            d->port = port;
            s->unq++;
            G.udp_bytes += d->n;
        }
    }
    pbuf_free(p);
}

static void cb_dns(const char *name, const ip_addr_t *ipaddr, void *arg)
{
    sock *s = (sock *)arg;
    (void)name;
    if (!s) return;
    if (ipaddr) ev_push(NS_EV_DNS_DONE, s->h, -1, 0, ip4_to_host(ip_2_ip4(ipaddr)));
    else ev_push(NS_EV_DNS_FAIL, s->h, -1, 0, 0);
    sock_free(s);
}

/* ---------------------------------------------------------------- netif */
static err_t out_cb(struct netif *n, struct pbuf *p)
{
    uint8_t *b;
    int idx;
    (void)n;
    if (getenv("NCT_LWIP_TRACE"))
        fprintf(stderr, "[lwip plug-in t=%u ms] tx frame %u bytes (after %u rx frames)\n", (unsigned)net_port_millis(), (unsigned)p->tot_len, G.nrx);
    if (G.tx_cnt >= TXQ_MAX) return ERR_MEM;
    b = (uint8_t *)malloc(p->tot_len ? p->tot_len : 1);
    if (!b) return ERR_MEM;
    pbuf_copy_partial(p, b, p->tot_len, 0);
    idx = (G.tx_head + G.tx_cnt) % TXQ_MAX;
    G.txq[idx] = b;
    G.txn[idx] = p->tot_len;
    G.tx_cnt++;
    return ERR_OK;
}

static err_t if_init(struct netif *n)
{
    n->name[0] = 'n';
    n->name[1] = 'c';
    n->hwaddr_len = 6;
    memcpy(n->hwaddr, G.cfg.mac, 6);
    n->mtu = (u16_t)(G.cfg.mtu ? G.cfg.mtu : 1500);
    n->output = etharp_output;
    n->linkoutput = out_cb;
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET | NETIF_FLAG_LINK_UP;
    return ERR_OK;
}

static void ip4_from_host(ip4_addr_t *a, uint32_t v) { ip4_addr_set_u32(a, lwip_htonl(v)); }

static size_t p_memory_in_use(void *st);

/* ---------------------------------------------------------------- required ops */
static void *p_create(const ns_config *cfg)
{
    ip4_addr_t ip, mask, gw;
    if (G.used_once) return NULL; /* see "one instance per process" above */
    memset(&G, 0, sizeof G);
    G.used_once = 1;
    G.cfg = *cfg;
    G.next_h = 1;
    net_port_host_seed_fixed(SEED_VALUE); /* before lwip_init(): it draws random numbers */
    lwip_init();
    if (cfg->use_dhcp) {
        ip4_addr_set_zero(&ip); ip4_addr_set_zero(&mask); ip4_addr_set_zero(&gw);
    } else {
        ip4_from_host(&ip, cfg->ip); ip4_from_host(&mask, cfg->mask); ip4_from_host(&gw, cfg->gateway);
    }
    if (!netif_add(&G.nif, &ip, &mask, &gw, NULL, if_init, ethernet_input)) return NULL;
    netif_set_default(&G.nif);
    if (!cfg->use_dhcp && cfg->dns) {
        ip_addr_t d;
        ip_addr_set_ip4_u32(&d, lwip_htonl(cfg->dns));
        dns_setserver(0, &d);
    }
    netif_set_up(&G.nif);
    netif_set_link_up(&G.nif);
    if (cfg->use_dhcp) dhcp_start(&G.nif);
    G.live = 1;
    return &G;
}

static void p_destroy(void *st)
{
    int i;
    (void)st;
    if (!G.live) return;
    if (getenv("NCT_LWIP_TRACE"))
        fprintf(stderr, "[lwip plug-in] memory_in_use at destroy: %zu bytes\n", p_memory_in_use(NULL));
    for (i = 0; i < SOCK_MAX; i++) {
        sock *s = &G.socks[i];
        if (s->kind == K_TCP || s->kind == K_LISTEN) {
            if (s->tpcb) {
                tcp_arg(s->tpcb, NULL);
                if (s->kind == K_LISTEN) { tcp_close(s->tpcb); }
                else { tcp_err(s->tpcb, NULL); tcp_abort(s->tpcb); }
            }
        } else if (s->kind == K_UDP && s->upcb) {
            udp_remove(s->upcb);
        }
        if (s->kind != K_FREE) sock_free(s);
    }
    if (G.cfg.use_dhcp) dhcp_stop(&G.nif);
    netif_remove(&G.nif);
    for (i = 0; i < G.tx_cnt; i++) free(G.txq[(G.tx_head + i) % TXQ_MAX]);
    G.tx_cnt = 0;
    G.live = 0;
}

/* EXPERIMENT ONLY (env NCT_LWIP_LEARN_MAC=1): before an IPv4 frame is handed to lwIP, feed lwIP an ARP reply
 * made from the frame's Ethernet source and IP source address, so the stack can answer without sending an
 * ARP request first.  It shows how many FAILs have that one cause; it is not part of the normal results. */
static void learn_mac(const uint8_t *f, size_t len)
{
    uint8_t a[42];
    struct pbuf *p;
    if (len < 34 || f[12] != 0x08 || f[13] != 0x00 || (f[6] & 1)) return;
    memcpy(a, G.cfg.mac, 6); memcpy(a + 6, f + 6, 6);
    a[12] = 0x08; a[13] = 0x06; a[14] = 0; a[15] = 1; a[16] = 8; a[17] = 0; a[18] = 6; a[19] = 4; a[20] = 0; a[21] = 2;
    memcpy(a + 22, f + 6, 6); memcpy(a + 28, f + 26, 4);
    memcpy(a + 32, G.cfg.mac, 6);
    a[38] = (uint8_t)(netif_ip4_addr(&G.nif)->addr); a[39] = (uint8_t)(netif_ip4_addr(&G.nif)->addr >> 8);
    a[40] = (uint8_t)(netif_ip4_addr(&G.nif)->addr >> 16); a[41] = (uint8_t)(netif_ip4_addr(&G.nif)->addr >> 24);
    p = pbuf_alloc(PBUF_RAW, 42, PBUF_POOL);
    if (!p) return;
    pbuf_take(p, a, 42);
    if (G.nif.input(p, &G.nif) != ERR_OK) pbuf_free(p);
}

static int p_rx_frame(void *st, const uint8_t *f, size_t len)
{
    struct pbuf *p;
    (void)st;
    if (len == 0 || len > 0xFFFF) return 0;
    G.nrx++;
    if (getenv("NCT_LWIP_LEARN_MAC")) learn_mac(f, len);
    net_port_entropy_rx_frame(f, len);
    p = pbuf_alloc(PBUF_RAW, (u16_t)len, PBUF_POOL);
    if (!p) return 0; /* pool exhausted: the frame is dropped, as on a real NIC */
    if (pbuf_take(p, f, (u16_t)len) != ERR_OK) { pbuf_free(p); return 0; }
    if (G.nif.input(p, &G.nif) != ERR_OK) pbuf_free(p);
    return 0;
}

static int p_tx_frame(void *st, uint8_t *buf, size_t cap, size_t *len)
{
    size_t n;
    (void)st;
    if (G.tx_cnt == 0) return 0;
    n = G.txn[G.tx_head];
    if (n > cap) n = cap;
    memcpy(buf, G.txq[G.tx_head], n);
    *len = G.txn[G.tx_head];
    if (*len > cap) *len = cap;
    free(G.txq[G.tx_head]);
    G.tx_head = (G.tx_head + 1) % TXQ_MAX;
    G.tx_cnt--;
    return 1;
}

static void sweep(void)
{
    int i;
    for (i = 0; i < SOCK_MAX; i++) {
        sock *s = &G.socks[i];
        if (s->kind != K_TCP || !s->app_closed || !s->tpcb) continue;
        if (s->close_pending) {
            if (tcp_close(s->tpcb) == ERR_OK) s->close_pending = 0;
            else continue;
        }
        { /* closed by the application and no longer an active connection (TIME_WAIT, gone): release the slot */
            struct tcp_pcb *q;
            int found = 0;
            for (q = tcp_active_pcbs; q; q = q->next) if (q == s->tpcb) { found = 1; break; }
            if (!found) { s->tpcb = NULL; sock_free(s); }
        }
    }
}

static void p_tick(void *st, uint32_t ms)
{
    (void)st;
    net_port_host_time_advance_ms(ms);
    sys_check_timeouts();
    sweep();
}

/* ---------------------------------------------------------------- UDP ops */
static int p_udp_open(void *st, uint16_t port)
{
    sock *s;
    struct udp_pcb *pcb;
    (void)st;
    s = sock_new(K_UDP);
    if (!s) return -1;
    pcb = udp_new();
    if (!pcb) { sock_free(s); return -1; }
    if (udp_bind(pcb, IP_ADDR_ANY, port) != ERR_OK) { udp_remove(pcb); sock_free(s); return -1; }
    udp_recv(pcb, cb_udp_recv, s);
    s->upcb = pcb;
    return s->h;
}

static int p_udp_sendto(void *st, int h, uint32_t ip, uint16_t port, const uint8_t *d, size_t n)
{
    sock *s = sock_find(h, K_UDP);
    struct pbuf *p;
    ip_addr_t dst;
    err_t e;
    (void)st;
    if (!s || n > 0xFFFF) return -1;
    p = pbuf_alloc(PBUF_TRANSPORT, (u16_t)n, PBUF_RAM);
    if (!p) return -1;
    if (n && pbuf_take(p, d, (u16_t)n) != ERR_OK) { pbuf_free(p); return -1; }
    ip_addr_set_ip4_u32(&dst, lwip_htonl(ip));
    e = udp_sendto(s->upcb, p, &dst, port);
    pbuf_free(p);
    return e == ERR_OK ? (int)n : -1;
}

static int p_udp_recv(void *st, int h, uint8_t *buf, size_t cap, uint32_t *ip, uint16_t *port)
{
    sock *s = sock_find(h, K_UDP);
    dgram d;
    size_t n;
    int i;
    (void)st;
    if (!s) return -1;
    if (s->unq == 0) return NS_NODATA;
    d = s->uq[0];
    for (i = 1; i < s->unq; i++) s->uq[i - 1] = s->uq[i];
    s->unq--;
    n = d.n < cap ? d.n : cap;
    memcpy(buf, d.d, n);
    if (ip) *ip = d.ip;
    if (port) *port = d.port;
    G.udp_bytes -= d.n;
    free(d.d);
    return (int)n;
}

/* ---------------------------------------------------------------- TCP ops */
static int p_tcp_listen(void *st, uint16_t port)
{
    sock *s;
    struct tcp_pcb *pcb, *l;
    (void)st;
    s = sock_new(K_LISTEN);
    if (!s) return -1;
    pcb = tcp_new();
    if (!pcb) { sock_free(s); return -1; }
    if (tcp_bind(pcb, IP_ADDR_ANY, port) != ERR_OK) { tcp_close(pcb); sock_free(s); return -1; }
    l = tcp_listen(pcb); /* frees pcb on success; on ERR_MEM pcb stays ours */
    if (!l) { tcp_close(pcb); sock_free(s); return -1; }
    s->tpcb = l;
    tcp_arg(l, s);
    tcp_accept(l, cb_tcp_accept);
    return s->h;
}

static int p_tcp_connect(void *st, uint32_t ip, uint16_t port)
{
    sock *s;
    struct tcp_pcb *pcb;
    ip_addr_t dst;
    (void)st;
    s = sock_new(K_TCP);
    if (!s) return -1;
    pcb = tcp_new();
    if (!pcb) { sock_free(s); return -1; }
    s->tpcb = pcb;
    tcp_arg(pcb, s);
    tcp_recv(pcb, cb_tcp_recv);
    tcp_err(pcb, cb_tcp_err);
    ip_addr_set_ip4_u32(&dst, lwip_htonl(ip));
    if (tcp_connect(pcb, &dst, port, cb_tcp_connected) != ERR_OK) {
        tcp_arg(pcb, NULL);
        tcp_err(pcb, NULL);
        tcp_abort(pcb);
        sock_free(s);
        return -1;
    }
    return s->h;
}

static int p_tcp_send(void *st, int h, const uint8_t *d, size_t n)
{
    sock *s = sock_find(h, K_TCP);
    u16_t room;
    size_t k;
    (void)st;
    if (!s || !s->tpcb || s->app_closed) return -1;
    room = tcp_sndbuf(s->tpcb);
    k = n < room ? n : room;
    if (k == 0) return 0;
    if (tcp_write(s->tpcb, d, (u16_t)k, TCP_WRITE_FLAG_COPY) != ERR_OK) return 0; /* ERR_MEM: nothing accepted */
    tcp_output(s->tpcb);
    return (int)k;
}

static int p_tcp_recv(void *st, int h, uint8_t *buf, size_t cap)
{
    sock *s = sock_find(h, K_TCP);
    size_t n;
    (void)st;
    if (!s) return -1;
    if (!s->rq) { tcp_maybe_closed(s); return 0; }
    n = s->rq_len < cap ? s->rq_len : cap;
    if (n == 0) return 0;
    pbuf_copy_partial(s->rq, buf, (u16_t)n, 0);
    s->rq = pbuf_free_header(s->rq, (u16_t)n);
    s->rq_len -= n;
    if (s->tpcb) tcp_recved(s->tpcb, (u16_t)n);
    tcp_maybe_closed(s);
    return (int)n;
}

static int p_tcp_close(void *st, int h)
{
    sock *s = sock_find(h, 0);
    (void)st;
    if (!s || (s->kind != K_TCP && s->kind != K_LISTEN)) return -1;
    if (s->kind == K_LISTEN) {
        if (s->tpcb) { tcp_arg(s->tpcb, NULL); tcp_close(s->tpcb); }
        s->tpcb = NULL;
        sock_free(s);
        return 0;
    }
    if (!s->tpcb || s->app_closed) return -1;
    if (s->rq_len) {
        tcp_recved(s->tpcb, (u16_t)s->rq_len);
        pbuf_free(s->rq);
        s->rq = NULL;
        s->rq_len = 0;
    }
    s->app_closed = 1;
    if (tcp_close(s->tpcb) != ERR_OK) s->close_pending = 1;
    return 0;
}

static int p_tcp_abort(void *st, int h)
{
    sock *s = sock_find(h, 0);
    (void)st;
    if (!s || (s->kind != K_TCP && s->kind != K_LISTEN)) return -1;
    if (s->tpcb) {
        tcp_arg(s->tpcb, NULL);
        if (s->kind == K_TCP) tcp_err(s->tpcb, NULL); /* tcp_err() asserts on a listening pcb */
        tcp_abort(s->tpcb); /* sends RST when the connection is synchronised */
        s->tpcb = NULL;
    }
    sock_free(s);
    return 0;
}

/* ---------------------------------------------------------------- misc ops */
static int p_poll_event(void *st, ns_event *ev)
{
    (void)st;
    if (G.ev_cnt == 0) return 0;
    *ev = G.evq[G.ev_head];
    G.ev_head = (G.ev_head + 1) % EVQ_MAX;
    G.ev_cnt--;
    return 1;
}

static int p_dns_resolve(void *st, const char *name)
{
    sock *s;
    ip_addr_t a;
    err_t e;
    (void)st;
    s = sock_new(K_DNS);
    if (!s) return -1;
    e = dns_gethostbyname_addrtype(name, &a, cb_dns, s, LWIP_DNS_ADDRTYPE_IPV4);
    if (e == ERR_OK) { /* numeric or cached: answer at once */
        ev_push(NS_EV_DNS_DONE, s->h, -1, 0, ip4_to_host(ip_2_ip4(&a)));
        { int h = s->h; sock_free(s); return h; }
    }
    if (e != ERR_INPROGRESS) { sock_free(s); return -1; }
    return s->h;
}

static size_t p_memory_in_use(void *st)
{
    size_t total = 0;
    (void)st;
#if MEM_STATS /* off in the experimental libc-malloc build (LWEXTRAINC), where lwIP has no heap of its own */
    total += lwip_stats.mem.used;
#endif
#if MEMP_STATS
    {
        int i;
        for (i = 0; i < MEMP_MAX; i++)
            total += (size_t)lwip_stats.memp[i]->used * memp_pools[i]->size;
    }
#endif
    return total + G.udp_bytes;
}

static uint32_t p_get_ip(void *st)
{
    (void)st;
    return ip4_to_host(netif_ip4_addr(&G.nif));
}

static const ns_ops OPS = {
    "lwip-2.2.1", NS_ABI_VERSION,
    p_create, p_destroy, p_rx_frame, p_tx_frame, p_tick,
    p_udp_open, p_udp_sendto, p_udp_recv,
    p_tcp_listen, p_tcp_connect, p_tcp_send, p_tcp_recv, p_tcp_close, p_tcp_abort,
    p_poll_event, p_dns_resolve, p_memory_in_use, p_get_ip,
};

const ns_ops *ns_plugin_ops(void) { return &OPS; }
