/*
 * ns_dhcp.c -- NetStack, DHCP client glue (step D).  The client itself is lwIP's dhcp.c with the address-conflict
 * detection of acd.c (LWIP_DHCP_DOES_ACD_CHECK, as in source/copland/net/port/lwipopts.h): the offered address is probed
 * with ARP before it is used; a conflict ends in DHCPDECLINE and a back-off.  This file starts and stops it, reports state
 * changes as IFACE_EVENT(DHCP) and adjusts the lease clocks after a sleep.
 */
#include <string.h>

#include "lwip/dhcp.h"
#include "lwip/etharp.h"
#include "lwip/netif.h"
#include "lwip/pbuf.h"
#include "lwip/prot/dhcp.h"
#include "net_port.h"
#include "ns_priv.h"

/* the state numbers of the ABI are lwIP's; fail the build if lwIP changes them */
NS_STATIC_ASSERT(d_off,   NS_DHCP_OFF == DHCP_STATE_OFF);
NS_STATIC_ASSERT(d_req,   NS_DHCP_REQUESTING == DHCP_STATE_REQUESTING);
NS_STATIC_ASSERT(d_init,  NS_DHCP_INIT == DHCP_STATE_INIT);
NS_STATIC_ASSERT(d_rebo,  NS_DHCP_REBOOTING == DHCP_STATE_REBOOTING);
NS_STATIC_ASSERT(d_rebi,  NS_DHCP_REBINDING == DHCP_STATE_REBINDING);
NS_STATIC_ASSERT(d_ren,   NS_DHCP_RENEWING == DHCP_STATE_RENEWING);
NS_STATIC_ASSERT(d_sel,   NS_DHCP_SELECTING == DHCP_STATE_SELECTING);
NS_STATIC_ASSERT(d_inf,   NS_DHCP_INFORMING == DHCP_STATE_INFORMING);
NS_STATIC_ASSERT(d_chk,   NS_DHCP_CHECKING == DHCP_STATE_CHECKING);
NS_STATIC_ASSERT(d_bound, NS_DHCP_BOUND == DHCP_STATE_BOUND);
NS_STATIC_ASSERT(d_back,  NS_DHCP_BACKING_OFF == DHCP_STATE_BACKING_OFF);

#if !LWIP_DHCP_DOES_ACD_CHECK
#error "NetStack expects DHCP with address-conflict detection (LWIP_DHCP_DOES_ACD_CHECK)"
#endif

/* The unicast DHCPRELEASE (and every renewal) needs the server's MAC.  lwIP keeps one packet per unresolved ARP entry and sends it when the
 * ARP reply comes; a release is followed at once by netif_remove(), so the reply would never be read and the release lost (found by
 * ns_eth_tests 1f).  The MAC is therefore learned from the server's own DHCP frames (source IP = the server lwIP selected) and
 * put into the ARP table as a synthetic ARP reply at BOUND and right before a release. */
static unsigned rd16(const uint8_t *p) { return ((unsigned)p[0] << 8) | p[1]; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

void ns_dhcp_note_frame(ns_t *ns, struct pbuf *p, const uint8_t *src_mac)
{
    uint8_t h[14 + 20 + 8];
    struct netif *nif = ns_net_netif();
    const struct dhcp *d;
    uint32_t sip;
    if (nif == NULL || (d = netif_dhcp_data(nif)) == NULL || d->state == DHCP_STATE_OFF) return;
    if (pbuf_copy_partial(p, h, sizeof h, 0) != sizeof h) return;
    if (h[12] != 0x08 || h[13] != 0x00 || h[14] != 0x45 || h[23] != 17 || (h[20] & 0x3Fu) != 0 || h[21] != 0) return;   /* IPv4, no options, UDP, not a fragment */
    if (rd16(h + 34) != 67u || rd16(h + 36) != 68u) return;
    sip = ((uint32_t)h[26] << 24) | ((uint32_t)h[27] << 16) | ((uint32_t)h[28] << 8) | h[29];
    if (ip4_addr_isany_val(*ip_2_ip4(&d->server_ip_addr)) || sip != ns_ip4_u32(ip_2_ip4(&d->server_ip_addr))) return;
    memcpy(ns->net.srv_mac, src_mac, 6);
    ns->net.srv_mac_ip = sip;
    ns->net.srv_mac_ok = 1;
}

static void seed_arp(ns_t *ns)
{
    struct netif *nif = ns_net_netif();
    uint8_t f[42];
    struct pbuf *p;
    if (nif == NULL || !ns->net.srv_mac_ok || ip4_addr_isany_val(*netif_ip4_addr(nif))) return;
    memcpy(f, ns->net.mac, 6); memcpy(f + 6, ns->net.srv_mac, 6); f[12] = 0x08; f[13] = 0x06;
    f[14] = 0; f[15] = 1; f[16] = 0x08; f[17] = 0; f[18] = 6; f[19] = 4; f[20] = 0; f[21] = 2;
    memcpy(f + 22, ns->net.srv_mac, 6); wr32(f + 28, ns->net.srv_mac_ip);
    memcpy(f + 32, ns->net.mac, 6); wr32(f + 38, ns_ip4_u32(netif_ip4_addr(nif)));
    p = pbuf_alloc(PBUF_RAW, (u16_t)sizeof f, PBUF_POOL);
    if (p == NULL) return;
    if (pbuf_take(p, f, (u16_t)sizeof f) != ERR_OK || nif->input(p, nif) != ERR_OK) pbuf_free(p);
}

int ns_dhcp_start(void)
{
    struct netif *nif = ns_net_netif();
    if (nif == NULL) return NS_E_PROTO;
    return dhcp_start(nif) == ERR_OK ? 0 : NS_E_NOMEM;
}

void ns_dhcp_stop(void)
{
    struct netif *nif = ns_net_netif();
    if (nif == NULL) return;
    if (ns_g != NULL && dhcp_supplied_address(nif)) seed_arp(ns_g);
    dhcp_release_and_stop(nif);
    dhcp_cleanup(nif);                 /* netif_remove() does not free the dhcp struct */
}

unsigned ns_dhcp_state(void)
{
    struct netif *nif = ns_net_netif();
    const struct dhcp *d = nif ? netif_dhcp_data(nif) : NULL;
    return d ? d->state : NS_DHCP_OFF;
}

uint32_t ns_dhcp_lease_s(void)
{
    struct netif *nif = ns_net_netif();
    const struct dhcp *d = nif ? netif_dhcp_data(nif) : NULL;
    return (d && dhcp_supplied_address(nif)) ? d->offered_t0_lease : 0u;
}

void ns_dhcp_sync(ns_t *ns)
{
    struct netif *nif = ns_net_netif();
    unsigned st;
    if (nif == NULL) return;
    st = ns_dhcp_state();
    if (st != ns->net.last_dhcp) {
        ns->net.last_dhcp = (uint8_t)st;
        if (st == NS_DHCP_BOUND) {
            seed_arp(ns);
        }
        (void)ns_net_push(ns, NS_EV_IFACE_EVENT, 0, 0, NS_IFE_DHCP, st,
                          dhcp_supplied_address(nif) ? ns_ip4_u32(netif_ip4_addr(nif)) : 0u, ns_dhcp_lease_s(), NULL, 0);
    }
}

/* After a sleep of `slept_s` seconds (lwIP's coarse timer counts minutes and did not run):
 *  - lease_used advances by the sleep (never past the expiry tick: lwIP's own expiry path then runs at the next coarse tick:
 *    release, new DISCOVER, because an expired lease must not be re-requested with INIT-REBOOT);
 *  - the renew / rebind countdowns drop by the sleep, never below 1 (they fire at the next coarse tick);
 *  - a sleep of NS_RESUME_REBOOT_S or more on a lease that has not expired: DHCP INIT-REBOOT (dhcp_network_changed_link_up):
 *    the Mac may have been moved to another network, the server confirms or NAKs the old address.
 * A BOUND client with no sleep to speak of (< 1 minute) is left alone. */
void ns_dhcp_resume(ns_t *ns, uint32_t slept_s)
{
    struct netif *nif = ns_net_netif();
    struct dhcp *d;
    uint32_t m;
    int expired = 0;
    if (nif == NULL) return;
    d = netif_dhcp_data(nif);
    if (d == NULL || d->state == DHCP_STATE_OFF) return;
    m = slept_s / 60u;
    if (m > 0xFFFFu) m = 0xFFFFu;
    if (m > 0 && d->t0_timeout != 0) {
        uint32_t room = (uint32_t)d->t0_timeout - 1u - d->lease_used;      /* ticks left before the expiry tick */
        if ((int32_t)room < 0) room = 0;
        if (m >= room + 1u) expired = 1;
        d->lease_used = (dhcp_timeout_t)(d->lease_used + (m < room ? m : room));
    }
    if (m > 0) {
        if (d->t2_rebind_time != 0) d->t2_rebind_time = (dhcp_timeout_t)(d->t2_rebind_time > m + 1u ? d->t2_rebind_time - m : 1u);
        if (d->t1_renew_time != 0) d->t1_renew_time = (dhcp_timeout_t)(d->t1_renew_time > m + 1u ? d->t1_renew_time - m : 1u);
    }
    if (!expired && slept_s >= NS_RESUME_REBOOT_S &&
        (d->state == DHCP_STATE_BOUND || d->state == DHCP_STATE_RENEWING || d->state == DHCP_STATE_REBINDING))
        dhcp_network_changed_link_up(nif);
    ns_dhcp_sync(ns);
}
