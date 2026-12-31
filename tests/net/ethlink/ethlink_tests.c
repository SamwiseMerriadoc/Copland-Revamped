/* ethlink_tests.c -- the control plane of ethlink (I_LINK / I_UNLINK) on the host. No OS, no network. A recording NetStack spy and a tiny driver model. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dlpi.h"
#include "ethlink.h"
#include "../dlpi/real_driver.h"
#include "ns_abi.h"

static int g_pass, g_fail;
#define CK(c, w) do { if (c) g_pass++; else { g_fail++; printf("  FAIL %s (line %d)\n", w, __LINE__); } } while (0)
static void w32(uint8_t *c, unsigned i, uint32_t v) { memcpy(c + 4u * i, &v, 4); }
static uint32_t r32(const uint8_t *c, unsigned i) { uint32_t v; memcpy(&v, c + 4u * i, 4); return v; }

typedef struct { uint16_t type; uint32_t a0; uint32_t n; } rec;
static rec g_rec[64]; static unsigned g_nrec;
static unsigned count(uint16_t t) { unsigned i, n = 0; for (i = 0; i < g_nrec; i++) if (g_rec[i].type == t) n++; return n; }
static int spy(void *ctx, uint16_t type, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, uint32_t n)
{
    (void)ctx; (void)a1; (void)a2; (void)a3; (void)pl;
    if (g_nrec < 64) { g_rec[g_nrec].type = type; g_rec[g_nrec].a0 = a0; g_rec[g_nrec].n = n; g_nrec++; }
    return 0;
}
static const uint8_t MAC[6] = { 2, 0, 0, 0, 0, 0x60 };
static unsigned g_last[2], g_seen_unbind[2], g_seen_ud[2];

/* a driver for the lower stream i: answers INFO/BIND, counts what it gets */
static void drv(int i, dlpi *d)
{
    const dlpi_msg *m;
    uint8_t c[80];
    unsigned g;
    for (g = 0; g < 50 && (m = dlpi_out_next(d)) != NULL; g++) {
        dlpi_msg cp = *m;
        uint32_t p = r32(cp.ctl, 0);
        dlpi_out_pop(d);
        if (p == DL_INFO_REQ) { memset(c, 0, 76); w32(c, 0, DL_INFO_ACK); w32(c, 1, 1500); w32(c, 2, 46); w32(c, 3, 8); w32(c, 4, DL_ETHER); w32(c, 7, (uint32_t)-2); w32(c, 8, DL_CLDLS); w32(c, 13, DL_STYLE1); dlpi_rx(d, c, 76, NULL, 0); }
        else if (p == DL_BIND_REQ && real_bind_errno(cp.ctl, cp.ctl_len)) { memset(c, 0, 16); w32(c, 0, DL_ERROR_ACK); w32(c, 1, p); w32(c, 2, real_bind_errno(cp.ctl, cp.ctl_len)); dlpi_rx(d, c, 16, NULL, 0); }
        else if (p == DL_BIND_REQ) { uint32_t sap = r32(cp.ctl, 1); memset(c, 0, 40); w32(c, 0, DL_BIND_ACK); w32(c, 1, sap); w32(c, 2, 8); w32(c, 3, 24); memcpy(c + 24, MAC, 6); c[30] = (uint8_t)(sap >> 8); c[31] = (uint8_t)sap; dlpi_rx(d, c, 32, NULL, 0); }
        else if (p == DL_UNBIND_REQ) { g_seen_unbind[i]++; memset(c, 0, 8); w32(c, 0, DL_OK_ACK); w32(c, 1, p); dlpi_rx(d, c, 8, NULL, 0); }
        else if (p == DL_UNITDATA_REQ) g_seen_ud[i]++;
        g_last[i] = p;
    }
}
static void run(ethlink *e) { drv(0, ethl_inst(e, 0)); drv(1, ethl_inst(e, 1)); drv(0, ethl_inst(e, 0)); drv(1, ethl_inst(e, 1)); }
static void fresh(ethlink *e)
{
    ethl_env env; env.ns_submit = spy; env.ctx = NULL;
    g_nrec = 0; memset(g_last, 0, sizeof g_last); memset(g_seen_unbind, 0, sizeof g_seen_unbind); memset(g_seen_ud, 0, sizeof g_seen_ud);
    ethl_init(e, &env, 1u, 0);
}
static int lk(ethlink *e, void *low, uint32_t idx) { ethl_linkblk b; b.lower = low; b.index = idx; return ethl_ioctl(e, ETHL_I_LINK, &b); }
static int ulk(ethlink *e, uint32_t idx, void **low) { ethl_linkblk b; int r; b.lower = NULL; b.index = idx; r = ethl_ioctl(e, ETHL_I_UNLINK, &b); if (low) *low = b.lower; return r; }
static uint8_t g_frame[60];
static void mkframe(uint16_t type) { memset(g_frame, 0, sizeof g_frame); memset(g_frame, 0xFF, 6); memcpy(g_frame + 6, MAC, 6); g_frame[12] = (uint8_t)(type >> 8); g_frame[13] = (uint8_t)type; }

int main(void)
{
    static ethlink e;
    int a, b, c;
    void *low = NULL;
    printf("ethlink control plane\n");
    /* 1: the normal way: link IP, link ARP -> configured once, link up */
    fresh(&e);
    CK(ethl_linked(&e) == 0, "nothing linked at the start");
    CK(lk(&e, &a, 11) == 0, "I_LINK 1 (IP) accepted");
    run(&e);
    CK(!ethl_configured(&e) && g_nrec == 0, "one lower stream is not enough: NetStack is not configured yet");
    CK(lk(&e, &b, 12) == 0, "I_LINK 2 (ARP) accepted");
    run(&e);
    CK(ethl_configured(&e) && count(NS_REQ_IFACE_SET) == 1 && count(NS_REQ_IFACE_UP) == 1 && count(NS_REQ_LINK) == 1, "both linked: IFACE_SET, IFACE_UP, LINK once each");
    CK(g_rec[0].type == NS_REQ_IFACE_SET && g_rec[0].n == 6u, "IFACE_SET carries the 6-byte address only");
    CK(ethl_inst(&e, 0)->sap == 0x0800u && ethl_inst(&e, 1)->sap == 0x0806u, "first link = SAP 0x0800, second = 0x0806");
    /* 2: refusals */
    CK(lk(&e, &c, 13) == ETHL_E_BUSY, "a third link is refused (EBUSY)");
    CK(lk(&e, &c, 11) == ETHL_E_INVAL, "a repeated mux id is refused");
    CK(lk(&e, &a, 14) == ETHL_E_INVAL, "the same lower stream twice is refused");
    CK(lk(&e, NULL, 15) == ETHL_E_INVAL && lk(&e, &c, 0) == ETHL_E_INVAL, "no lower stream / mux id 0 is refused");
    { ethl_linkblk x; x.lower = &c; x.index = 16; CK(ethl_ioctl(&e, ETHL_I_PLINK, &x) == ETHL_E_INVAL && ethl_ioctl(&e, 0x4101u, &x) == ETHL_E_INVAL && ethl_ioctl(&e, ETHL_I_LINK, NULL) == ETHL_E_INVAL, "I_PLINK, unknown commands and a missing linkblk are refused"); }
    CK(ulk(&e, 99, NULL) == ETHL_E_INVAL, "an unknown mux id in I_UNLINK is refused (a 'mystery' unlink)");
    CK(ethl_linked(&e) == 2, "refusals changed nothing");
    /* 3: unlink while frames are queued */
    mkframe(0x0800);
    CK(ethl_frame_out(&e, g_frame, 60) == 0 && ethl_frame_out(&e, g_frame, 60) == 0, "two frames queued towards the driver");
    CK(ulk(&e, 11, &low) == 0 && low == &a, "I_UNLINK 11: the lower stream handle comes back");
    run(&e);
    CK(g_seen_unbind[0] == 1u && g_seen_ud[0] == 0u, "the queued frames were dropped, UNBIND was sent");
    CK(!ethl_configured(&e) && count(NS_REQ_LINK) == 2 && g_rec[g_nrec - 1].a0 == 0u, "NetStack was told: link down");
    CK(ethl_frame_out(&e, g_frame, 60) < 0, "no frame goes down while the IP stream is gone");
    /* 4: link back (same address): no second IFACE_SET / IFACE_UP */
    CK(lk(&e, &c, 21) == 0, "a new IP lower stream is linked");
    run(&e);
    CK(ethl_configured(&e) && count(NS_REQ_IFACE_SET) == 1 && count(NS_REQ_IFACE_UP) == 1 && count(NS_REQ_LINK) == 3 && g_rec[g_nrec - 1].a0 == 1u, "back up: LINK(1) only, the stack's interface is not set up twice");
    CK(ethl_frame_out(&e, g_frame, 60) == 0, "frames flow again");
    /* 5: the driver of one link dies */
    ethl_lower_hangup(&e, 12);
    CK(count(NS_REQ_LINK) == 4 && g_rec[g_nrec - 1].a0 == 0u, "driver gone: LINK(0) to the stack");
    mkframe(0x0806);
    CK(ethl_frame_out(&e, g_frame, 60) < 0, "no frame to a dead driver stream");
    CK(ulk(&e, 12, &low) == 0, "the dead link can still be unlinked");
    CK(ethl_linked(&e) == 1, "one link left");
    /* 6: the control stream is closed without any I_UNLINK */
    fresh(&e);
    (void)lk(&e, &a, 31); (void)lk(&e, &b, 32); run(&e);
    mkframe(0x0800);
    (void)ethl_frame_out(&e, g_frame, 60);
    ethl_control_closed(&e);
    CK(count(NS_REQ_IFACE_DOWN) == 1 && g_rec[g_nrec - 1].type == NS_REQ_IFACE_DOWN && g_rec[g_nrec - 1].a0 == 1u, "control stream closed: IFACE_DOWN with DHCPRELEASE, once");
    CK(ethl_linked(&e) == 2 && ethl_frame_out(&e, g_frame, 60) == 0, "the lowers stay until the stack's last frames (the release) are passed down");
    CK(lk(&e, &c, 33) == ETHL_E_INVAL, "no new link while closing");
    ethl_control_closed(&e);
    CK(count(NS_REQ_IFACE_DOWN) == 1, "closing twice sends IFACE_DOWN once");
    run(&e);
    CK(g_seen_ud[0] == 2u, "both frames (data and release) reached the driver");
    ethl_finish(&e);
    run(&e);
    CK(ethl_linked(&e) == 0 && g_seen_unbind[0] == 1u && g_seen_unbind[1] == 1u, "finish: both lowers unlinked, UNBIND on each");
    CK(ethl_frame_out(&e, g_frame, 60) < 0, "nothing goes down any more");
    ethl_finish(&e); ethl_control_closed(&e);
    CK(ethl_linked(&e) == 0, "closing again is harmless");
    /* 7: control stream closed before the stack was configured */
    fresh(&e);
    (void)lk(&e, &a, 41);
    ethl_control_closed(&e);
    CK(count(NS_REQ_IFACE_DOWN) == 0, "closed before configuration: no IFACE_DOWN (nothing to release)");
    ethl_finish(&e);
    CK(ethl_linked(&e) == 0, "and the one lower is unlinked");
    /* 8: the stream head unlinks BEFORE the control stream closes (live net21 d1): the release is requested at the first unlink, once; a lower stream that returns starts a fresh configuration */
    fresh(&e);
    (void)lk(&e, &a, 51); (void)lk(&e, &b, 52); run(&e);
    ethl_going_down(&e, 99);
    CK(count(NS_REQ_IFACE_DOWN) == 0, "an unknown mux id asks for no release");
    ethl_going_down(&e, 51);
    CK(count(NS_REQ_IFACE_DOWN) == 1 && g_rec[g_nrec - 1].a0 == 1u, "first unlink: IFACE_DOWN with DHCPRELEASE");
    CK(ulk(&e, 51, &low) == 0, "then the unlink itself");
    ethl_going_down(&e, 52);
    CK(ulk(&e, 52, &low) == 0 && count(NS_REQ_IFACE_DOWN) == 1, "the second unlink asks for no second release");
    ethl_control_closed(&e);
    CK(count(NS_REQ_IFACE_DOWN) == 1, "and the close after the unlinks asks for none either");
    fresh(&e);
    (void)lk(&e, &a, 61); (void)lk(&e, &b, 62); run(&e);
    ethl_going_down(&e, 61); (void)ulk(&e, 61, &low);
    CK(lk(&e, &c, 63) == 0, "the IP lower stream comes back");
    run(&e);
    CK(count(NS_REQ_IFACE_SET) == 2 && count(NS_REQ_IFACE_UP) == 2, "after a release the stack gets IFACE_SET and IFACE_UP again (the lease is gone)");
    printf("ethlink: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail != 0;
}
