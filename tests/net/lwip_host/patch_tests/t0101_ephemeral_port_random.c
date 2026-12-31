/* Patch 0101 (ours, RFC 6056): ephemeral TCP and UDP ports are drawn at random per allocation, in
 * 49152..65535, and a port in use is skipped. Unpatched lwIP counts upward (+1) from a random start. */
#include "ptest.h"
#include "lwip/udp.h"

#define N 100

static int in_range(unsigned p) { return p >= 49152 && p <= 65535; }

static void run_udp(void)
{
    unsigned ports[N]; struct udp_pcb *pcbs[N]; int i, seq = 0, dup = 0, range_ok = 1, j;
    /* a bound pcb is released at once so the pool (8 pcbs) is never exhausted; ports are compared as a list */
    for (i = 0; i < N; i++) {
        struct udp_pcb *p = udp_new();
        pcbs[i] = p;
        if (!p || udp_bind(p, IP_ADDR_ANY, 0) != ERR_OK) { printf("udp bind failed\n"); pt_failed++; return; }
        ports[i] = p->local_port;
        udp_remove(p);
    }
    for (i = 0; i < N; i++) {
        if (!in_range(ports[i])) range_ok = 0;
        if (i && ports[i] == ports[i - 1] + 1) seq++;
        for (j = 0; j < i; j++) if (ports[j] == ports[i]) dup++;
    }
    printf("  UDP: first ports %u %u %u %u, %d of %d steps are +1, %d repeats\n", ports[0], ports[1], ports[2], ports[3], seq, N - 1, dup);
    CHECK(range_ok, "UDP ports all in 49152..65535");
    CHECK(seq < 8, "UDP ports are not sequential (+1 steps are rare)");
    (void)pcbs;
}

static void run_tcp(void)
{
    unsigned ports[N]; int i, seq = 0, range_ok = 1;
    for (i = 0; i < N; i++) {
        struct tcp_pcb *p = tcp_new();
        if (!p || tcp_bind(p, IP_ADDR_ANY, 0) != ERR_OK) { printf("tcp bind failed\n"); pt_failed++; return; }
        ports[i] = p->local_port;
        tcp_close(p);
    }
    for (i = 0; i < N; i++) {
        if (!in_range(ports[i])) range_ok = 0;
        if (i && ports[i] == ports[i - 1] + 1) seq++;
    }
    printf("  TCP: first ports %u %u %u %u, %d of %d steps are +1\n", ports[0], ports[1], ports[2], ports[3], seq, N - 1);
    CHECK(range_ok, "TCP ports all in 49152..65535");
    CHECK(seq < 8, "TCP ports are not sequential (+1 steps are rare)");
}

/* the same random draw twice (generator reseeded to the same value): the second allocation must not
 * return the port the first pcb still holds */
static void run_skip(void)
{
    struct udp_pcb *a, *b; struct tcp_pcb *ta, *tb;
    net_port_host_seed_fixed(0x1234);
    a = udp_new(); udp_bind(a, IP_ADDR_ANY, 0);
    net_port_host_seed_fixed(0x1234);
    b = udp_new(); udp_bind(b, IP_ADDR_ANY, 0);
    printf("  UDP same draw twice: %u then %u\n", a->local_port, b->local_port);
    CHECK(a->local_port != b->local_port && in_range(b->local_port), "UDP: a port in use is skipped, result in range");
    udp_remove(a); udp_remove(b);
    net_port_host_seed_fixed(0x1234);
    ta = tcp_new(); tcp_bind(ta, IP_ADDR_ANY, 0);
    net_port_host_seed_fixed(0x1234);
    tb = tcp_new(); tcp_bind(tb, IP_ADDR_ANY, 0);
    printf("  TCP same draw twice: %u then %u\n", ta->local_port, tb->local_port);
    CHECK(ta->local_port != tb->local_port && in_range(tb->local_port), "TCP: a port in use is skipped, result in range");
    tcp_close(ta); tcp_close(tb);
}

int main(void)
{
    printf("0101 ephemeral-port-random\n");
    if (pt_init()) return 2;
    run_udp();
    run_tcp();
    run_skip();
    return pt_done();
}
