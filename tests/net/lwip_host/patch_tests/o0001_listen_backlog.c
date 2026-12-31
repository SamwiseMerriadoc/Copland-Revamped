/* Option test o0001 (our option TCP_LISTEN_BACKLOG 1, design decision, see tests/netconf/GIVE_UP_TIMES.md): what the listen backlog really does in lwIP 2.2.1.
 *
 * Source (tcp_in.c tcp_listen_input, tcp.c tcp_backlog_*): a listener counts `accepts_pending`. It is raised when a SYN creates a
 * SYN_RCVD pcb, lowered when the handshake completes (just before the accept callback runs), raised again if the callback calls
 * tcp_backlog_delayed(newpcb) ("the program has not really accepted yet") and lowered by tcp_backlog_accepted(pcb), or by closing /
 * aborting / purging that pcb. A SYN that arrives while accepts_pending >= backlog is DROPPED SILENTLY: no SYN-ACK, no RST (the peer's
 * SYN timer retries). tcp_listen() uses TCP_DEFAULT_LISTEN_BACKLOG (0xff); tcp_listen_with_backlog(pcb, 0) means 1.
 * With TCP_LISTEN_BACKLOG 0 (NOBL=1 build) the backlog argument is ignored and the delayed/accepted calls compile to nothing:
 * the only limit left is the pcb pool (MEMP_NUM_TCP_PCB).
 */
#include "ptest.h"

static struct tcp_pcb *held[8];
static int nheld;
static err_t acc_delay_cb(void *arg, struct tcp_pcb *n, err_t e)
{
    (void)arg;
    if (e != ERR_OK || n == NULL) return e;
    tcp_backlog_delayed(n);                      /* "not accepted by the program yet": stays counted against the backlog */
    if (nheld < 8) held[nheld++] = n;
    tcp_recv(n, pt_recv_cb);
    return ERR_OK;
}

static int flags_of(int i) { return pt_out[i].d[14 + 20 + 13]; }

/* SYN from peer port sport; returns 1 when a SYN|ACK came back, 0 when nothing was sent, -1 for anything else (RST, ...) */
static int syn(unsigned sport, uint32_t *isn)
{
    pt_sport = sport; pt_dport = 7;
    pt_seg(1000, 0, 0x02, NULL, 0);
    if (pt_nout == 0) return 0;
    if (pt_nout == 1 && (flags_of(0) & 0x17) == 0x12) { if (isn) *isn = pt_get32(pt_out[0].d + 14 + 20 + 4); return 1; }
    return -1;
}
static void ack(unsigned sport, uint32_t isn) { pt_sport = sport; pt_dport = 7; pt_seg(1001, isn + 1, 0x10, NULL, 0); }

#if TCP_LISTEN_BACKLOG
static unsigned pending(struct tcp_pcb *l) { return ((struct tcp_pcb_listen *)l)->accepts_pending; }
static unsigned limit(struct tcp_pcb *l)   { return ((struct tcp_pcb_listen *)l)->backlog; }
#endif

int main(void)
{
    struct tcp_pcb *l, *l2, *p;
    uint32_t isn[8];
    int r;
    printf("o0001 listen backlog (TCP_LISTEN_BACKLOG=%d)\n", (int)TCP_LISTEN_BACKLOG);
    if (pt_init()) return 2;

    l = tcp_new(); tcp_bind(l, IP_ADDR_ANY, 7);
    l = tcp_listen_with_backlog(l, 2);
    if (!l) { printf("listen failed\n"); return 2; }
    tcp_accept(l, acc_delay_cb);
#if TCP_LISTEN_BACKLOG
    CHECK(limit(l) == 2, "tcp_listen_with_backlog(pcb, 2) stores backlog 2");
#endif
    /* two full handshakes, the program holds both back */
    r = syn(5001, &isn[0]); CHECK(r == 1, "handshake 1: SYN answered with SYN|ACK");
    ack(5001, isn[0]);      CHECK(nheld == 1, "handshake 1: accept callback ran");
    r = syn(5002, &isn[1]); CHECK(r == 1, "handshake 2: SYN answered with SYN|ACK");
    ack(5002, isn[1]);      CHECK(nheld == 2, "handshake 2: accept callback ran");
#if TCP_LISTEN_BACKLOG
    CHECK(pending(l) == 2, "two delayed connections count against the backlog (accepts_pending 2)");
    r = syn(5003, &isn[2]);
    CHECK(r == 0, "handshake 3: SYN over the backlog is dropped silently (no SYN|ACK, no RST)");
    r = syn(5003, &isn[2]);
    CHECK(r == 0, "handshake 3: the peer's SYN retransmission is dropped as well");
    CHECK(pending(l) == 2, "dropped SYNs create no pcb and change nothing");
    /* the program takes connection 1: one slot is free again */
    tcp_backlog_accepted(held[0]);
    CHECK(pending(l) == 1, "tcp_backlog_accepted() frees one slot");
    r = syn(5003, &isn[2]);
    CHECK(r == 1, "handshake 3 now succeeds after a slot was freed");
    ack(5003, isn[2]);
    CHECK(nheld == 3 && pending(l) == 2, "handshake 3 completed, two delayed connections again");
    /* aborting a delayed connection frees its slot too (tcp_pcb_purge) */
    tcp_abort(held[1]);
    CHECK(pending(l) == 1, "aborting a delayed connection frees its slot");
    /* a connection that is only SYN_RCVD counts too: backlog 2, two half-open handshakes fill it */
    r = syn(5004, &isn[3]); CHECK(r == 1, "SYN 4 answered (slot free)");
    r = syn(5005, &isn[4]); CHECK(r == 0, "SYN 5 dropped: SYN_RCVD 4 + one delayed connection = 2 = backlog");
    CHECK(pending(l) == 2, "SYN_RCVD pcb counted (accepts_pending 2)");
#else
    /* TCP_LISTEN_BACKLOG 0: the argument is ignored, nothing counts; only the pcb pool limits */
    r = syn(5003, &isn[2]);
    CHECK(r == 1, "without the option the third SYN is answered (backlog argument ignored)");
    ack(5003, isn[2]);
    CHECK(nheld == 3, "without the option all three connections are accepted: unlimited up to MEMP_NUM_TCP_PCB");
    tcp_backlog_accepted(held[0]);   /* compiles to nothing */
#endif
    (void)held; (void)p;

    /* defaults */
    l2 = tcp_new(); tcp_bind(l2, IP_ADDR_ANY, 9);
    l2 = tcp_listen(l2);
    CHECK(l2 != NULL, "tcp_listen() works");
#if TCP_LISTEN_BACKLOG
    CHECK(limit(l2) == TCP_DEFAULT_LISTEN_BACKLOG, "tcp_listen() uses TCP_DEFAULT_LISTEN_BACKLOG (0xff): no practical limit, as before the option");
    tcp_close(l2);
    l2 = tcp_new(); tcp_bind(l2, IP_ADDR_ANY, 9);
    l2 = tcp_listen_with_backlog(l2, 0);
    CHECK(l2 && limit(l2) == 1, "backlog argument 0 means 1 (tcp_backlog_set)");
#endif
    return pt_done();
}
