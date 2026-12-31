/* Patch 0009 (41a3609): a SYN with a timestamp option (TSval 0x01020304) must be echoed as TSecr 0x01020304 in
 * our SYN|ACK. Built with TCP timestamps ON (Makefile TS=1; our real configuration has them off).
 * Little-endian host: the old code is right by accident (ntohl swaps back), so this test PASSES unpatched
 * and cannot show the bug -> it exits 3. Big-endian (qemu-ppc, make be-pt): unpatched echoes 0x04030201. */
#define PT_NO_ALLOC
#include "ptest.h"
int main(void)
{
    uint8_t f[100], opts[12] = {1, 1, 8, 10, 0x01, 0x02, 0x03, 0x04, 0, 0, 0, 0};
    size_t n, i; int found = 0; uint32_t tsecr = 0;
    printf("0009 tcp-timestamp-byteorder (host byte order %s)\n", BYTE_ORDER == BIG_ENDIAN ? "big" : "little");
    if (pt_init()) return 2;
    CHECK(LWIP_TCP_TIMESTAMPS == 1, "built with LWIP_TCP_TIMESTAMPS=1");
    CHECK(pt_listen(pt_dport) != NULL, "listen");
    n = pt_tcp(f, 5000, pt_dport, 1000, 0, 0x02, 4096, opts, 12, NULL, 0);
    pt_clear_out(); pt_inject(f, n);
    CHECK(pt_nout == 1, "SYN|ACK sent");
    if (pt_nout >= 1) {
        const uint8_t *t = pt_out[0].d + 14 + 20; size_t tl = (size_t)(t[12] >> 4) * 4;
        for (i = 20; i + 12 <= tl; i++)
            if (t[i] == 1 && t[i + 1] == 1 && t[i + 2] == 8 && t[i + 3] == 10) { found = 1; tsecr = pt_get32(t + i + 8); break; }
        CHECK(found, "our SYN|ACK carries a timestamp option");
        printf("  TSecr in our SYN|ACK: %08x (sent TSval 01020304)\n", (unsigned)tsecr);
        CHECK(tsecr == 0x01020304u, "TSecr equals the TSval of the SYN (network byte order kept)");
    }
    if (pt_failed) return pt_done();
    if (BYTE_ORDER != BIG_ENDIAN) { printf("NOTE: little-endian host: passes without the patch too, bug not observable here\n"); (void)pt_done(); return 3; }
    return pt_done();
}
