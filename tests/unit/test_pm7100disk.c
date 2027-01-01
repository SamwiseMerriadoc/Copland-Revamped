/*
 * test_pm7100disk.c — the parts of tools/host/pm7100disk on made-up data: appending driver partitions, adding
 * resources, the NVRAM block, the early pool layout, the boot block and the extents lookup. Each is also given
 * damaged input, which it must refuse, and randomly damaged input, which it must survive (run it under the
 * address and undefined behaviour sanitizers to see that it reads nothing outside its buffers). Asset-free.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "coplandhost/rsrc.h"
#include "../../tools/host/pm7100disk/pm7100.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            fprintf(stderr, "line %d: %s\n", __LINE__, #c);                  \
            exit(1);                                                         \
        }                                                                    \
    } while (0)

#define BLK PM7100_BLOCK

static uint32_t g_seed = 1u;

static uint32_t rnd(uint32_t n)
{
    g_seed = g_seed * 1103515245u + 12345u;
    return (g_seed >> 8) % n;
}

/* A copy of exactly len bytes, so that a sanitizer sees any access outside it. */
static uint8_t *copy(const uint8_t *p, size_t len)
{
    uint8_t *c = (uint8_t *)ch_xmalloc(len ? len : 1);
    memcpy(c, p, len);
    return c;
}

static void damage(uint8_t *p, size_t len)
{
    unsigned i, n = 1u + rnd(6);
    for (i = 0; i < n; i++) {
        size_t at = rnd((uint32_t)len);
        p[at] = rnd(2) ? 0xFF : (uint8_t)rnd(256);
    }
}

/* ------------------------------------------------------------------ partition map */

static void entry(uint8_t *disk, unsigned i, uint32_t count_map, uint32_t start, uint32_t blocks, const char *type)
{
    uint8_t *e = disk + (size_t)i * BLK;
    e[0] = 'P';
    e[1] = 'M';
    ch_wr32(e + 4, count_map);
    ch_wr32(e + 8, start);
    ch_wr32(e + 12, blocks);
    strcpy((char *)e + 48, type);
}

#define GOLD_BLOCKS 128u
#define REF_BLOCKS 200u

/* The Copland image: map (1-63), the boot code partition, and HFS from block 70. */
static void make_golden(ch_buf *img)
{
    ch_buf_init(img);
    ch_buf_zero(img, (size_t)GOLD_BLOCKS * BLK);
    img->p[0] = 'E';
    img->p[1] = 'R';
    ch_wr16(img->p + 2, BLK);
    ch_wr32(img->p + 4, GOLD_BLOCKS);
    entry(img->p, 1, 3, 1, 63, "Apple_partition_map");
    entry(img->p, 2, 3, 64, 6, "Apple_MacOSPrep");
    entry(img->p, 3, 3, 70, GOLD_BLOCKS - 70, "Apple_HFS");
    ch_wr32(img->p + 2 * BLK + 96, 0x121D);
    ch_wr16(img->p + 70 * BLK + 0x1B0, 0x673C);
}

/* The 7.5.5 disk: two driver partitions at 100 and 110. */
static void make_ref(uint8_t *ref)
{
    unsigned i;
    memset(ref, 0, (size_t)REF_BLOCKS * BLK);
    ref[0] = 'E';
    ref[1] = 'R';
    ch_wr16(ref + 16, 2);
    ch_wr32(ref + 18, 100);
    ch_wr16(ref + 22, 7);
    ch_wr16(ref + 24, 1);
    ch_wr32(ref + 26, 110);
    ch_wr16(ref + 30, 9);
    ch_wr16(ref + 32, 0xFFFF);
    entry(ref, 1, 3, 1, 63, "Apple_partition_map");
    entry(ref, 2, 3, 100, 3, "Apple_Driver43");
    entry(ref, 3, 3, 110, 2, "Apple_Driver43");
    for (i = 0; i < 3 * BLK; i++)
        ref[100 * BLK + i] = (uint8_t)(i * 3u);
    for (i = 0; i < 2 * BLK; i++)
        ref[110 * BLK + i] = (uint8_t)(i * 5u);
}

typedef struct {
    const uint8_t *p;
    size_t len;
} mem_t;

static int mem_read(void *ctx, uint64_t off, void *dst, size_t n)
{
    const mem_t *m = (const mem_t *)ctx;
    if (off > m->len || n > m->len - off)
        return -1;
    memcpy(dst, m->p + off, n);
    return 0;
}

static const char *run_drivers(ch_buf *img, const uint8_t *ref, size_t ref_len)
{
    mem_t m;
    m.p = ref;
    m.len = ref_len;
    return pm7100_add_drivers(img, ref, 64u * BLK, mem_read, &m);
}

static void partition_map(void)
{
    static uint8_t ref[REF_BLOCKS * BLK], bad[REF_BLOCKS * BLK];
    ch_buf img, before;
    unsigned i;

    make_golden(&img);
    make_ref(ref);
    ch_buf_init(&before);
    ch_buf_put(&before, img.p, img.len);
    CHECK(run_drivers(&img, ref, sizeof ref) == NULL);
    CHECK(img.len == (GOLD_BLOCKS + 5u) * BLK);
    CHECK(ch_rd32(img.p + 4) == GOLD_BLOCKS + 5u);
    CHECK(ch_rd16(img.p + 16) == 2);
    CHECK(ch_rd32(img.p + 18) == GOLD_BLOCKS && ch_rd16(img.p + 22) == 7 && ch_rd16(img.p + 24) == 1);
    CHECK(ch_rd32(img.p + 26) == GOLD_BLOCKS + 3u && ch_rd16(img.p + 30) == 9 && ch_rd16(img.p + 32) == 0xFFFF);
    for (i = 1; i <= 5; i++)
        CHECK(ch_rd32(img.p + i * BLK + 4) == 5);
    CHECK(ch_rd32(img.p + 4 * BLK + 8) == GOLD_BLOCKS && ch_rd32(img.p + 5 * BLK + 8) == GOLD_BLOCKS + 3u);
    CHECK(memcmp(img.p + GOLD_BLOCKS * BLK, ref + 100 * BLK, 3 * BLK) == 0);
    CHECK(memcmp(img.p + (GOLD_BLOCKS + 3u) * BLK, ref + 110 * BLK, 2 * BLK) == 0);
    /* everything from the HFS partition on is as before */
    CHECK(memcmp(img.p + 70 * BLK, before.p + 70 * BLK, before.len - 70 * BLK) == 0);
    /* a second time: the image has a driver now */
    CHECK(run_drivers(&img, ref, sizeof ref) != NULL);
    ch_buf_free(&img);

#define REFUSE(change)                                  \
    do {                                                \
        make_golden(&img);                              \
        memcpy(bad, ref, sizeof ref);                   \
        change;                                         \
        CHECK(run_drivers(&img, bad, sizeof bad) != NULL); \
        ch_buf_free(&img);                              \
    } while (0)
    REFUSE(img.p[0] = 0);
    REFUSE(img.len -= 1);
    REFUSE(img.p[BLK] = 0);                              /* no map */
    REFUSE(ch_wr32(img.p + BLK + 12, 3));                /* map full */
    REFUSE(bad[0] = 0);
    REFUSE(ch_wr16(bad + 16, 0));
    REFUSE(ch_wr16(bad + 16, 62));
    REFUSE(ch_wr32(bad + 18, 101));                      /* descriptor outside the driver partitions */
    REFUSE(ch_wr32(bad + 2 * BLK + 8, 0xFFFFFF00u));     /* partition past the disk */
    REFUSE(ch_wr32(bad + 2 * BLK + 12, 0));
    REFUSE(ch_wr32(bad + 2 * BLK + 12, 0x7FFFFFFFu));
    REFUSE(memset(bad + 2 * BLK, 0, 2 * BLK));           /* no driver */
#undef REFUSE

    for (i = 0; i < 3000; i++) {
        make_golden(&img);
        memcpy(bad, ref, sizeof ref);
        damage(bad, 4 * BLK);
        damage(img.p, 4 * BLK);
        (void)run_drivers(&img, bad, sizeof bad);
        ch_buf_free(&img);
    }
    ch_buf_free(&before);
}

/* ------------------------------------------------------------------ resources */

static const uint8_t itlc[5] = { 1, 2, 3, 4, 5 }, kchr[7] = { 7, 6, 5, 4, 3, 2, 1 }, code[3] = { 9, 9, 9 };

static void make_forks(ch_buf *have, ch_buf *from)
{
    ch_resource a[2], b[3];
    memset(a, 0, sizeof a);
    memset(b, 0, sizeof b);
    memcpy(a[0].type, "CODE", 4);
    a[0].id = 1;
    a[0].data = code;
    a[0].len = sizeof code;
    memcpy(a[1].type, "KCHR", 4);
    a[1].id = 5;
    a[1].data = kchr;
    a[1].len = 2;
    memcpy(b[0].type, "itlc", 4);
    b[0].data = itlc;
    b[0].len = sizeof itlc;
    memcpy(b[1].type, "KCHR", 4);
    b[1].data = kchr;
    b[1].len = sizeof kchr;
    memcpy(b[2].type, "CODE", 4);
    b[2].id = 1;
    b[2].data = itlc;
    b[2].len = 1;
    ch_rsrc_build(a, 2, have);
    ch_rsrc_build(b, 3, from);
}

static const pm7100_want wanted[3] = {
    { { 'i', 't', 'l', 'c' }, 0 }, { { 'K', 'C', 'H', 'R' }, 0 }, { { 'C', 'O', 'D', 'E' }, 1 }
};

static void holds(const ch_buf *f, const char *type, int id, const uint8_t *data, size_t len)
{
    const uint8_t *d = NULL;
    size_t n = 0;
    CHECK(ch_rsrc_get(f->p, f->len, type, (int16_t)id, &d, &n) == 1);
    CHECK(n == len && memcmp(d, data, len) == 0);
}

static void resources(void)
{
    ch_buf have, from, out, again;
    unsigned i;

    make_forks(&have, &from);
    CHECK(pm7100_rsrc_add(have.p, have.len, from.p, from.len, wanted, 3, &out) == NULL);
    holds(&out, "itlc", 0, itlc, sizeof itlc);
    holds(&out, "KCHR", 0, kchr, sizeof kchr);
    holds(&out, "KCHR", 5, kchr, 2);
    holds(&out, "CODE", 1, code, sizeof code); /* already there: not replaced */
    CHECK(ch_rsrc_count(out.p, out.len, "KCHR", NULL) == 2);
    /* nothing left to add: the same bytes */
    CHECK(pm7100_rsrc_add(out.p, out.len, from.p, from.len, wanted, 3, &again) == NULL);
    CHECK(again.len == out.len && memcmp(again.p, out.p, out.len) == 0);
    ch_buf_free(&again);
    ch_buf_free(&out);

    /* the source lacks one */
    CHECK(pm7100_rsrc_add(from.p, from.len, have.p, have.len, wanted, 1, &out) != NULL);
    for (i = 0; i < 16; i += 4) { /* a header field past the end */
        uint8_t *bad = copy(have.p, have.len);
        ch_wr32(bad + i, 0x7FFFFFF0u);
        CHECK(pm7100_rsrc_add(bad, have.len, from.p, from.len, wanted, 2, &out) != NULL);
        free(bad);
    }
    for (i = 0; i < 40000; i++) {
        size_t hl = rnd(4) ? have.len : rnd((uint32_t)have.len), fl = rnd(4) ? from.len : rnd((uint32_t)from.len);
        uint8_t *h = copy(have.p, hl), *f = copy(from.p, fl);
        uint8_t *target = rnd(2) ? h : f;
        size_t tl = target == h ? hl : fl;
        if (tl > 256) /* damage the map most of the time: it holds the offsets */
            damage(target + (rnd(3) ? 256 : 0), tl - 256);
        else if (tl)
            damage(target, tl);
        if (pm7100_rsrc_add(h, hl, f, fl, wanted, 2, &out) == NULL)
            ch_buf_free(&out);
        free(h);
        free(f);
    }
    ch_buf_free(&have);
    ch_buf_free(&from);
}

/* ------------------------------------------------------------------ nvrm */

static uint16_t sum16(const uint8_t *p)
{
    uint32_t a = 0;
    unsigned i;
    for (i = 0; i < 0x800; i += 2)
        a += ch_rd16(p + i);
    return (uint16_t)(a + (a >> 16));
}

static void make_loader(ch_buf *fork, size_t rc_len)
{
    static uint8_t nv[0x900], rc[0x900];
    ch_resource r[4];
    unsigned i;

    memset(nv, 0, sizeof nv);
    nv[0] = 0x12;
    nv[1] = 0x75;
    nv[3] = 8;
    ch_wr32(nv + 0x20, 0x4000);
    /* ten strings from the top down; the first is "ab", the others empty */
    ch_wr16(nv + 0x34, 0x7FE);
    ch_wr16(nv + 0x36, 2);
    memcpy(nv + 0x7FE, "ab", 2);
    for (i = 1; i < 10; i++)
        ch_wr16(nv + 0x34 + 4 * i, 0x7FE);
    ch_wr16(nv + 4, (uint16_t)~sum16(nv));
    CHECK(sum16(nv) == 0xFFFF);
    nv[0x800] = 0x5A; /* past the partition: stays */

    memset(rc, 'r', sizeof rc);
    rc[rc_len] = 0;
    memset(r, 0, sizeof r);
    memcpy(r[0].type, "nvrm", 4);
    r[0].data = nv;
    r[0].len = sizeof nv;
    memcpy(r[1].type, "ofpt", 4);
    r[1].id = -15;
    r[1].data = rc;
    r[1].len = rc_len + 1;
    memcpy(r[2].type, "ofpt", 4);
    r[2].id = -14;
    r[2].data = (const uint8_t *)"go\0";
    r[2].len = 3;
    memcpy(r[3].type, "ofpt", 4);
    r[3].id = 131;
    r[3].data = (const uint8_t *)"300000\0";
    r[3].len = 7;
    ch_rsrc_build(r, 4, fork);
}

static void nvram(void)
{
    ch_buf fork;
    const uint8_t *nv = NULL;
    size_t n = 0;
    unsigned i;

    make_loader(&fork, 20);
    CHECK(pm7100_set_nvram(fork.p, fork.len) == NULL);
    CHECK(ch_rsrc_get(fork.p, fork.len, "nvrm", 0, &nv, &n) == 1 && n == 0x900);
    CHECK(sum16(nv) == 0xFFFF && nv[0x800] == 0x5A);
    CHECK(ch_rd32(nv + 0x20) == 0x300000);
    CHECK(ch_rd16(nv + 6) == 0x5C);
    CHECK(ch_rd16(nv + 0x34) == 0x7FE && memcmp(nv + 0x7FE, "ab", 2) == 0);     /* kept */
    CHECK(ch_rd16(nv + 0x34 + 32) == 0x7FE - 20 && ch_rd16(nv + 0x34 + 34) == 20); /* nvramrc */
    CHECK(nv[0x7FE - 20] == 'r' && nv[0x7FD] == 'r');
    CHECK(ch_rd16(nv + 0x34 + 36) == 0x7FE - 22 && ch_rd16(nv + 0x34 + 38) == 2); /* boot-command */
    CHECK(memcmp(nv + 0x7FE - 22, "go", 2) == 0);
    CHECK(ch_rd16(nv + 8) == 0x7FE - 22);
    ch_buf_free(&fork);

    make_loader(&fork, 0x800); /* does not fit */
    CHECK(pm7100_set_nvram(fork.p, fork.len) != NULL);
    ch_buf_free(&fork);

#define REFUSE(at, value)                                               \
    do {                                                                \
        make_loader(&fork, 20);                                         \
        CHECK(ch_rsrc_get(fork.p, fork.len, "nvrm", 0, &nv, &n) == 1);  \
        fork.p[(size_t)(nv - fork.p) + (at)] = (value);                 \
        CHECK(pm7100_set_nvram(fork.p, fork.len) != NULL);              \
        ch_buf_free(&fork);                                             \
    } while (0)
    REFUSE(0, 0);      /* signature */
    REFUSE(3, 7);      /* pages */
    REFUSE(0x100, 1);  /* checksum */
#undef REFUSE
    make_loader(&fork, 20); /* a string outside the partition, with a right checksum */
    CHECK(ch_rsrc_get(fork.p, fork.len, "nvrm", 0, &nv, &n) == 1);
    {
        uint8_t *w = fork.p + (nv - fork.p);
        ch_wr16(w + 0x36, 0x700);
        ch_wr16(w + 4, 0);
        ch_wr16(w + 4, (uint16_t)~sum16(w));
    }
    CHECK(pm7100_set_nvram(fork.p, fork.len) != NULL);
    ch_buf_free(&fork);

    make_loader(&fork, 20);
    for (i = 0; i < 20000; i++) {
        uint8_t *bad = copy(fork.p, fork.len);
        damage(bad, fork.len);
        (void)pm7100_set_nvram(bad, fork.len);
        free(bad);
    }
    ch_buf_free(&fork);
}

/* ------------------------------------------------------------------ early pool */

#define MAG_LEN 512u
#define MA_LEN 0x4500u
#define MA_CODE 0x80u
#define MB 0x100000u

static const char *const exports[5] = {
    "ggDefaultGlobalSysAllocator", "ggKernelResidentBigBlockSpace", "ggKernelResidentPageSpace",
    "ggResidentBigBlockSpace", "ggResidentPageSpace"
};

/* Buffers of 4, 3, 1, 1 MB. */
static void make_pool(uint8_t *mag, uint8_t *ma)
{
    static const uint32_t value[5] = { 0, 8, 8 + 4 * MB, 8 + 7 * MB, 8 + 8 * MB };
    uint32_t loader = 100, sym = loader + 56 + 4 + 20, str = loader + 250, at = 0;
    unsigned i;

    memset(mag, 0, MAG_LEN);
    memcpy(mag, "Joy!peffpwpc", 12);
    ch_wr32(mag + 48, 8 + 9 * MB);
    ch_wr32(mag + 88, loader);
    ch_wr32(mag + loader + 40, 250);    /* strings */
    ch_wr32(mag + loader + 44, 56);     /* hash table */
    ch_wr32(mag + loader + 48, 0);      /* one slot */
    ch_wr32(mag + loader + 52, 5);
    for (i = 0; i < 5; i++) {
        ch_wr32(mag + sym + 10 * i, 0x01000000u | at);
        ch_wr32(mag + sym + 10 * i + 4, value[i]);
        memcpy(mag + str + at, exports[i], strlen(exports[i]));
        at += (uint32_t)strlen(exports[i]);
    }
    memset(ma, 0, MA_LEN);
    ch_wr32(ma + 60, MA_CODE);
    ch_wr32(ma + MA_CODE + 0x440C, 0x3CC00000u | 64u);
    ch_wr32(ma + MA_CODE + 0x442C, 0x3D400000u | 48u);
}

static void pool(void)
{
    static uint8_t mag[MAG_LEN], ma[MA_LEN], mag0[MAG_LEN], ma0[MA_LEN];
    uint32_t sym = 100 + 56 + 4 + 20;
    unsigned i;

    make_pool(mag, ma);
    CHECK(pm7100_early_pool(mag, sizeof mag, ma, sizeof ma, 1, 1) == NULL);
    CHECK(ch_rd32(mag + sym + 14) == 8 && ch_rd32(mag + sym + 24) == 8 + MB);
    CHECK(ch_rd32(mag + sym + 34) == 8 + 2 * MB && ch_rd32(mag + sym + 44) == 8 + 3 * MB);
    CHECK(ch_rd32(mag + 48) == 8 + 4 * MB);
    CHECK(ch_rd32(ma + MA_CODE + 0x440C) == (0x3CC00000u | 16u));
    CHECK(ch_rd32(ma + MA_CODE + 0x442C) == (0x3D400000u | 16u));
    memcpy(mag0, mag, sizeof mag);
    memcpy(ma0, ma, sizeof ma);
    CHECK(pm7100_early_pool(mag, sizeof mag, ma, sizeof ma, 1, 1) == NULL); /* again: no change */
    CHECK(memcmp(mag0, mag, sizeof mag) == 0 && memcmp(ma0, ma, sizeof ma) == 0);
    CHECK(pm7100_early_pool(mag, sizeof mag, ma, sizeof ma, 0, 1) != NULL);

#define REFUSE(change)                                                          \
    do {                                                                        \
        make_pool(mag, ma);                                                     \
        change;                                                                 \
        memcpy(mag0, mag, sizeof mag);                                          \
        memcpy(ma0, ma, sizeof ma);                                             \
        CHECK(pm7100_early_pool(mag, sizeof mag, ma, sizeof ma, 1, 1) != NULL); \
        CHECK(memcmp(mag0, mag, sizeof mag) == 0 && memcmp(ma0, ma, sizeof ma) == 0); \
    } while (0)
    REFUSE(mag[0] = 'X');
    REFUSE(ch_wr32(mag + 88, 0xFFFFFFFFu));
    REFUSE(ch_wr32(mag + 100 + 52, 0x10000000u));
    REFUSE(ch_wr32(mag + 100 + 40, 0xFFFFFF00u));
    REFUSE(ch_wr32(mag + sym + 14, 9));                 /* layout */
    REFUSE(ch_wr32(mag + 48, 9 * MB));                  /* not whole megabytes */
    REFUSE(ch_wr32(ma + 60, 0xFFFFFF00u));              /* code past the end */
    REFUSE(ch_wr32(ma + MA_CODE + 0x442C, 0));          /* another instruction */
#undef REFUSE
    for (i = 0; i < 20000; i++) {
        uint8_t *g = copy(mag0, sizeof mag0), *a;
        make_pool(mag, ma);
        memcpy(g, mag, sizeof mag);
        damage(g, sizeof mag);
        a = copy(ma, sizeof ma);
        if (rnd(2))
            damage(a, 64);
        (void)pm7100_early_pool(g, rnd(8) ? sizeof mag : rnd(MAG_LEN), a, rnd(8) ? sizeof ma : rnd(MA_LEN), 1, 1);
        free(g);
        free(a);
    }
}

/* ------------------------------------------------------------------ boot block, extents */

static void boot_block(void)
{
    ch_buf img;
    unsigned i;

    make_golden(&img);
    CHECK(pm7100_boot_fix(img.p, img.len) == NULL);
    CHECK(ch_rd16(img.p + 70 * BLK + 0x1B0) == 0x4E71 && ch_rd32(img.p + 2 * BLK + 96) == 0x121E);
    CHECK(pm7100_boot_fix(img.p, img.len) == NULL);
    ch_wr16(img.p + 70 * BLK + 0x1B0, 1);
    CHECK(pm7100_boot_fix(img.p, img.len) != NULL);
    ch_wr16(img.p + 70 * BLK + 0x1B0, 0x673C);
    ch_wr32(img.p + 2 * BLK + 96, 5);
    CHECK(pm7100_boot_fix(img.p, img.len) != NULL);
    CHECK(ch_rd16(img.p + 70 * BLK + 0x1B0) == 0x673C); /* refused: nothing written */
    ch_wr32(img.p + 2 * BLK + 96, 0x121D);
    ch_wr32(img.p + 3 * BLK + 8, 0xFFFFFFFFu);
    CHECK(pm7100_boot_fix(img.p, img.len) != NULL);
    ch_buf_free(&img);
    for (i = 0; i < 3000; i++) {
        uint8_t *bad;
        size_t len;
        make_golden(&img);
        len = rnd(2) ? img.len : rnd((uint32_t)img.len);
        bad = copy(img.p, len);
        if (len)
            damage(bad, len < 4 * BLK ? len : 4 * BLK);
        (void)pm7100_boot_fix(bad, len);
        free(bad);
        ch_buf_free(&img);
    }
}

static void extents(void)
{
    static uint8_t xt[2 * BLK];
    uint8_t *node = xt + BLK, *rec = node + 14;
    uint16_t ext[6];
    unsigned i;

    node[8] = 0xFF;
    ch_wr16(node + 10, 1);
    ch_wr16(node + BLK - 2, 14);
    rec[0] = 7;
    rec[1] = 0xFF;
    ch_wr32(rec + 2, 42);
    ch_wr16(rec + 6, 9);
    for (i = 0; i < 6; i++)
        ch_wr16(rec + 8 + 2 * i, (uint16_t)(100 + i));
    CHECK(pm7100_find_extents(xt, sizeof xt, 42, 0xFF, 9, ext) == NULL);
    CHECK(ext[0] == 100 && ext[5] == 105);
    CHECK(pm7100_find_extents(xt, sizeof xt, 42, 0, 9, ext) != NULL);
    CHECK(pm7100_find_extents(xt, sizeof xt, 43, 0xFF, 9, ext) != NULL);
    CHECK(pm7100_find_extents(xt, sizeof xt, 42, 0xFF, 10, ext) != NULL);
    CHECK(pm7100_find_extents(xt, BLK, 42, 0xFF, 9, ext) != NULL);
    for (i = 0; i < 3000; i++) {
        uint8_t *bad = copy(xt, sizeof xt);
        damage(bad + BLK, BLK);
        (void)pm7100_find_extents(bad, sizeof xt, 42, 0xFF, 9, ext);
        free(bad);
    }
}

int main(void)
{
    ch_set_progname("test_pm7100disk");
    partition_map();
    resources();
    nvram();
    pool();
    boot_block();
    extents();
    puts("ok");
    return 0;
}
