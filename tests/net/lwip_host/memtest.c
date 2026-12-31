/*
 * memtest.c -- how much of lwIP's static memory is in use: at rest, with 1 and with N TCP connections open
 * (idle, then each with a full send buffer queued). Built for PowerPC (big-endian, freestanding) and run
 * under qemu-ppc-static by `make mem-be`; with -DNET_LWIP_STATS so lwIP's own counters (mem.used / mem.max,
 * memp[].used / .max) are available. Element sizes are the real sizes of the PowerPC build (memp_pools[i]->size).
 *
 *   MT_CONNS (-D, default 8)  number of connections for the large case (<= MEMP_NUM_TCP_PCB)
 * Prints a block per phase. The numbers are bytes. Test support, not product code.
 */
#define PT_NO_ALLOC
#include "ptest.h"
#include "lwip/memp.h"
#include "lwip/priv/memp_priv.h"
#include "lwip/stats.h"

#ifndef MT_CONNS
#define MT_CONNS 8
#endif

static const char *const pool_name[MEMP_MAX] = {
#define LWIP_MEMPOOL(name, num, size, desc) #name,
#include "lwip/priv/memp_std.h"
};

static unsigned heap_used(void) { return (unsigned)lwip_stats.mem.used; }

static void show(const char *phase)
{
    unsigned total = 0, i, pools = 0;
    printf("-- %s\n", phase);
    printf("   heap (MEM_SIZE %u): used %u, max %u\n", (unsigned)MEM_SIZE, heap_used(), (unsigned)lwip_stats.mem.max);
    total += heap_used();
    for (i = 0; i < MEMP_MAX; i++) {
        const struct memp_desc *d = memp_pools[i];
        unsigned used = d->stats->used, max = d->stats->max;
        if (used || max)
            printf("   pool %s: element %u B, in use %u of %u (max %u) = %u B\n", pool_name[i], d->size, used, d->num, max, used * d->size);
        pools += used * d->size;
    }
    printf("   in use: heap %u + pools %u = %u bytes\n", heap_used(), pools, heap_used() + pools);
    (void)total;
}

static struct tcp_pcb *conn[MT_CONNS];

/* like pt_open(), but the peer's SYN carries an MSS option of 1460 (a real peer's does; without it lwIP assumes 536) */
static int mt_open(void)
{
    uint8_t f[100]; static const uint8_t mss[4] = {2, 4, 0x05, 0xb4}; size_t n;
    pt_acc = NULL;
    n = pt_tcp(f, pt_sport, pt_dport, 1000, 0, 0x02, 4096, mss, 4, NULL, 0); pt_clear_out(); pt_inject(f, n);
    if (pt_nout < 1 || (pt_out[0].d[14 + 20 + 13] & 0x12) != 0x12) return -1;
    pt_our_isn = pt_get32(pt_out[0].d + 14 + 20 + 4);
    pt_seg(1001, pt_our_isn + 1, 0x10, NULL, 0);
    return pt_acc ? 0 : -1;
}
static int open_range(int from, int n)
{
    int k;
    for (k = from; k < n; k++) {
        pt_sport = 5000 + (unsigned)k;
        if (mt_open() != 0) { printf("   connection %d failed\n", k); return -1; }
        conn[k] = pt_acc;
    }
    return 0;
}

static void fill_all(int n)   /* connections whose buffer is already full are skipped (sndbuf 0) */
{
    static uint8_t buf[TCP_SND_BUF]; int k, failed = 0; unsigned queued = 0;
    memset(buf, 0x55, sizeof buf);
    for (k = 0; k < n; k++) {
        u16_t room = tcp_sndbuf(conn[k]);
        if (room == 0) continue;
        if (room > sizeof buf) room = (u16_t)sizeof buf;
        if (tcp_write(conn[k], buf, room, TCP_WRITE_FLAG_COPY) == ERR_OK) queued += room; else failed++;
        tcp_output(conn[k]);
    }
    printf("   queued %u bytes of send data; %d tcp_write calls failed (out of memory)\n", queued, failed);
}

int main(void)
{
    printf("memtest: MEM_SIZE %u PBUF_POOL %u x %u TCP_WND %u TCP_SND_BUF %u TCP_PCB %u SEG %u\n", (unsigned)MEM_SIZE, (unsigned)PBUF_POOL_SIZE,
           (unsigned)PBUF_POOL_BUFSIZE, (unsigned)TCP_WND, (unsigned)TCP_SND_BUF, (unsigned)MEMP_NUM_TCP_PCB, (unsigned)MEMP_NUM_TCP_SEG);
    printf("sizeof: tcp_pcb %u tcp_pcb_listen %u udp_pcb %u pbuf %u tcp_seg %u netif %u\n", (unsigned)sizeof(struct tcp_pcb),
           (unsigned)sizeof(struct tcp_pcb_listen), (unsigned)sizeof(struct udp_pcb), (unsigned)sizeof(struct pbuf),
           (unsigned)sizeof(struct tcp_seg), (unsigned)sizeof(struct netif));
    if (pt_init()) return 2;
    show("at rest after lwip_init + netif up (no listener)");
    if (!pt_listen(pt_dport)) return 2;
    show("one listening port");
    if (open_range(0, 1)) return 2;
    show("1 TCP connection open, idle");
    fill_all(1);
    show("1 TCP connection, send buffer full");
    if (open_range(1, MT_CONNS)) return 2;
    printf("== %d connections open\n", MT_CONNS);
    show("MT_CONNS connections, idle except the first (full send buffer)");
    fill_all(MT_CONNS);
    show("every connection with a full send buffer");
    return 0;
}
