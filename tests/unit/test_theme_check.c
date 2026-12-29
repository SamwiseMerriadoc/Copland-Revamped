/* Host test of theme_check.h: a synthetic theme passes; each kind of fault is refused with its reason and
 * resource; truncated and damaged forks, in exactly sized heap buffers, are never read outside (run it under
 * ASan and UBSan). When a Copland image is given and present, the two themes on it (read only) pass, so do
 * the themes recolored from them, and both are damaged in every part; otherwise that is skipped.
 * Asset-free (rule 17). */
#include "coplandhost/hfs.h"

#include "../../source/copland/system/theme_check.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long g_checks, g_failures;

#define CHECK(x) \
    do { \
        g_checks++; \
        if (!(x)) { \
            g_failures++; \
            if (g_failures < 30) \
                fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); \
        } \
    } while (0)

#define T(a, b, c, d) TR_TYPE(a, b, c, d)

#include "theme_synthetic.h"

/* The reason for the synthetic theme with r[i] as it is now; *where must name r[i] (kTcBadFork: the fork). */
static void expect(const Res *r, int n, int i, int reason)
{
    uint32_t len;
    uint8_t *fork = build(r, n, &len);
    TcWhere where;
    int got = tc_check(fork, len, &where);
    CHECK(got == reason);
    if (got != reason)
        fprintf(stderr, "  resource %d: got %d, expected %d\n", i, got, reason);
    if (i >= 0 && got == reason && reason != kTcBadFork)
        CHECK(where.type == r[i].type && where.id == ((uint32_t)r[i].id & 0xFFFFu));
    free(fork);
}

/* One field of one resource set to a value: v of `size` bytes at `at`. */
static void broken(int i, uint32_t at, int size, uint32_t v, int reason)
{
    Res r[kResources];
    make_resources(r);
    if (size == 1)
        r[i].data[at] = (uint8_t)v;
    else if (size == 2)
        be16(r[i].data + at, v);
    else
        be32(r[i].data + at, v);
    expect(r, kResources, i, reason);
}

static void shortened(int i, int by, int reason)
{
    Res r[kResources];
    make_resources(r);
    r[i].len = (uint32_t)((int)r[i].len - by);
    expect(r, kResources, i, reason);
}

static void test_synthetic(void)
{
    Res r[kResources];
    make_resources(r);
    expect(r, kResources, -1, kTcOk);
    CHECK(tc_reason_text(kTcBadValue)[0] && !tc_reason_text(kTcReasons)[0]);

    broken(kTdat, 4, 2, 7005, kTcMissing);
    broken(kTdat, 22, 2, 7005, kTcMissing);
    broken(kTdat, 0, 4, T('n', 'o', 'n', 'e'), kTcMissing);
    shortened(kTdat, 1, kTcBadLength);
    shortened(kIdoi, 1, kTcBadLength);
    broken(kPlut, 4, 4, 3, kTcBadLength);
    broken(kPlut, 4, 4, 0x20000002u, kTcBadLength);
    broken(kPlut, 12, 2, 7005, kTcMissing);
    broken(kPlut, 20, 2, 7005, kTcMissing);
    broken(kPlut, 14, 2, 4, kTcBadIndex);
    broken(kClr, 2, 2, 3, kTcBadLength);
    broken(kClr, 4, 2, 7005, kTcMissing);
    broken(kClr, 10, 2, 4, kTcBadIndex);
    broken(kClut, 6, 2, 4, kTcBadFork); /* tr_check: a table longer than its resource */
    shortened(kPxm, 1, kTcBadLength);
    broken(kPxm, 22, 2, 3, kTcBadLength);
    broken(kPxm, 22, 2, 0, kTcBadValue);
    broken(kPxm, 8, 2, 0, kTcBadValue);
    broken(kPxm, 10, 2, 0xFFFF, kTcBadValue);
    broken(kPxm, 12, 2, 3, kTcBadValue);
    broken(kPxm, 20, 2, 7005, kTcMissing);
    broken(kPpat, 0, 2, 2, kTcBadValue);
    broken(kPpat, 28 + 4, 2, 2, kTcBadValue);       /* not a PixMap */
    broken(kPpat, 28 + 10, 2, 3, kTcBadValue);      /* height not a power of two */
    broken(kPpat, 28 + 12, 2, 16, kTcBadValue);     /* wider than rowBytes holds */
    broken(kPpat, 28 + 32, 2, 16, kTcBadValue);
    broken(kPpat, 28 + 10, 2, 64, kTcBadFork);      /* tr_check: pixels past the end */
    broken(kLayo, 4, 4, 100, kTcBadLength);
    broken(kLayo, 24, 2, 3, kTcBadLength);
    broken(kLayo, 26 + 28, 2, 129, kTcMissing);
    broken(kCltn, 0, 4, 3, kTcBadLength);
    broken(kCltn, 16, 2, 100, kTcBadLength);
    broken(kTxto, 0, 4, 15, kTcBadLength);
    broken(kTxto, 10, 2, 5, kTcBadLength);
    shortened(kFrme, 21, kTcBadLength);

    /* a needed resource is not there */
    static const int needed[] = {kTdat, kIdoi, kPlut, kClr};
    for (int k = 0; k < 4; k++) {
        make_resources(r);
        r[needed[k]].id = 999;
        expect(r, kResources, -1, kTcNotATheme);
    }
    make_resources(r);
    r[kFrme].attributes = 1;
    expect(r, kResources, kFrme, kTcCompressed);

    /* the map's names, and two resources on the same bytes */
    uint32_t len;
    make_resources(r);
    uint8_t *fork = build(r, kResources, &len);
    uint32_t map = tr_get32(fork + 4), ref = map + 28 + 2 + 8 * kResources;
    be16(fork + ref + 2, 0); /* the name that is there */
    CHECK(tc_check(fork, len, 0) == kTcOk);
    be16(fork + ref + 2, 1); /* the list's end */
    CHECK(tc_check(fork, len, 0) == kTcBadFork);
    be16(fork + ref + 2, 0xFFFF);
    be32(fork + ref + 12 + 4, 0);
    CHECK(tc_check(fork, len, 0) == kTcOverlap);
    free(fork);
}

/* ---- damage ---- */
static uint32_t g_seed = 1;

static uint32_t roll(void)
{
    g_seed = g_seed * 1103515245u + 12345u;
    return (g_seed >> 8) & 0xFFFFFFu;
}

static long g_runs, g_refused;

static void run(const uint8_t *fork, uint32_t len)
{
    TcWhere where;
    int got = tc_check(fork, len, &where);
    CHECK(got >= kTcOk && got < kTcReasons);
    g_runs++;
    g_refused += got != kTcOk;
}

/* The fork cut to n bytes, in a buffer of exactly n. */
static void cut(const uint8_t *fork, uint32_t n)
{
    uint8_t *p = malloc(n ? n : 1);
    memcpy(p, fork, n);
    run(p, n);
    free(p);
}

/* The byte at `at` set to each value in turn, then put back. */
static void poke(uint8_t *fork, uint32_t len, uint32_t at)
{
    static const uint8_t values[5] = {0x00, 0x01, 0x7F, 0x80, 0xFF};
    uint8_t was = fork[at];
    for (int i = 0; i < 5; i++) {
        fork[at] = values[i];
        run(fork, len);
    }
    fork[at] = (uint8_t)(was ^ (1u << (roll() & 7u)));
    run(fork, len);
    fork[at] = was;
}

/* Header, map (every `step`th byte) and the start of up to `each` resources of every type byte by byte, cuts
 * at every `every`th resource and every `cuts` bytes, then random damage. */
static void damage(const uint8_t *whole, uint32_t len, uint32_t step, int each, uint32_t deep, int random,
                   uint32_t cuts)
{
    uint8_t *fork = malloc(len);
    memcpy(fork, whole, len);
    TrFork f = {0, 0, 0, 0, 0, 0, 0};
    TrAt at = {0, 0};
    TrItem item;
    CHECK(tr_open(&f, whole, len) == kTrOk);
    for (uint32_t i = 0; i < 16; i++)
        poke(fork, len, i);
    for (uint32_t i = 0; i < f.map_len; i += step)
        poke(fork, len, f.map + i);
    uint32_t types = 0, type = 0;
    int seen = 0;
    while (tr_next(&f, &at, &item) == 1) {
        if (item.type != type) {
            type = item.type;
            types++;
            seen = 0;
        }
        /* cut at a resource's start, middle and end */
        cut(whole, item.at);
        cut(whole, item.at + item.len / 2);
        cut(whole, item.at + item.len);
        if (seen++ >= each)
            continue;
        for (uint32_t i = 0; i < item.len + 4u && i < deep; i++)
            poke(fork, len, item.at - 4u + i);
    }
    CHECK(types >= 10);
    for (int i = 0; i < random; i++) {
        uint32_t where[8];
        uint8_t was[8];
        int n = 1 + (int)(roll() % 8u);
        for (int k = 0; k < n; k++) {
            where[k] = roll() % len;
            was[k] = fork[where[k]];
            fork[where[k]] = (uint8_t)roll();
        }
        run(fork, len);
        while (n--)
            fork[where[n]] = was[n];
    }
    CHECK(memcmp(fork, whole, len) == 0);
    for (uint32_t n = 0; n < len; n += cuts)
        cut(whole, n);
    free(fork);
}

/* ---- the image's themes ---- */
static void test_real(const char *image)
{
    FILE *file = fopen(image, "rb");
    if (!file) {
        printf("real themes: SKIP (%s is absent)\n", image);
        return;
    }
    fclose(file);
    ch_hfs v;
    ch_hfs_file *files;
    ch_hfs_open(image, &v);
    size_t n = ch_hfs_catalog(&v, &files);
    static const char *const suffix[2] = {":Themes:Default Theme", ":Themes:Z Theme"};
    static const uint32_t colors[5] = {0xCC7733, 0x2255CC, 0xB0B0B0, 0x000000, 0xFFFFFF};
    for (int k = 0; k < 2; k++) {
        const ch_hfs_file *theme = ch_hfs_find(files, n, suffix[k]);
        CHECK(theme != NULL);
        if (!theme)
            continue;
        ch_buf fork;
        ch_hfs_read_fork(&v, theme->r_exts, theme->r_lg_len, &fork);
        uint32_t len = (uint32_t)fork.len;
        uint8_t *copy = malloc(len);
        memcpy(copy, fork.p, len);
        TcWhere where;
        int got = tc_check(copy, len, &where);
        CHECK(got == kTcOk);
        printf("real %s: %s (%08X %u), %u bytes\n", suffix[k] + 1, tc_reason_text(got), (unsigned)where.type,
               (unsigned)where.id, (unsigned)len);
        /* and the themes made from it, as "Theming Studio" makes them */
        for (int c = 0; c < 5; c++)
            for (int strength = 0; strength <= 100; strength += 50) {
                TrScheme s;
                s.parts = kTrWindows | kTrHighlights | (k == 0 ? kTrText : 0);
                s.strength = strength;
                s.windows.r = (uint16_t)((colors[c] >> 16) * 257u);
                s.windows.g = (uint16_t)(((colors[c] >> 8) & 0xFFu) * 257u);
                s.windows.b = (uint16_t)((colors[c] & 0xFFu) * 257u);
                s.highlights = s.text = s.windows;
                memcpy(copy, fork.p, len);
                CHECK(tr_recolor(copy, len, &s, (const uint8_t *)"Test", 4, 0) == kTrOk);
                CHECK(tc_check(copy, len, 0) == kTcOk);
            }
        long runs = g_runs, refused = g_refused;
        damage(fork.p, len, 11, 1, 48, 500, 4999);
        printf("real %s damaged: %ld forks, %ld refused\n", suffix[k] + 1, g_runs - runs, g_refused - refused);
        free(copy);
        ch_buf_free(&fork);
    }
}

int main(int argc, char **argv)
{
    test_synthetic();
    Res r[kResources];
    make_resources(r);
    uint32_t len;
    uint8_t *fork = build(r, kResources, &len);
    damage(fork, len, 1, 1, 256, 20000, 1);
    free(fork);
    printf("synthetic damaged: %ld forks, %ld refused\n", g_runs, g_refused);
    if (argc > 1)
        test_real(argv[1]);
    printf("theme_check: %ld checks, %ld failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
