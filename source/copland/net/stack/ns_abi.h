/*
 * ns_abi.h -- NetStack message ABI between a module (client of the stack) and the stack.
 *
 *  *** DRAFT *** (ABI_VERSION 0x0001, "draft 1").  The kernel probes P1..P8 (design note SHIM_DESIGN
 *  section 9) are not all in; nothing here is frozen.  What is DRAFT: every number, the field use of a0..a3,
 *  the payload limit, the reserved ranges, the error values.  What is not expected to change: the shape
 *  (fixed 40-byte header + optional payload, no pointers), the epoch/generation rules, the credit rules.
 *
 * Rules
 *  - Freestanding C99, MSVC-clean: fixed-width integers, no bitfields, no pointers, no unions, no packing
 *    pragmas.  Every field is naturally aligned, so the layout is the same on the big-endian PowerPC target
 *    and on a little-endian host.
 *  - Byte order: every field is in the NATIVE byte order of the machine that runs both ends.  Sender and
 *    receiver of a message are always on the same machine (module and stack in one Mac), so nothing is
 *    swapped.  Payload bytes are opaque.  IPv4 addresses are 32-bit numbers in HOST order with the first
 *    octet in the most significant byte (127.0.0.1 = 0x7F000001); ports are plain 16-bit numbers.
 *    A message is NOT a wire format; do not send it between machines.
 *  - Limits: header 40 bytes; payload at most NS_MAX_PAYLOAD (1460) bytes, so a SEND/DATA message is at most
 *    1500 bytes.  The 256-byte limit of kernel "buffered" async messages (SHIM_DESIGN section 2) applies only to
 *    CONTROL messages (header only, 40 bytes, always well under 256); payload-carrying messages must use the
 *    unbuffered path or a transport that copies them.
 *  - Epoch: every message and every handle carries a 16-bit epoch (ns_create's argument).  The stack drops a
 *    message of another epoch without reading further and counts it.  The module drops events likewise.
 *  - Handles: `handle` is a table index (1..NS_MAX_HANDLES, 0 invalid) and `gen` a 16-bit generation that
 *    changes every time the slot is reused, so a stale handle never matches a new endpoint.  `owner` is a
 *    module-chosen 32-bit id of the client (one per OT stream owner); a handle can only be used with the owner
 *    that opened it.
 *  - Credits: TX credit is cumulative (SEND_CREDIT.a0 = bytes ever granted since CONNECTED; the module may
 *    have sent at most that much in total); RX consumption is cumulative (CONSUME.a0 = bytes the module has
 *    finished with since CONNECTED).  Cumulative counters make a lost or repeated wake-up harmless.
 *
 * Field use (a0..a3 are unused = 0 unless listed; len = payload bytes that follow the header)
 *  requests (module -> stack)                       reply / effect
 *   OPEN        a0 = kind (NS_KIND_*)                OPENED(handle, gen)
 *   BIND        a0 = ip, a1 = port (0 = any), a2 = flags (NS_BIND_REUSE: SO_REUSEADDR, TCP only)   BOUND(a0 = ip, a1 = port actually bound)
 *   LISTEN      a0 = backlog (clamped 1..2)          LISTENING
 *   CONNECT     a0 = ip, a1 = port                   CONNECTED later, or DISCONNECTED(reason)
 *   ACCEPT      handle = listener, seq = connection seq from CONN_IND, a0 = response handle, a1 = its gen
 *                                                    CONNECTED on the response handle
 *   REJECT      handle = listener, seq               (the connection is reset)
 *   SEND        len = bytes                          (SEND_CREDIT later); at most granted-used bytes
 *   SEND_TO     a0 = ip, a1 = port, len = bytes      (UDP; no credit)
 *   SHUTDOWN_TX                                      (FIN after queued data)
 *   DISCONNECT                                       abort (RST); DISCONNECTED(NS_E_CONNABORTED), handle back to IDLE
 *   CLOSE                                            none; the handle is gone (graceful FIN for TCP if possible)
 *   CONSUME     a0 = cumulative bytes consumed       (opens the receive window)
 *   GET_ADDRS                                        ADDRS(a0 = local ip, a1 = local port, a2 = remote ip, a3 = remote port)
 *   STOP        a0 = grace ms (ignored by the host library)   STOPPED
 *  network requests (step D, no handle; see the defines): IFACE_SET/UP/DOWN/GET, SET_ADDR, LINK, FRAME_IN, DNS_QUERY, PING, SUSPEND, RESUME
 *  events (stack -> module)
 *   OPENED      handle, gen
 *   BOUND       a0 = ip, a1 = port
 *   LISTENING
 *   CONNECTED   a0 = remote ip, a1 = remote port, a2 = local port; counters restart at 0; SEND_CREDIT follows
 *   CONN_IND    handle = listener, seq = connection seq, a0 = pending handle, a1 = its gen, a2 = remote ip, a3 = remote port
 *   DATA_IND    a0 = cumulative offset of the first byte, len = bytes (<= NS_MAX_PAYLOAD)
 *   DATA_FROM   a0 = peer ip, a1 = peer port, a2 = cumulative offset, len = bytes (UDP datagram)
 *   ORDREL_IND  a0 = number of data events delivered before it (peer sent FIN, all data already delivered)
 *   SEND_CREDIT a0 = cumulative bytes granted
 *   DISCONNECTED a0 = reason (0 = graceful: both directions done, else NS_E_*), a1 = data events delivered
 *   ERROR       a0 = NS_E_*, a1 = type of the failed request, a2 = detail (accepted bytes for SEND)
 *   STOPPED
 *   ADDRS       see GET_ADDRS
 *   CONN_CANCEL handle = listener, seq, a0 = reason: a connection already announced by CONN_IND is gone
 *               (peer reset, 10 s timeout, listener closed)
 *   network events (step D): FRAME_OUT, IFACE_EVENT, DNS_RESULT, PING_RESULT (see the defines)
 *  Message size: an ns_msg now has a payload array of 1516 bytes (an Ethernet frame is 1514); data messages (SEND, SEND_TO, DATA_*) are
 *  still limited to NS_MAX_PAYLOAD (1460). Only FRAME_IN / FRAME_OUT carry up to NS_MAX_FRAME.
 */
#ifndef NS_ABI_H
#define NS_ABI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NS_ABI_VERSION      0x0001u
#define NS_ABI_IS_DRAFT     1

#define NS_MAX_PAYLOAD      1460u   /* data messages (SEND, SEND_TO, DATA_IND, DATA_FROM) */
#define NS_MAX_FRAME        1514u   /* an Ethernet frame without FCS (FRAME_IN / FRAME_OUT): 14 + 1500 */
#define NS_MIN_FRAME        14u
#define NS_MSG_PAYLOAD_BYTES 1516u  /* payload array of ns_msg: NS_MAX_FRAME rounded up to 4 so the struct has no padding */
#define NS_HDR_BYTES        40u
#define NS_MAX_CONTROL      256u   /* control messages (no payload) are NS_HDR_BYTES, far below this */

/* C99-safe static assert (negative array size on failure; works in MSVC C mode too) */
#define NS_STATIC_ASSERT(name, cond) typedef char ns_static_assert_##name[(cond) ? 1 : -1]

/* ---- endpoint kinds ---- */
#define NS_KIND_TCP         1u
#define NS_KIND_UDP         2u

/* ---- request types (module -> stack) ---- */
#define NS_REQ_OPEN         1u
#define NS_REQ_BIND         2u
#define NS_BIND_REUSE       1u    /* BIND a2 bit 0: BSD SO_REUSEADDR (lwIP SOF_REUSEADDR): a port that only a TIME_WAIT connection holds may be bound again */
#define NS_REQ_LISTEN       3u
#define NS_REQ_CONNECT      4u
#define NS_REQ_ACCEPT       5u
#define NS_REQ_REJECT       6u
#define NS_REQ_SEND         7u
#define NS_REQ_SEND_TO      8u
#define NS_REQ_SHUTDOWN_TX  9u
#define NS_REQ_DISCONNECT   10u
#define NS_REQ_CLOSE        11u
#define NS_REQ_CONSUME      12u
#define NS_REQ_GET_ADDRS    13u
#define NS_REQ_STOP         14u
#define NS_REQ_LAST_HANDLE  14u   /* requests 1..14 address an endpoint handle */
/* reserved, NOT implemented: answered with ERROR(NS_E_NOSYS) */
#define NS_REQ_OPTION_SET   16u
#define NS_REQ_OPTION_GET   17u
/* network-interface requests (step D). They carry no endpoint handle (handle field ignored, owner free). */
#define NS_REQ_IFACE_GET    18u   /* -> IFACE_EVENT(ADDRS) with an ns_ifinfo payload */
#define NS_REQ_IFACE_SET    19u   /* payload = 6 bytes MAC + 0..63 bytes host name; only while the interface is down */
#define NS_REQ_DNS_QUERY    20u   /* payload = name (1..255 bytes, no NUL) -> DNS_RESULT */
#define NS_REQ_SUSPEND      21u   /* stop timers and frame output, keep all state */
#define NS_REQ_RESUME       22u   /* a0 = seconds slept */
#define NS_REQ_FRAME_IN     23u   /* module -> stack: one received Ethernet frame (payload 14..1514 bytes) */
#define NS_REQ_IFACE_UP     24u   /* a0 = flags (NS_IF_DHCP) */
#define NS_REQ_IFACE_DOWN   25u   /* a0 = 1: send DHCPRELEASE if a lease is held */
#define NS_REQ_SET_ADDR     26u   /* a0 ip, a1 mask, a2 gateway, a3 dns server 0; optional payload u32 dns server 1; all zero = back to DHCP */
#define NS_REQ_LINK         27u   /* a0 = 1 link up / 0 link down, as seen by the driver */
#define NS_REQ_PING         28u   /* a0 = destination ip, a1 = payload bytes (0..1400), a2 = timeout ms (0 = 3000) -> PING_RESULT */
/* 29 was a connection-log request (removed; removed 2026-12-25 by owner decision: the product keeps no log). The number stays unused. */
#define NS_REQ_LAST_NET     28u
#define NS_REQ_RESERVED_MAX 63u

#define NS_IF_DHCP          0x0001u   /* IFACE_UP flag: configure by DHCP */

/* ---- event types (stack -> module) ---- */
#define NS_EV_OPENED        0x81u
#define NS_EV_BOUND         0x82u
#define NS_EV_LISTENING     0x83u
#define NS_EV_CONNECTED     0x84u
#define NS_EV_CONN_IND      0x85u
#define NS_EV_DATA_IND      0x86u
#define NS_EV_DATA_FROM     0x87u
#define NS_EV_ORDREL_IND    0x88u
#define NS_EV_SEND_CREDIT   0x89u
#define NS_EV_DISCONNECTED  0x8Au
#define NS_EV_ERROR         0x8Bu
#define NS_EV_STOPPED       0x8Cu
#define NS_EV_ADDRS         0x8Du
#define NS_EV_CONN_CANCEL   0x8Eu
/* reserved, NOT implemented now */
/* network events (step D) */
#define NS_EV_DNS_RESULT    0x90u   /* seq = DNS_QUERY seq, a0 = error (0 = ok), a1 = number of addresses (0..4); payload = a1 host-order u32 addresses */
#define NS_EV_IFACE_EVENT   0x91u   /* a0 = NS_IFE_* kind, see below; handle = 0 */
#define NS_EV_FRAME_OUT     0x92u   /* payload = one Ethernet frame to transmit; a0 = frames queued so far, a1 = frames dropped so far (queue full) */
#define NS_EV_PING_RESULT   0x93u   /* seq = PING seq, a0 = error (0 = reply received), a1 = round trip ms, a2 = ICMP sequence number, a3 = reply payload bytes */

/* IFACE_EVENT kinds */
#define NS_IFE_LINK         1u      /* a1 = link up, a2 = interface administratively up */
#define NS_IFE_DHCP         2u      /* a1 = NS_DHCP_* state, a2 = address held (0 = none), a3 = lease length in seconds */
#define NS_IFE_ADDRS        3u      /* a1 = ip, a2 = mask, a3 = gateway; payload = ns_ifinfo (also the answer to IFACE_GET, seq echoed) */
#define NS_IFE_SUSPENDED    4u
#define NS_IFE_RESUMED      5u      /* a1 = seconds slept as told by RESUME */

/* DHCP states reported (the values of lwIP 2.2.1 dhcp_state_enum_t, checked at compile time in ns_dhcp.c) */
#define NS_DHCP_OFF         0u
#define NS_DHCP_REQUESTING  1u
#define NS_DHCP_INIT        2u
#define NS_DHCP_REBOOTING   3u
#define NS_DHCP_REBINDING   4u
#define NS_DHCP_RENEWING    5u
#define NS_DHCP_SELECTING   6u
#define NS_DHCP_INFORMING   7u
#define NS_DHCP_CHECKING    8u   /* address-conflict probes (ACD) before binding */
#define NS_DHCP_BOUND       10u
#define NS_DHCP_BACKING_OFF 12u  /* after DHCPDECLINE (conflict found) or NAK: waiting before a new DISCOVER */

/* ---- error / reason numbers ("errno-like": the values of Linux errno, chosen for readability; the module
 *      maps them to TPI/OT errors).  Returned by ns_submit as -NS_E_x and carried in ERROR / DISCONNECTED. ---- */
#define NS_E_OK             0
#define NS_E_BADF           9     /* stale or unknown handle, wrong generation */
#define NS_E_AGAIN          11    /* event queue full: message NOT consumed, poll and retry */
#define NS_E_NOMEM          12    /* no handle / pcb / slab / datagram slot */
#define NS_E_ACCES          13    /* wrong owner */
#define NS_E_INVAL          22    /* malformed message, bad field */
#define NS_E_NOSYS          38    /* reserved or unknown type */
#define NS_E_PROTO          71    /* message not legal in the handle's state (TPI TOUTSTATE) */
#define NS_E_MSGSIZE        90
#define NS_E_NETDOWN        100   /* the stack is stopped */
#define NS_E_NETUNREACH     101
#define NS_E_CONNABORTED    103   /* local DISCONNECT, or abort by the stack */
#define NS_E_CONNRESET      104
#define NS_E_NOBUFS         105   /* no TX credit / lwIP out of buffers: nothing was consumed */
#define NS_E_NOTCONN        107
#define NS_E_TIMEDOUT       110
#define NS_E_CONNREFUSED    111
#define NS_E_ADDRINUSE      98
#define NS_E_STALE          116   /* message of another epoch (dropped silently, only the return value says so) */
#define NS_E_DQUOT          122   /* owner quota exceeded */
#define NS_E_DNS_NOSERVER   150   /* DNS_RESULT: no DNS server configured */
#define NS_E_DNS_FAILED     151   /* DNS_RESULT: no answer, or the server said no (lwIP does not tell which) */

/* ---- the message ---- */
typedef struct ns_hdr {
    uint16_t abi;       /* NS_ABI_VERSION */
    uint16_t type;      /* NS_REQ_* / NS_EV_* */
    uint16_t epoch;
    uint16_t gen;       /* generation of `handle` */
    uint32_t handle;    /* table index, 0 = none */
    uint32_t seq;       /* request tag, echoed in the reply; CONN_IND/ACCEPT: connection sequence */
    uint32_t owner;     /* client id; checked against the handle's owner */
    uint32_t a0, a1, a2, a3;
    uint32_t len;       /* payload bytes after the header */
} ns_hdr;

typedef struct ns_msg {
    ns_hdr  h;
    uint8_t payload[NS_MSG_PAYLOAD_BYTES];
} ns_msg;

/* payload of IFACE_EVENT(ADDRS): all fields host order, naturally aligned (36 bytes) */
typedef struct ns_ifinfo {
    uint32_t flags;      /* bit 0 interface up, bit 1 link up, bit 2 DHCP configured, bit 3 address came from DHCP, bit 4 suspended */
    uint32_t ip, mask, gw, dns0, dns1;
    uint32_t lease_s;    /* DHCP lease length, 0 = none */
    uint8_t  mac[6];
    uint16_t mtu;
} ns_ifinfo;
#define NS_IFF_UP    0x01u   /* configured AND holding an address (with DHCP: from BOUND on, not while the address is being probed) */
#define NS_IFF_LINK  0x02u
#define NS_IFF_DHCP  0x04u
#define NS_IFF_LEASE 0x08u
#define NS_IFF_SUSP  0x10u

typedef ns_msg ns_event;

NS_STATIC_ASSERT(hdr_size,   sizeof(ns_hdr) == NS_HDR_BYTES);
NS_STATIC_ASSERT(msg_size,   sizeof(ns_msg) == NS_HDR_BYTES + NS_MSG_PAYLOAD_BYTES);
NS_STATIC_ASSERT(frame_fits, NS_MSG_PAYLOAD_BYTES >= NS_MAX_FRAME);
NS_STATIC_ASSERT(ifinfo_size, sizeof(ns_ifinfo) == 36);
NS_STATIC_ASSERT(u16_size,   sizeof(uint16_t) == 2);
NS_STATIC_ASSERT(u32_size,   sizeof(uint32_t) == 4);
NS_STATIC_ASSERT(ctl_small,  NS_HDR_BYTES <= NS_MAX_CONTROL);
NS_STATIC_ASSERT(hdr_a32,    NS_HDR_BYTES % 4u == 0u);

#ifdef __cplusplus
}
#endif
#endif /* NS_ABI_H */
