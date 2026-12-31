/* Patch 0005 (6a3a944): in SYN_RCVD an ACK with the right acknowledgement number but a sequence number far
 * outside the receive window completed the handshake. Patched: not accepted, an ACK is sent, and the correct
 * ACK afterwards still completes it. */
#include "ptest.h"
int main(void)
{
    struct tcp_pcb *l;
    printf("0005 tcp-synrcvd-window\n");
    if (pt_init()) return 2;
    l = pt_listen(pt_dport);
    CHECK(l != NULL, "listen");
    pt_seg(1000, 0, 0x02, NULL, 0);
    CHECK(pt_nout == 1 && (pt_out[0].d[14 + 20 + 13] & 0x12) == 0x12, "SYN -> SYN|ACK");
    pt_our_isn = pt_get32(pt_out[0].d + 14 + 20 + 4);
    pt_acc = NULL;
    /* window edges: rcv_nxt = 1001, SYN_RCVD window = TCP_WND, so the last acceptable sequence number is 1001+TCP_WND-1 */
    pt_seg(1001 + TCP_WND, pt_our_isn + 1, 0x10, NULL, 0);    /* ONE BEYOND the right edge */
    CHECK(pt_acc == NULL, "ACK with seqno exactly one beyond the right window edge: not accepted");
    pt_seg(1001 - 1, pt_our_isn + 1, 0x10, NULL, 0);          /* ONE BELOW rcv_nxt */
    CHECK(pt_acc == NULL, "ACK with seqno exactly one below rcv_nxt: not accepted");
    pt_seg(1001 + 50000, pt_our_isn + 1, 0x10, NULL, 0);      /* ackno right, seqno 50000 beyond the window */
    CHECK(pt_acc == NULL, "ACK with seqno outside the window does not complete the handshake");
    CHECK(pt_nout >= 1 && (pt_out[0].d[14 + 20 + 13] & 0x17) == 0x10, "an ACK (no SYN/FIN/RST) is sent in answer");
    pt_seg(1001 - 70000, pt_our_isn + 1, 0x10, NULL, 0);      /* far below rcv_nxt */
    CHECK(pt_acc == NULL, "ACK with seqno far below the window: not accepted either");
    pt_seg(1001 + TCP_WND - 1, pt_our_isn + 1, 0x10, NULL, 0);   /* LAST sequence number inside the window */
    CHECK(pt_acc != NULL, "ACK at the last sequence number of the window (edge, accepted) completes the handshake"
                          " (sanity: the unpatched code accepts it too)");
    return pt_done();
}
