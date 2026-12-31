/* Patch 0105 (ours, RFC 6298 5.5 / RFC 1122 4.2.3.1): the retransmission timeout of a SYN doubles for each
 * retransmission (3 s, 6 s, 12 s ...). lwIP 2.2.1 excludes SYN_SENT from the back-off: every 3 s. The connect
 * attempt must also last at least 3 minutes (RFC 1122 4.2.3.5) before the error callback runs. */
#include "ptest.h"

static int err_called; static err_t err_val; static unsigned long err_ms;
static unsigned long now_ms;
static void err_cb(void *arg, err_t e) { (void)arg; err_called++; err_val = e; err_ms = now_ms; }
static err_t conn_cb(void *arg, struct tcp_pcb *p, err_t e) { (void)arg; (void)p; (void)e; return ERR_OK; }

int main(void)
{
    struct tcp_pcb *pcb; ip_addr_t peer; unsigned long t[16]; int nsyn = 0, i; unsigned long gaps[16];
    printf("0105 syn-backoff\n");
    if (pt_init()) return 2;
    pcb = tcp_new(); tcp_err(pcb, err_cb);
    IP_ADDR4(&peer, 192, 168, 7, 50);
    pt_clear_out();
    if (tcp_connect(pcb, &peer, 80, conn_cb) != ERR_OK) { printf("connect failed\n"); return 2; }
    for (now_ms = 0; now_ms <= 400000 && !err_called; now_ms += 50) {
        int k;
        if (now_ms) { net_port_host_time_advance_ms(50); sys_check_timeouts(); }
        for (k = 0; k < pt_nout; k++)
            if (pt_out[k].len > 14 + 20 + 13 && pt_out[k].d[14 + 9] == 6 && (pt_out[k].d[14 + 20 + 13] & 0x12) == 0x02 && nsyn < 16) t[nsyn++] = now_ms;
        pt_clear_out();
    }
    printf("  SYN sent at (s):");
    for (i = 0; i < nsyn; i++) printf(" %.2f", (double)t[i] / 1000.0);
    printf("\n  gaps (s):");
    for (i = 1; i < nsyn; i++) { gaps[i] = t[i] - t[i - 1]; printf(" %.2f", (double)gaps[i] / 1000.0); }
    printf("\n  error callback after %.2f s (err %d)\n", (double)err_ms / 1000.0, (int)err_val);
    CHECK(nsyn == 7, "initial SYN + 6 retransmissions (TCP_SYNMAXRTX)");
    if (nsyn >= 4) {
        CHECK(gaps[2] >= gaps[1] * 2 - 600 && gaps[2] <= gaps[1] * 2 + 600, "second gap is twice the first");
        CHECK(gaps[3] >= gaps[2] * 2 - 800 && gaps[3] <= gaps[2] * 2 + 800, "third gap is twice the second");
    }
    CHECK(gaps[1] >= 2500 && gaps[1] <= 3600, "first retransmission after about 3 s");
    CHECK(err_called == 1 && err_ms >= 180000, "connect gives up not before 3 minutes (RFC 1122 4.2.3.5)");
    return pt_done();
}
