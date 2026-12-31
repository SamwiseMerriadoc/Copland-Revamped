/*
 * tpi.h -- TPI mapping layer: Open Transport STREAMS primitives (T_*_REQ / T_*_IND in M_PROTO / M_PCPROTO + M_DATA)
 *          <-> NetStack requests and events (source/copland/net/stack/ns_abi.h).
 *
 *  *** DRAFT ***  See README.md in this directory for what is verified, what is a hypothesis and what is not done.
 *
 * A module-side library with NO OS dependence and NO allocation of its own: the module supplies the allocator (tpi_mem), the way
 * to submit a request to the NetStack, and the way to put a message upstream (tpi_env).  Freestanding C99, MSVC-clean.
 *
 * Threading: ONE thread calls everything here (the module's deferred task, SHIM_DESIGN section 1 rule 3).  Nothing is re-entrant.
 *
 * How the module uses it
 *   - one tpi_hub per module instance, one tpi_ep per stream (the structures are plain data: embed them in the stream's private data);
 *   - open():      tpi_ep_open(hub, ep, NS_KIND_TCP|UDP, owner, user)       (the stream starts in TS_UNBND)
 *   - write put/service procedure:  r = tpi_wput(ep, mp);   TPI_DONE = the message is consumed;  TPI_RETRY = NOT consumed, nothing
 *     changed: put it back at the head of the write queue and wait for env->wake(ep) (credit, NetStack answer, ...) or, for
 *     ep->retry_why == TPI_WHY_MEM, for the module's own bufcall;  (this is the canput/flow-control semantic: data requests wait
 *     for TX credit and are consumed in pieces, the message keeps its unsent rest);
 *   - after every ns_poll() event:  tpi_event(hub, &ev)  (TPI_RETRY = out of memory: keep the event and call again later);
 *     then tpi_rsrv(ep) for the endpoints whose upstream may take messages, and tpi_hub_run(hub) (retries NetStack submissions
 *     that found its event queue full);
 *   - read service procedure: tpi_rsrv(ep) delivers queued indications while env->up_canput says yes, and sends CONSUME for the
 *     data it delivered (CONSUME after delivery);
 *   - close():     tpi_ep_close(ep);
 *   - NetStack restart (new epoch): tpi_hub_ns_restart(hub, new_epoch) BEFORE the new NetStack is used.
 */
#ifndef TPI_H
#define TPI_H

#include <stddef.h>
#include <stdint.h>

#include "ns_abi.h"
#include "tpi_msg.h"
#include "tpi_prim.h"
#include "tpi_opt.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TPI_MAX_EPS     64u     /* endpoints per hub (build-time) */
#define TPI_MAX_PEND    2u      /* outstanding T_CONN_IND per listener = NS_MAX_PENDING */
#define TPI_RXQ         16u     /* queued indications per endpoint (the NetStack's windows keep it far below this) */
#define TPI_MAX_CTL     256u    /* largest control part accepted (primitive + address + options) */
#define TPI_CLOSEQ      32u     /* NetStack CLOSE requests that found the event queue full */
#define TPI_ORPHANS     16u     /* OPEN requests of endpoints closed before OPENED arrived */

/* return of tpi_wput / tpi_event */
#define TPI_DONE        0
#define TPI_RETRY       1

/* why TPI_RETRY (ep->retry_why) */
#define TPI_WHY_NONE    0
#define TPI_WHY_CREDIT  1      /* no TX credit: wake comes with SEND_CREDIT */
#define TPI_WHY_NSBUSY  2      /* the NetStack handle is not ready (OPENED / BOUND pending) or its event queue is full: wake comes with the next event / tpi_hub_run */
#define TPI_WHY_MEM     3      /* the module's allocator returned NULL */

/* errors of tpi_ep_open (negative) */
#define TPI_E_INVAL     1
#define TPI_E_NOMEM     2
#define TPI_E_NOSPACE   3

struct tpi_ep;
struct tpi_hub;

typedef struct tpi_env {
    tpi_mem  mem;
    /* submit a request: the NetStack's ns_submit() (0 or -NS_E_x); `len` = 40 + payload bytes */
    int      (*ns_submit)(void *ctx, const ns_msg *m, size_t len);
    /* canput on the stream's read queue: nonzero if one more message can be put upstream; NULL = always */
    int      (*up_canput)(void *ctx, struct tpi_ep *ep);
    /* putnext on the read queue: takes the message */
    void     (*up_put)(void *ctx, struct tpi_ep *ep, tpi_mblk *mp);
    /* T_CONN_RES.ACCEPTOR_id -> endpoint (in the real module the id is the address of the accepting stream's read queue); NULL if unknown */
    struct tpi_ep *(*resolve)(void *ctx, uint32_t acceptor_id);
    /* the write side may make progress (credit arrived, handle ready, ...): qenable the write queue.  May be NULL. */
    void     (*wake)(void *ctx, struct tpi_ep *ep);
    /* M_FLUSH with FLUSHW: the module flushes its write queue.  May be NULL. */
    void     (*flush_write)(void *ctx, struct tpi_ep *ep);
    void    *ctx;
    /* 1 when the NetStack can apply options (NS_REQ_OPTION_SET): NOT the case in ABI draft 1; options are then stored and answered
     * but have no effect on the stack (README.md lists which). */
    uint8_t  ns_applies_options;
} tpi_env;

typedef struct tpi_rxent {
    uint8_t   data;         /* a T_DATA_IND / T_UNITDATA_IND (the only entries M_FLUSH drops) */
    tpi_mblk *mp;           /* the upstream message (control block, data blocks chained) */
    uint32_t  consume_to;   /* cumulative RX offset after this message when it carries NetStack data (CONSUME after delivery), else 0 */
} tpi_rxent;

typedef struct tpi_pend {
    uint8_t  used;
    uint32_t seq;           /* NetStack connection sequence (= TPI SEQ_number) */
    uint32_t ip, port;      /* peer */
} tpi_pend;

typedef struct tpi_ep {
    struct tpi_hub *hub;
    void      *user;        /* the module's own pointer, never touched */
    uint32_t   owner;
    uint8_t    kind;        /* NS_KIND_TCP / NS_KIND_UDP */
    uint8_t    used, dead, stale;
    uint8_t    state;       /* TS_* */
    uint8_t    nss;         /* NetStack handle state, TPI_NSS_* in tpi.c */
    uint8_t    retry_why;
    uint8_t    crossing;    /* a provider disconnect indication is in flight: data / orderly release requests are discarded */
    uint8_t    listening;
    uint8_t    conind;      /* CONIND_number granted */
    uint8_t    consumable;  /* the NetStack handle is in a state that accepts CONSUME */
    uint8_t    bound_seen;
    uint8_t    eng_blocked; /* the plan engine found the NetStack event queue full: tpi_hub_run continues it */
    uint8_t    ph, after;   /* plan engine phase and what to do when the plan is done */
    uint16_t   plan;
    uint8_t    owed;        /* a notification owed after a failed allocation (restart) */
    uint32_t   open_seq;
    uint32_t   h, old_h;                  /* NetStack handle; the one to close/disconnect/accept on */
    uint16_t   gen, old_gen;
    uint32_t   want_ip, want_port;        /* address asked for (and re-bound to after a connection ends) */
    uint32_t   req_port;                  /* port of the last T_BIND_REQ (0 = ephemeral: the re-bind after a connection asks for any port again) */
    uint32_t   lip, lport;                /* address actually bound */
    uint32_t   peer_ip, peer_port;
    uint32_t   acc_seq;                   /* connection being accepted by the plan engine (accept on the listening endpoint itself) */
    uint32_t   tx_granted, tx_used;
    uint32_t   rx_total, consumed, consume_want;
    uint32_t   pend_ev_err;               /* unused, reserved */
    tpi_optvals opt;
    tpi_pend   pend[TPI_MAX_PEND];
    unsigned   npend;
    tpi_rxent  rxq[TPI_RXQ];
    unsigned   rx_head, rx_n;
    tpi_mblk  *pre;                       /* preallocated acknowledgement for an asynchronous completion */
    uint32_t   n_in, n_up;                /* primitives received / messages put upstream */
} tpi_ep;

typedef struct tpi_stats {
    uint32_t prims_in, acks_ok, acks_err, fatal, retries_credit, retries_nsbusy, retries_mem;
    uint32_t ns_requests, ns_failed, ns_again;
    uint32_t ev_in, ev_stale, ev_unknown, ev_bad, ev_shadow_err, orphans_closed, close_lost, crossing_drops, rxq_overflow;
    uint32_t pc_unexpected, unknown_type, data_bytes_in, data_bytes_out, restarts, malformed, abort_flushes;
} tpi_stats;

typedef struct tpi_hub {
    tpi_env    env;
    uint16_t   epoch;
    uint32_t   seq;
    tpi_ep    *eps[TPI_MAX_EPS];
    struct { uint8_t used; uint32_t h, owner; uint16_t gen; } closeq[TPI_CLOSEQ];
    struct { uint8_t used; uint32_t seq, owner; } orph[TPI_ORPHANS];
    tpi_stats  st;
    ns_msg     msg;          /* the one request being built (one thread) */
} tpi_hub;

void tpi_hub_init(tpi_hub *hub, const tpi_env *env, uint16_t epoch);

/* open an endpoint: submits NS OPEN.  0, or -TPI_E_x.  The stream is usable at once; primitives that need the NetStack handle
 * get TPI_RETRY until OPENED arrives. */
int  tpi_ep_open(tpi_hub *hub, tpi_ep *ep, uint8_t kind, uint32_t owner, void *user);
/* close: releases the NetStack handle (CLOSE, or when OPEN is still unanswered: remembered and closed on OPENED), frees every queued
 * message.  The tpi_ep may be freed afterwards. */
void tpi_ep_close(tpi_ep *ep);

/* a message from the write queue.  TPI_DONE = consumed.  TPI_RETRY = not consumed (see ep->retry_why); the message may have been
 * trimmed (the sent part of a T_DATA_REQ is gone). */
int  tpi_wput(tpi_ep *ep, tpi_mblk *mp);

/* an event from ns_poll().  TPI_DONE = consumed (also: dropped as stale / unknown, counted).  TPI_RETRY = out of memory, not consumed. */
int  tpi_event(tpi_hub *hub, const ns_msg *ev);

/* deliver queued indications upstream while env->up_canput allows, then CONSUME what was delivered */
void tpi_rsrv(tpi_ep *ep);
/* retry what found the NetStack queue full (plan engines, CONSUME, CLOSE, owed notifications); call after every ns_poll() batch */
void tpi_hub_run(tpi_hub *hub);

/* the NetStack was restarted with `new_epoch`: every endpoint loses its handle (T_DISCON_IND / M_ERROR upstream) and refuses requests */
void tpi_hub_ns_restart(tpi_hub *hub, uint16_t new_epoch);

/* consistency check of one endpoint; 0 = ok, else the number of the first violated invariant (tpi.c) */
int  tpi_ep_check(const tpi_ep *ep);
/* consistency of the hub: registry, queues; 0 = ok */
int  tpi_hub_check(const tpi_hub *hub);

/* names for tests and logs */
const char *tpi_prim_name(int prim);
const char *tpi_state_name(int state);

#ifdef __cplusplus
}
#endif
#endif /* TPI_H */
