/* Patch 0002 (102f8ff): IPv4 packet with protocol UDP and only a 20-byte header, destination not ours:
 * ip4_input looked for the DHCP client port 2 bytes behind the buffer. Exact 20-byte heap block + ASan. */
#include "ptest.h"
int main(void)
{
    uint8_t ip[20]; static const uint8_t other[4] = {10, 9, 9, 9};
    struct pbuf *p;
    printf("0002 ip4-udp-nonetif-length\n");
    if (pt_init()) return 2;
    pt_ip_hdr(ip, 0, 0x1111, 0, 17, PT_PEER_IP, other);
    p = pt_exact_pbuf(ip, 20);
    pt_clear_out();
    (void)ip4_input(p, &pt_if);
    CHECK(pt_nout == 0, "UDP packet of 20 bytes for another host: dropped silently");
    {   /* 23 bytes: IP length field says 23, so ip4_input accepts the length; the UDP header is cut after 3 bytes and
         * the destination port (bytes 22-23) would be read one byte past the buffer. */
        uint8_t pk[23];
        memset(pk, 0, sizeof pk);
        pt_ip_hdr(pk, 3, 0x1112, 0, 17, PT_PEER_IP, other);
        p = pt_exact_pbuf(pk, 23);
        pt_clear_out();
        (void)ip4_input(p, &pt_if);
        CHECK(pt_nout == 0, "UDP packet cut inside its port field (23 bytes): dropped, port not read past the end");
    }
    pt_free_all();
    return pt_done();
}
