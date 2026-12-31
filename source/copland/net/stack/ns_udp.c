/* ns_udp.c -- UDP part of the NetStack: one udp pcb per bound handle, datagrams queued in a shared pool. */
#include <string.h>

#include "lwip/pbuf.h"
#include "lwip/udp.h"
#include "ns_priv.h"

static int err_ret(ns_t *ns, const ns_hdr *q, int code)
{
    (void)nse_error(ns, q->handle, q->gen, q->seq, q->owner, code, q->type, 0);
    return code;
}

static unsigned queued(const ns_t *ns, unsigned hidx)
{
    unsigned i, n = 0;
    for (i = 0; i < NS_UDP_DGRAMS; i++)
        if (ns->dg[i].used && ns->dg[i].owner_h == hidx) n++;
    return n;
}

static void cb_udp_recv(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    ns_t *ns = ns_g;
    ns_handle *h = (ns_handle *)arg;
    unsigned i, hidx;
    (void)pcb;
    if (ns == NULL || h == NULL || addr == NULL) { if (p) pbuf_free(p); return; }
    hidx = nsh_index(ns, h);
    if (p->tot_len > NS_MAX_PAYLOAD || queued(ns, hidx) + h->ev_n >= NS_UDP_PER_HANDLE) {
        ns->st.udp_drops++;                /* UDP: when the module does not keep up, datagrams are dropped */
        pbuf_free(p);
        return;
    }
    for (i = 0; i < NS_UDP_DGRAMS; i++) {
        if (!ns->dg[i].used) {
            ns_dgram *d = &ns->dg[i];
            d->used = 1;
            d->owner_h = (uint16_t)hidx;
            d->len = p->tot_len;
            d->port = port;
            d->ip = nsh_ip_to_u32(addr);
            d->order = ns->dg_order++;
            pbuf_copy_partial(p, d->data, p->tot_len, 0);
            pbuf_free(p);
            return;
        }
    }
    ns->st.udp_drops++;
    pbuf_free(p);
}

void ns_udp_drop_dgrams(ns_t *ns, unsigned hidx)
{
    unsigned i;
    for (i = 0; i < NS_UDP_DGRAMS; i++)
        if (ns->dg[i].used && ns->dg[i].owner_h == hidx) ns->dg[i].used = 0;
}

int ns_udp_next_dgram(ns_t *ns, unsigned hidx, ns_event *out)
{
    unsigned i, best = NS_UDP_DGRAMS;
    ns_handle *h = &ns->h[hidx];
    ns_dgram *d;
    if (h->ev_n >= NS_MAX_INFLIGHT) return 0;
    for (i = 0; i < NS_UDP_DGRAMS; i++) {
        if (ns->dg[i].used && ns->dg[i].owner_h == hidx &&
            (best == NS_UDP_DGRAMS || (int32_t)(ns->dg[i].order - ns->dg[best].order) < 0))
            best = i;
    }
    if (best == NS_UDP_DGRAMS) return 0;
    d = &ns->dg[best];
    memset(&out->h, 0, sizeof out->h);
    out->h.abi = NS_ABI_VERSION; out->h.type = NS_EV_DATA_FROM; out->h.epoch = ns->epoch;
    out->h.gen = h->gen; out->h.handle = hidx; out->h.owner = h->owner;
    out->h.a0 = d->ip; out->h.a1 = d->port; out->h.a2 = h->rx_delivered;
    out->h.len = d->len;
    memcpy(out->payload, d->data, d->len);
    h->rx_delivered += d->len;
    h->ev_end[h->ev_n++] = h->rx_delivered;
    h->data_events++;
    d->used = 0;
    return 1;
}

int ns_udp_consume(ns_t *ns, ns_handle *h, uint32_t cumulative)
{
    uint32_t delta = cumulative - h->rx_consumed;
    (void)ns;
    if ((int32_t)delta < 0 || delta > h->rx_delivered - h->rx_consumed) return NS_E_INVAL;
    h->rx_consumed += delta;
    while (h->ev_n && (int32_t)(h->rx_consumed - h->ev_end[0]) >= 0) {
        h->ev_end[0] = h->ev_end[1];
        h->ev_n--;
    }
    return 0;
}

void ns_udp_close_handle(ns_t *ns, ns_handle *h)
{
    ns_udp_drop_dgrams(ns, nsh_index(ns, h));
    if (h->pcb) {
        struct udp_pcb *p = (struct udp_pcb *)h->pcb;
        udp_recv(p, NULL, NULL);
        h->pcb = NULL;
        udp_remove(p);
    }
    nsh_free(ns, h);
}

static int req_bind(ns_t *ns, const ns_hdr *q, ns_handle *h)
{
    struct udp_pcb *pcb;
    ip_addr_t ip;
    err_t e;
    if (q->a1 > 0xFFFFu) return err_ret(ns, q, NS_E_INVAL);
    pcb = udp_new();
    g_ns_user_pcbs++;
    if (pcb == NULL) return err_ret(ns, q, NS_E_NOMEM);
    if (q->a0 == 0) ip = *IP_ADDR_ANY; else nsh_u32_to_ip(&ip, q->a0);
    e = udp_bind(pcb, &ip, (u16_t)q->a1);
    if (e != ERR_OK) {
        udp_remove(pcb);
        return err_ret(ns, q, e == ERR_USE ? NS_E_ADDRINUSE : NS_E_INVAL);
    }
    udp_recv(pcb, cb_udp_recv, h);
    h->pcb = pcb;
    h->state = NS_S_BOUND;
    h->rx_delivered = h->rx_consumed = 0;
    (void)nse_push(ns, NS_EV_BOUND, q->handle, h->gen, q->seq, h->owner, nsh_ip_to_u32(&pcb->local_ip), pcb->local_port, 0, 0);
    return 0;
}

static int req_send_to(ns_t *ns, const ns_hdr *q, ns_handle *h, const uint8_t *payload)
{
    struct pbuf *p;
    ip_addr_t ip;
    err_t e;
    if (q->len == 0 || q->a1 == 0 || q->a1 > 0xFFFFu || q->a0 == 0) { ns->st.handler_err++; return err_ret(ns, q, NS_E_INVAL); }
    p = pbuf_alloc(PBUF_TRANSPORT, (u16_t)q->len, PBUF_RAM);
    if (p == NULL) return err_ret(ns, q, NS_E_NOBUFS);
    memcpy(p->payload, payload, q->len);     /* single-pbuf PBUF_RAM allocation: contiguous */
    nsh_u32_to_ip(&ip, q->a0);
    e = udp_sendto((struct udp_pcb *)h->pcb, p, &ip, (u16_t)q->a1);
    pbuf_free(p);
    if (e != ERR_OK) return err_ret(ns, q, e == ERR_RTE ? NS_E_NETUNREACH : NS_E_NOBUFS);
    h->peer_ip = q->a0; h->peer_port = (uint16_t)q->a1;
    return 0;
}

static int req_get_addrs(ns_t *ns, const ns_hdr *q, ns_handle *h)
{
    const struct udp_pcb *p = (const struct udp_pcb *)h->pcb;
    (void)nse_push(ns, NS_EV_ADDRS, q->handle, h->gen, q->seq, h->owner, nsh_ip_to_u32(&p->local_ip), p->local_port, 0, 0);
    return 0;
}

int ns_udp_req(ns_t *ns, const ns_hdr *q, ns_handle *h, const uint8_t *payload)
{
    switch (q->type) {
    case NS_REQ_BIND:     return req_bind(ns, q, h);
    case NS_REQ_SEND_TO:  return req_send_to(ns, q, h, payload);
    case NS_REQ_CLOSE:    ns_udp_close_handle(ns, h); return 0;
    case NS_REQ_CONSUME: {
        int r = ns_udp_consume(ns, h, q->a0);
        return r ? err_ret(ns, q, r) : 0;
    }
    case NS_REQ_GET_ADDRS: return req_get_addrs(ns, q, h);
    default:              return err_ret(ns, q, NS_E_NOSYS);
    }
}
