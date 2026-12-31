/* ent_tick_rule.h -- the credit rule for the clock samples (the 16 open samples and the tick samples) of the entropy pool (host-testable, freestanding C99, no libc).
 *
 * ASSUMPTION (design decision): the rule below is a guess about what the timing of a real Mac's 100 ms tick looks like.  Its effect on a real
 * Mac is UNKNOWN: it was never measured there.  Two recordings (a Power Mac 7500 and a Power Mac 7100 emulated in DingusPPC) were taken, and the
 * host test prints what the rule credits on them.  The credit is an estimate made by a person, not a measurement.
 *
 * The rule.  Every tick sample gives an interval d_us = (microsecond clock now) - (clock at the previous TICK sample).  The first tick sample has no
 * previous tick and gives no interval.  Shift each interval: s = d_us >> 4 (drops the low 4 bits, 16 us).  Eight consecutive shifted intervals form
 * a BLOCK: s[0..7].  The block has 7 differences between neighbours: e[i] = s[i+1] - s[i] (i = 0..6, signed).  The block earns ONE bit if and only if
 *   (a) at least ENT_TICK_MIN_DISTINCT (6) of the 7 values e[0..6] are distinct from each other (6 or 7 different values among the 7), and
 *   (b) a previous block exists and the block's s[0..7] is not identical to it (an exact repeat of the previous block earns nothing, and the very
 *       first block of a start is only the baseline for the next one and earns nothing; without this a fixed pattern of period 8, whose 7 differences
 *       may all be different, would earn a bit in every block, or at least in the first).
 * Condition (b) is an addition of the implementer, needed so that a period-8 pattern earns 0.  Its limit: a pattern of period 16, 24, ... that is
 * not an exact repeat of the block before is not detected by it.
 * One stream: the open samples (back-to-back readings at the first start of a pool) and the tick samples are fed to the SAME state, in the order
 * they happen, one interval per sample after the first; ONE block rule and ONE cap.  (Update, design decision: the open samples no longer have a
 * cap of their own; two caps of 16 would be 32 again.)
 * Total credit from open samples and ticks together: at most ENT_TICK_CAP (16) bits.  A constant, an alternation, a linear ramp, a period-3 and a period-8 pattern earn 0.
 */
#ifndef COPLAND_ENT_TICK_RULE_H
#define COPLAND_ENT_TICK_RULE_H

#include <stdint.h>

#define ENT_TICK_BLOCK        8u
#define ENT_TICK_SHIFT        4u
#define ENT_TICK_MIN_DISTINCT 6u
#define ENT_TICK_CAP          16u

typedef struct {
    uint32_t last_us;                 /* clock at the previous tick sample */
    int      have;                    /* last_us is valid */
    uint32_t s[ENT_TICK_BLOCK];       /* the shifted intervals of the block being filled */
    uint32_t prev[ENT_TICK_BLOCK];    /* the last completed block */
    unsigned n;                       /* entries in s */
    int      prev_have;
    unsigned bits;                    /* credited so far */
} ent_tick_state;

/* the decision on one complete block (pure): 1 = it earns a bit.  prev == 0 means there is no previous block: no credit (baseline). */
static inline int ent_tick_block_credit(const uint32_t *s, const uint32_t *prev)
{
    int32_t e[ENT_TICK_BLOCK - 1u];
    unsigned i, j, distinct = 0u, same = 0u;
    for (i = 0u; i + 1u < ENT_TICK_BLOCK; i++) e[i] = (int32_t)(s[i + 1u] - s[i]);
    for (i = 0u; i + 1u < ENT_TICK_BLOCK; i++) {
        int seen = 0;
        for (j = 0u; j < i; j++) if (e[j] == e[i]) { seen = 1; break; }
        if (!seen) distinct++;
    }
    if (distinct < ENT_TICK_MIN_DISTINCT) return 0;
    if (prev == 0) return 0;
    for (i = 0u; i < ENT_TICK_BLOCK; i++) if (s[i] == prev[i]) same++;
    if (same == ENT_TICK_BLOCK) return 0;
    return 1;
}

/* one clock sample, open or tick (us = the microsecond clock): returns the bits credited by it (0 or 1) */
static inline unsigned ent_tick_feed(ent_tick_state *t, uint32_t us)
{
    unsigned bits = 0u, i;
    if (t->have) {
        t->s[t->n++] = (us - t->last_us) >> ENT_TICK_SHIFT;
        if (t->n == ENT_TICK_BLOCK) {
            if (t->bits < ENT_TICK_CAP && ent_tick_block_credit(t->s, t->prev_have ? t->prev : 0) != 0) { bits = 1u; t->bits++; }
            for (i = 0u; i < ENT_TICK_BLOCK; i++) t->prev[i] = t->s[i];
            t->prev_have = 1;
            t->n = 0u;
        }
    }
    t->last_us = us;
    t->have = 1;
    return bits;
}

#endif
