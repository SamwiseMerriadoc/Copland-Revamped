/* Patch 0109 (ours): dns_flush_cache() empties the DNS answer cache and ends every lookup in flight, each callback ONCE.
 * Unpatched, the function does not exist: the test then reports the missing function (FAIL), and shows that the answer stays in the cache. */
#include "ptest.h"
#include "lwip/dns.h"
#include "lwip/udp.h"

static int cnt1, ok1, cnt2, ok2, cnt3;
static void cb1(const char *n, const ip_addr_t *a, void *arg) { (void)n; (void)arg; cnt1++; ok1 = (a != NULL && !ip_addr_isany(a)); }
static void cb2(const char *n, const ip_addr_t *a, void *arg) { (void)n; (void)arg; cnt2++; ok2 = (a != NULL && !ip_addr_isany(a)); }
static void cb3(const char *n, const ip_addr_t *a, void *arg) { (void)n; (void)a; (void)arg; cnt3++; }

/* the last captured DNS query (UDP to port 53), or -1 */
static int last_query(void)
{
    int i, r = -1;
    for (i = 0; i < pt_nout; i++) {
        const uint8_t *d = pt_out[i].d;
        if (pt_out[i].len > 14 + 28 + 12 && pt_get16(d + 12) == 0x0800 && d[14 + 9] == 17 && pt_get16(d + 14 + 20 + 2) == 53) r = i;
    }
    return r;
}

/* answer to captured query q: one A record 10.9.8.7, TTL 3600 */
static size_t answer(uint8_t *f, int q, const char *name)
{
    const uint8_t *qq = pt_out[q].d; uint8_t d[120]; size_t n = 12; const char *s = name; uint8_t from[4];
    memcpy(from, qq + 14 + 16, 4);
    memset(d, 0, sizeof d);
    pt_put16(d, pt_get16(qq + 14 + 20 + 8)); d[2] = 0x81; d[3] = 0x80; pt_put16(d + 4, 1); pt_put16(d + 6, 1);
    while (*s) { const char *e = strchr(s, '.'); size_t l = e ? (size_t)(e - s) : strlen(s); d[n++] = (uint8_t)l; memcpy(d + n, s, l); n += l; s += l + (e ? 1 : 0); }
    d[n++] = 0; pt_put16(d + n, 1); pt_put16(d + n + 2, 1); n += 4;
    pt_put16(d + n, 0xC00C); pt_put16(d + n + 2, 1); pt_put16(d + n + 4, 1); pt_put32(d + n + 6, 3600); pt_put16(d + n + 10, 4);
    d[n + 12] = 10; d[n + 13] = 9; d[n + 14] = 8; d[n + 15] = 7; n += 16;
    return pt_udp(f, 53, pt_get16(qq + 14 + 20), d, n, from, PT_OUR_IP);
}

int main(void)
{
    ip_addr_t s0, a; uint8_t f[300]; size_t n; err_t e; int q, i;
    printf("0109 dns-flush-cache\n");
    if (pt_init()) return 2;
    IP_ADDR4(&s0, 192, 168, 7, 50);
    dns_setserver(0, &s0);
    pt_learn_peer();

    /* 1. resolve a name, the answer is cached */
    pt_clear_out(); e = dns_gethostbyname("c.test", &a, cb1, NULL);
    q = last_query();
    CHECK(e == ERR_INPROGRESS && q >= 0, "first lookup of c.test goes to the wire");
    n = answer(f, q, "c.test"); pt_clear_out(); pt_inject(f, n);
    CHECK(cnt1 == 1 && ok1, "answered 10.9.8.7");
    pt_clear_out(); e = dns_gethostbyname("c.test", &a, cb1, NULL);
    CHECK(e == ERR_OK && pt_nout == 0 && last_query() < 0, "second lookup: from the cache, nothing on the wire");

    /* 2. lookups in flight: two requests for one name and one for another (3 entries/requests) */
    pt_clear_out(); cnt1 = cnt2 = cnt3 = 0;
    e = dns_gethostbyname("p.test", &a, cb2, NULL); CHECK(e == ERR_INPROGRESS, "p.test pending");
    e = dns_gethostbyname("p.test", &a, cb2, NULL); CHECK(e == ERR_INPROGRESS, "p.test again: a duplicate request of the same entry");
    e = dns_gethostbyname("r.test", &a, cb3, NULL); CHECK(e == ERR_INPROGRESS, "r.test pending");
    CHECK(cnt2 == 0 && cnt3 == 0, "no callback yet");

#ifdef LWIP_DNS_FLUSH_CACHE
    dns_flush_cache();
    CHECK(1, "dns_flush_cache() exists");
#else
    CHECK(0, "dns_flush_cache() exists (not in the pristine tree)");
#endif
    CHECK(cnt2 == 2 && !ok2 && cnt3 == 1, "after the flush: each pending callback was called once (NULL address): p.test twice (two requests), r.test once");
    for (i = 0; i < 20; i++) dns_tmr();               /* the retry timers of the old entries must find nothing: no second call, no crash */
    CHECK(cnt2 == 2 && cnt3 == 1, "later timer ticks call nothing again");
    /* a late answer to the flushed query is not used (no entry), and no crash */
    pt_clear_out(); e = dns_gethostbyname("c.test", &a, cb1, NULL); q = last_query();
    CHECK(e == ERR_INPROGRESS && q >= 0, "c.test after the flush: asked on the wire again (the cache was emptied)");
    cnt1 = 0;
    if (q >= 0) { size_t m = answer(f, q, "c.test"); pt_clear_out(); pt_inject(f, m); }
    CHECK(cnt1 == 1 && ok1, "and answered again");
    return pt_done();
}
