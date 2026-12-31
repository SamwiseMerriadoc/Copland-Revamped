/* Patch 0003 (d5523bb): ip4_input with a first pbuf shorter than an IP header read bytes 2-3 (the length)
 * behind a 1- or 2-byte buffer. Exact heap blocks of 1, 2, 3 and 19 bytes + ASan. */
#include "ptest.h"
int main(void)
{
    static const size_t sizes[4] = {1, 2, 3, 19};
    uint8_t b[20]; int i;
    printf("0003 ip4-input-version-length\n");
    if (pt_init()) return 2;
    memset(b, 0, sizeof b); b[0] = 0x45;
    pt_clear_out();
    for (i = 0; i < 4; i++) {
        struct pbuf *p = pt_exact_pbuf(b, sizes[i]);
        err_t e = ip4_input(p, &pt_if);
        CHECK(e == ERR_OK, "short packet: ip4_input returns ERR_OK (and frees it)");
    }
    CHECK(pt_nout == 0, "nothing sent");
    pt_free_all();
    return pt_done();
}
