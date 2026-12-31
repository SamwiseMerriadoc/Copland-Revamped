/* Patch 0008 (3d896ba): options whose last byte is an option kind: the parser read the length byte (and
 * for unknown kinds the length) behind the TCP header. SYN to a listening port, packet in an exact heap block
 * so that the first byte after the options is outside the buffer. Tried with the MSS kind (2) and an unknown kind. */
#include "ptest.h"
int main(void)
{
    static const uint8_t kinds[3] = {2, 77, 3};          /* MSS, unknown, window scale */
    int i;
    printf("0008 tcp-options-past-end\n");
    if (pt_init()) return 2;
    CHECK(pt_listen(pt_dport) != NULL, "listen");
    for (i = 0; i < 3; i++) {
        uint8_t f[100], opts[4] = {1, 1, 1, 0}; size_t n;
        opts[3] = kinds[i];
        n = pt_tcp(f, 5100 + (unsigned)i, pt_dport, 7000, 0, 0x02, 4096, opts, 4, NULL, 0);
        pt_clear_out(); pt_inject_exact(f, n);
        CHECK(pt_nout == 1 && (pt_out[0].d[14 + 20 + 13] & 0x12) == 0x12, "SYN with options ending in a bare kind byte: SYN|ACK, no crash");
        /* reset the half-open connection */
        { uint32_t isn = pt_get32(pt_out[0].d + 14 + 20 + 4);
          n = pt_tcp(f, 5100 + (unsigned)i, pt_dport, 7001, isn + 1, 0x14, 4096, NULL, 0, NULL, 0);
          pt_clear_out(); pt_inject(f, n); }
    }
    pt_free_all();
    return pt_done();
}
