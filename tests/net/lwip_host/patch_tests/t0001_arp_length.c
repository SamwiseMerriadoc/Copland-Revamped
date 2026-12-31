/* Patch 0001 (dc08cf7): a 15-byte frame (14 Ethernet + 1 byte) with ethertype ARP must be dropped, not parsed.
 * The frame sits in a heap block of exactly 15 bytes: AddressSanitizer stops the unpatched read of the ARP header. */
#include "ptest.h"
int main(void)
{
    uint8_t f[15] = {0}; size_t n, k;
    static const uint8_t bc[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    printf("0001 arp-input-length\n");
    if (pt_init()) return 2;
    n = pt_eth(f, bc, PT_PEER_MAC, 0x0806); f[n] = 0;
    pt_clear_out(); pt_inject_exact(f, 15);
    CHECK(pt_nout == 0, "15-byte ARP frame: dropped, nothing sent");
    for (k = 15; k < 15 + 14; k += 7) {   /* 15, 22, 29: shorter than 14 + 28 = 42 */
        uint8_t g[40] = {0};
        pt_eth(g, bc, PT_PEER_MAC, 0x0806);
        pt_clear_out(); pt_inject_exact(g, k);
        CHECK(pt_nout == 0, "ARP frame shorter than 42 bytes: dropped");
    }
    pt_free_all();
    return pt_done();
}
