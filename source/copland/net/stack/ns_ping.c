/*
 * ns_ping.c -- NetStack, ICMP echo requests (step D): PING -> PING_RESULT.
 *
 * lwIP answers echo REQUESTS by itself (icmp.c, LWIP_ICMP).  Its core has no echo-request sender and (without LWIP_RAW,
 * and the project's lwIP subset has no raw.c) no way to hand echo REPLIES to a program.  So:
 *  - the request is built here and sent with ip4_output_if() (lwIP adds and checksums the IP header, routes by netif);
 *  - the reply is taken by the LWIP_HOOK_IP4_INPUT hook (ns_ip4_input_hook in ns_eth.c), which sees every IPv4 packet
 *    BEFORE lwIP looks at it.  The hook checks the IP header completely itself (version, header length, total length,
 *    checksum, no fragment, protocol ICMP, destination = our address on the receiving interface) and takes the packet only
 *    if it is an echo reply whose ICMP checksum is right and whose source address, identifier, sequence number and data
 *    (the pattern that was sent, the same length) match an outstanding request.  Everything else returns 0: lwIP sees the
 *    packet exactly as without the hook.  ICMP errors (unreachable, time exceeded) are not attributed to a ping: it times out.
 */
#include <string.h>

#include "lwip/icmp.h"
#include "lwip/inet_chksum.h"
#include "lwip/ip.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/prot/icmp.h"
#include "lwip/prot/ip4.h"
#include "net_port.h"
#include "ns_priv.h"

void ns_net_fill(ns_t *ns, ns_event *out, uint16_t type, uint32_t seq, uint32_t owner,
                 uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, uint32_t plen);

#if NS_MAX_PAYLOAD < NS_PING_MAX_DATA + 8u
#error "the hook uses ns->scratch as the buffer of one echo reply"
#endif

static uint8_t pat(unsigned i) { return (uint8_t)(0x41u + i); }

static void done(ns_t *ns, ns_pingq *p, uint32_t err, uint32_t rtt)
{
    p->err = err; p->rtt = rtt;
    p->state = NS_Q_DONE;
    if (err == 0) ns->st.ping_ok++; else if (err == NS_E_TIMEDOUT) ns->st.ping_timeouts++;
}

/* called by ns_ip4_input_hook for a complete IPv4 packet addressed to us: 1 = it was the answer to one of our pings (freed) */
int ns_ping_input(struct pbuf *p, const ns_ipinfo *ip, struct netif *inp)
{
    ns_t *ns = ns_g;
    struct icmp_echo_hdr *eh;
    unsigned plen, i, k, n;
    ns_pingq *q = NULL;
    uint8_t *buf;
    (void)inp;
    if (ns == NULL || ip->proto != IP_PROTO_ICMP) return 0;
    for (k = 0; k < NS_PING_SLOTS; k++) if (ns->net.ping[k].state == NS_Q_PENDING) break;
    if (k == NS_PING_SLOTS) return 0;                                 /* nothing outstanding */
    n = ip->tot - ip->hl;
    if (n < sizeof *eh) return 0;
    plen = n - (unsigned)sizeof *eh;
    if (plen > NS_PING_MAX_DATA) return 0;
    buf = ns->scratch;                                                /* free: FRAME_IN does not use it, requests are not processed meanwhile */
    if (pbuf_copy_partial(p, buf, (u16_t)n, (u16_t)ip->hl) != (u16_t)n) return 0;
    eh = (struct icmp_echo_hdr *)(void *)buf;
    if (ICMPH_TYPE(eh) != ICMP_ER || ICMPH_CODE(eh) != 0) return 0;
    for (k = 0; k < NS_PING_SLOTS; k++) {
        ns_pingq *c = &ns->net.ping[k];
        if (c->state == NS_Q_PENDING && c->dst == ip->src && c->id == lwip_ntohs(eh->id) && c->pseq == lwip_ntohs(eh->seqno)) { q = c; break; }
    }
    if (q == NULL) return 0;
    if (plen != q->plen || inet_chksum(buf, (u16_t)n) != 0) { ns->st.ping_badsum++; return 0; }
    for (i = 0; i < plen; i++) if (buf[sizeof *eh + i] != pat(i)) { ns->st.ping_badsum++; return 0; }
    done(ns, q, 0, (uint32_t)(net_port_millis() - q->t_sent));
    pbuf_free(p);
    return 1;
}

int ns_ping_req(ns_t *ns, const ns_hdr *q)
{
    ns_net *n = &ns->net;
    unsigned i, k;
    ns_pingq *s = NULL;
    struct pbuf *p;
    struct icmp_echo_hdr *eh;
    ip4_addr_t dst;
    struct netif *nif;
    err_t e;
    uint32_t timeout = q->a2 == 0 ? NS_PING_DEFAULT_MS : q->a2;
    if (!n->up) return ns_net_error(ns, q, NS_E_NETUNREACH);
    if (q->a1 > NS_PING_MAX_DATA || timeout < 50u || timeout > 60000u) return ns_net_error(ns, q, NS_E_INVAL);
    if ((q->a0 >> 24) == 0u || (q->a0 >> 24) >= 224u) return ns_net_error(ns, q, NS_E_INVAL);   /* not 0.x, not multicast / broadcast */
    for (k = 0; k < NS_PING_SLOTS; k++) if (n->ping[k].state == NS_Q_FREE) { s = &n->ping[k]; break; }
    if (s == NULL) return ns_net_error(ns, q, NS_E_NOMEM);
    ns_u32_ip4(&dst, q->a0);
    p = pbuf_alloc(PBUF_IP, (u16_t)(sizeof *eh + q->a1), PBUF_RAM);
    if (p == NULL) return ns_net_error(ns, q, NS_E_NOBUFS);
    ns->st.dispatched++; ns->st.net_dispatched++;
    memset(s, 0, sizeof *s);
    s->id = (uint16_t)(0x4E00u + k);
    s->pseq = ++n->ping_ctr;
    s->plen = (uint16_t)q->a1;
    s->seq = q->seq; s->owner = q->owner; s->dst = q->a0;
    s->timeout = timeout;
    s->t_sent = net_port_millis();
    eh = (struct icmp_echo_hdr *)p->payload;
    ICMPH_TYPE_SET(eh, ICMP_ECHO); ICMPH_CODE_SET(eh, 0);
    eh->chksum = 0;
    eh->id = lwip_htons(s->id);
    eh->seqno = lwip_htons(s->pseq);
    for (i = 0; i < s->plen; i++) ((uint8_t *)p->payload)[sizeof *eh + i] = pat(i);
    eh->chksum = inet_chksum(p->payload, p->len);
    nif = ip4_route(&dst);
    s->state = NS_Q_PENDING;
    ns->st.ping_sent++;
    if (nif == NULL) e = ERR_RTE;
    else e = ip4_output_if(p, netif_ip4_addr(nif), &dst, IP_DEFAULT_TTL, 0, IP_PROTO_ICMP, nif);
    pbuf_free(p);
    if (e != ERR_OK) done(ns, s, e == ERR_RTE ? NS_E_NETUNREACH : NS_E_NOBUFS, 0);
    ns_net_rearm(ns);
    return 0;
}

void ns_ping_tick(ns_t *ns)
{
    unsigned k;
    uint32_t now = net_port_millis();
    for (k = 0; k < NS_PING_SLOTS; k++) {
        ns_pingq *p = &ns->net.ping[k];
        if (p->state == NS_Q_PENDING && (uint32_t)(now - p->t_sent) >= p->timeout) done(ns, p, NS_E_TIMEDOUT, 0);
    }
}

int32_t ns_ping_next_deadline(const ns_t *ns, uint32_t now)
{
    int32_t best = INT32_MAX;
    unsigned k;
    for (k = 0; k < NS_PING_SLOTS; k++) {
        const ns_pingq *p = &ns->net.ping[k];
        if (p->state == NS_Q_PENDING) {
            int32_t left = (int32_t)(p->t_sent + p->timeout - now);
            if (left < best) best = left;
        }
    }
    return best;
}

void ns_ping_cancel_all(ns_t *ns, uint32_t err)
{
    unsigned k;
    for (k = 0; k < NS_PING_SLOTS; k++)
        if (ns->net.ping[k].state == NS_Q_PENDING) done(ns, &ns->net.ping[k], err, 0);
}

void ns_ping_reset(ns_t *ns)
{
    memset(ns->net.ping, 0, sizeof ns->net.ping);
}

int ns_ping_next_event(ns_t *ns, ns_event *out)
{
    unsigned k;
    for (k = 0; k < NS_PING_SLOTS; k++) {
        ns_pingq *p = &ns->net.ping[k];
        if (p->state != NS_Q_DONE) continue;
        ns_net_fill(ns, out, NS_EV_PING_RESULT, p->seq, p->owner, p->err, p->rtt, p->pseq, p->plen, NULL, 0);
        memset(p, 0, sizeof *p);
        return 1;
    }
    return 0;
}

/* 121 slot state invalid   122 a pending ping while the interface is down */
int ns_ping_check(const ns_t *ns)
{
    unsigned k;
    for (k = 0; k < NS_PING_SLOTS; k++) {
        const ns_pingq *p = &ns->net.ping[k];
        if (p->state > NS_Q_DONE) return 121;
        if (p->state == NS_Q_PENDING && !ns->net.up) return 122;
    }
    return 0;
}
