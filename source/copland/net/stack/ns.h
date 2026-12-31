/*
 * ns.h -- NetStack: lwIP (NO_SYS=1) behind two entry points, ns_submit() and ns_poll().
 *
 * DRAFT (see ns_abi.h).  Freestanding C99, MSVC-clean.  This header does not include lwIP: the lwIP
 * pointers inside are void *.
 *
 * Threading: ONE thread owns every ns_* call (lwIP is not thread safe).  A transport that has several
 * threads must queue messages to that thread.
 * One instance per process: lwIP keeps process-global state, ns_create refuses a second live instance.
 * No allocation: the table, rings and queues live in the caller-provided `ns_t`; lwIP uses its own pools
 * and heap.
 */
#ifndef NS_H
#define NS_H

#include <stddef.h>
#include <stdint.h>

#include "ns_abi.h"
#include "ns_net.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef NS_MAX_HANDLES
#define NS_MAX_HANDLES      32u     /* table size; build-time, must be < 65535 */
#endif
#ifndef NS_RX_SLABS
#define NS_RX_SLABS         8u      /* receive rings, one per connected pcb: must be >= MEMP_NUM_TCP_PCB */
#endif
#ifndef NS_RX_RING
#define NS_RX_RING          5840u   /* bytes per receive ring: must be >= TCP_WND (checked in ns_tcp.c). lwIP can hand over a coalesced chain of up
                                       to TCP_WND bytes in ONE callback and cannot be given part of it, so a smaller ring could refuse forever.
                                       Because tcp_recved is only called on CONSUME, queued + delivered-but-unconsumed bytes never exceed TCP_WND,
                                       so a ring of TCP_WND always has room. It is also the cap of data queued on a PENDING connection
                                       (the design said 4 KB; rounded up to the ring for this reason). */
#endif
#ifndef NS_UDP_DGRAMS
#define NS_UDP_DGRAMS       8u      /* shared pool of queued received datagrams */
#endif
#define NS_UDP_PER_HANDLE   2u      /* queued datagrams per UDP handle */
#define NS_EVQ              32u     /* synchronous-reply event queue (headers only) */
#define NS_MAX_PENDING      2u      /* pending (not yet accepted) connections per listener */
#define NS_PENDING_TIMEOUT_MS 10000u
#define NS_MAX_INFLIGHT     2u
#ifndef NS_LOOP_BUDGET
#define NS_LOOP_BUDGET      64u     /* loopback packets delivered per half of one ns_poll drive (see loop_poll in ns_core.c) */
#endif      /* data events delivered but not yet consumed, per handle */

/* handle states (a handle slot is FREE or in exactly one of these) */
enum {
    NS_S_FREE = 0,
    NS_S_IDLE,          /* opened, no pcb yet */
    NS_S_BOUND,
    NS_S_LISTENING,
    NS_S_PENDING,       /* accepted by lwIP, not yet by the module (no data event before ACCEPT) */
    NS_S_CONNECTING,
    NS_S_ESTABLISHED,
    NS_S_HALF_CLOSED_TX,/* we sent FIN */
    NS_S_HALF_CLOSED_RX,/* peer's FIN delivered (ORDREL_IND) */
    NS_S_CLOSING,       /* both directions finished; waiting for CLOSE */
    NS_S_DEAD,          /* pcb gone (reset, timeout, abort); waiting for CLOSE */
    NS_S_COUNT
};

typedef struct ns_handle {
    uint8_t  state;
    uint8_t  kind;
    uint16_t gen;
    uint32_t owner;
    void    *pcb;              /* struct tcp_pcb * / tcp_pcb_listen * / udp_pcb * */
    uint16_t evf;              /* pending asynchronous events (NS_EVF_*) */
    uint16_t listener;         /* PENDING / cancelled: index of the listener */
    uint8_t  slab;             /* receive ring index or 0xFF */
    uint8_t  fin_rcvd, ordrel_sent, disc_sent, tx_shut;
    uint8_t  ev_n;             /* data events in flight (0..NS_MAX_INFLIGHT) */
    uint8_t  conn_ind_sent;    /* PENDING: CONN_IND delivered */
    uint8_t  reason;           /* DISCONNECTED / CONN_CANCEL reason (NS_E_*, 0 = graceful) */
    uint16_t rx_off, rx_len;   /* ring: read offset, queued bytes */
    uint16_t pend_cnt;         /* listener: PENDING/cancelled children */
    uint32_t seq;              /* listener: last connection seq; PENDING: its seq */
    uint32_t t_pend;           /* PENDING: creation time (ms) */
    uint32_t rx_delivered, rx_consumed;   /* cumulative bytes delivered in events / consumed by the module */
    uint32_t ev_end[NS_MAX_INFLIGHT];     /* cumulative end offset of each in-flight data event */
    uint32_t data_events;      /* data events delivered so far */
    uint32_t tx_granted, tx_used;         /* cumulative TX credit granted / bytes accepted from the module */
    uint32_t credit_sent;      /* tx_granted value last reported */
    uint32_t peer_ip;          /* CONNECTED event data, saved when the connection is made (the pcb may be released before the event is read) */
    uint16_t peer_port, local_port;
} ns_handle;

typedef struct ns_dgram {
    uint8_t  used;
    uint16_t owner_h;          /* handle index */
    uint16_t len;
    uint16_t port;
    uint32_t ip;
    uint32_t order;
    uint8_t  data[NS_MAX_PAYLOAD];
} ns_dgram;

typedef struct ns_stats {
    uint32_t submitted;        /* ns_submit calls */
    uint32_t dispatched;       /* requests that passed every check and reached a handler (the only ones that may call lwIP) */
    uint32_t bad_len, bad_abi, bad_epoch, bad_type, bad_handle, bad_gen, bad_owner, bad_state, bad_arg;
    uint32_t no_credit, quota_hits, again, handler_err;   /* handler_err: argument errors found inside a handler (after dispatch) */
    uint32_t events_out, data_events_out;
    uint32_t ring_refusals;    /* recv callback answered ERR_MEM (ring full) */
    uint32_t pending_timeouts, pending_drops;
    uint32_t udp_drops;
    uint32_t write_mem;        /* tcp_write failed with ERR_MEM */
    uint32_t loop_budget_hits; /* a drive used its whole loopback budget (queue not empty) */
    /* Ethernet side (step D) */
    uint32_t frames_in, frames_in_bad, frames_in_drop, frames_in_foreign, frames_in_nobuf;   /* drop: interface down / suspended; foreign: not for our MAC / bad source MAC */
    uint32_t frames_out, frames_out_drop, frames_out_nolink;                              /* drop: queue full; nolink: link down or suspended */
    uint32_t netev_drops, net_dispatched, net_rejected;
    uint32_t martian_src;                  /* IPv4 packets for our address from an impossible source address, dropped by the input hook */
    uint32_t dns_queries, dns_ok, dns_fail, dns_weak_seed, dns_filtered, ping_sent, ping_ok, ping_timeouts, ping_badsum;
} ns_stats;

typedef void (*ns_idle_fn)(void *ctx, uint32_t ms);

typedef struct ns {
    uint32_t     magic;
    uint16_t     epoch;
    uint8_t      running;      /* 1 after ns_create, 0 after STOP processed */
    uint8_t      stopped;
    ns_handle    h[NS_MAX_HANDLES + 1u];     /* index 0 unused */
    uint8_t      slab_used[NS_RX_SLABS];
    uint8_t      slab[NS_RX_SLABS][NS_RX_RING];
    ns_dgram     dg[NS_UDP_DGRAMS];
    uint32_t     dg_order;
    ns_hdr       evq[NS_EVQ];
    uint32_t     evq_head, evq_n;
    uint32_t     rr;           /* round-robin scan position */
    uint8_t      scratch[NS_MAX_PAYLOAD];    /* the single copy of an incoming payload */
    ns_net       net;
    ns_idle_fn   idle;
    void        *idle_ctx;
    ns_stats     st;
} ns_t;

/* ns_create: initialise (and on first use lwip_init + loop interface).  0 or -NS_E_x.
 * Fails with -NS_E_AGAIN (name: busy) if another instance is live, -NS_E_INVAL if `epoch` equals the epoch of the previous instance. */
int  ns_create(ns_t *ns, uint16_t epoch);
/* ns_destroy: abort/close everything of this instance and drain lwIP's pcb lists and the loop queue, so the
 * lwIP pools return to their state after the first ns_create.  The instance may then be re-created with a new epoch. */
void ns_destroy(ns_t *ns);

/* ns_submit: one request (header + payload, `len` bytes in all).  Returns 0 = accepted (a reply or ERROR event may
 * follow), or -NS_E_x: -NS_E_AGAIN = event queue full, nothing consumed; others = rejected (counted; an ERROR event
 * is queued when a handle or type is to blame, none for a wrong epoch / abi / length). */
int  ns_submit(ns_t *ns, const ns_msg *m, size_t len);
/* 1 = a static address with these numbers would be accepted by NS_REQ_SET_ADDR (ip/mask/gateway/dns). Pure function, no instance needed. */
int  ns_addr_valid(uint32_t ip, uint32_t mask, uint32_t gw, uint32_t dns0, uint32_t dns1);

/* ns_poll: runs lwIP (loop queue, timers), then delivers at most ONE event into *out.  Returns 0 with an event, or
 * 1 = none after waiting `timeout_ms` of stack time (the idle hook is asked to wait; without a hook no waiting). */
int  ns_poll(ns_t *ns, ns_event *out, uint32_t timeout_ms);

/* The idle hook is asked to wait up to `ms` (the time to the next lwIP timer or the rest of the timeout).  Real use:
 * ReceiveMessageSync(timeout) on the transport; host tests: advance the fake clock. */
void ns_set_idle_hook(ns_t *ns, ns_idle_fn fn, void *ctx);

/* Consistency check of the handle table, rings, queues, quota counts and the lwIP back-pointers.  0 = consistent,
 * else a number identifying the first violated invariant (see ns_handles.c). */
int  ns_check(const ns_t *ns);

/* handles of `owner` currently in use (any state but FREE) of `kind` (0 = both) */
unsigned ns_owner_count(const ns_t *ns, uint32_t owner, unsigned kind);

#ifdef __cplusplus
}
#endif
#endif /* NS_H */
