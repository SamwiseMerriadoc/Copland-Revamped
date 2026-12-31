/* Patch 0004 (73b45e2): DHCP OFFER whose options span three pbufs; an option (200 bytes of an unknown
 * option 100) covers the whole short middle pbuf. The unpatched parser moved only one pbuf on and read
 * options[200] of the 10-byte middle block. The three pbufs are exact heap blocks; the reply goes through
 * ethernet_input -> ip4 -> udp -> dhcp_recv, so the whole receive path runs. */
#include "ptest.h"

int main(void)
{
    static const uint8_t srv_ip[4] = {192, 168, 7, 1};
    uint8_t d[600], f[800], opt[300];
    size_t on = 0, i, n;
    struct dhcp *dhcp; uint32_t xid;
    struct pbuf *p1, *p2, *p3;
    size_t split1, split2;
    printf("0004 dhcp-options-3-pbufs\n");
    if (pt_init()) return 2;
    CHECK(dhcp_start(&pt_if) == ERR_OK, "dhcp_start");
    CHECK(pt_nout >= 1, "DISCOVER sent");
    dhcp = netif_dhcp_data(&pt_if);
    CHECK(dhcp != NULL && dhcp->state == DHCP_STATE_SELECTING, "state SELECTING");
    xid = dhcp->xid;
    /* options */
    opt[on++] = 53; opt[on++] = 1; opt[on++] = 2;                          /* message type: OFFER */
    opt[on++] = 54; opt[on++] = 4; memcpy(opt + on, srv_ip, 4); on += 4;   /* server id */
    opt[on++] = 51; opt[on++] = 4; opt[on++] = 0; opt[on++] = 0; opt[on++] = 0x0e; opt[on++] = 0x10; /* lease 3600 */
    opt[on++] = 1; opt[on++] = 4; opt[on++] = 255; opt[on++] = 255; opt[on++] = 255; opt[on++] = 0;   /* subnet mask */
    opt[on++] = 100; opt[on++] = 200;                                      /* unknown option, 200 bytes */
    for (i = 0; i < 200; i++) opt[on++] = (uint8_t)i;
    opt[on++] = 255;                                                       /* END */
    /* DHCP message */
    memset(d, 0, sizeof d);
    d[0] = 2; d[1] = 1; d[2] = 6; d[3] = 0;                                 /* BOOTREPLY, ethernet, hlen 6 */
    pt_put32(d + 4, xid);
    d[16] = 192; d[17] = 168; d[18] = 7; d[19] = 77;                       /* yiaddr */
    memcpy(d + 28, PT_OUR_MAC, 6);                                          /* chaddr */
    d[236] = 0x63; d[237] = 0x82; d[238] = 0x53; d[239] = 0x63;             /* magic cookie */
    memcpy(d + 240, opt, on);
    n = pt_udp(f, 67, 68, d, 240 + on, srv_ip, PT_OUR_IP);
    /* split the Ethernet frame: first block = 14 + 20 + 8 + 240 + 23 bytes, second 10 bytes, third the rest */
    split1 = 14 + 20 + 8 + 240 + 23; split2 = 10;
    p1 = pt_exact_pbuf(f, split1);
    p2 = pt_exact_pbuf(f + split1, split2);
    p3 = pt_exact_pbuf(f + split1 + split2, n - split1 - split2);
    p1->tot_len = (u16_t)n; p2->tot_len = (u16_t)(n - split1);
    p1->next = p2; p2->next = p3;
    pt_clear_out();
    if (pt_if.input(p1, &pt_if) != ERR_OK) pbuf_free(p1);
    CHECK(dhcp->state == DHCP_STATE_REQUESTING, "OFFER parsed across 3 pbufs: state REQUESTING");
    CHECK(pt_nout >= 1, "REQUEST sent");
    pt_free_all();
    return pt_done();
}
