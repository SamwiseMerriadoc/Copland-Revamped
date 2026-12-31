/* Host tests of source/copland/system/tcpip_entropy_logic.h (the holder's part of the better random data). */
#include <stdio.h>
#include <string.h>
#include "tcpip_entropy_logic.h"

static int passed, failed;
#define CHECK(c, what) do { if (c) passed++; else { failed++; printf("  FAIL %s  (%s:%d)\n", what, __FILE__, __LINE__); } } while (0)

typedef struct { int groups, words, rc; uint32_t last_n, first_hi, first_lo; } Snd;
static int snd(void *c, uint32_t n, const uint32_t *hi, const uint32_t *lo) { Snd *s = c; s->groups++; s->words += (int)n; s->last_n = n; s->first_hi = hi[0]; s->first_lo = lo[0]; return s->rc; }

typedef struct { int exists, queue, creates, sets, removes, remove_rc, set_rc; } Reg;
static int r_create(void *c, uint32_t q) { Reg *r = c; r->creates++; if (r->exists) return -1; r->exists = 1; r->queue = (int)q; return 0; }
static int r_set(void *c, uint32_t q) { Reg *r = c; r->sets++; if (r->set_rc || !r->exists) return -1; r->queue = (int)q; return 0; }
static int r_remove(void *c) { Reg *r = c; r->removes++; if (r->remove_rc) return -1; r->exists = 0; return 0; }

static void t_ring(void)
{
    static TeRing r; uint32_t hi[8], lo[8], i, n;
    printf("== ring\n");
    te_ring_init(&r);
    for (i = 0; i < 5; i++) te_ring_put(&r, 1u, 100u + i);
    n = te_ring_take(&r, hi, lo, 3);
    CHECK(n == 3 && lo[0] == 100u && lo[2] == 102u, "words come out in order, three taken");
    n = te_ring_take(&r, hi, lo, 8);
    CHECK(n == 2 && lo[1] == 104u, "the rest");
    for (i = 0; i < TE_RING + 10; i++) te_ring_put(&r, 2u, i);
    CHECK(r.dropped == 10u, "full ring: the extra words are dropped and counted, the writer never blocks");
    n = te_ring_take(&r, hi, lo, 8);
    CHECK(n == 8 && lo[0] == 0u, "oldest first after a full ring");
    for (i = 0; i < 3 * TE_RING; i++) { te_ring_put(&r, 3u, i); (void)te_ring_take(&r, hi, lo, 1); }
    CHECK(r.head - r.tail < TE_RING, "wrap of the counters is harmless");
}

static void t_pump(void)
{
    static TeRing r; TePump p; Snd s; uint32_t i;
    printf("== pump: groups of 8, or after half a second\n");
    memset(&s, 0, sizeof s); te_ring_init(&r); te_pump_init(&p, &s, snd);
    te_pump_run(&p, &r, 0);
    CHECK(s.groups == 0, "nothing in the ring: nothing sent");
    for (i = 0; i < 3; i++) te_ring_put(&r, 7u, 10u + i);
    te_pump_run(&p, &r, 100);
    CHECK(s.groups == 0 && p.n == 3u, "three words wait for their group");
    te_pump_run(&p, &r, 100 + TE_FLUSH_TICKS - 1u);
    CHECK(s.groups == 0, "29 ticks: still waiting");
    te_pump_run(&p, &r, 100 + TE_FLUSH_TICKS);
    CHECK(s.groups == 1 && s.last_n == 3u && s.first_hi == 7u && s.first_lo == 10u && p.n == 0u, "30 ticks: the group goes");
    for (i = 0; i < 20; i++) te_ring_put(&r, 7u, i);
    te_pump_run(&p, &r, 500);
    CHECK(s.groups == 3 && s.words == 3 + 16 && p.n == 4u, "20 words: two groups of 8 at once, 4 wait");
    s.rc = -1;
    te_pump_flush(&p);
    CHECK(p.failed_groups == 1u && p.n == 0u, "a send that fails drops the group: nothing is kept, nothing retried");
    s.rc = 0;
    te_ring_put(&r, 1u, 1u); te_pump_run(&p, &r, 600); te_pump_run(&p, &r, 700);
    CHECK(s.words == 3 + 16 + 4 + 1 && p.sent_words == 3 + 16 + 1, "afterwards it works again (the failed group was not counted as sent)");
}

static void t_reg(void)
{
    Reg g; TeRegIo io; memset(&g, 0, sizeof g);
    io.ctx = &g; io.create = r_create; io.set_queue = r_set; io.remove = r_remove;
    printf("== registry entry: created, reused after a killed holder, deleted or set to 0\n");
    CHECK(te_publish(&io, 700) == 1 && g.exists && g.queue == 700 && g.sets == 0, "first start: the entry is made with the queue");
    te_unpublish(&io);
    CHECK(!g.exists && g.removes == 1 && g.sets == 0, "quit: the entry is deleted");
    CHECK(te_publish(&io, 701) == 1, "start again");
    /* killed: the entry stays with a dead queue; the next holder reuses it */
    CHECK(te_publish(&io, 702) == 1 && g.queue == 702 && g.sets == 1, "an entry left by a killed holder: its property is set to the new queue");
    g.remove_rc = -1;
    te_unpublish(&io);
    CHECK(g.exists && g.queue == 0, "if the delete fails: the property is set to 0");
    g.set_rc = -1;
    CHECK(te_publish(&io, 703) == 0, "neither create nor set works: not published (nothing breaks)");
    te_unpublish(&io);
    CHECK(1, "unpublish with everything failing returns");
}

int main(void)
{
    t_ring();
    t_pump();
    t_reg();
    printf("tcpip_entropy_tests: %d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
