/*
 * ns_net.h -- state of the Ethernet side of the NetStack (step D).  Plain data, no lwIP types: it lives inside ns_t.
 * The lwIP objects themselves (the netif, the raw ICMP pcb) are file-static in ns_eth.c / ns_ping.c: lwIP is one
 * instance per process, so is the netif.
 */
#ifndef NS_NET_H
#define NS_NET_H

#include <stdint.h>

#include "ns_abi.h"

#ifndef NS_TXQ
#define NS_TXQ              8u      /* frames waiting for the module (FRAME_OUT); a full queue drops and counts */
#endif
#define NS_NETEVQ           16u     /* interface events (LINK, DHCP, ADDRS, SUSPENDED, RESUMED); a full ring drops and counts */
#define NS_NETEV_PL         40u
#ifndef NS_DNS_SLOTS
#define NS_DNS_SLOTS        4u      /* outstanding DNS queries (lwIP's own table has DNS_TABLE_SIZE entries) */
#endif
#define NS_PING_SLOTS       2u
#define NS_DNS_NAME_MAX     255u
#define NS_DNS_ADDR_WAIT_MS 30000u  /* a lookup waits at most this long for the DHCP address (DISCOVER .. ACD probes .. BOUND), then NETUNREACH */
#define NS_DNS_ADDR_POLL_MS 250u
#define NS_DNS_WAIT_MS      10000u  /* ENTROPY_SEED_DESIGN section 4: a lookup waits at most this long for the entropy pool */
#define NS_PING_MAX_DATA    1400u
#define NS_PING_DEFAULT_MS  3000u
#define NS_RESUME_REBOOT_S  120u    /* RESUME after at least this long: DHCP INIT-REBOOT (the Mac may have moved) */

typedef struct ns_frame {
    uint16_t len;
    uint8_t  data[NS_MSG_PAYLOAD_BYTES];
} ns_frame;

typedef struct ns_netev {
    uint16_t type, plen;
    uint32_t seq, owner, a0, a1, a2, a3;
    uint8_t  pl[NS_NETEV_PL];
} ns_netev;

enum { NS_Q_FREE = 0, NS_Q_WAIT, NS_Q_PENDING, NS_Q_DONE, NS_Q_ADDR };   /* NS_Q_ADDR: waits for the DHCP address (ACD probes, RFC 5227) */

typedef struct ns_dnsq {
    uint8_t  state;
    uint16_t gen;
    uint32_t seq, owner, t0, err, n;
    uint32_t ip[4];
    char     name[NS_DNS_NAME_MAX + 1u];
} ns_dnsq;

/* what we sent: DNS queries on the wire, so a response is accepted only for the id, source port and server we used (ns_dns.c) */
typedef struct ns_dnsb {
    uint8_t  used;
    uint16_t id, sport;
    uint32_t dip, t;
} ns_dnsb;
#define NS_DNSB             16u
#define NS_DNSB_LIFE_MS     60000u

typedef struct ns_pingq {
    uint8_t  state;
    uint16_t id, pseq, plen;
    uint32_t seq, owner, dst, t_sent, timeout, rtt, err;
} ns_pingq;

typedef struct ns_net {
    uint8_t  mac[6];
    uint8_t  mac_set, up, link, dhcp_cfg, suspended, static_cfg, hostname_len, last_dhcp;
    char     hostname[64];
    uint32_t suspend_ms;
    uint32_t last_ip, last_mask, last_gw;
    uint32_t last_dns0, last_dns1;      /* the DNS servers when ns_net_sync last looked: a change empties lwIP's answer cache (dns_cache_flush in ns_eth.c) */
    uint8_t  last_up_rep;
    /* the DHCP server's MAC, taken from its replies (ns_net_frame_in); seeded into the ARP table at BOUND and before a release (ns_dhcp.c) */
    uint8_t  srv_mac[6], srv_mac_ok;
    uint32_t srv_mac_ip;
    /* frames to the module */
    uint16_t tx_head, tx_n;
    uint32_t tx_count, tx_dropped;
    ns_frame txq[NS_TXQ];
    /* interface events */
    uint16_t ev_head, ev_n;
    ns_netev evq[NS_NETEVQ];
    ns_dnsq  dns[NS_DNS_SLOTS];
    uint8_t  dns_wait;              /* the one entropy wait of this start: 0 not used yet, 1 running (since dns_wait_t0), 2 over */
    uint32_t dns_wait_t0;
    ns_pingq ping[NS_PING_SLOTS];
    uint16_t ping_ctr;
    ns_dnsb  dnsb[NS_DNSB];
    uint8_t  dnsb_next;
    uint8_t  alt;                   /* alternation between network events and handle events */
} ns_net;

#endif
