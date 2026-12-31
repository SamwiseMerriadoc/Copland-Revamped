/* Option test o0002 (LWIP_TCP_KEEPALIVE 1, TCP_KEEPIDLE/INTVL/CNT_DEFAULT = 60 s / 10 s / 6, design decision, see tests/netconf/GIVE_UP_TIMES.md):
 *  - a new connection has keep-alive OFF (SOF_KEEPALIVE not set): nothing is sent on an idle connection for 10 minutes;
 *  - the per-connection fields hold the project defaults;
 *  - after ip_set_option(pcb, SOF_KEEPALIVE) the first probe goes out after 60 s idle, then every 10 s, and after 6 unanswered probes
 *    the connection is aborted (tcp_err callback ERR_ABRT) at 60 + 6 x 10 = 120 s (+ up to one 500 ms slow-timer tick). */
#include "ptest.h"

static int err_called; static err_t err_val; static unsigned long err_ms, now_ms;
static void err_cb(void *arg, err_t e) { (void)arg; err_called++; err_val = e; err_ms = now_ms; }

/* run `ms` of virtual time in 50 ms steps, count idle probes (pure ACK, no data) and RSTs */
static int nprobe, nrst; static unsigned long probe_at[16];
static void run(unsigned long ms)
{
    unsigned long end = now_ms + ms; int k;
    pt_clear_out();
    while (now_ms < end && !err_called) {
        now_ms += 50; net_port_host_time_advance_ms(50); sys_check_timeouts();
        for (k = 0; k < pt_nout; k++) {
            unsigned f = pt_out[k].d[14 + 20 + 13];
            if (pt_out[k].len >= 14 + 40 && pt_out[k].d[14 + 9] == 6) {
                if (f & 0x04) nrst++;
                else if ((f & 0x17) == 0x10 && nprobe < 16) probe_at[nprobe++] = now_ms;
            }
        }
        pt_clear_out();
    }
}

int main(void)
{
    struct tcp_pcb *l;
    int i;
    printf("o0002 keep-alive defaults (LWIP_TCP_KEEPALIVE=%d)\n", (int)LWIP_TCP_KEEPALIVE);
    if (pt_init()) return 2;
    l = pt_listen(7);
    if (!l || pt_open()) { printf("no connection\n"); return 2; }
    tcp_err(pt_acc, err_cb);
    CHECK(!ip_get_option(pt_acc, SOF_KEEPALIVE), "keep-alive is off by default (SOF_KEEPALIVE not set)");
    CHECK(pt_acc->keep_idle == 60000UL, "keep_idle default 60000 ms");
    CHECK(pt_acc->keep_intvl == 10000UL, "keep_intvl default 10000 ms");
    CHECK(pt_acc->keep_cnt == 6, "keep_cnt default 6");
    now_ms = 0;
    run(600000UL);
    CHECK(nprobe == 0 && nrst == 0 && !err_called, "off: an idle connection sends nothing and is not given up for 10 minutes");

    pt_learn_peer();                                        /* the ARP entry of the peer has expired during the idle run (ARP_MAXAGE 300 s) */
    pt_seg(pt_peer_next, pt_our_isn + 1, 0x10, NULL, 0);   /* the peer speaks: the idle time starts now (a keep-alive turned on after 10 idle minutes would fire at once) */
    ip_set_option(pt_acc, SOF_KEEPALIVE);
    nprobe = 0; now_ms = 0;
    run(300000UL);
    printf("  probes at (s):");
    for (i = 0; i < nprobe; i++) printf(" %.2f", (double)probe_at[i] / 1000.0);
    printf("\n  tcp_err ERR_ABRT after %.2f s, RSTs sent: %d\n", (double)err_ms / 1000.0, nrst);
    CHECK(nprobe == 6, "on: 6 probes");
    CHECK(nprobe >= 1 && probe_at[0] >= 60000 && probe_at[0] <= 61500, "first probe after about 60 s idle");
    if (nprobe >= 2) CHECK(probe_at[1] - probe_at[0] >= 9500 && probe_at[1] - probe_at[0] <= 11000, "then every 10 s");
    CHECK(err_called == 1 && err_val == ERR_ABRT, "the program gets ERR_ABRT");
    CHECK(err_ms >= 119500 && err_ms <= 121500, "after 60 + 6 x 10 = 120 s");
    CHECK(nrst >= 1, "an RST is sent when the connection is given up");
    return pt_done();
}
