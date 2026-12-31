/* ---------------------------------------------------------------------------------------------------
 * tcpip_entropy_logic.h: the TCP/IP Holder's part of the better random data (network plan 3b, design decision 2026-12-26: the HOLDER owns the kernel queue, the reader task and the
 * Name Registry entry; the network module owns none of them). Header only, portable C99, host-tested (tests/net/panel/tcpip_entropy_tests.c).
 *
 *  - The InputDevices library notices the time words of every physical key / mouse event of the driver on the kernel queue published as entry "NetEntropy", property "Queue".
 *    Only the time words travel: no key, no position, no device. Nothing is stored in a file or logged.
 *  - The reader TASK (own kernel task of the holder) only puts the words into a ring (TeRing, one producer, one consumer, never blocks, drops when full).
 *  - The holder's MAIN task takes them out of the ring and passes them to the module in groups of at most 8 by the private request ENTROPY_TIMES (no answer, never waits). A group goes
 *    when 8 are there or the oldest is TE_FLUSH_TICKS old. One task uses the provider: no two tasks share it.
 *  - Registry entry: created at start; if the entry is already there (a holder that was killed left it) its property is set to the new queue; at quit the entry is deleted, and if the
 *    delete fails the property is set to 0. The library takes a 0 or dead queue without harm: it drops the notice and looks again a second later.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_TCPIP_ENTROPY_LOGIC_H
#define COPLAND_TCPIP_ENTROPY_LOGIC_H

#include <stddef.h>
#include <stdint.h>

#ifndef TC_FN
#define TC_FN static inline
#endif

#define TE_RING 64u
#define TE_GROUP 8u
#define TE_FLUSH_TICKS 30u     /* half a second: the oldest word waits at most this long for its group */

typedef struct TeRing {
    volatile uint32_t head;    /* written by the reader task only */
    volatile uint32_t tail;    /* written by the main task only */
    uint32_t hi[TE_RING], lo[TE_RING];
    uint32_t dropped;          /* written by the reader task: the ring was full */
} TeRing;

TC_FN void te_ring_init(TeRing *r) { uint32_t i; r->head = r->tail = 0u; r->dropped = 0u; for (i = 0; i < TE_RING; i++) r->hi[i] = r->lo[i] = 0u; }
/* producer (the reader task): never blocks */
TC_FN void te_ring_put(TeRing *r, uint32_t hi, uint32_t lo)
{
    uint32_t h = r->head;
    if (h - r->tail >= TE_RING) { r->dropped++; return; }
    r->hi[h % TE_RING] = hi; r->lo[h % TE_RING] = lo;
    r->head = h + 1u;
}
/* consumer (the main task): up to max words, returns how many */
TC_FN uint32_t te_ring_take(TeRing *r, uint32_t *hi, uint32_t *lo, uint32_t max)
{
    uint32_t n = 0, t = r->tail;
    while (n < max && t != r->head) { hi[n] = r->hi[t % TE_RING]; lo[n] = r->lo[t % TE_RING]; n++; t++; }
    r->tail = t;
    return n;
}

typedef struct TePump {
    void *ctx;
    int (*send)(void *ctx, uint32_t n, const uint32_t *hi, const uint32_t *lo);    /* ENTROPY_TIMES; 0 or an error: an error drops the group (nothing blocks, nothing is kept) */
    uint32_t hi[TE_GROUP], lo[TE_GROUP], n, t_first;
    uint32_t sent_groups, sent_words, failed_groups;
} TePump;

TC_FN void te_pump_init(TePump *p, void *ctx, int (*send)(void *, uint32_t, const uint32_t *, const uint32_t *))
{
    p->ctx = ctx; p->send = send; p->n = 0u; p->t_first = 0u; p->sent_groups = p->sent_words = p->failed_groups = 0u;
}
TC_FN void te_pump_flush(TePump *p)
{
    if (p->n == 0u) return;
    if (p->send(p->ctx, p->n, p->hi, p->lo) == 0) { p->sent_groups++; p->sent_words += p->n; } else p->failed_groups++;
    p->n = 0u;
}
/* called by the main task on every pass of its event loop */
TC_FN void te_pump_run(TePump *p, TeRing *r, uint32_t now_ticks)
{
    uint32_t room;
    for (;;) {
        room = TE_GROUP - p->n;
        if (room > 0u) {
            uint32_t got = te_ring_take(r, p->hi + p->n, p->lo + p->n, room);
            if (got != 0u) { if (p->n == 0u) p->t_first = now_ticks; p->n += got; }
            else break;
        }
        if (p->n >= TE_GROUP) te_pump_flush(p);
        else break;
    }
    if (p->n != 0u && now_ticks - p->t_first >= TE_FLUSH_TICKS) te_pump_flush(p);
}

/* ---- the registry entry ---- */
typedef struct TeRegIo {
    void *ctx;
    int (*create)(void *ctx, uint32_t queue);        /* RegCreateEntry "NetEntropy" + property "Queue"; 0 = made, nonzero (also: exists) */
    int (*set_queue)(void *ctx, uint32_t queue);     /* the entry exists: RegSetProperty "Queue"; 0 or an error */
    int (*remove)(void *ctx);                        /* RegDeleteEntry; 0 or an error */
} TeRegIo;

/* 1 = published (new or reused entry), 0 = not published (the library then simply finds nothing and sends nothing) */
TC_FN int te_publish(const TeRegIo *io, uint32_t queue)
{
    if (io->create(io->ctx, queue) == 0) return 1;
    return io->set_queue(io->ctx, queue) == 0 ? 1 : 0;
}
TC_FN void te_unpublish(const TeRegIo *io)
{
    if (io->remove(io->ctx) != 0) (void)io->set_queue(io->ctx, 0u);
}

#endif
