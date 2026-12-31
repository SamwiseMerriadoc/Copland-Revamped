/* Patch 0106 (ours, RFC 7126; with IP_OPTIONS_ALLOWED=1 in lwipopts.h): harmless IP options are skipped,
 * source routing (LSRR 0x83, SSRR 0x89) and malformed option lists are dropped. Unpatched lwIP delivers all of them.
 * Test traffic: UDP datagram to a bound port with the options in the IP header. */
#include "ptest.h"
#include "lwip/udp.h"

static int got; static unsigned got_len; static uint8_t got_data[16];
static void recv_cb(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    (void)arg; (void)pcb; (void)addr; (void)port;
    got++; got_len = p->tot_len; pbuf_copy_partial(p, got_data, sizeof got_data, 0); pbuf_free(p);
}

/* IPv4 header with `optlen` bytes of options (multiple of 4), UDP datagram "WXYZ" to port 7777 */
static size_t frame(uint8_t *f, const uint8_t *opt, size_t optlen)
{
    size_t n = pt_eth(f, PT_OUR_MAC, PT_PEER_MAC, 0x0800), tot = 20 + optlen + 8 + 4;
    uint8_t *ip = f + n, *u = ip + 20 + optlen; unsigned c;
    ip[0] = (uint8_t)(0x40 | ((20 + optlen) / 4)); ip[1] = 0; pt_put16(ip + 2, (unsigned)tot); pt_put16(ip + 4, 0x2222); pt_put16(ip + 6, 0);
    ip[8] = 64; ip[9] = 17; pt_put16(ip + 10, 0); memcpy(ip + 12, PT_PEER_IP, 4); memcpy(ip + 16, PT_OUR_IP, 4);
    if (optlen) memcpy(ip + 20, opt, optlen);
    pt_put16(ip + 10, (~pt_sum16(ip, 20 + optlen, 0)) & 0xffff);
    pt_put16(u, 4000); pt_put16(u + 2, 7777); pt_put16(u + 4, 12); pt_put16(u + 6, 0); memcpy(u + 8, "WXYZ", 4);
    c = (~pt_l4_sum(ip, u, 12, 17)) & 0xffff; pt_put16(u + 6, c ? c : 0xffff);
    return n + tot;
}
static int send_opts(const uint8_t *opt, size_t optlen)
{
    uint8_t f[200]; size_t n = frame(f, opt, optlen);
    got = 0; pt_clear_out(); pt_inject(f, n);
    return got;
}

int main(void)
{
    struct udp_pcb *u; int r;
    printf("0106 ip-options\n");
    if (pt_init()) return 2;
    u = udp_new(); udp_bind(u, IP_ADDR_ANY, 7777); udp_recv(u, recv_cb, NULL);

    r = send_opts(NULL, 0);
    CHECK(r == 1 && got_len == 4 && memcmp(got_data, "WXYZ", 4) == 0, "no options: delivered");
    { static const uint8_t o[] = {1, 1, 1, 0};                      /* NOP NOP NOP EOL */
      r = send_opts(o, sizeof o); CHECK(r == 1 && got_len == 4, "NOP/EOL padding: delivered (options skipped)"); }
    { static const uint8_t o[] = {0, 0, 0, 0};                      /* EOL then padding */
      r = send_opts(o, sizeof o); CHECK(r == 1, "EOL only: delivered"); }
    { static const uint8_t o[] = {7, 7, 4, 0, 0, 0, 0, 0};          /* Record Route, 7 bytes, pointer 4 */
      r = send_opts(o, sizeof o); CHECK(r == 1 && got_len == 4, "Record Route: delivered (options skipped)"); }
    { static const uint8_t o[] = {0x94, 4, 0, 0};                   /* Router Alert */
      r = send_opts(o, sizeof o); CHECK(r == 1, "Router Alert: delivered"); }
    { static const uint8_t o[] = {1, 0x83, 7, 4, 10, 1, 2, 3};      /* NOP, LSRR with one hop */
      r = send_opts(o, sizeof o); CHECK(r == 0, "LSRR (0x83): dropped"); }
    { static const uint8_t o[] = {0x89, 7, 4, 10, 1, 2, 3, 0};      /* SSRR */
      r = send_opts(o, sizeof o); CHECK(r == 0, "SSRR (0x89): dropped"); }
    { static const uint8_t o[] = {7, 3, 4, 1, 0x83, 3, 4, 0};       /* Record Route then LSRR behind it */
      r = send_opts(o, sizeof o); CHECK(r == 0, "LSRR after another option: dropped"); }
    { static const uint8_t o[] = {0x44, 0, 0, 0};                   /* option with length 0 */
      r = send_opts(o, sizeof o); CHECK(r == 0, "option length 0: dropped (malformed)"); }
    { static const uint8_t o[] = {1, 1, 1, 0x44};                   /* type byte with no length byte */
      r = send_opts(o, sizeof o); CHECK(r == 0, "option without length byte: dropped (malformed)"); }
    { static const uint8_t o[] = {0x44, 9, 0, 0};                   /* length past the header */
      r = send_opts(o, sizeof o); CHECK(r == 0, "option length past the header: dropped (malformed)"); }
    { static const uint8_t o[] = {0, 0x83, 7, 4, 10, 1, 2, 3};      /* LSRR hidden behind EOL: not an option */
      r = send_opts(o, sizeof o); CHECK(r == 1, "bytes after EOL are padding, not options: delivered"); }
    r = send_opts(NULL, 0);
    CHECK(r == 1, "a plain datagram is still delivered afterwards");
    return pt_done();
}
