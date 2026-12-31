/*
 * ns_dns.c -- NetStack, DNS lookups (step D): DNS_QUERY -> DNS_RESULT, on lwIP's dns.c (LWIP_DNS_SECURE 7: random
 * transaction id, random source port per query, one outstanding request per name).
 *
 * What lwIP does and does not do (2.2.1, read in dns.c): it accepts an answer only from the configured server address
 * and the query's UDP source port, with the matching transaction id and the same question; it follows no CNAME chain
 * itself (it scans the answer section for the first A record and skips CNAME records on the way), returns at most ONE
 * address, and does not tell NXDOMAIN, SERVFAIL and a timeout apart (callback with NULL).  So DNS_RESULT carries 0 or 1
 * address here; the message has room for 4.
 *
 * Entropy (ENTROPY_SEED_DESIGN section 4): the FIRST query of a start that would need random numbers while the pool is not ready
 * opens one wait window of at most NS_DNS_WAIT_MS; every query that arrives inside the window shares it, and all of them go on when the pool
 * is ready or the window ends (counted as weak-seed queries).  After the window, an unready pool no longer delays any query of this start:
 * each starts at once and is counted as weak-seed.  The wait window is used once per ns_create.
 */
#include <string.h>

#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "lwip/pbuf.h"
#include "lwip/prot/ip.h"
#include "lwip/ip4_addr.h"
#include "net_port.h"
#include "ns_priv.h"

void ns_net_fill(ns_t *ns, ns_event *out, uint16_t type, uint32_t seq, uint32_t owner,
                 uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, uint32_t plen);

static uint16_t g_gen;                 /* never reset: a callback of an older instance can never match a live slot */

static int name_ok(const uint8_t *s, unsigned n)
{
    unsigned i, label = 0;
    if (n == 0 || n > NS_DNS_NAME_MAX) return 0;
    for (i = 0; i < n; i++) {
        uint8_t c = s[i];
        if (c == '.') {
            if (label == 0) return 0;                       /* empty label (also a leading dot); one trailing dot is allowed below */
            label = 0;
        } else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
            if (++label > 63u) return 0;
        } else {
            return 0;                                       /* NUL, space, control, non-ASCII ... */
        }
    }
    /* RFC 1035: the encoded name (one length byte per label + the zero byte) is at most 255 bytes: n + 2 without a trailing dot, n + 1 with one.
     * (Found by ns_eth_tests 5: 254- and 255-character names were passed to lwIP and sent as a 256 / 257-byte question name.) */
    return (n + (label == 0 ? 1u : 2u)) <= 255u;            /* a name may end in one dot (label == 0 after it) */
}

static void finish(ns_t *ns, ns_dnsq *d, uint32_t err, uint32_t n, uint32_t ip0)
{
    d->err = err; d->n = n; d->ip[0] = ip0;
    d->state = NS_Q_DONE;
    if (err == 0) ns->st.dns_ok++; else ns->st.dns_fail++;
}

static void found_cb(const char *name, const ip_addr_t *addr, void *arg)
{
    ns_t *ns = ns_g;
    uintptr_t a = (uintptr_t)arg;
    unsigned idx = (unsigned)(a & 0xFFu);
    uint16_t gen = (uint16_t)(a >> 8);
    ns_dnsq *d;
    (void)name;
    if (ns == NULL || idx >= NS_DNS_SLOTS) return;
    d = &ns->net.dns[idx];
    if (d->state != NS_Q_PENDING || d->gen != gen) return;   /* cancelled, finished or an older instance */
    if (addr == NULL) finish(ns, d, NS_E_DNS_FAILED, 0, 0);
    else              finish(ns, d, 0, 1, nsh_ip_to_u32(addr));
}

static void start(ns_t *ns, ns_dnsq *d, unsigned idx)
{
    ip_addr_t a;
    err_t e;
    d->state = NS_Q_PENDING;
    d->t0 = net_port_millis();
    e = dns_gethostbyname(d->name, &a, found_cb, (void *)(((uintptr_t)d->gen << 8) | idx));
    if (e == ERR_OK)              { if (d->state == NS_Q_PENDING) finish(ns, d, 0, 1, nsh_ip_to_u32(&a)); }
    else if (e == ERR_INPROGRESS) { /* found_cb will finish it (it may already have, synchronously) */ }
    else if (d->state == NS_Q_PENDING)
        finish(ns, d, e == ERR_VAL ? NS_E_DNS_NOSERVER : e == ERR_MEM ? NS_E_NOMEM : NS_E_INVAL, 0, 0);
}

static int needs_network(const char *name)
{
    ip4_addr_t a;
    return !(ip4addr_aton(name, &a) || strcmp(name, "localhost") == 0);
}

int ns_dns_query(ns_t *ns, const ns_hdr *q, const uint8_t *name)
{
    ns_net *n = &ns->net;
    unsigned i;
    ns_dnsq *d = NULL;
    if (!name_ok(name, q->len)) return ns_net_error(ns, q, q->len == 0 || q->len > NS_DNS_NAME_MAX ? NS_E_MSGSIZE : NS_E_INVAL);
    for (i = 0; i < NS_DNS_SLOTS; i++) if (n->dns[i].state == NS_Q_FREE) { d = &n->dns[i]; break; }
    if (d == NULL) return ns_net_error(ns, q, NS_E_NOMEM);
    ns_net_sync(ns);                                    /* a change of address or DNS server that lwIP made on its own timer is seen (and the DNS cache emptied) before this lookup starts */
    ns->st.dispatched++; ns->st.net_dispatched++; ns->st.dns_queries++;
    memset(d, 0, sizeof *d);
    memcpy(d->name, name, q->len);
    d->name[q->len] = '\0';
    d->seq = q->seq; d->owner = q->owner;
    d->gen = ++g_gen;
    d->t0 = net_port_millis();
    if (!n->up && needs_network(d->name)) { finish(ns, d, NS_E_NETUNREACH, 0, 0); return 0; }
    if (needs_network(d->name) && n->dhcp_cfg && !ns_net_has_address(ns)) {      /* DHCP is configured, the address is not bound yet: wait for it */
        d->state = NS_Q_ADDR;
        ns_net_rearm(ns);
        return 0;
    }
    if (needs_network(d->name) && !net_port_entropy_ready()) {
        if (n->dns_wait == 2u) ns->st.dns_weak_seed++;          /* the wait of this start is over: go on at once, counted */
        else {
            if (n->dns_wait == 0u) { n->dns_wait = 1u; n->dns_wait_t0 = d->t0; }
            d->state = NS_Q_WAIT;
            ns_net_rearm(ns);
            return 0;
        }
    }
    start(ns, d, i);
    ns_net_rearm(ns);
    return 0;
}

void ns_dns_tick(ns_t *ns)
{
    unsigned i;
    uint32_t now = net_port_millis();
    for (i = 0; i < NS_DNS_SLOTS; i++) {
        ns_dnsq *d = &ns->net.dns[i];
        if (d->state == NS_Q_ADDR) {
            if (ns_net_has_address(ns)) {
                if (net_port_entropy_ready() || ns->net.dns_wait == 2u) { if (!net_port_entropy_ready()) ns->st.dns_weak_seed++; start(ns, d, i); }
                else { if (ns->net.dns_wait == 0u) { ns->net.dns_wait = 1u; ns->net.dns_wait_t0 = now; } d->state = NS_Q_WAIT; }
            }
            else if (!ns->net.dhcp_cfg || !ns->net.up || (uint32_t)(now - d->t0) >= NS_DNS_ADDR_WAIT_MS) finish(ns, d, NS_E_NETUNREACH, 0, 0);
            continue;
        }
        if (d->state != NS_Q_WAIT) continue;
        if (net_port_entropy_ready()) start(ns, d, i);
        else if (ns->net.dns_wait == 2u || (uint32_t)(now - ns->net.dns_wait_t0) >= NS_DNS_WAIT_MS) { ns->net.dns_wait = 2u; ns->st.dns_weak_seed++; start(ns, d, i); }
    }
}

int32_t ns_dns_next_deadline(const ns_t *ns, uint32_t now)
{
    int32_t best = INT32_MAX;
    unsigned i;
    for (i = 0; i < NS_DNS_SLOTS; i++) {
        const ns_dnsq *d = &ns->net.dns[i];
        if (d->state == NS_Q_WAIT) {
            int32_t left = (int32_t)(ns->net.dns_wait_t0 + NS_DNS_WAIT_MS - now);
            if (left < best) best = left;
        }
        if (d->state == NS_Q_ADDR && (int32_t)NS_DNS_ADDR_POLL_MS < best) best = (int32_t)NS_DNS_ADDR_POLL_MS;
    }
    return best;
}

void ns_dns_cancel_all(ns_t *ns, uint32_t err)
{
    unsigned i;
    for (i = 0; i < NS_DNS_SLOTS; i++) {
        ns_dnsq *d = &ns->net.dns[i];
        if (d->state == NS_Q_WAIT || d->state == NS_Q_PENDING || d->state == NS_Q_ADDR) finish(ns, d, err, 0, 0);   /* lwIP's entry runs out by itself; its callback no longer matches */
    }
}

void ns_dns_reset(ns_t *ns)
{
    memset(ns->net.dns, 0, sizeof ns->net.dns);
}

int ns_dns_next_event(ns_t *ns, ns_event *out)
{
    unsigned i;
    for (i = 0; i < NS_DNS_SLOTS; i++) {
        ns_dnsq *d = &ns->net.dns[i];
        if (d->state != NS_Q_DONE) continue;
        ns_net_fill(ns, out, NS_EV_DNS_RESULT, d->seq, d->owner, d->err, d->n, 0, 0, d->ip, d->n * 4u);
        memset(d, 0, sizeof *d);
        return 1;
    }
    return 0;
}

/* 111 slot state invalid   112 more than 4 addresses, or a result with an error and addresses   113 name not terminated */
int ns_dns_check(const ns_t *ns)
{
    unsigned i;
    for (i = 0; i < NS_DNS_SLOTS; i++) {
        const ns_dnsq *d = &ns->net.dns[i];
        if (d->state > NS_Q_ADDR) return 111;
        if (d->state == NS_Q_FREE) continue;
        if (d->n > 4u || (d->err != 0 && d->n != 0)) return 112;
        if (d->name[NS_DNS_NAME_MAX] != '\0') return 113;
    }
    return 0;
}

/* ---------------------------------------------------------------------------------- response filter (before lwIP)
 * What lwIP 2.2.1 does not check (read in dns.c, dns_recv): the SOURCE PORT of the answer (the argument is unused: only the
 * server's address is compared), and which of its UDP sockets received it (the transaction id is looked up in the whole
 * table).  It also does not verify names in the answer section, and a malformed message is only caught by its own bounds
 * checks.  So every incoming UDP packet whose destination port is the source port of a query we sent in the last minute
 * (ns_dns_note_frame records id, source port and server of every query on its way out) must
 *   - come from the server's address and from port 53,
 *   - carry the transaction id sent from that port to that server,
 *   - be structurally sound (ns_dns_validate: no TC, one question, name pointers strictly backwards and inside the
 *     message, counts that fit, record lengths that fit).
 * Anything else is dropped here; lwIP never sees it.  Packets for other ports are not touched.
 */
static unsigned rd16(const uint8_t *p) { return ((unsigned)p[0] << 8) | p[1]; }
static uint32_t rd32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

/* name at m[*pos]: advance *pos past it (a pointer is 2 bytes, a plain name up to its zero byte) */
static int name_skip(const uint8_t *m, unsigned n, unsigned *pos)
{
    unsigned p = *pos, total = 0, hops = 0;
    int jumped = 0;
    for (;;) {
        unsigned c;
        if (p >= n) return 0;
        c = m[p];
        if (c == 0) { if (!jumped) *pos = p + 1u; return 1; }
        if ((c & 0xC0u) == 0xC0u) {
            unsigned off;
            if (p + 1u >= n) return 0;
            off = ((c & 0x3Fu) << 8) | m[p + 1u];
            if (off < 12u || off >= p) return 0;               /* strictly backwards, behind the header: no loop is possible */
            if (!jumped) *pos = p + 2u;
            jumped = 1;
            if (++hops > 32u) return 0;
            p = off;
            continue;
        }
        if ((c & 0xC0u) != 0) return 0;                       /* 0x40 / 0x80 label types are reserved */
        if (p + 1u + c > n) return 0;
        total += c + 1u;
        if (total > 255u) return 0;
        p += 1u + c;
    }
}

int ns_dns_validate(const uint8_t *m, unsigned n)
{
    unsigned qd, an, ns_, ar, pos, i, rrs;
    if (n < 12u) return 0;
    if ((m[2] & 0x80u) == 0 || (m[2] & 0x78u) != 0 || (m[2] & 0x02u) != 0) return 0;   /* QR must be set, opcode 0, TC clear */
    qd = rd16(m + 4); an = rd16(m + 6); ns_ = rd16(m + 8); ar = rd16(m + 10);
    if (qd != 1u) return 0;
    rrs = an + ns_ + ar;                                       /* each record needs at least 11 bytes: name 1 + 10 */
    if (rrs * 11u > n - 12u) return 0;
    pos = 12;
    if (!name_skip(m, n, &pos) || pos + 4u > n) return 0;
    pos += 4u;
    for (i = 0; i < rrs; i++) {
        unsigned rdlen;
        if (!name_skip(m, n, &pos) || pos + 10u > n) return 0;
        rdlen = rd16(m + pos + 8u);
        if (rd16(m + pos) == 1u && rd16(m + pos + 2u) == 1u && rdlen != 4u) return 0;   /* an A record is 4 bytes */
        pos += 10u;
        if (rdlen > n - pos) return 0;
        pos += rdlen;
    }
    return 1;
}

void ns_dns_note_frame(ns_t *ns, const uint8_t *f, unsigned len)
{
    const uint8_t *ip, *udp;
    unsigned hl, sport, id, i;
    uint32_t dip, now = net_port_millis();
    ns_dnsb *b = NULL;
    if (len < 14u + 20u + 8u + 12u || f[12] != 0x08 || f[13] != 0x00) return;
    ip = f + 14;
    if ((ip[0] >> 4) != 4) return;
    hl = (unsigned)(ip[0] & 15u) * 4u;
    if (hl < 20u || 14u + hl + 8u + 12u > len || ip[9] != 17) return;
    udp = ip + hl;
    if (rd16(udp + 2) != 53u || (udp[10] & 0x80u) != 0) return;     /* a query to port 53 */
    sport = rd16(udp); id = rd16(udp + 8); dip = rd32(ip + 16);
    for (i = 0; i < NS_DNSB; i++) {
        ns_dnsb *e = &ns->net.dnsb[i];
        if (e->used && e->id == id && e->sport == sport && e->dip == dip) { b = e; break; }
    }
    if (b == NULL) { b = &ns->net.dnsb[ns->net.dnsb_next % NS_DNSB]; ns->net.dnsb_next = (uint8_t)((ns->net.dnsb_next + 1u) % NS_DNSB); }
    b->used = 1; b->id = (uint16_t)id; b->sport = (uint16_t)sport; b->dip = dip; b->t = now;
}

int ns_dns_filter(struct pbuf *p, const ns_ipinfo *ip)
{
    ns_t *ns = ns_g;
    uint8_t uh[8];
    unsigned sport, dport, ulen, i, bound = 0, ok = 0;
    uint32_t now = net_port_millis();
    if (ns == NULL || ip->proto != IP_PROTO_UDP || ip->tot - ip->hl < 8u) return 0;
    if (pbuf_copy_partial(p, uh, 8, (u16_t)ip->hl) != 8) return 0;
    sport = rd16(uh); dport = rd16(uh + 2); ulen = rd16(uh + 4);
    for (i = 0; i < NS_DNSB; i++) {
        const ns_dnsb *e = &ns->net.dnsb[i];
        if (e->used && e->sport == dport && (uint32_t)(now - e->t) < NS_DNSB_LIFE_MS) bound = 1;
    }
    if (!bound) return 0;                                      /* not the port of one of our queries: not our business */
    if (sport == 53u && ulen >= 8u + 12u && ulen <= ip->tot - ip->hl && ulen - 8u <= NS_MAX_PAYLOAD) {
        uint8_t *m = ns->scratch;
        unsigned n = ulen - 8u, id;
        if (pbuf_copy_partial(p, m, (u16_t)n, (u16_t)(ip->hl + 8u)) == (u16_t)n) {
            id = rd16(m);
            for (i = 0; i < NS_DNSB; i++) {
                const ns_dnsb *e = &ns->net.dnsb[i];
                if (e->used && e->sport == dport && e->id == id && e->dip == ip->src && (uint32_t)(now - e->t) < NS_DNSB_LIFE_MS) ok = 1;
            }
            if (ok && !ns_dns_validate(m, n)) ok = 0;
        }
    }
    if (ok) return 0;
    ns->st.dns_filtered++;
    pbuf_free(p);
    return 1;
}
