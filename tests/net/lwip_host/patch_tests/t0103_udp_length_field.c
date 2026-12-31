/* Patch 0103 (ours, RFC 768): the UDP length field is honoured. Length < 8 or > IP payload: dropped;
 * length < IP payload: data cut to the length field and the checksum covers the UDP length only. */
#include "ptest.h"
#include "lwip/udp.h"

static int got; static unsigned got_len; static uint8_t got_data[64];
static void recv_cb(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    (void)arg; (void)pcb; (void)addr; (void)port;
    got++; got_len = p->tot_len;
    pbuf_copy_partial(p, got_data, sizeof got_data, 0);
    pbuf_free(p);
}

/* frame with `datalen` bytes after the UDP header (0x41.. then 0xEE), length field `lenfield`, checksum
 * summed over `covered` bytes of UDP datagram (with that number as pseudo-header length), or 0 = none */
static size_t frame(uint8_t *f, unsigned lenfield, size_t datalen, size_t covered, int nochecksum)
{
    size_t n = pt_eth(f, PT_OUR_MAC, PT_PEER_MAC, 0x0800), i;
    uint8_t *ip = f + n, *u = ip + 20; unsigned c;
    pt_put16(u, 4000); pt_put16(u + 2, 7777); pt_put16(u + 4, lenfield); pt_put16(u + 6, 0);
    for (i = 0; i < datalen; i++) u[8 + i] = (uint8_t)(i < 4 ? 0x41 + i : 0xEE);
    pt_ip_hdr(ip, 8 + datalen, 0x2222, 0, 17, PT_PEER_IP, PT_OUR_IP);
    if (!nochecksum) {
        c = (~pt_l4_sum(ip, u, covered, 17)) & 0xffff;
        pt_put16(u + 6, c ? c : 0xffff);
    }
    return n + 20 + 8 + datalen;
}
static void send_frame(size_t n, const uint8_t *f) { got = 0; got_len = 0; pt_clear_out(); pt_inject(f, n); }

int main(void)
{
    uint8_t f[200]; size_t n; struct udp_pcb *u;
    printf("0103 udp-length-field\n");
    if (pt_init()) return 2;
    u = udp_new(); udp_bind(u, IP_ADDR_ANY, 7777); udp_recv(u, recv_cb, NULL);

    n = frame(f, 8 + 4, 4, 8 + 4, 0); send_frame(n, f);
    CHECK(got == 1 && got_len == 4, "A normal datagram: delivered, 4 bytes");

    n = frame(f, 7, 4, 8 + 4, 0); send_frame(n, f);
    CHECK(got == 0, "B length field 7 (< 8): dropped");
    n = frame(f, 0, 4, 8 + 4, 0); send_frame(n, f);
    CHECK(got == 0, "B' length field 0: dropped");
    n = frame(f, 8 + 4 + 10, 4, 8 + 4, 0); send_frame(n, f);
    CHECK(got == 0, "C length field larger than the IP payload: dropped");

    n = frame(f, 8 + 4, 4 + 6, 8 + 4, 0); send_frame(n, f);
    CHECK(got == 1 && got_len == 4, "D trailer after the UDP length, checksum over UDP length: delivered, cut to 4 bytes");
    if (got == 1) CHECK(memcmp(got_data, "ABCD", 4) == 0, "D data intact");
    n = frame(f, 8 + 4, 4 + 6, 0, 1); send_frame(n, f);
    CHECK(got == 1 && got_len == 4, "E trailer, checksum field 0: delivered, cut to 4 bytes (trailer not handed over)");
    n = frame(f, 8 + 4, 4 + 6, 8 + 4 + 6, 0); send_frame(n, f);
    CHECK(got == 0, "F checksum covering the trailer (wrong by RFC 768): dropped");
    return pt_done();
}
