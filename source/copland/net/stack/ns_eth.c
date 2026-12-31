/*
 * ns_eth.c -- NetStack, Ethernet side (step D): the lwIP netif for Ethernet, FRAME_IN / FRAME_OUT, link state,
 * interface configuration (IFACE_SET/UP/DOWN/GET, SET_ADDR, LINK), SUSPEND / RESUME and the interface events.
 *
 * The module owns the NIC.  It hands every received frame to the stack with FRAME_IN (copied once into a pbuf) and gets
 * every frame lwIP wants to send as a FRAME_OUT event.  The queue of frames waiting for the module is bounded
 * (NS_TXQ); when the module does not drain it, frames are dropped and counted (TCP and ARP recover like on a lossy wire).
 * DHCP: ns_dhcp.c.  DNS: ns_dns.c.  ICMP echo requests: ns_ping.c.
 */
#include <string.h>

#include "lwip/def.h"
#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/etharp.h"
#include "lwip/inet_chksum.h"
#include "lwip/ip4.h"
#include "lwip/ip4_addr.h"
#include "lwip/prot/ip4.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"
#include "net_port.h"
#include "ns_priv.h"

static struct netif g_if;
static int          g_if_added;
static int          g_from_wire;      /* set while a FRAME_IN frame is inside lwIP: the loop interface (our own address) delivers packets from ourselves legitimately */
static int          g_mute;          /* linkoutput drops everything (teardown without DHCPRELEASE) */

struct netif *ns_net_netif(void) { return g_if_added ? &g_if : NULL; }

uint32_t ns_ip4_u32(const void *a) { return lwip_ntohl(ip4_addr_get_u32((const ip4_addr_t *)a)); }
void ns_u32_ip4(void *a, uint32_t v) { ip4_addr_set_u32((ip4_addr_t *)a, lwip_htonl(v)); }

/* ---------------------------------------------------------------------------------------------------------- events */

int ns_net_push(ns_t *ns, uint16_t type, uint32_t seq, uint32_t owner, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                const void *pl, unsigned plen)
{
    ns_net *n = &ns->net;
    ns_netev *e;
    if (plen > NS_NETEV_PL) plen = NS_NETEV_PL;
    if (n->ev_n >= NS_NETEVQ) { ns->st.netev_drops++; return -1; }
    e = &n->evq[(n->ev_head + n->ev_n) % NS_NETEVQ];
    memset(e, 0, sizeof *e);
    e->type = type; e->seq = seq; e->owner = owner;
    e->a0 = a0; e->a1 = a1; e->a2 = a2; e->a3 = a3;
    e->plen = (uint16_t)plen;
    if (plen) memcpy(e->pl, pl, plen);
    n->ev_n++;
    return 0;
}

static void fill_hdr(ns_t *ns, ns_event *out, uint16_t type, uint32_t seq, uint32_t owner,
                     uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t len)
{
    memset(&out->h, 0, sizeof out->h);
    out->h.abi = NS_ABI_VERSION;
    out->h.type = type;
    out->h.epoch = ns->epoch;
    out->h.seq = seq;
    out->h.owner = owner;
    out->h.a0 = a0; out->h.a1 = a1; out->h.a2 = a2; out->h.a3 = a3;
    out->h.len = len;
}

/* used by ns_dns.c / ns_ping.c as well */
void ns_net_fill(ns_t *ns, ns_event *out, uint16_t type, uint32_t seq, uint32_t owner,
                 uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, uint32_t plen);
void ns_net_fill(ns_t *ns, ns_event *out, uint16_t type, uint32_t seq, uint32_t owner,
                 uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, uint32_t plen)
{
    fill_hdr(ns, out, type, seq, owner, a0, a1, a2, a3, plen);
    if (plen) memcpy(out->payload, pl, plen);
}

int ns_net_next_event(ns_t *ns, ns_event *out)
{
    ns_net *n = &ns->net;
    if (n->ev_n) {
        const ns_netev *e = &n->evq[n->ev_head];
        ns_net_fill(ns, out, e->type, e->seq, e->owner, e->a0, e->a1, e->a2, e->a3, e->pl, e->plen);
        n->ev_head = (uint16_t)((n->ev_head + 1u) % NS_NETEVQ);
        n->ev_n--;
        return 1;
    }
    if (ns_dns_next_event(ns, out)) return 1;
    if (ns_ping_next_event(ns, out)) return 1;
    if (n->tx_n) {
        const ns_frame *f = &n->txq[n->tx_head];
        ns_net_fill(ns, out, NS_EV_FRAME_OUT, 0, 0, n->tx_count, n->tx_dropped, 0, 0, f->data, f->len);
        n->tx_head = (uint16_t)((n->tx_head + 1u) % NS_TXQ);
        n->tx_n--;
        n->tx_count++;                                   /* a0 of the NEXT event; a0 above is the number delivered before this one */
        return 1;
    }
    return 0;
}

int ns_net_error(ns_t *ns, const ns_hdr *q, int code)
{
    ns->st.net_rejected++;
    (void)nse_error(ns, 0, 0, q->seq, q->owner, code, q->type, 0);
    return code;
}

/* ---------------------------------------------------------------------------------------------------- the netif */

static err_t if_linkoutput(struct netif *nif, struct pbuf *p)
{
    ns_t *ns = ns_g;
    ns_net *n;
    ns_frame *f;
    (void)nif;
    if (ns == NULL) return ERR_OK;
    n = &ns->net;
    if (g_mute) return ERR_OK;
    if (!n->link || n->suspended) { ns->st.frames_out_nolink++; return ERR_OK; }       /* unplugged cable / asleep: the frame is lost */
    if (p->tot_len < NS_MIN_FRAME || p->tot_len > NS_MAX_FRAME) { ns->st.frames_out_drop++; return ERR_OK; }   /* cannot happen with MTU 1500 */
    if (n->tx_n >= NS_TXQ) { ns->st.frames_out_drop++; n->tx_dropped++; return ERR_OK; }     /* the module does not drain: drop and count */
    f = &n->txq[(n->tx_head + n->tx_n) % NS_TXQ];
    f->len = (uint16_t)pbuf_copy_partial(p, f->data, p->tot_len, 0);
    ns_dns_note_frame(ns, f->data, f->len);
    n->tx_n++;
    ns->st.frames_out++;
    return ERR_OK;
}

static err_t if_init(struct netif *nif)
{
    ns_t *ns = ns_g;
    nif->name[0] = 'e'; nif->name[1] = 'n';
    nif->output = etharp_output;
    nif->linkoutput = if_linkoutput;
    nif->mtu = 1500;
    nif->hwaddr_len = 6;
    memcpy(nif->hwaddr, ns->net.mac, 6);
    nif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
#if LWIP_NETIF_HOSTNAME
    /* Owner decision (2026-12-24): the computer's name is NOT sent in DHCP. lwIP writes option 12 in every client
     * message whenever netif->hostname is a non-empty string, so the netif never gets a name here; the name given with
     * IFACE_SET stays in net.hostname for the host program that asked, and goes nowhere on the wire. */
    nif->hostname = NULL;
#endif
    return ERR_OK;
}

static void flush_queues(ns_t *ns)
{
    ns_net *n = &ns->net;
    n->tx_head = 0; n->tx_n = 0;
    n->ev_head = 0; n->ev_n = 0;
}

/* netif_remove() does not free what is still queued for delivery on the interface itself (the loop queue: a reply to a packet
 * addressed to our own address, e.g. the RST to a SYN whose source and destination are both our address).  Without this the pbuf stayed in lwIP's heap
 * after ns_destroy (found by ns_efuzz seed 2: heap in use 0 -> 88). */
static void loop_drop(struct netif *nif)
{
    while (nif->loop_first != NULL) {
        struct pbuf *in = nif->loop_first, *in_end = in;
        while (in_end->len != in_end->tot_len) in_end = in_end->next;
        if (in_end == nif->loop_last) nif->loop_first = nif->loop_last = NULL;
        else nif->loop_first = in_end->next;
        in_end->next = NULL;
        pbuf_free(in);
    }
}

/* lwIP's DNS answer cache is static (answers live up to 7 days) and lookups in flight are bound to the old servers: it is emptied whenever the interface goes
 * down and whenever the address or a DNS server changes. Every lookup in flight ends (found_cb: NS_E_DNS_FAILED, or already finished by ns_dns_cancel_all). The call
 * exists in the patched lwIP (patch 0109, LWIP_DNS_FLUSH_CACHE); in the pristine tree (some host tests) there is nothing to call. */
static void dns_cache_flush(void)
{
#ifdef LWIP_DNS_FLUSH_CACHE
    dns_flush_cache();
#endif
}

/* take the interface away: DHCP stopped (DHCPRELEASE only if `release`), TCP pcbs on its address aborted by lwIP */
static void net_down(ns_t *ns, int release)
{
    ns_net *n = &ns->net;
    if (!g_if_added) { n->up = 0; return; }
    ns_ping_cancel_all(ns, NS_E_NETDOWN);
    ns_dns_cancel_all(ns, NS_E_NETDOWN);
    dns_cache_flush();
    g_mute = release ? 0 : 1;
    ns_dhcp_stop();                                      /* frees the dhcp struct; sends DHCPRELEASE if a lease is held (muted when !release) */
    loop_drop(&g_if);
    netif_remove(&g_if);
    loop_drop(&g_if);                                    /* netif_remove() aborts TCP pcbs bound to our address: their RST to a peer that is our own address is queued again */
    g_mute = 0;
    g_if_added = 0;
    dns_setserver(0, NULL);
    n->srv_mac_ok = 0;
    dns_setserver(1, NULL);
    n->up = 0; n->static_cfg = 0; n->dhcp_cfg = 0;
    n->last_dhcp = 0; n->last_ip = n->last_mask = n->last_gw = 0; n->last_up_rep = 0; n->last_dns0 = n->last_dns1 = 0;
}

static void net_timer_cb(void *arg)
{
    (void)arg;
    if (ns_g != NULL) ns_net_drive(ns_g);
}

void ns_net_create(ns_t *ns)
{
    (void)ns;
    g_if_added = 0;
    g_mute = 0;
}

void ns_net_destroy(ns_t *ns)
{
    net_down(ns, 0);
    dns_cache_flush();                                   /* also when the interface was never added: the cache is static and outlives this instance */
    sys_untimeout(net_timer_cb, NULL);
    ns_dns_reset(ns);
    ns_ping_reset(ns);
    flush_queues(ns);
}

void ns_net_stop(ns_t *ns)
{
    net_down(ns, 0);
    dns_cache_flush();
    ns_dns_reset(ns);
    ns_ping_reset(ns);
    flush_queues(ns);
}

/* ---------------------------------------------------------------------------------------------- frames in */

int ns_net_frame_in(ns_t *ns, const ns_hdr *q, const uint8_t *frame)
{
    ns_net *n = &ns->net;
    uint8_t eh[14];
    struct pbuf *p;
    static const uint8_t bcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
    ns->st.frames_in++;
    if (q->len < NS_MIN_FRAME || q->len > NS_MAX_FRAME) { ns->st.frames_in_bad++; ns->st.bad_len++; return -NS_E_MSGSIZE; }
    if (!g_if_added || n->suspended || !n->link) { ns->st.frames_in_drop++; return 0; }
    memcpy(eh, frame, sizeof eh);                         /* the caller's memory is read once for the Ethernet header ... */
    if (memcmp(eh, n->mac, 6) != 0 && memcmp(eh, bcast, 6) != 0) { ns->st.frames_in_foreign++; return 0; }   /* a NIC in normal mode does not deliver these; multicast is not used (no IGMP) */
    if ((eh[6] & 1u) != 0 || memcmp(eh + 6, n->mac, 6) == 0) { ns->st.frames_in_foreign++; return 0; }       /* source is multicast, or ourselves */
    p = pbuf_alloc(PBUF_RAW, (u16_t)q->len, PBUF_POOL);
    if (p == NULL) { ns->st.frames_in_nobuf++; return 0; }
    if (pbuf_take(p, frame, (u16_t)q->len) != ERR_OK) { pbuf_free(p); ns->st.frames_in_nobuf++; return 0; }   /* ... and once more for the whole frame; lwIP only sees the copy */
    ns_dhcp_note_frame(ns, p, eh + 6);
    net_port_entropy_rx_frame(p->payload, p->len);
    ns->st.dispatched++;
    g_from_wire = 1;
    if (g_if.input(p, &g_if) != ERR_OK) pbuf_free(p);
    g_from_wire = 0;
    ns_net_sync(ns);
    return 0;
}

/* ------------------------------------------------------------------------------------------ interface state */

static void fill_info(const ns_t *ns, ns_ifinfo *o)
{
    const ns_net *n = &ns->net;
    memset(o, 0, sizeof *o);
    memcpy(o->mac, n->mac, 6);
    o->mtu = 1500;
    /* up = configured AND holding an address: with DHCP the offered address is probed first (acd.c, RFC 5227, several seconds) and the
     * interface holds no address until BOUND; a static address is set at once */
    if (n->up && g_if_added && !ip4_addr_isany_val(*netif_ip4_addr(&g_if))) o->flags |= NS_IFF_UP;
    if (n->link) o->flags |= NS_IFF_LINK;
    if (n->dhcp_cfg) o->flags |= NS_IFF_DHCP;
    if (n->suspended) o->flags |= NS_IFF_SUSP;
    if (g_if_added) {
        const ip_addr_t *d0 = dns_getserver(0), *d1 = dns_getserver(1);
        o->ip = ns_ip4_u32(netif_ip4_addr(&g_if));
        o->mask = ns_ip4_u32(netif_ip4_netmask(&g_if));
        o->gw = ns_ip4_u32(netif_ip4_gw(&g_if));
        o->dns0 = ns_ip4_u32(ip_2_ip4(d0));
        o->dns1 = ns_ip4_u32(ip_2_ip4(d1));
        if (ns_dhcp_lease_s() != 0) { o->flags |= NS_IFF_LEASE; o->lease_s = ns_dhcp_lease_s(); }
    }
}

static void push_addrs(ns_t *ns, uint32_t seq, uint32_t owner)
{
    ns_ifinfo info;
    fill_info(ns, &info);
    (void)ns_net_push(ns, NS_EV_IFACE_EVENT, seq, owner, NS_IFE_ADDRS, info.ip, info.mask, info.gw, &info, sizeof info);
}

static void push_link(ns_t *ns)
{
    (void)ns_net_push(ns, NS_EV_IFACE_EVENT, 0, 0, NS_IFE_LINK, ns->net.link, ns->net.up, 0, NULL, 0);
}

void ns_net_sync(ns_t *ns)
{
    ns_net *n = &ns->net;
    uint32_t ip, mask, gw;
    if (!g_if_added) return;
    ns_dhcp_sync(ns);
    ip = ns_ip4_u32(netif_ip4_addr(&g_if));
    mask = ns_ip4_u32(netif_ip4_netmask(&g_if));
    gw = ns_ip4_u32(netif_ip4_gw(&g_if));
    {
        uint32_t d0 = ns_ip4_u32(ip_2_ip4(dns_getserver(0))), d1 = ns_ip4_u32(ip_2_ip4(dns_getserver(1)));
        if (ip != n->last_ip || d0 != n->last_dns0 || d1 != n->last_dns1) dns_cache_flush();     /* a new address or other DNS servers: no answer from the old ones is kept */
        n->last_dns0 = d0; n->last_dns1 = d1;
    }
    if (ip != n->last_ip || mask != n->last_mask || gw != n->last_gw || n->last_up_rep != 1) {
        n->last_ip = ip; n->last_mask = mask; n->last_gw = gw; n->last_up_rep = 1;
        push_addrs(ns, 0, 0);
    }
}

int ns_net_has_address(const ns_t *ns)
{
    return ns->net.up && g_if_added && !ip4_addr_isany_val(*netif_ip4_addr(&g_if));
}

/* one lwIP timeout wakes the deadlines of DNS waits and pings; nothing is armed when there are none */
void ns_net_rearm(ns_t *ns)
{
    uint32_t now = net_port_millis();
    int32_t a = ns_dns_next_deadline(ns, now), b = ns_ping_next_deadline(ns, now), d = a < b ? a : b;
    sys_untimeout(net_timer_cb, NULL);
    if (d != INT32_MAX) sys_timeout((u32_t)(d < 1 ? 1 : d), net_timer_cb, NULL);
}

void ns_net_drive(ns_t *ns)
{
    if (ns->net.suspended) return;
    ns_net_sync(ns);                                     /* first: a new address or DNS server empties lwIP's DNS cache BEFORE a waiting lookup is started below, not after */
    ns_dns_tick(ns);
    ns_ping_tick(ns);
    ns_net_sync(ns);
    ns_net_rearm(ns);
}

/* ----------------------------------------------------------------------------------------------- requests */

static int mac_ok(const uint8_t *m)
{
    unsigned i, any = 0;
    if (m[0] & 1u) return 0;                              /* multicast / broadcast */
    for (i = 0; i < 6; i++) any |= m[i];
    return any != 0;
}

static int host_ok(const char *s, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.')) return 0;
    }
    return 1;
}

static int unicast_host(uint32_t ip)
{
    uint32_t top = ip >> 24;
    return top != 0u && top != 127u && top < 224u;
}

static int addr_ok(uint32_t ip, uint32_t mask, uint32_t gw)
{
    uint32_t inv = ~mask;
    if (!unicast_host(ip)) return 0;
    if (mask < 0x80000000u || mask > 0xFFFFFFFCu || (inv & (inv + 1u)) != 0u) return 0;   /* contiguous, /1../30 */
    if ((ip & inv) == 0u || (ip & inv) == inv) return 0;                                 /* network or broadcast address */
    if (gw != 0u) {
        if ((gw & mask) != (ip & mask) || gw == ip || (gw & inv) == 0u || (gw & inv) == inv) return 0;
    }
    return 1;
}

static int dns_ok(uint32_t s) { return s == 0u || unicast_host(s); }

/* The one rule for a typed address, shared with the module glue (private dnr call SET_ADDR) so a bad entry is refused before anything is stored. 1 = SET_ADDR would accept it. */
int ns_addr_valid(uint32_t ip, uint32_t mask, uint32_t gw, uint32_t dns0, uint32_t dns1)
{
    return addr_ok(ip, mask, gw) && dns_ok(dns0) && dns_ok(dns1);
}

static void apply_dns(uint32_t d0, uint32_t d1)
{
    ip_addr_t a;
    nsh_u32_to_ip(&a, d0); dns_setserver(0, d0 ? &a : NULL);
    nsh_u32_to_ip(&a, d1); dns_setserver(1, d1 ? &a : NULL);
}

static void gratuitous(ns_t *ns)
{
    if (g_if_added && ns->net.link && !ns->net.suspended && !ip4_addr_isany_val(*netif_ip4_addr(&g_if)))
        (void)etharp_gratuitous(&g_if);
}

static int do_iface_set(ns_t *ns, const ns_hdr *q, const uint8_t *pl)
{
    ns_net *n = &ns->net;
    unsigned hl;
    if (n->up) return ns_net_error(ns, q, NS_E_PROTO);
    if (q->len < 6u || q->len > 6u + 63u) return ns_net_error(ns, q, NS_E_MSGSIZE);
    if (!mac_ok(pl)) return ns_net_error(ns, q, NS_E_INVAL);
    hl = q->len - 6u;
    if (!host_ok((const char *)pl + 6, hl)) return ns_net_error(ns, q, NS_E_INVAL);
    ns->st.dispatched++; ns->st.net_dispatched++;
    memcpy(n->mac, pl, 6);
    memcpy(n->hostname, pl + 6, hl);
    n->hostname[hl] = '\0';
    n->hostname_len = (uint8_t)hl;
    n->mac_set = 1;
    return 0;
}

static int do_iface_up(ns_t *ns, const ns_hdr *q)
{
    ns_net *n = &ns->net;
    ip4_addr_t z;
    if (!n->mac_set || n->up) return ns_net_error(ns, q, NS_E_PROTO);
    if ((q->a0 & ~NS_IF_DHCP) != 0u) return ns_net_error(ns, q, NS_E_INVAL);
    ns->st.dispatched++; ns->st.net_dispatched++;
    ip4_addr_set_zero(&z);
    memset(&g_if, 0, sizeof g_if);
    if (netif_add(&g_if, &z, &z, &z, NULL, if_init, ethernet_input) == NULL) { memset(&g_if, 0, sizeof g_if); return ns_net_error(ns, q, NS_E_NOMEM); }
    g_if_added = 1;
    n->up = 1; n->dhcp_cfg = (q->a0 & NS_IF_DHCP) ? 1 : 0; n->static_cfg = 0;
    n->last_dhcp = 0; n->last_ip = n->last_mask = n->last_gw = 0; n->last_up_rep = 0;
    netif_set_default(&g_if);
    netif_set_up(&g_if);
    if (n->link) {
        netif_set_link_up(&g_if);
        if (n->dhcp_cfg) (void)ns_dhcp_start();
    }
    push_link(ns);
    ns_net_sync(ns);
    return 0;
}

static int do_iface_down(ns_t *ns, const ns_hdr *q)
{
    ns_net *n = &ns->net;
    if (!n->up) return ns_net_error(ns, q, NS_E_PROTO);
    ns->st.dispatched++; ns->st.net_dispatched++;
    net_down(ns, q->a0 == 1u);
    push_link(ns);
    push_addrs(ns, 0, 0);
    ns->net.last_ip = ns->net.last_mask = ns->net.last_gw = 0;
    return 0;
}

static int do_set_addr(ns_t *ns, const ns_hdr *q, const uint8_t *pl)
{
    ns_net *n = &ns->net;
    uint32_t d1 = 0;
    if (!n->up) return ns_net_error(ns, q, NS_E_PROTO);
    if (q->len != 0u && q->len != 4u) return ns_net_error(ns, q, NS_E_MSGSIZE);
    if (q->len == 4u) memcpy(&d1, pl, 4);
    if (q->a0 == 0u && q->a1 == 0u && q->a2 == 0u && q->a3 == 0u && d1 == 0u) {
        /* all zero: leave static configuration, go back to DHCP if it was asked for at IFACE_UP */
        ip4_addr_t z;
        ns->st.dispatched++; ns->st.net_dispatched++;
        ip4_addr_set_zero(&z);
        netif_set_addr(&g_if, &z, &z, &z);
        apply_dns(0, 0);
        n->static_cfg = 0;
        if (n->dhcp_cfg && n->link) (void)ns_dhcp_start();
        ns_net_sync(ns);
        return 0;
    }
    if (!addr_ok(q->a0, q->a1, q->a2) || !dns_ok(q->a3) || !dns_ok(d1)) return ns_net_error(ns, q, NS_E_INVAL);
    ns->st.dispatched++; ns->st.net_dispatched++;
    {
        ip4_addr_t ip, mask, gw;
        ns_dhcp_stop();                                   /* a lease we hold is released first (this also zeroes the address) */
        ns_u32_ip4(&ip, q->a0); ns_u32_ip4(&mask, q->a1); ns_u32_ip4(&gw, q->a2);
        netif_set_addr(&g_if, &ip, &mask, &gw);
        apply_dns(q->a3, d1);
        n->static_cfg = 1;
        gratuitous(ns);                                   /* LWIP_ACD is on, so lwIP itself announces nothing for a static address */
    }
    ns_net_sync(ns);
    return 0;
}

static int do_link(ns_t *ns, const ns_hdr *q)
{
    ns_net *n = &ns->net;
    int now;
    if (q->a0 > 1u) return ns_net_error(ns, q, NS_E_INVAL);
    ns->st.dispatched++; ns->st.net_dispatched++;
    now = (int)q->a0;
    if (now == n->link) return 0;
    n->link = (uint8_t)now;
    if (g_if_added) {
        if (now) {
            netif_set_link_up(&g_if);                     /* lwIP: DHCP INIT-REBOOT (or a new DISCOVER) if DHCP was running */
            if (n->dhcp_cfg && !n->static_cfg && ns_dhcp_state() == NS_DHCP_OFF) (void)ns_dhcp_start();
            if (n->static_cfg) gratuitous(ns);                /* LWIP_ACD is on: lwIP announces nothing at link up; a switch that has aged out our MAC needs it */
        } else {
            netif_set_link_down(&g_if);
        }
    }
    push_link(ns);
    ns_net_sync(ns);
    return 0;
}

static int do_suspend(ns_t *ns, const ns_hdr *q)
{
    ns_net *n = &ns->net;
    if (n->suspended) return ns_net_error(ns, q, NS_E_PROTO);
    ns->st.dispatched++; ns->st.net_dispatched++;
    n->suspended = 1;
    n->suspend_ms = net_port_millis();
    (void)ns_net_push(ns, NS_EV_IFACE_EVENT, q->seq, q->owner, NS_IFE_SUSPENDED, 0, 0, 0, NULL, 0);
    return 0;
}

/* RESUME: the module tells how long the Mac slept (a0 seconds, from the real-time clock).  lwIP's own clocks stood still:
 *  - ARP table: flushed (we may be on another wire, entries are stale);
 *  - link: an event reports the link state the stack believes in (the module answers with LINK if it differs);
 *  - DHCP: ns_dhcp_resume (lease clocks advanced by the sleep; INIT-REBOOT after NS_RESUME_REBOOT_S; expiry handled by lwIP's own path);
 *  - a gratuitous ARP for the address we hold. */
static int do_resume(ns_t *ns, const ns_hdr *q)
{
    ns_net *n = &ns->net;
    if (!n->suspended) return ns_net_error(ns, q, NS_E_PROTO);
    ns->st.dispatched++; ns->st.net_dispatched++;
    n->suspended = 0;
    (void)ns_net_push(ns, NS_EV_IFACE_EVENT, q->seq, q->owner, NS_IFE_RESUMED, q->a0, 0, 0, NULL, 0);
    push_link(ns);
    if (g_if_added) {
        etharp_cleanup_netif(&g_if);
        ns_dhcp_resume(ns, q->a0);
        gratuitous(ns);
        ns_net_sync(ns);
        ns_net_rearm(ns);
    }
    return 0;
}

int ns_net_req(ns_t *ns, const ns_hdr *q, const uint8_t *pl)
{
    /* payload length rules; everything else about a request is checked in its handler */
    switch (q->type) {
    case NS_REQ_IFACE_SET: case NS_REQ_DNS_QUERY: case NS_REQ_SET_ADDR: break;
    default: if (q->len != 0) return ns_net_error(ns, q, NS_E_MSGSIZE); break;
    }
    switch (q->type) {
    case NS_REQ_IFACE_GET:
        ns->st.dispatched++; ns->st.net_dispatched++;
        push_addrs(ns, q->seq, q->owner);
        return 0;
    case NS_REQ_IFACE_SET:  return do_iface_set(ns, q, pl);
    case NS_REQ_IFACE_UP:   return do_iface_up(ns, q);
    case NS_REQ_IFACE_DOWN: return do_iface_down(ns, q);
    case NS_REQ_SET_ADDR:   return do_set_addr(ns, q, pl);
    case NS_REQ_LINK:       return do_link(ns, q);
    case NS_REQ_SUSPEND:    return do_suspend(ns, q);
    case NS_REQ_RESUME:     return do_resume(ns, q);
    case NS_REQ_DNS_QUERY:  return ns_dns_query(ns, q, pl);
    case NS_REQ_PING:       return ns_ping_req(ns, q);
    default: break;
    }
    return ns_net_error(ns, q, NS_E_NOSYS);
}

/* ------------------------------------------------------------------------------------------------ invariants
 * 101 frame queue counters out of range     102 a queued frame has a bad length     103 event ring out of range
 * 104 interface flag and lwIP netif disagree  105 DHCP active without an interface   106 hostname too long / mac unset while up
 * 111.. DNS slots (ns_dns_check)             121.. ping slots (ns_ping_check)
 */
int ns_net_check(const ns_t *ns)
{
    const ns_net *n = &ns->net;
    unsigned i;
    int r;
    if (n->tx_n > NS_TXQ || n->tx_head >= NS_TXQ) return 101;
    for (i = 0; i < n->tx_n; i++) {
        const ns_frame *f = &n->txq[(n->tx_head + i) % NS_TXQ];
        if (f->len < NS_MIN_FRAME || f->len > NS_MAX_FRAME) return 102;
    }
    if (n->ev_n > NS_NETEVQ || n->ev_head >= NS_NETEVQ) return 103;
    if ((n->up != 0) != (g_if_added != 0)) return 104;
    if (g_if_added && ((g_if.flags & NETIF_FLAG_UP) == 0 || (((g_if.flags & NETIF_FLAG_LINK_UP) != 0) != (n->link != 0))))
        return 104;
    if (!g_if_added && ns_dhcp_state() != NS_DHCP_OFF) return 105;
    if (n->hostname_len > 63u || (n->up && !n->mac_set)) return 106;
    if ((r = ns_dns_check(ns)) != 0) return r;
    if ((r = ns_ping_check(ns)) != 0) return r;
    return 0;
}

/* ------------------------------------------------------------------------------------------ IPv4 input hook
 * LWIP_HOOK_IP4_INPUT: lwIP calls it for every IPv4 packet BEFORE its own checks.  The hook does its own complete
 * check of the header (ns_ip_parse) and passes the packet to the ping answer matcher and the DNS response filter;
 * everything they do not take goes to lwIP unchanged (return 0).
 */
int ns_ip_parse(const struct pbuf *p, const struct netif *inp, ns_ipinfo *o)
{
    const struct ip_hdr *iph;
    ip4_addr_t t;
    if (p->len < IP_HLEN) return 0;
    iph = (const struct ip_hdr *)p->payload;
    if (IPH_V(iph) != 4) return 0;
    o->hl = IPH_HL_BYTES(iph);
    o->tot = lwip_ntohs(IPH_LEN(iph));
    if (o->hl < IP_HLEN || o->hl > p->len || o->tot < o->hl || o->tot > p->tot_len) return 0;
    if ((IPH_OFFSET(iph) & PP_HTONS(IP_OFFMASK | IP_MF)) != 0) return 0;      /* fragments: lwIP drops them (IP_REASSEMBLY 0) */
    if (inet_chksum(iph, (u16_t)o->hl) != 0) return 0;
    ip4_addr_copy(t, iph->dest);
    if (!ip4_addr_cmp(&t, netif_ip4_addr(inp))) return 0;                      /* unicast to our address on this interface */
    o->proto = IPH_PROTO(iph);
    ip4_addr_copy(t, iph->src);
    o->src = ns_ip4_u32(&t);
    ip4_addr_copy(t, iph->dest);
    o->dst = ns_ip4_u32(&t);
    return 1;
}

int ns_ip4_input_hook(struct pbuf *p, struct netif *inp)
{
    ns_ipinfo ip;
    if (ns_g == NULL || !ns_ip_parse(p, inp, &ip)) return 0;
    /* a packet for our address whose SOURCE cannot be a host on this wire (our own address, 0.x, loopback, multicast, class E, broadcast):
     * spoofed or looped.  lwIP would answer it (ICMP echo reply, TCP RST), often to ourselves through the loop queue. */
    if (g_from_wire && (ip.src == ip.dst || (ip.src >> 24) == 0u || (ip.src >> 24) == 127u || (ip.src >> 24) >= 224u)) {
        ns_g->st.martian_src++;
        pbuf_free(p);
        return 1;
    }
    if (ns_ping_input(p, &ip, inp)) return 1;
    return ns_dns_filter(p, &ip);
}
