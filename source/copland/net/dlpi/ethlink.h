/*
 * ethlink.h -- the link between NetStack and the Ethernet driver's DLPI streams (round 8).  C99, no Open Transport calls: HOST-TESTABLE.
 *
 * Two DLPI instances (one stream, one SAP each): 0x0800 (IP) and 0x0806 (ARP).  This file is the glue that was missing: it
 *   - starts both, and when BOTH are ready (same address) tells NetStack: IFACE_SET (the 6-byte address ONLY -- the computer's name is NEVER sent,
 *     owner decision), IFACE_UP (DHCP if asked), LINK;
 *   - hands every NetStack FRAME_OUT to the instance of its Ethertype (ARP -> 0x0806, everything else -> 0x0800), refusing what is not a frame;
 *   - hands every frame a DLPI instance received to NetStack as FRAME_IN;
 *   - passes link changes on.
 * It owns no memory and calls nothing outside the two callbacks; messages to the driver stream are taken from ethl_inst(el,i) with dlpi_out_next.
 */
#ifndef ETHLINK_H
#define ETHLINK_H

#include "dlpi.h"

#define ETHL_IP  0
#define ETHL_ARP 1

typedef struct {
    /* a request to NetStack: type = NS_REQ_*; returns 0 when accepted */
    int  (*ns_submit)(void *ctx, uint16_t type, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, uint32_t n);
    void *ctx;
} ethl_env;

/* ---- the control plane: STREAMS I_LINK / I_UNLINK (round 9) ------------------------------------------------------------------------------------------
 * Apple's way (VERIFIED by offsets in OTATalkControllerLib, see design note ETHERNET_PLAN round 9): a user-band controller opens the upper stream, creates each
 * lower stream, sends I_LINK (0x410C = MIOC_CMD('A',12); three times, at 0x2fec, 0x30e4, 0x31d0 of atalk_Controller) with the lower stream and closes its own handle
 * of the lower stream at once. It never sends I_UNLINK (not in the file) and never uses I_PLINK (0x4116): the stream is torn down by CLOSING the upper (control)
 * stream, which in SVR4 STREAMS unlinks what it linked (STRONGLY SUPPORTED, not read in the stream head). The module on the upper stream (adev802x) has the string
 * "Mystery I_UNLINK's" for an unlink it did not expect, and gets link changes as misc events (ProcessMisc) and hangups (ProcessHangup).
 * Ours: two lower streams, the first one = IP (0x0800), the second = ARP (0x0806). A third link, a repeated mux id, an I_PLINK, or a link while closing are refused. */
#define ETHL_I_LINK    0x410Cu
#define ETHL_I_UNLINK  0x410Du      /* ASSUMPTION: SVR4 numbering (13); Apple's controller does not use it */
#define ETHL_I_PLINK   0x4116u      /* refused */
#define ETHL_E_INVAL   22
#define ETHL_E_BUSY    16
#define ETHL_E_NOSTR   2

typedef struct { void *lower; uint32_t index; } ethl_linkblk;     /* l_qbot (our handle for the lower stream) and l_index (the mux id the stream head chose) */

typedef struct {
    ethl_env env;
    void    *lower[2];                                  /* the linked lower streams (slot 0 = IP, slot 1 = ARP) */
    uint32_t muxid[2];
    int      linked[2], closing;
    unsigned off_sent;
    int      ever;                                      /* NetStack has been configured once (IFACE_SET / IFACE_UP are not repeated) */
    dlpi     inst[2];
    unsigned dhcp;
    int      ready[2], configured, link_up, failed, dropped_out, dropped_in;
    uint8_t  mac[6];
} ethlink;

void  ethl_init(ethlink *e, const ethl_env *env, unsigned dhcp, uint32_t ppa);
int   ethl_start(ethlink *e);                          /* 0, or -1 */
dlpi *ethl_inst(ethlink *e, int which);
int   ethl_frame_out(ethlink *e, const uint8_t *f, uint32_t len);   /* from a NetStack FRAME_OUT; 0 queued, <0 dropped */
void  ethl_going_down(ethlink *e, uint32_t muxid);                    /* before an I_UNLINK is applied: IFACE_DOWN with DHCPRELEASE once (the caller then lets the stack's frames out) */
void  ethl_close(ethlink *e);                          /* (kept) close both instances at once */
int   ethl_ioctl(ethlink *e, uint32_t cmd, ethl_linkblk *lb);     /* I_LINK / I_UNLINK: 0 or an ETHL_E_*; I_UNLINK finds the slot by lb->index and returns lb->lower */
int   ethl_release_now(ethlink *e, unsigned release);  /* the panel's private IFACE_DOWN: once, while the lower streams still carry frames (release 1 = DHCPRELEASE if a lease is held); a later link starts fresh */
void  ethl_control_closed(ethlink *e);                 /* the control stream was closed WITHOUT unlink: TCP/IP is off: IFACE_DOWN with DHCPRELEASE now; the lowers stay until ethl_finish */
void  ethl_finish(ethlink *e);                         /* after the stack's last frames were passed down: unlink everything (what a close of the control stream does) */
void  ethl_lower_hangup(ethlink *e, uint32_t muxid);   /* the driver stream of this link died */
int   ethl_linked(const ethlink *e);                   /* number of lower streams linked */
int   ethl_configured(const ethlink *e);

#endif
