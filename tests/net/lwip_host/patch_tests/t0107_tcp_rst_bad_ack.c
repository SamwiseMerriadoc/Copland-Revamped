/* Patch 0107 (ours, RFC 9293 3.10.7.3 / RFC 793 pp.36, 66): a segment with an unacceptable ACK number on a connection in
 * SYN-RECEIVED or SYN-SENT is answered with <SEQ=SEG.ACK><CTL=RST>: RST alone, ack field 0 (2.2.1 sent RST|ACK with ack=SEG.SEQ+LEN). */
#include "ptest.h"

#define SYN 0x02
#define RST 0x04
#define ACK 0x10

struct rst { int ok; uint32_t seq, ack; unsigned flags; };
/* the first TCP frame we sent that has the RST bit (in SYN-SENT lwIP also resends its SYN right after the reset) */
static struct rst last(void)
{
    struct rst r = {0, 0, 0, 0};
    int i;
    for (i = 0; i < pt_nout; i++) {
        if (pt_out[i].d[14 + 9] == 6 && (pt_out[i].d[14 + 20 + 13] & RST)) {
            const uint8_t *t = pt_out[i].d + 14 + 20;
            r.ok = 1; r.seq = pt_get32(t + 4); r.ack = pt_get32(t + 8); r.flags = t[13];
            break;
        }
    }
    return r;
}

static err_t conn_cb(void *arg, struct tcp_pcb *pcb, err_t err) { (void)arg; (void)pcb; (void)err; return ERR_OK; }

int main(void)
{
    struct rst r; uint32_t isn; uint8_t f[200]; size_t n;
    printf("0107 tcp-rst-bad-ack-states\n");
    if (pt_init()) return 2;

    /* --- SYN-RECEIVED --- */
    printf("  -- SYN-RECEIVED, ACK with a wrong acknowledgment number\n");
    if (!pt_listen(7)) return 2;
    pt_seg(1000, 0, SYN, NULL, 0);
    if (pt_nout < 1 || (pt_out[0].d[14 + 20 + 13] & 0x12) != 0x12) { printf("no SYN|ACK\n"); return 2; }
    isn = pt_get32(pt_out[0].d + 14 + 20 + 4);
    pt_seg(1001, isn + 77, ACK, NULL, 0);
    r = last();
    printf("     got flags %02x seq %u ack %u (isn %u)\n", r.flags, (unsigned)r.seq, (unsigned)r.ack, (unsigned)isn);
    CHECK(r.ok && r.flags == RST, "SYN_RCVD bad ACK: RST without the ACK flag");
    CHECK(r.ok && r.seq == isn + 77, "SYN_RCVD bad ACK: SEQ = SEG.ACK");
    CHECK(r.ok && r.ack == 0, "SYN_RCVD bad ACK: acknowledgment field 0");

    /* --- SYN-SENT --- */
    printf("  -- SYN-SENT, SYN|ACK with a wrong acknowledgment number\n");
    {
        struct tcp_pcb *c = tcp_new(); ip_addr_t peer; uint32_t iss; unsigned sport;
        IP_ADDR4(&peer, PT_PEER_IP[0], PT_PEER_IP[1], PT_PEER_IP[2], PT_PEER_IP[3]);
        pt_clear_out();
        if (!c || tcp_connect(c, &peer, 9000, conn_cb) != ERR_OK) { printf("tcp_connect failed\n"); return 2; }
        sys_check_timeouts();
        if (pt_nout < 1 || pt_out[pt_nout - 1].d[14 + 9] != 6 || (pt_out[pt_nout - 1].d[14 + 20 + 13] & 0x12) != 0x02) {
            printf("no SYN seen\n"); return 3;
        }
        iss = pt_get32(pt_out[pt_nout - 1].d + 14 + 20 + 4);
        sport = pt_get16(pt_out[pt_nout - 1].d + 14 + 20);
        n = pt_tcp(f, 9000, sport, 5000, iss + 55, SYN | ACK, 4096, NULL, 0, NULL, 0);
        pt_clear_out(); pt_inject(f, n);
        r = last();
        printf("     got flags %02x seq %u ack %u (iss %u)\n", r.flags, (unsigned)r.seq, (unsigned)r.ack, (unsigned)iss);
        CHECK(r.ok && r.flags == RST, "SYN_SENT bad ACK: RST without the ACK flag");
        CHECK(r.ok && r.seq == iss + 55, "SYN_SENT bad ACK: SEQ = SEG.ACK");
        CHECK(r.ok && r.ack == 0, "SYN_SENT bad ACK: acknowledgment field 0");
    }
    return pt_done();
}
