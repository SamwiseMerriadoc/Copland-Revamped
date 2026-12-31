/* Patch 0007 (777e6d4): an out-of-order segment carrying a FIN is covered by an in-sequence segment that
 * fills the whole receive window. Unpatched: the FIN is copied onto it (length window+1): window underflow
 * (assertion "tcplen > rcv_wnd"). Patched: the FIN is not taken (it lies outside the window). */
#include "ptest.h"
int main(void)
{
    uint8_t buf[1500]; uint32_t base;
    printf("0007 tcp-fin-window\n");
    if (pt_init()) return 2;
    CHECK(pt_listen(pt_dport) != NULL, "listen");
    CHECK(pt_open() == 0, "connection established");
    pt_send_inseq(4500);
    CHECK(pt_acc->rcv_wnd == TCP_WND - 4500, "window shrunk to 1340");
    base = pt_acc->rcv_nxt;
    memset(buf, 0x63, sizeof buf);
    pt_seg(base + 100, pt_our_isn + 1, 0x11, buf, 50);         /* ACK|FIN, 50 bytes, out of order */
    CHECK(pt_acc->ooseq != NULL, "out-of-order FIN segment queued");
    pt_seg(base, pt_our_isn + 1, 0x10, buf, 1340);             /* in sequence, exactly the window */
    CHECK(pt_acc->rcv_wnd == 0, "window exactly used up (no wrap-around)");
    CHECK(!pt_got_fin && pt_acc->state == ESTABLISHED, "the FIN beyond the window was not accepted");
    return pt_done();
}
