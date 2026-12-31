/* ns_priv.h -- internals shared by the NetStack sources (not part of the ABI). */
#ifndef NS_PRIV_H
#define NS_PRIV_H

#include "lwip/ip_addr.h"
#include "ns.h"

/* pending asynchronous events of a handle, delivered by ns_poll in this order */
#define NS_EVF_CONNECTED   0x0001u
#define NS_EVF_CONNIND     0x0002u
#define NS_EVF_CREDIT      0x0004u
#define NS_EVF_DISC        0x0008u   /* DISCONNECTED(reason) (abort kinds) */
#define NS_EVF_CANCEL      0x0010u   /* CONN_CANCEL for a DEAD pending connection: the slot is freed after delivery */

#define NS_NO_SLAB         0xFFu

extern ns_t *ns_g;        /* the one live instance; lwIP callbacks reach it through this */

/* ---- ns_handles.c ---- */
unsigned   nsh_index(const ns_t *ns, const ns_handle *h);
ns_handle *nsh_alloc(ns_t *ns, uint8_t kind, uint32_t owner, uint8_t state);
void       nsh_free(ns_t *ns, ns_handle *h);
int        nsh_slab_get(ns_t *ns, ns_handle *h);
void       nsh_slab_put(ns_t *ns, ns_handle *h);
uint8_t   *nsh_ring(ns_t *ns, ns_handle *h);
void       nsh_reset_conn(ns_handle *h);                 /* counters of a (re)connection to zero */
int        nsh_quota_ok(const ns_t *ns, uint32_t owner, unsigned kind);
unsigned   nsh_quota(unsigned kind);
int        nse_push(ns_t *ns, uint16_t type, unsigned hidx, uint16_t gen, uint32_t seq, uint32_t owner,
                    uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3);
int        nse_error(ns_t *ns, unsigned hidx, uint16_t gen, uint32_t seq, uint32_t owner, int err, unsigned reqtype, uint32_t detail);
uint32_t   nsh_ip_to_u32(const ip_addr_t *a);
void       nsh_u32_to_ip(ip_addr_t *a, uint32_t v);

/* ---- ns_tcp.c ---- */
int  ns_tcp_req(ns_t *ns, const ns_hdr *q, ns_handle *h);       /* every TCP request but OPEN/STOP; returns 0 or NS_E_x (ERROR event already queued) */
void ns_tcp_close_handle(ns_t *ns, ns_handle *h);               /* CLOSE of any TCP handle (frees it) */
void ns_tcp_close_all(ns_t *ns);                                /* STOP / destroy: close or abort every TCP handle */
void ns_tcp_pending_sweep(ns_t *ns, uint32_t now);
void ns_tcp_retry_refused(ns_t *ns);
int  ns_tcp_consume(ns_t *ns, ns_handle *h, uint32_t cumulative);   /* 0 or NS_E_x */
void ns_tcp_drain_lwip(void);                                   /* abort every pcb left in lwIP's lists */

/* ---- ns_udp.c ---- */
int  ns_udp_req(ns_t *ns, const ns_hdr *q, ns_handle *h, const uint8_t *payload);
void ns_udp_close_handle(ns_t *ns, ns_handle *h);
int  ns_udp_next_dgram(ns_t *ns, unsigned hidx, ns_event *out);     /* 1 if a datagram event was produced */
void ns_udp_drop_dgrams(ns_t *ns, unsigned hidx);
int  ns_udp_consume(ns_t *ns, ns_handle *h, uint32_t cumulative);


/* ---- ns_eth.c: Ethernet interface, frames, link, suspend/resume, interface events ---- */
struct netif;
void ns_net_create(ns_t *ns);
void ns_net_destroy(ns_t *ns);                                   /* ns_destroy: interface down without DHCPRELEASE, free everything */
void ns_net_stop(ns_t *ns);                                      /* STOP: same, and drop every queued frame / event */
int  ns_net_req(ns_t *ns, const ns_hdr *q, const uint8_t *payload);          /* IFACE_*, SET_ADDR, LINK, DNS_QUERY, PING, SUSPEND, RESUME: 0 or NS_E_x (ERROR queued) */
int  ns_net_frame_in(ns_t *ns, const ns_hdr *q, const uint8_t *frame);       /* 0 or -NS_E_x */
void ns_net_drive(ns_t *ns);                                     /* every drive: DNS/ping deadlines, interface state events */
void ns_net_sync(ns_t *ns);                                      /* report DHCP / address changes as events */
int  ns_net_next_event(ns_t *ns, ns_event *out);
int  ns_net_check(const ns_t *ns);
int  ns_net_push(ns_t *ns, uint16_t type, uint32_t seq, uint32_t owner, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, unsigned plen);
void ns_net_rearm(ns_t *ns);                                     /* (re)arm the one lwIP timeout that wakes DNS-wait and ping deadlines */
int  ns_net_has_address(const ns_t *ns);                            /* 1 = the interface holds an address (static, or DHCP BOUND) */
struct netif *ns_net_netif(void);                                /* NULL while the interface does not exist (tests) */
int  ns_net_error(ns_t *ns, const ns_hdr *q, int code);          /* queue ERROR for a network request, count it, return code */
uint32_t ns_ip4_u32(const void *ip4_addr);                       /* ip4_addr_t -> host-order number */
void ns_u32_ip4(void *ip4_addr, uint32_t v);

/* ---- ns_dhcp.c ---- */
int      ns_dhcp_start(void);                                    /* 0 or NS_E_x */
void     ns_dhcp_stop(void);                                     /* dhcp_release_and_stop + free the struct; sends DHCPRELEASE if a lease is held */
unsigned ns_dhcp_state(void);
void     ns_dhcp_sync(ns_t *ns);
struct pbuf;
void     ns_dhcp_resume(ns_t *ns, uint32_t slept_s);
void     ns_dhcp_note_frame(ns_t *ns, struct pbuf *p, const uint8_t *src_mac);   /* a frame from the wire: remember the DHCP server's MAC */
uint32_t ns_dhcp_lease_s(void);

/* ---- ns_dns.c ---- */
int  ns_dns_query(ns_t *ns, const ns_hdr *q, const uint8_t *name);
void ns_dns_tick(ns_t *ns);
void ns_dns_cancel_all(ns_t *ns, uint32_t err);                  /* every WAIT / PENDING slot finishes with `err` (delivered as DNS_RESULT) */
int  ns_dns_next_event(ns_t *ns, ns_event *out);
int  ns_dns_check(const ns_t *ns);
int32_t ns_dns_next_deadline(const ns_t *ns, uint32_t now);      /* ms until the next DNS-wait deadline, or INT32_MAX */
void ns_dns_reset(ns_t *ns);                                     /* forget every slot (no events) */

/* ---- ns_ping.c ---- */
struct pbuf;
typedef struct ns_ipinfo { unsigned hl, tot; uint8_t proto; uint32_t src, dst; } ns_ipinfo;
int  ns_ip_parse(const struct pbuf *p, const struct netif *inp, ns_ipinfo *o);   /* 1 = a complete, checksummed, unfragmented IPv4 packet for our address */
int  ns_ping_input(struct pbuf *p, const ns_ipinfo *ip, struct netif *inp);      /* 1 = taken (freed) */
int  ns_dns_filter(struct pbuf *p, const ns_ipinfo *ip);                         /* 1 = dropped (freed) */
void ns_dns_note_frame(ns_t *ns, const uint8_t *f, unsigned len);                /* a frame we send: remember DNS queries */
int  ns_ip4_input_hook(struct pbuf *p, struct netif *inp);                       /* LWIP_HOOK_IP4_INPUT */
int  ns_dns_validate(const uint8_t *m, unsigned n);                              /* strict DNS response structure check (tests call it too) */
int  ns_ping_req(ns_t *ns, const ns_hdr *q);
void ns_ping_tick(ns_t *ns);
void ns_ping_cancel_all(ns_t *ns, uint32_t err);
int  ns_ping_next_event(ns_t *ns, ns_event *out);
int  ns_ping_check(const ns_t *ns);
int32_t ns_ping_next_deadline(const ns_t *ns, uint32_t now);
void ns_ping_reset(ns_t *ns);

extern uint32_t g_ns_user_pcbs;           /* endpoints of programs ever created (round 35e: the port counters are redrawn only while this is 0) */
unsigned ns_ports_redrawn(void);
void ns_ports_state_reset(void);
#endif
