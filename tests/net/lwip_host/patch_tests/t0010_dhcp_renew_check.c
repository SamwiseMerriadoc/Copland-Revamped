/* Patch 0010 (01e9026): the ACK of a renew that offers a DIFFERENT address must go through the address
 * conflict check (state CHECKING, probes) instead of being bound at once. The client is put in RENEWING by
 * setting the state field after dhcp_start (a shortcut for a full lease cycle). */
#include "ptest.h"
static const uint8_t srv_ip[4] = {192, 168, 7, 1};
/* renew ACK offering yiaddr = a.b.c.d to the client (xid of the running client) */
static void renew_ack(struct dhcp *dhcp, uint8_t a, uint8_t b, uint8_t c, uint8_t dd)
{
    uint8_t d[300], f[500]; size_t on = 240, n;
    memset(d, 0, sizeof d);
    d[0] = 2; d[1] = 1; d[2] = 6;
    pt_put32(d + 4, dhcp->xid);
    d[16] = a; d[17] = b; d[18] = c; d[19] = dd;
    memcpy(d + 28, PT_OUR_MAC, 6);
    d[236] = 0x63; d[237] = 0x82; d[238] = 0x53; d[239] = 0x63;
    d[on++] = 53; d[on++] = 1; d[on++] = 5;                                 /* ACK */
    d[on++] = 54; d[on++] = 4; memcpy(d + on, srv_ip, 4); on += 4;
    d[on++] = 51; d[on++] = 4; d[on++] = 0; d[on++] = 0; d[on++] = 0x0e; d[on++] = 0x10;
    d[on++] = 1;  d[on++] = 4; d[on++] = 255; d[on++] = 255; d[on++] = 255; d[on++] = 0;
    d[on++] = 255;
    n = pt_udp(f, 67, 68, d, on, srv_ip, PT_OUR_IP);
    pt_clear_out(); pt_inject(f, n);
}
int main(void)
{
    struct dhcp *dhcp;
    printf("0010 dhcp-renew-address-check\n");
    if (pt_init()) return 2;
    CHECK(dhcp_start(&pt_if) == ERR_OK, "dhcp_start");
    dhcp = netif_dhcp_data(&pt_if);

    /* (1) unchanged address, and the ACD client guards that very address: bound at once, no new check.
     * Sanity check only: the unpatched code binds at once as well (does not tell patched from unpatched). */
    dhcp->state = DHCP_STATE_RENEWING;
    ip4_addr_set_u32(&dhcp->acd.ipaddr, PP_HTONL(0xC0A80702UL));
    renew_ack(dhcp, 192, 168, 7, 2);
    CHECK(dhcp->state == DHCP_STATE_BOUND, "unchanged address, ACD guards it: bound at once (sanity, not discriminating)");

    /* (2) unchanged address but the ACD client was started with another one (acd.ipaddr 0 here): checked */
    dhcp->state = DHCP_STATE_RENEWING;
    ip4_addr_set_zero(&dhcp->acd.ipaddr);
    renew_ack(dhcp, 192, 168, 7, 2);
    CHECK(dhcp->state == DHCP_STATE_CHECKING, "unchanged address, ACD guards a different one: state CHECKING");

    /* (3) changed address: checked, netif address kept until the check is done */
    dhcp->state = DHCP_STATE_RENEWING;
    renew_ack(dhcp, 192, 168, 7, 99);
    CHECK(dhcp->state == DHCP_STATE_CHECKING, "changed address after renew: state CHECKING (address conflict check running)");
    CHECK(ip4_addr_get_u32(netif_ip4_addr(&pt_if)) == PP_HTONL(0xC0A80702UL), "netif address not changed before the check is done");
    return pt_done();
}
