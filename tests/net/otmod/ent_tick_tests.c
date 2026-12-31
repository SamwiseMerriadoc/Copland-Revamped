/* ent_tick_tests.c -- host tests of the tick credit rule (source/copland/net/otmod/ent_tick_rule.h).  Header-only, no mock OS, no network.
 * The rule is an ASSUMPTION; these tests prove what it credits on fixed patterns and on two recordings made in an emulator.  What it credits on a
 * real Mac is UNKNOWN. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "ent_tick_rule.h"
#include "ent_tick_fixtures.h"

static int g_checks, g_fail;
#define CHECK(c, msg) do { g_checks++; if (!(c)) { printf("  FAIL %s (line %d)\n", (msg), __LINE__); g_fail++; } } while (0)

/* credit of a series of intervals d[0..n-1]: a priming sample first (it gives no interval), then one sample per interval */
static unsigned credit_of(const uint32_t *d, unsigned n)
{
    ent_tick_state t;
    uint32_t us = 123456u;
    unsigned i, tot = 0u;
    memset(&t, 0, sizeof t);
    tot += ent_tick_feed(&t, us);
    for (i = 0u; i < n; i++) { us += d[i]; tot += ent_tick_feed(&t, us); }
    CHECK(tot == t.bits, "the returned bits add up to the state's count");
    return tot;
}

/* an independent second implementation of the same rule (sorting instead of the pairwise scan), for the recordings */
static int cmp_i32(const void *a, const void *b) { int32_t x = *(const int32_t *)a, y = *(const int32_t *)b; return x < y ? -1 : x > y; }
static unsigned credit_ref(const uint32_t *d, unsigned n)
{
    unsigned b, i, tot = 0u, nb = n / 8u;
    for (b = 1u; b < nb; b++) {            /* block 0 has no predecessor: baseline, never credited */
        int32_t e[7];
        unsigned distinct = 1u;
        int identical = 1;
        for (i = 0u; i < 7u; i++) e[i] = (int32_t)((d[b * 8u + i + 1u] >> 4) - (d[b * 8u + i] >> 4));
        qsort(e, 7, sizeof e[0], cmp_i32);
        for (i = 1u; i < 7u; i++) if (e[i] != e[i - 1u]) distinct++;
        for (i = 0u; i < 8u; i++) if ((d[b * 8u + i] >> 4) != (d[(b - 1u) * 8u + i] >> 4)) identical = 0;
        if (distinct >= 6u && !identical && tot < 16u) tot++;
    }
    return tot;
}

static void test_patterns(void)
{
    static uint32_t d[1000];
    unsigned i;
    static const uint32_t p3[3] = { 100100u, 99950u, 100900u };
    static const uint32_t p8[8] = { 100000u, 100370u, 99400u, 101700u, 98100u, 103500u, 96000u, 107000u };  /* the 7 neighbour differences are all different */
    printf("ent_tick test 1: constant, alternating, ramp, period 3, period 8 over 1000 samples earn 0\n");
    for (i = 0u; i < 1000u; i++) d[i] = 100000u;
    CHECK(credit_of(d, 1000u) == 0u, "constant: 0 bits");
    for (i = 0u; i < 1000u; i++) d[i] = (i & 1u) ? 100800u : 99200u;
    CHECK(credit_of(d, 1000u) == 0u, "alternating: 0 bits");
    for (i = 0u; i < 1000u; i++) d[i] = 90000u + 100u * i;       /* climbs 100 us per tick, i.e. 6.25 shifted units: not constant in shifted units */
    CHECK(credit_of(d, 1000u) == 0u, "linear ramp (100 us per step): 0 bits");
    for (i = 0u; i < 1000u; i++) d[i] = 90000u + 160u * (i % 600u);   /* exactly 10 shifted units per step */
    CHECK(credit_of(d, 500u) == 0u, "linear ramp (160 us per step): 0 bits");
    for (i = 0u; i < 1000u; i++) d[i] = p3[i % 3u];
    CHECK(credit_of(d, 1000u) == 0u, "period 3: 0 bits");
    for (i = 0u; i < 1000u; i++) d[i] = p8[i % 8u];
    CHECK(credit_of(d, 1000u) == 0u, "period 8 (7 different neighbour differences): 0 bits");
    /* meaning of the test: ONE block of that period-8 pattern passes condition (a), only the repeat check (b) gives 0 */
    { uint32_t s[8], pv[8]; for (i = 0u; i < 8u; i++) s[i] = p8[i] >> 4;
      CHECK(ent_tick_block_credit(s, s) == 0, "a block that repeats the previous block earns nothing (b)");
      CHECK(ent_tick_block_credit(s, 0) == 0, "the first block of a start has no previous block: baseline, nothing");
      for (i = 0u; i < 8u; i++) pv[i] = s[i] + (i == 3u ? 1u : 0u);
      CHECK(ent_tick_block_credit(s, pv) == 1, "the same block after a block that differs in one value passes (a): only (b) kept the pattern at 0"); }
    /* a long ramp whose slope is not a multiple of 16 us: neighbour differences take 2 values, never 6 */
    for (i = 0u; i < 1000u; i++) d[i] = 50000u + 37u * i;
    CHECK(credit_of(d, 1000u) == 0u, "ramp of 37 us per step: 0 bits");
}

static void test_threshold(void)
{
    uint32_t s[8], pv[8] = { 9999u, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
    unsigned i;
    printf("ent_tick test 2: at least 6 of the 7 neighbour differences different from each other\n");
    /* s = 0,1,3,6,10,15,21,28: differences 1,2,3,4,5,6,7 = 7 distinct */
    s[0] = 0; for (i = 1u; i < 8u; i++) s[i] = s[i - 1u] + i;
    CHECK(ent_tick_block_credit(s, pv) == 1, "7 distinct differences: credit");
    /* make one pair equal: 1,2,3,4,5,6,6 -> 6 distinct */
    s[7] = s[6] + 6u;
    CHECK(ent_tick_block_credit(s, pv) == 1, "6 distinct differences: credit");
    /* 1,2,3,4,5,5,5 -> 5 distinct */
    s[6] = s[5] + 5u; s[7] = s[6] + 5u;
    CHECK(ent_tick_block_credit(s, pv) == 0, "5 distinct differences: no credit");
    /* a block that goes down and up uses signed differences */
    s[0] = 100u; s[1] = 90u; s[2] = 95u; s[3] = 80u; s[4] = 90u; s[5] = 70u; s[6] = 90u; s[7] = 60u;   /* -10,5,-15,10,-20,20,-30 */
    CHECK(ent_tick_block_credit(s, pv) == 1, "signed differences, all different: credit");
}

static void test_cap_and_blocks(void)
{
    static uint32_t d[2000];
    ent_tick_state t;
    uint32_t us = 5u, x = 12345u;
    unsigned i, got = 0u, firstc = 0u, k;
    printf("ent_tick test 3: cap 16, one bit per block of 8 (first block = baseline), the first tick has no interval\n");
    for (i = 0u; i < 2000u; i++) { x = x * 1664525u + 1013904223u; d[i] = 100000u + ((x >> 8) % 20000u); }
    memset(&t, 0, sizeof t);
    got += ent_tick_feed(&t, us);
    CHECK(t.n == 0u && !got, "the first sample: no interval, no credit");
    for (i = 0u; i < 2000u; i++) {
        us += d[i];
        k = ent_tick_feed(&t, us);
        got += k;
        if (k && !firstc) { firstc = i + 1u; }
    }
    CHECK(firstc == 16u, "the first block is only the baseline: the first bit comes with the 16th interval (the 17th sample)");
    CHECK(got == ENT_TICK_CAP && t.bits == ENT_TICK_CAP, "irregular intervals: exactly the cap, 16 bits, and no more");
    CHECK(ENT_TICK_CAP == 16u && ENT_TICK_BLOCK == 8u && ENT_TICK_SHIFT == 4u && ENT_TICK_MIN_DISTINCT == 6u, "constants of the rule");
    /* the low 4 bits do not count: intervals that differ only below 16 us are the same shifted value */
    for (i = 0u; i < 1000u; i++) d[i] = 100000u + (i & 15u);
    CHECK(credit_of(d, 1000u) == 0u, "jitter below 16 us earns nothing");
    /* only 7 intervals: no block yet */
    for (i = 0u; i < 7u; i++) d[i] = 100000u + 5000u * i * i;
    CHECK(credit_of(d, 7u) == 0u, "7 intervals are not a block");
}

/* blocks that satisfy the rule, without the cap, and the index (1-based) of the block that reaches the cap */
static void blocks_uncapped(const uint32_t *d, unsigned n, unsigned *qual, unsigned *capblk)
{
    unsigned b, i, nb = n / 8u;
    uint32_t s[8], pv[8];
    *qual = 0u; *capblk = 0u;
    for (b = 0u; b < nb; b++) {
        for (i = 0u; i < 8u; i++) s[i] = d[b * 8u + i] >> 4;
        if (ent_tick_block_credit(s, b ? pv : 0) != 0) { (*qual)++; if (*qual == ENT_TICK_CAP) *capblk = b + 1u; }
        for (i = 0u; i < 8u; i++) pv[i] = s[i];
    }
}

static void test_recordings(void)
{
    unsigned q, cb;
    uint32_t d[700];
    unsigned i, c, r;
    printf("ent_tick test 4: the two recordings (emulator, NOT a real Mac): what the rule credits (the open samples are NOT in the recordings: ticks only)\n");
    /* the first interval of a recording runs from the last open sample to the first tick, so it is not a tick-to-tick interval: it primes the rule */
    for (i = 1u; i < 700u; i++) d[i - 1u] = ent_fx_pm7500[i];
    c = credit_of(d, 699u); r = credit_ref(d, 699u);
    printf("  pm7500 recording: 699 tick-to-tick intervals, %u blocks, credit = %u bit(s) (second implementation: %u)\n", 699u / 8u, c, r);
    blocks_uncapped(d, 699u, &q, &cb); printf("  pm7500: %u of 87 blocks satisfy the rule before the cap; the cap (16) is reached with block %u\n", q, cb);
    CHECK(c == r, "pm7500: the rule equals the independent implementation");
    CHECK(c <= ENT_TICK_CAP, "pm7500: within the cap");
    for (i = 1u; i < 700u; i++) d[i - 1u] = ent_fx_pm7100[i];
    c = credit_of(d, 699u); r = credit_ref(d, 699u);
    printf("  pm7100 recording: 699 tick-to-tick intervals, %u blocks, credit = %u bit(s) (second implementation: %u)\n", 699u / 8u, c, r);
    blocks_uncapped(d, 699u, &q, &cb); printf("  pm7100: %u of 87 blocks satisfy the rule before the cap; the cap (16) is reached with block %u\n", q, cb);
    CHECK(c == r, "pm7100: the rule equals the independent implementation");
    CHECK(c <= ENT_TICK_CAP, "pm7100: within the cap");
}

/* open samples and ticks share ONE state and ONE cap of 16 (the open samples have no cap of their own) */
static void test_open_shared_cap(void)
{
    ent_tick_state t;
    uint32_t us = 1000u, x = 777u;
    unsigned i, open_bits = 0u, tick_bits = 0u, first_tick_credit = 0u, k;
    printf("ent_tick test 5: 16 open samples + ticks share one cap of 16\n");
    memset(&t, 0, sizeof t);
    for (i = 0u; i < 16u; i++) { x = x * 1664525u + 1013904223u; us += 3u + ((x >> 8) % 400u); open_bits += ent_tick_feed(&t, us); }
    CHECK(t.n == 7u && t.prev_have == 1, "16 open samples = 15 intervals = one baseline block + 7 carried");
    CHECK(open_bits == 0u, "the open samples alone credit 0 (the first block is the baseline)");
    for (i = 0u; i < 3000u; i++) {
        x = x * 1664525u + 1013904223u; us += 100000u + ((x >> 8) % 20000u);
        k = ent_tick_feed(&t, us); tick_bits += k;
        if (k && !first_tick_credit) first_tick_credit = i + 1u;
    }
    CHECK(first_tick_credit == 1u, "the block completed by the first tick interval is the first to earn");
    CHECK(open_bits + tick_bits == ENT_TICK_CAP && t.bits == ENT_TICK_CAP, "open + ticks together: exactly 16, never 32");
    /* open samples that jitter, then a constant tick: the blocks of the carried open intervals do not earn after the cap */
    memset(&t, 0, sizeof t);
    open_bits = 0u; us = 1000u;
    for (i = 0u; i < 40u; i++) { x = x * 1664525u + 1013904223u; us += 3000u + ((x >> 8) % 4000u); open_bits += ent_tick_feed(&t, us); }
    CHECK(open_bits <= ENT_TICK_CAP, "40 irregular back-to-back samples: within the one cap");
}

int main(void)
{
    test_patterns();
    test_threshold();
    test_cap_and_blocks();
    test_recordings();
    test_open_shared_cap();
    printf("\n%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
