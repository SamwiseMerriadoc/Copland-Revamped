/*
 * netstack_ops.h -- plug-in interface of the level-0 TCP/IP conformance suite.
 *
 * Any stack (our own clean-room stack, or a wrapped third-party one) is
 * tested by providing ONE function, ns_plugin_ops(), that returns a pointer
 * to a static ns_ops table.  The runner never opens a socket, never touches
 * the network and never reads the real clock: it feeds Ethernet frames in
 * through rx_frame(), collects frames out of tx_frame() and advances the
 * stack's time only through tick().
 *
 * Required operations: create, destroy, rx_frame, tx_frame, tick.
 * Every other pointer may be NULL.  When a script needs an operation that is
 * NULL the script is reported as "SKIP: op not provided: <name>", never as a
 * failure.
 *
 * Conventions
 *   - All IPv4 addresses are host-order uint32_t (192.168.1.2 = 0xC0A80102).
 *   - All ports are host order.  MAC addresses are 6 bytes, network order.
 *   - The stack must copy anything it keeps: the buffers handed to it are
 *     only valid during the call.
 *   - The stack must be single-threaded and must not call malloc() more than
 *     cfg->mem_limit bytes in total (memory_in_use() reports this figure;
 *     the suite checks it against the limit).
 *   - Handles are small non-negative integers chosen by the stack; a negative
 *     return value is an error.
 */
#ifndef NETSTACK_OPS_H
#define NETSTACK_OPS_H

#include <stddef.h>
#include <stdint.h>

#define NS_ABI_VERSION 1u
#define NS_NODATA (-2) /* udp_recv: nothing queued */

typedef struct ns_config {
    uint8_t mac[6];
    uint32_t ip;      /* ignored when use_dhcp != 0 */
    uint32_t mask;    /* ignored when use_dhcp != 0 */
    uint32_t gateway; /* 0 = none; ignored when use_dhcp != 0 */
    uint32_t dns;     /* 0 = none; ignored when use_dhcp != 0 */
    int use_dhcp;     /* 1: obtain ip/mask/gateway/dns with DHCP, start at once */
    unsigned mtu;     /* IP MTU, e.g. 1500 */
    size_t mem_limit; /* upper bound for memory_in_use(), bytes */
    /* Policy (the suite takes the strict, safe option; see README.md). */
    int policy_reassemble;  /* 0 = IP fragments are dropped (suite default) */
    int policy_bcast_echo;  /* 0 = no reply to broadcast/multicast echo (default) */
} ns_config;

typedef enum ns_event_type {
    NS_EV_NONE = 0,
    NS_EV_CONNECTED,  /* tcp_connect() finished: connection established          */
    NS_EV_ACCEPT,     /* listener got a new connection: handle=new, listener=lst */
    NS_EV_DATA,       /* new bytes can be read with tcp_recv() (len = available) */
    NS_EV_CLOSED,     /* the peer sent FIN and every byte was delivered (EOF), or
                         the connection ended gracefully                          */
    NS_EV_RESET,      /* connection reset by the peer (RST received)              */
    NS_EV_ERROR,      /* connection failed: refused, timed out, aborted locally   */
    NS_EV_DNS_DONE,   /* dns_resolve() finished: handle=query, addr=IPv4          */
    NS_EV_DNS_FAIL    /* dns_resolve() failed (NXDOMAIN, timeout, bad answer)     */
} ns_event_type;

typedef struct ns_event {
    int type;          /* ns_event_type */
    int handle;        /* connection / query handle the event is about */
    int listener;      /* NS_EV_ACCEPT: handle of the listener, else -1 */
    size_t len;        /* NS_EV_DATA: bytes available */
    uint32_t addr;     /* NS_EV_DNS_DONE: resolved address */
} ns_event;

typedef struct ns_ops {
    const char *name;     /* stack name for reports */
    unsigned abi_version; /* must be NS_ABI_VERSION */

    /* ---- required ---- */
    void *(*create)(const ns_config *cfg);               /* NULL = failure */
    void (*destroy)(void *s);
    int (*rx_frame)(void *s, const uint8_t *frame, size_t len); /* 0 = consumed (also when dropped) */
    /* Fetch the next frame the stack wants to send.  Copy at most cap bytes
       into buf, set *len, return 1.  Return 0 when nothing is pending. */
    int (*tx_frame)(void *s, uint8_t *buf, size_t cap, size_t *len);
    void (*tick)(void *s, uint32_t ms); /* virtual time passed; ms >= 1 */

    /* ---- optional ---- */
    int (*udp_open)(void *s, uint16_t port); /* port 0 = ephemeral */
    int (*udp_sendto)(void *s, int h, uint32_t ip, uint16_t port, const uint8_t *d, size_t n);
    int (*udp_recv)(void *s, int h, uint8_t *buf, size_t cap, uint32_t *ip, uint16_t *port);
                                             /* length >= 0, NS_NODATA = nothing queued */
    int (*tcp_listen)(void *s, uint16_t port);
    int (*tcp_connect)(void *s, uint32_t ip, uint16_t port);
    int (*tcp_send)(void *s, int h, const uint8_t *d, size_t n); /* bytes accepted (may be < n) */
    int (*tcp_recv)(void *s, int h, uint8_t *buf, size_t cap);   /* bytes read, 0 = none now */
    int (*tcp_close)(void *s, int h);   /* orderly: send FIN after queued data */
    int (*tcp_abort)(void *s, int h);   /* send RST, drop state */
    int (*poll_event)(void *s, ns_event *ev); /* 1 = event stored, 0 = none */
    int (*dns_resolve)(void *s, const char *name); /* query handle, answer comes as event */
    size_t (*memory_in_use)(void *s);   /* bytes currently allocated by the stack */
    uint32_t (*get_ip)(void *s);        /* current IPv4 address, 0 = none (DHCP tests) */
} ns_ops;

/* The one symbol a plug-in must export. */
const ns_ops *ns_plugin_ops(void);

#endif
