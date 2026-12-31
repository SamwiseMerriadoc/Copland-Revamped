/* Patch 0108 (ours, RFC 1035 4.1.1 / RFC 2308 2.1): RCODE 3 ("name does not exist") from a DNS server ends the lookup;
 * it is not repeated at the next server. SERVFAIL (2) and REFUSED (5) still go on to the backup server. */
#include "ptest.h"
#include "lwip/dns.h"
#include "lwip/udp.h"

static int found_cnt, found_ok;
static void found_cb(const char *name, const ip_addr_t *a, void *arg)
{
    (void)name; (void)arg; found_cnt++; found_ok = (a != NULL && !ip_addr_isany(a));
}

/* did a frame leave for host .last (a DNS query to it, or the ARP request for its address)? */
static int sent_to(unsigned last)
{
    int i;
    for (i = 0; i < pt_nout; i++) {
        const uint8_t *d = pt_out[i].d;
        if (pt_get16(d + 12) == 0x0800 && d[14 + 9] == 17 && d[14 + 19] == last) return 1;
        if (pt_get16(d + 12) == 0x0806 && d[14 + 24 + 3] == last) return 1;
    }
    return 0;
}

/* reply to the last captured query with the given RCODE and no answer, from its destination address */
static int last_q;
static size_t reply(uint8_t *f, unsigned rcode, const char *name, unsigned *dst_last)
{
    const uint8_t *q = pt_out[last_q].d; uint8_t d[100]; size_t n = 12; const char *s = name; uint8_t from[4];
    memcpy(from, q + 14 + 16, 4); *dst_last = from[3];
    memset(d, 0, sizeof d);
    pt_put16(d, pt_get16(q + 14 + 20 + 8)); d[2] = 0x81; d[3] = (uint8_t)(0x80 | rcode); pt_put16(d + 4, 1);
    while (*s) { const char *e = strchr(s, '.'); size_t l = e ? (size_t)(e - s) : strlen(s); d[n++] = (uint8_t)l; memcpy(d + n, s, l); n += l; s += l + (e ? 1 : 0); }
    d[n++] = 0; pt_put16(d + n, 1); pt_put16(d + n + 2, 1); n += 4;
    return pt_udp(f, 53, pt_get16(q + 14 + 20), d, n, from, PT_OUR_IP);
}

int main(void)
{
    ip_addr_t s0, s1, a; uint8_t f[300]; size_t n; unsigned last, nq; err_t e;
    printf("0108 dns-nxdomain-final\n");
    if (pt_init()) return 2;
    IP_ADDR4(&s0, 192, 168, 7, 50); IP_ADDR4(&s1, 192, 168, 7, 51);
    dns_setserver(0, &s0); dns_setserver(1, &s1);
    pt_learn_peer();

    /* NXDOMAIN from server 0: final, nothing goes to server 1 */
    pt_clear_out(); e = dns_gethostbyname("nx.test", &a, found_cb, NULL);
    CHECK(e == ERR_INPROGRESS && pt_nout >= 1, "query sent to server 0"); last_q = pt_nout - 1;
    CHECK(pt_out[pt_nout - 1].d[14 + 19] == 50, "...and it is server 0");
    n = reply(f, 3, "nx.test", &last); pt_clear_out(); pt_inject(f, n);
    CHECK(found_cnt == 1 && !found_ok, "NXDOMAIN ends the lookup at once with 'not found'");
    CHECK(!sent_to(51), "nothing was sent to the second server");

    /* SERVFAIL from server 0: the backup server is asked */
    found_cnt = 0;
    pt_clear_out(); e = dns_gethostbyname("sf.test", &a, found_cb, NULL);
    CHECK(e == ERR_INPROGRESS && pt_nout >= 1, "query 2 sent"); last_q = pt_nout - 1;
    n = reply(f, 2, "sf.test", &last); pt_clear_out(); pt_inject(f, n);
    CHECK(found_cnt == 0 && sent_to(51), "SERVFAIL: the lookup goes on to server 1 (its ARP request or the query itself)");
    nq = 0;
    { int i; for (i = 0; i < pt_nout; i++) if (pt_get16(pt_out[i].d + 12) == 0x0806) nq = 1; }
    if (nq) { /* the peer .51 answers the ARP request, then lwIP sends the query */
        uint8_t a2[64]; size_t m; static const uint8_t mac1[6] = {2, 0, 0, 0, 0, 51}; static const uint8_t ip1[4] = {192, 168, 7, 51};
        m = pt_eth(a2, pt_out[0].d + 6, mac1, 0x0806);
        pt_put16(a2 + m, 1); pt_put16(a2 + m + 2, 0x0800); a2[m + 4] = 6; a2[m + 5] = 4; pt_put16(a2 + m + 6, 2);
        memcpy(a2 + m + 8, mac1, 6); memcpy(a2 + m + 14, ip1, 4); memcpy(a2 + m + 18, pt_out[0].d + 6, 6); memcpy(a2 + m + 24, PT_OUR_IP, 4);
        pt_clear_out(); pt_inject(a2, m + 28);
        { int i; last_q = -1; for (i = 0; i < pt_nout; i++) if (pt_get16(pt_out[i].d + 12) == 0x0800 && pt_out[i].d[14 + 19] == 51) last_q = i; }
    }
    CHECK(last_q >= 0 && pt_out[last_q].d[14 + 19] == 51, "...and the query reaches server 1");
    if (last_q >= 0) { n = reply(f, 3, "sf.test", &last); pt_inject(f, n); }
    CHECK(last == 51 && found_cnt == 1 && !found_ok, "NXDOMAIN from server 1 ends it as well");
    return pt_done();
}
