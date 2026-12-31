/* Patch 0104 (ours, RFC 793 / RFC 9293 3.10.7.1): the reset sent for a segment that belongs to no connection is
 *   segment had ACK:     <SEQ=SEG.ACK><CTL=RST>                    (no ACK flag, ack field 0)
 *   segment had no ACK:  <SEQ=0><ACK=SEG.SEQ+SEG.LEN><CTL=RST,ACK>                                   */
#include "ptest.h"

struct rst { int ok; uint32_t seq, ack; unsigned flags; };
static struct rst last(void)
{
    struct rst r = {0, 0, 0, 0};
    if (pt_nout == 1 && pt_out[0].d[14 + 9] == 6) {
        const uint8_t *t = pt_out[0].d + 14 + 20;
        r.ok = 1; r.seq = pt_get32(t + 4); r.ack = pt_get32(t + 8); r.flags = t[13];
    }
    return r;
}
static struct rst send(unsigned dport, uint32_t seq, uint32_t ack, unsigned flags, size_t dlen)
{
    uint8_t f[200], d[8] = {1, 2, 3, 4, 5, 6, 7, 8}; size_t n;
    n = pt_tcp(f, 6000, dport, seq, ack, flags, 4096, NULL, 0, d, dlen);
    pt_clear_out(); pt_inject(f, n);
    return last();
}
#define SYN 0x02
#define RST 0x04
#define ACK 0x10
#define FIN 0x01
#define PSH 0x08

int main(void)
{
    struct rst r; unsigned port; int pass;
    printf("0104 tcp-rst-closed-port\n");
    if (pt_init()) return 2;
    for (pass = 0; pass < 2; pass++) {       /* pass 0: closed port 99, pass 1: a listening port 7 (only ACK segments get a reset there) */
        port = pass ? 7 : 99;
        if (pass && !pt_listen(7)) return 2;
        printf("  -- %s\n", pass ? "listening port 7, segments with ACK" : "closed port 99");
        r = send(port, 500, 7777, ACK, 0);
        CHECK(r.ok && r.flags == RST && r.seq == 7777 && r.ack == 0, "ACK segment: <SEQ=SEG.ACK><RST>, no ACK flag, ack field 0");
        printf("     got flags %02x seq %u ack %u\n", r.flags, (unsigned)r.seq, (unsigned)r.ack);
        r = send(port, 500, 7777, ACK | PSH, 5);
        CHECK(r.ok && r.flags == RST && r.seq == 7777 && r.ack == 0, "ACK+data segment: <SEQ=SEG.ACK><RST>");
        r = send(port, 500, 4242, SYN | ACK, 0);
        CHECK(r.ok && r.flags == RST && r.seq == 4242 && r.ack == 0, "SYN|ACK segment: <SEQ=SEG.ACK><RST>");
        if (pass) break;
        r = send(port, 500, 0, SYN, 0);
        CHECK(r.ok && r.flags == (RST | ACK) && r.seq == 0 && r.ack == 501, "SYN: <SEQ=0><ACK=SEG.SEQ+1><RST,ACK>");
        printf("     got flags %02x seq %u ack %u\n", r.flags, (unsigned)r.seq, (unsigned)r.ack);
        r = send(port, 500, 0x12345678u, SYN, 0);
        CHECK(r.ok && r.flags == (RST | ACK) && r.seq == 0 && r.ack == 501, "SYN with a nonzero ack field but no ACK flag: SEQ is 0, not the ack field");
        r = send(port, 500, 0, FIN, 0);
        CHECK(r.ok && r.flags == (RST | ACK) && r.seq == 0 && r.ack == 501, "FIN without ACK: <SEQ=0><ACK=SEG.SEQ+1><RST,ACK>");
        r = send(port, 500, 0, PSH, 5);
        CHECK(r.ok && r.flags == (RST | ACK) && r.seq == 0 && r.ack == 505, "data without ACK: ack = SEG.SEQ + 5");
        r = send(port, 500, 7777, RST | ACK, 0);
        CHECK(pt_nout == 0, "a RST gets no reply");
    }
    return pt_done();
}
