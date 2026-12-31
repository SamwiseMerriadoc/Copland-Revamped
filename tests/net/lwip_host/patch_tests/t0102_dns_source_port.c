/* Patch 0102 (ours, RFC 5452 9.1/9.2): a DNS answer is accepted only from the server's address AND port 53,
 * and only on the local port the question was sent from. Query IDs and source ports are random per query
 * (LWIP_DNS_SECURE=7, no patch needed; checked here as a regression). */
#include "ptest.h"
#include "lwip/dns.h"
#include "lwip/udp.h"

static int found_cnt[3]; static ip_addr_t found_addr[3];
static void found_cb(const char *name, const ip_addr_t *a, void *arg)
{
    int k = (int)(intptr_t)arg; (void)name;
    found_cnt[k]++;
    if (a) found_addr[k] = *a; else ip_addr_set_zero(&found_addr[k]);
}

struct q { unsigned txid, sport; const char *name; };

/* dns payload of the last captured frame (query) */
static int get_query(struct q *q, const char *name)
{
    const uint8_t *f; unsigned dport;
    if (pt_nout < 1) return -1;
    f = pt_out[pt_nout - 1].d;
    if (f[14 + 9] != 17) return -1;
    q->sport = pt_get16(f + 14 + 20);
    dport = pt_get16(f + 14 + 20 + 2);
    q->txid = pt_get16(f + 14 + 20 + 8);
    q->name = name;
    return dport == 53 ? 0 : -1;
}

/* answer for host name "a.test" (labels 1 'a', 4 'test') with address 10.1.2.3, built as the server would */
static size_t answer(uint8_t *f, const struct q *q, unsigned from_port, unsigned to_port, const uint8_t *from_ip, const char *name)
{
    uint8_t d[120]; size_t n = 12; const char *s = name;
    memset(d, 0, sizeof d);
    pt_put16(d, q->txid); d[2] = 0x81; d[3] = 0x80; pt_put16(d + 4, 1); pt_put16(d + 6, 1);
    while (*s) {                                        /* labels */
        const char *e = strchr(s, '.'); size_t l = e ? (size_t)(e - s) : strlen(s);
        d[n++] = (uint8_t)l; memcpy(d + n, s, l); n += l; s += l + (e ? 1 : 0);
    }
    d[n++] = 0; pt_put16(d + n, 1); pt_put16(d + n + 2, 1); n += 4;       /* question: A IN */
    pt_put16(d + n, 0xc00c); pt_put16(d + n + 2, 1); pt_put16(d + n + 4, 1); pt_put32(d + n + 6, 60);
    pt_put16(d + n + 10, 4); d[n + 12] = 10; d[n + 13] = 1; d[n + 14] = 2; d[n + 15] = 3; n += 16;
    return pt_udp(f, from_port, to_port, d, n, from_ip, PT_OUR_IP);
}

int main(void)
{
    ip_addr_t srv, a; struct q q0, q1, q2; uint8_t f[300]; size_t n; err_t e;
    static const uint8_t OTHER_IP[4] = {192, 168, 7, 51};
    int i, same = 0; unsigned ids[8];
    printf("0102 dns-source-port\n");
    if (pt_init()) return 2;
    IP_ADDR4(&srv, 192, 168, 7, 50); dns_setserver(0, &srv);

    /* two names in flight: two requests, two source ports, two IDs */
    pt_clear_out(); e = dns_gethostbyname("a.test", &a, found_cb, (void *)(intptr_t)0);
    CHECK(e == ERR_INPROGRESS, "query 0 sent"); CHECK(get_query(&q0, "a.test") == 0, "query 0 captured");
    pt_clear_out(); e = dns_gethostbyname("b.test", &a, found_cb, (void *)(intptr_t)1);
    CHECK(e == ERR_INPROGRESS, "query 1 sent"); CHECK(get_query(&q1, "b.test") == 0, "query 1 captured");
    pt_clear_out(); e = dns_gethostbyname("c.test", &a, found_cb, (void *)(intptr_t)2);
    CHECK(e == ERR_INPROGRESS && get_query(&q2, "c.test") == 0, "query 2 sent");
    printf("  query 0: id %u port %u; query 1: id %u port %u\n", q0.txid, q0.sport, q1.txid, q1.sport);
    CHECK(q0.sport != q1.sport && q0.sport >= 1024 && q1.sport >= 1024, "separate source ports >= 1024");
    CHECK(q0.txid != q1.txid, "separate IDs");

    /* forged answers */
    n = answer(f, &q0, 53, q0.sport, OTHER_IP, "a.test"); pt_inject(f, n);
    CHECK(found_cnt[0] == 0, "answer from another server address is ignored");
    n = answer(f, &q2, 1234, q2.sport, PT_PEER_IP, "c.test"); pt_inject(f, n);
    CHECK(found_cnt[2] == 0, "answer (query 2) from the right server but source port 1234 is ignored");
    n = answer(f, &q0, 53, q1.sport, PT_PEER_IP, "a.test"); pt_inject(f, n);
    CHECK(found_cnt[0] == 0, "answer to the OTHER request's local port, with query 0's ID, is ignored");
    /* and the true answer still works */
    n = answer(f, &q0, 53, q0.sport, PT_PEER_IP, "a.test"); pt_inject(f, n);
    CHECK(found_cnt[0] == 1 && ip4_addr_get_u32(ip_2_ip4(&found_addr[0])) != 0, "the genuine answer to query 0 is accepted");
    n = answer(f, &q1, 53, q1.sport, PT_PEER_IP, "b.test"); pt_inject(f, n);
    CHECK(found_cnt[1] == 1, "the genuine answer to query 1 is accepted");
    n = answer(f, &q2, 53, q2.sport, PT_PEER_IP, "c.test"); pt_inject(f, n);
    CHECK(found_cnt[2] == 1, "the genuine answer to query 2 is accepted");

    /* IDs and ports over several queries are not a counter */
    for (i = 0; i < 8; i++) {
        char nm[32]; struct q q;
        snprintf(nm, sizeof nm, "h%d.test", i);
        pt_clear_out(); e = dns_gethostbyname(nm, &a, found_cb, (void *)(intptr_t)0);
        if (e != ERR_INPROGRESS || get_query(&q, nm)) { CHECK(0, "query sent"); break; }
        ids[i] = q.txid;
        n = answer(f, &q, 53, q.sport, PT_PEER_IP, nm); pt_inject(f, n);       /* finish it, frees the slot */
        if (i && (ids[i] == ids[i - 1] + 1)) same++;
    }
    CHECK(same < 3, "query IDs are not sequential");
    return pt_done();
}
