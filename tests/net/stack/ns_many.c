/*
 * ns_many.c -- test 5 (S4): 8 connections whose receiving module never reads, plus a 9th that must still make progress.
 *
 * Pool sizes: both ends of a loopback connection live in this process, so nine connections need 18 pcbs, more than the
 * default profile's 8 (MEMP_NUM_TCP_PCB).  The Makefile therefore builds this program with its own sizes
 * (VARIANT=big): MEMP_NUM_TCP_PCB 24, MEMP_NUM_TCP_SEG 96, MEM_SIZE 131072, PBUF_POOL_SIZE 48, NS_RX_SLABS 24,
 * NS_MAX_HANDLES 64.  Owner quota = half the pcb pool = 12.  Everything else is the default profile
 * (TCP_WND 5840, TCP_SND_BUF 5840).
 */
#include <stdint.h>
#include <string.h>

#include "tdrv.h"

#define NCONN 9
#define BIG   200000u

static void fill_pattern(uint8_t *p, size_t n, uint32_t seed)
{
    size_t i;
    uint32_t x = seed * 2654435761u + 12345u;
    for (i = 0; i < n; i++) { x = x * 1664525u + 1013904223u; p[i] = (uint8_t)(x >> 24); }
}
static int c_got_big(void *p) { return ((tep *)p)->rx_total >= BIG; }

int main(void)
{
    tep *L, *C[NCONN], *S[NCONN];
    uint8_t *src = malloc(BIG), *dst = malloc(BIG);
    memsnap b0, b1;
    unsigned i, stuck_total = 0, rx_before[NCONN];
    unsigned pbuf_max, seg_max, heap_max;
    int ok = 1;
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("test 5: 8 non-reading connections and a 9th (pool: %u tcp pcbs, %u handles, quota %u)\n",
           (unsigned)MEMP_NUM_TCP_PCB, (unsigned)NS_MAX_HANDLES, (unsigned)(MEMP_NUM_TCP_PCB / 2));
    CHECK(tdrv_start(5) == 0, "ns_create(epoch 5)");
    tdrv_settle_raw(1000);
    snap(&b0);
    fill_pattern(src, BIG, 55);
    L = tdrv_open(2, NS_KIND_TCP);
    CHECK(L && tdrv_bind(L, IP_LO, 7005) == 0 && tdrv_listen(L, 2) == 0, "listener");
    for (i = 0; i < NCONN && ok; i++) {
        C[i] = tdrv_open(1, NS_KIND_TCP);
        if (!C[i] || tdrv_connect(C[i], IP_LO, 7005) != 0 || !tdrv_until(c_nci, L, 5000)) { ok = 0; break; }
        S[i] = tdrv_open(2, NS_KIND_TCP);
        if (!S[i] || tdrv_accept(L, 0, S[i]) != 0 || !tdrv_until(c_connected, S[i], 5000) || !tdrv_until(c_connected, C[i], 5000)) { ok = 0; break; }
        if (i < 8) { S[i]->auto_consume = 0; }                 /* the 8 receivers never read */
        else { S[i]->auto_consume = 1; S[i]->rx = dst; S[i]->rxcap = BIG; }
        C[i]->tx = src; C[i]->txlen = BIG;
    }
    CHECK(ok, "9 connections established (owner 1 holds 9 client endpoints, owner 2 the listener and 9 server endpoints)");
    tdrv_idle_ms(20000);                                       /* the first 8 stall; the 9th runs through */
    for (i = 0; i < 8; i++) {
        stuck_total += S[i]->rx_total;
        rx_before[i] = S[i]->rx_total;
        CHECKQ(S[i]->rx_total <= 2u * NS_MAX_PAYLOAD && S[i]->data_events <= 2, "non-reading receiver holds at most 2 data events");
        CHECKQ(C[i]->sent < BIG, "its sender is held back by lack of credit");
    }
    printf("  the 8 non-readers received %u bytes in all (limit 8 x 2920 = %u); senders stopped at about %u..%u bytes each\n",
           stuck_total, 8u * 2u * NS_MAX_PAYLOAD, C[0]->sent, C[7]->sent);
    CHECK(S[8]->rx_total == BIG && memcmp(dst, src, BIG) == 0, "the 9th connection transferred 200000 bytes byte-for-byte while 8 others are stuck");
    CHECK(C[8]->sent == BIG, "its sender used all the credit it needed");
    for (i = 0; i < 8; i++) CHECKQ(S[i]->rx_total == rx_before[i], "non-readers still hold the same data (nothing moved)");
    CHECK(C[8]->nerr == 0 && S[8]->nerr == 0, "no error events on the 9th");
    pbuf_max = (unsigned)lwip_stats.memp[MEMP_PBUF_POOL]->max;
    seg_max = (unsigned)lwip_stats.memp[MEMP_TCP_SEG]->max;
    heap_max = (unsigned)lwip_stats.mem.max;
    printf("  lwIP peaks: pbuf pool %u of %u, tcp segs %u of %u, heap %u of %u\n", pbuf_max, (unsigned)PBUF_POOL_SIZE, seg_max, (unsigned)MEMP_NUM_TCP_SEG, heap_max, (unsigned)MEM_SIZE);
    CHECK(ns_check(&g_ns) == 0, "ns_check() == 0");
    /* one non-reader starts reading: it recovers and receives everything */
    S[0]->auto_consume = 1; S[0]->rx = malloc(BIG); S[0]->rxcap = BIG;
    (void)tdrv_rq(S[0], NS_REQ_CONSUME, S[0]->rx_total, 0, 0, 0, NULL, 0); S[0]->consumed = S[0]->rx_total;
    (void)memcpy(S[0]->rx, src, S[0]->rx_total);
    CHECK(tdrv_until(c_got_big, S[0], 120000) && memcmp(S[0]->rx, src, BIG) == 0, "a non-reader that starts to CONSUME receives the whole 200000 bytes after all");
    free(S[0]->rx);
    for (i = 0; i < NCONN; i++) { (void)tdrv_close(C[i]); (void)tdrv_close(S[i]); }
    (void)tdrv_close(L);
    tdrv_idle_ms(130000);
    snap(&b1);
    CHECK(snap_same(&b0, &b1, "after test 5"), "counters back to the start values");
    CHECK(g_unexpected == 0 && ns_check(&g_ns) == 0, "clean");
    ns_destroy(&g_ns);
    free(src); free(dst);
    printf("\nns_many: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
