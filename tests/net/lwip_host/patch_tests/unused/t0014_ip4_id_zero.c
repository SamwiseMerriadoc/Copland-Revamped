/* Patch 0014 (13d7ac3): small TCP packets we send carry IP identification 0 and leave the shared counter
 * alone; other packets (ICMP) still count. Sequence: ping, TCP reply (RST|ACK to a closed port), ping. */
#include "ptest.h"
/* UDP datagram to a closed port: our ICMP "port unreachable" is a new packet that takes the next counter value
 * (an echo REPLY would not: it is the request rewritten in place and keeps the sender's identification). */
static size_t udp_closed(uint8_t *f)
{
    static const uint8_t data[4] = {1, 2, 3, 4};
    return pt_udp(f, 4000, 9999, data, 4, PT_PEER_IP, PT_OUR_IP);
}
int main(void)
{
    uint8_t f[100]; size_t n; unsigned id1, id2, idt = 0xffff; int i;
    printf("0014 ip4-id-zero-small-tcp\n");
    if (pt_init()) return 2;
    n = udp_closed(f); pt_clear_out(); pt_inject(f, n);
    CHECK(pt_nout == 1, "ICMP port unreachable 1"); id1 = pt_nout ? pt_get16(pt_out[0].d + 14 + 4) : 0;
    for (i = 0; i < 3; i++) {
        n = pt_tcp(f, 6000 + (unsigned)i, 99, 500, 0, 0x02, 4096, NULL, 0, NULL, 0);   /* SYN to a closed port */
        pt_clear_out(); pt_inject(f, n);
        CHECK(pt_nout == 1, "RST|ACK sent");
        if (pt_nout == 1) {
            idt = pt_get16(pt_out[0].d + 14 + 4);
            CHECK(idt == 0, "small TCP packet: IP identification 0");
            CHECK(pt_sum16(pt_out[0].d + 14, 20, 0) == 0xffff, "IP header checksum still valid");
        }
    }
    n = udp_closed(f); pt_clear_out(); pt_inject(f, n);
    CHECK(pt_nout == 1, "ICMP port unreachable 2"); id2 = pt_nout ? pt_get16(pt_out[0].d + 14 + 4) : 0;
    printf("  ICMP ids %u %u, TCP id %u\n", id1, id2, idt);
    CHECK(id2 == id1 + 1, "ICMP packets still use the counter, one step apart (TCP did not move it)");
    return pt_done();
}
