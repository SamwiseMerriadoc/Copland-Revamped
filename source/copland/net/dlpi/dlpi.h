/* dlpi.h - the DLPI client of the Copland TCP/IP module as a PURE STATE MACHINE (round 8, slice E1b).
 * No Open Transport call, no mblk, no allocation, no clock, no OS: it turns requests from the module core into DLPI control messages for a driver
 * stream (dlpi_out_next) and turns the messages a driver sends up (dlpi_rx) into events and Ethernet frames for the core (callbacks).
 * One instance = one driver stream = one bound SAP (the module opens two: 0x0800 and 0x0806).
 *
 * EVIDENCE (AGENTS.md rule 2).
 *   V  the primitive NAMES used here are the ones Apple's PCI-driver document uses for the Copland/DLPI driver (assets/reference/apple_developer/
 *      Designing_PCI_Cards_Drivers.txt: DL_INFO_REQ/ACK, DL_BIND_REQ/ACK, DL_SUBS_BIND, DL_UNITDATA_REQ/IND, DL_PHYS_ADDR_REQ/ACK, DL_ENABMULTI_REQ,
 *      DL_PROMISCON_REQ, DL_OK_ACK, DL_ERROR_ACK) and the 7500 driver is the DDK's sample DLPI (ETHERNET_PLAN.md 3.2).
 *   VERIFIED (round 12, net18 c1 + drv_gc disassembly BindTheStream): dl_bind_req_t is {ulong prim; ulong sap; ulong max_conind; ushort service_mode; ushort conn_mgmt; ulong xidtest_flg} = 20 bytes,
 *      NOT the SVR4 24-byte one: the driver wants a HALFWORD 2 at offset 12 or it answers DL_ERROR_ACK(DL_BIND_REQ, DL_UNSUPPORTED 7). Apple's TADEV8022 sends the same 20 bytes (xidtest_flg = 3).
 *   ASSUMPTION  (A1) the primitive NUMBERS, field order and sizes below are the standard DLPI 2.0 ones (SVR4 <sys/dlpi.h>), written from memory: Apple's header
 *      copy used for OTPortRecord (build/sdk_work/disc/CIncludes) has no DLPI structures, and no DDK DLPI header is in the tree. Fields are 32 bit in the
 *      NATIVE byte order of the host (as the TPI words are, tpi_prim.h): big endian on the PowerPC.
 *   ASSUMPTION  (A2) a DLSAP address is 6 bytes MAC followed by a 2-byte SAP (dl_sap_length -2) for Ethernet II binds; DL_UNITDATA_REQ carries the
 *      destination as such an address.
 *   ASSUMPTION  (A3) the sample driver accepts DL_BIND_REQ with dl_sap = the Ethernet type (0x0800, 0x0806) as "Ethernet II" and delivers/sends frames with
 *      DL_UNITDATA_IND/REQ in that mode (ETHERNET_PLAN.md 3.2: DIX is a first-class packet type; U2/U10 open).
 *   ASSUMPTION  (A4) "link lost" is reported to the module by something outside DLPI (M_HANGUP/M_ERROR or a driver event); the core calls dlpi_link_event().
 *   ASSUMPTION  (A5) DL_ENABMULTI_REQ is legal in DL_IDLE and answered by DL_OK_ACK or DL_ERROR_ACK.
 *   Every one of A1..A5 is UNKNOWN until a real driver has answered (probe E1a).
 *
 * Rules the machine keeps (round 8): a driver may answer in any order or not at all, so there is NO timeout that makes it give up by itself
 * (it exposes only the age of the pending request); dlpi_close() always succeeds at once, in every state, without waiting for any answer.
 * Freestanding C99 (MSVC rules: no VLA, declarations first). */
#ifndef DLPI_H
#define DLPI_H

#include <stddef.h>
#include <stdint.h>

/* ---- primitive numbers (A1) ---- */
enum {
    DL_INFO_REQ = 0x00, DL_BIND_REQ = 0x01, DL_UNBIND_REQ = 0x02, DL_INFO_ACK = 0x03, DL_BIND_ACK = 0x04, DL_ERROR_ACK = 0x05, DL_OK_ACK = 0x06,
    DL_UNITDATA_REQ = 0x07, DL_UNITDATA_IND = 0x08, DL_UDERROR_IND = 0x09, DL_ATTACH_REQ = 0x0B, DL_DETACH_REQ = 0x0C,
    DL_ENABMULTI_REQ = 0x1D, DL_DISABMULTI_REQ = 0x1E, DL_PROMISCON_REQ = 0x1F, DL_PROMISCOFF_REQ = 0x20,
    DL_PHYS_ADDR_REQ = 0x31, DL_PHYS_ADDR_ACK = 0x32
};
enum { DL_CURR_PHYS_ADDR = 1, DL_FACT_PHYS_ADDR = 2, DL_STYLE1 = 0x0500, DL_STYLE2 = 0x0501, DL_ETHER = 0x04, DL_CLDLS = 0x02 };
enum { DL_BADSAP = 0, DL_BADADDR = 1, DL_OUTSTATE = 3, DL_SYSERR = 4, DL_UNSUPPORTED = 7, DL_BADPRIM = 9, DL_NOTSUPPORTED = 0x12, DL_BUSY = 0x15 };

/* ---- sizes of the control parts (A1) ---- */
enum {
    DLPI_SZ_INFO_REQ = 4, DLPI_SZ_INFO_ACK = 76, DLPI_SZ_ATTACH_REQ = 8, DLPI_SZ_DETACH_REQ = 4, DLPI_SZ_BIND_REQ = 20, DLPI_SZ_BIND_ACK = 24,
    DLPI_SZ_UNBIND_REQ = 4, DLPI_SZ_OK_ACK = 8, DLPI_SZ_ERROR_ACK = 16, DLPI_SZ_UNITDATA_REQ = 20, DLPI_SZ_UNITDATA_IND = 24, DLPI_SZ_UDERROR_IND = 20,
    DLPI_SZ_PHYS_ADDR_REQ = 8, DLPI_SZ_PHYS_ADDR_ACK = 12, DLPI_SZ_MULTI_REQ = 12
};

#define DLPI_MAX_FRAME 1514u        /* Ethernet frame without CRC */
#define DLPI_CTL_MAX   64u          /* biggest control part we build: UNITDATA_REQ 20 + 8 address bytes, padded */
#define DLPI_OUTQ      8u           /* outgoing messages queued (two more slots are kept for dlpi_close) */
#define DLPI_REQQ      4u           /* multicast requests queued while another request is pending */

typedef enum {                       /* DLPI states (DLPI 2.0 chapter 3) plus ours */
    DLS_CLOSED = 0,                  /* never started, or dlpi_close() done */
    DLS_INFO_PENDING,                /* DL_INFO_REQ sent */
    DLS_UNATTACHED, DLS_ATTACH_PENDING, DLS_UNBOUND, DLS_BIND_PENDING, DLS_IDLE, DLS_UNBIND_PENDING, DLS_DETACH_PENDING,
    DLS_FAILED,                      /* the driver refused a step that cannot be repeated (see dlpi_fail_code) */
    DLS_GONE                         /* the driver stream is closed under us (hangup) */
} dlpi_state;

/* why a DLPI instance went to DLS_FAILED (informational; fail_code carries the DL_ error) */
typedef enum {
    DLW_NONE = 0,
    DLW_OTHER,                       /* the driver refused a step (INFO / ATTACH / BIND ...): fail_code says which error */
    DLW_NO_STATION_ADDR,             /* no usable station address: INFO_ACK, BIND_ACK and PHYS_ADDR_ACK were all-zero, group or cut short */
    DLW_PHYS_ADDR_REFUSED            /* the driver answered DL_PHYS_ADDR_REQ with an error and gave no address before */
} dlpi_why;

typedef enum { DLE_READY = 1, DLE_FAILED, DLE_LINK, DLE_DRIVER_CLOSED, DLE_UDERROR, DLE_CLOSED, DLE_MULTI_DONE } dlpi_evt;

typedef struct {
    void (*on_event)(void *ctx, dlpi_evt e, uint32_t arg, const uint8_t *mac6);     /* READY: mac6 = our address; FAILED: arg = DL_ error; LINK: arg 0/1; UDERROR: arg = unix errno; MULTI_DONE: arg 1 = ok */
    void (*on_frame)(void *ctx, const uint8_t *frame, uint32_t len);                 /* a received Ethernet frame (dst, src, type, payload), valid during the call */
    void *ctx;
} dlpi_cb;

typedef struct { uint8_t ctl[DLPI_CTL_MAX]; uint32_t ctl_len; uint8_t data[DLPI_MAX_FRAME]; uint32_t data_len; } dlpi_msg;

typedef struct { uint32_t rx_frames, rx_bad_len, rx_bad_off, rx_unknown_prim, rx_stray_ack, rx_wrong_sap, rx_dropped, rx_while_closed,
                 tx_frames, tx_dropped, tx_refused, errors_acked; } dlpi_stats;

typedef struct dlpi {
    dlpi_state st;
    dlpi_cb    cb;
    uint32_t   sap, ppa;
    int        force_style;          /* 0 = from DL_INFO_ACK; DL_STYLE1 / DL_STYLE2 to override (tests, E1a findings) */
    uint32_t   style, max_sdu, sap_len_abs;
    uint32_t   pend;                 /* primitive of the request we wait for, 0xFFFFFFFF = none */
    uint32_t   pend_age_ms;          /* time the pending request waits; informational ONLY */
    int        attached, bound, link_up, have_mac, ready_sent, mac_from_bind;
    uint8_t    mac[6];
    uint32_t   fail_code;
    dlpi_why   fail_why;
    uint8_t    zero_mac_seen;        /* bit 1: the BIND_ACK address was all-zero or invalid, bit 2: the PHYS_ADDR_ACK address was (informational, for the log; the INFO_ACK address is not read) */
    struct { uint8_t mac[6]; int on; } reqq[DLPI_REQQ];
    unsigned   nreq;
    uint32_t   multi_pending_on, multi_pending;     /* the multicast request on the wire */
    dlpi_msg   q[DLPI_OUTQ + 2];
    unsigned   qh, qn;               /* ring */
    dlpi_stats s;
} dlpi;

void       dlpi_init(dlpi *d, uint32_t sap, uint32_t ppa, int force_style, const dlpi_cb *cb);
int        dlpi_start(dlpi *d);                         /* send DL_INFO_REQ; 0, or -1 when not in DLS_CLOSED */
void       dlpi_rx(dlpi *d, const uint8_t *ctl, uint32_t ctl_len, const uint8_t *data, uint32_t data_len);   /* a message from the driver (M_PROTO/M_PCPROTO + M_DATA); never reads outside the given lengths */
void       dlpi_hangup(dlpi *d);                        /* the driver stream died (M_HANGUP / M_ERROR / driver closed) */
void       dlpi_link_event(dlpi *d, int up);
int        dlpi_send_frame(dlpi *d, const uint8_t *frame, uint32_t len);   /* 0 queued; -1 not bound / link down / gone; -2 bad frame; -3 queue full */
int        dlpi_multi(dlpi *d, const uint8_t mac6[6], int on);              /* 0 accepted; -1 refused (gone/closed/failed); -2 not a group address; -3 request queue full */
const dlpi_msg *dlpi_out_next(dlpi *d);                 /* oldest message for the driver stream, NULL = none; valid until dlpi_out_pop */
void       dlpi_out_pop(dlpi *d);
void       dlpi_close(dlpi *d);                         /* ALWAYS completes at once; queues UNBIND (+DETACH style 2) best effort; the caller then closes the stream */
void       dlpi_age(dlpi *d, uint32_t ms);              /* informational: how long the pending request has waited */
dlpi_state dlpi_get_state(const dlpi *d);
const char *dlpi_state_name(dlpi_state s);
const char *dlpi_why_text(dlpi_why w);                 /* one line for the log, e.g. "no usable station address ..." */

#endif
