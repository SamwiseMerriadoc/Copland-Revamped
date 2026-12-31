/* Patch 0006 (3b94c1a): out-of-order segment that starts inside the window and ends beyond its right edge.
 * Window is first shrunk to 840 bytes (rcv_nxt = base); an out-of-order segment at base+10 has 830 bytes of room.
 * Unpatched, a longer segment is queued untrimmed; when the 10-byte gap is filled rcv_wnd would go negative
 * (assertion "ooseq tcplen > rcv_wnd"). Cases: 1000 bytes (far past), 831 (ONE past the edge), 830 (exactly to the
 * edge), 829 + FIN (FIN exactly on the last window position: kept), 830 + FIN (FIN one beyond: dropped). */
#include "ptest.h"

static void scen(unsigned port, size_t len, int fin, size_t exp_len, int exp_fin, const char *name, int discriminating)
{
    uint8_t buf[1000]; uint32_t base;
    char msg[160];
    pt_sport = port;
    memset(buf, 0x62, sizeof buf);
    CHECK(pt_open() == 0, "connection established");
    if (!pt_acc) return;
    pt_send_inseq(5000);
    base = pt_acc->rcv_nxt;
    pt_seg(base + 10, pt_our_isn + 1, fin ? 0x11 : 0x10, buf, len);
    CHECK(pt_acc->ooseq != NULL, "out-of-order segment queued");
    if (pt_acc->ooseq) {
        snprintf(msg, sizeof msg, "%s: queued %u data bytes (expected %u)%s", name, (unsigned)pt_acc->ooseq->len,
                 (unsigned)exp_len, discriminating ? "" : " [sanity, same unpatched]");
        CHECK(pt_acc->ooseq->len == exp_len, msg);
        snprintf(msg, sizeof msg, "%s: FIN %s%s", name, exp_fin ? "kept" : "dropped", discriminating ? "" : " [sanity, same unpatched]");
        CHECK(((TCPH_FLAGS(pt_acc->ooseq->tcphdr) & TCP_FIN) != 0) == exp_fin, msg);
    }
    /* fill the gap -- only when the queued segment is not oversized: unpatched, that would trip lwIP's assertion and
     * abort the program, hiding the checks that come after (the oversize is already reported above) */
    if (pt_acc->ooseq && pt_acc->ooseq->len <= exp_len && ((TCPH_FLAGS(pt_acc->ooseq->tcphdr) & TCP_FIN) != 0) == exp_fin) {
        pt_seg(base, pt_our_isn + 1, 0x10, buf, 10);
        CHECK(pt_acc->rcv_wnd <= TCP_WND, "receive window did not wrap around");
    }
}

int main(void)
{
    uint8_t buf[1000]; uint32_t base;
    printf("0006 tcp-ooseq-trim\n");
    if (pt_init()) return 2;
    CHECK(pt_listen(pt_dport) != NULL, "listen");
    CHECK(pt_open() == 0, "connection established");
    pt_send_inseq(5000);
    CHECK(pt_acc->rcv_wnd == TCP_WND - 5000, "window shrunk to 840 (data not consumed)");
    base = pt_acc->rcv_nxt;
    memset(buf, 0x62, sizeof buf);
    pt_seg(base + 10, pt_our_isn + 1, 0x10, buf, 1000);        /* out of order, 170 bytes past the right edge */
    CHECK(pt_acc->ooseq != NULL, "out-of-order segment queued");
    CHECK(pt_acc->ooseq == NULL || pt_acc->ooseq->len <= 830, "queued segment trimmed to the window (<= 830 bytes)");
    if (pt_acc->ooseq && pt_acc->ooseq->len <= 830) {          /* fill the gap (not when oversized: unpatched, the assertion would abort) */
        pt_seg(base, pt_our_isn + 1, 0x10, buf, 10);
        CHECK(pt_acc->rcv_wnd <= TCP_WND, "receive window did not wrap around");
        CHECK(pt_acc->rcv_wnd == 0 && pt_acc->rcv_nxt == base + 840, "all 840 bytes of window used, nothing beyond");
    }

    scen(5001, 831, 0, 830, 0, "one past the edge", 1);
    scen(5002, 830, 0, 830, 0, "exactly to the edge", 0);
    scen(5003, 829, 1, 829, 1, "829 data + FIN on the last position", 0);
    scen(5004, 830, 1, 830, 0, "830 data + FIN one beyond", 1);
    return pt_done();
}
