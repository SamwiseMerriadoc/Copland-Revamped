/*
 * test_hfs_grow_fork.c - ch_hcopy_grow_data_fork (tools/host/goldenpatch/hfs_hcopy.c) on a made-up HFS
 * volume of 64 allocation blocks: the extents and catalog trees, the file "Grow" whose data fork is moved, and
 * "Other", which must not change. After each good case the volume is checked as a whole: no block used twice,
 * the bitmap marks exactly the blocks in use, the MDB's free count is the bitmap's, and nothing of "Grow" but
 * its data fork has changed.
 *
 * usage: test_hfs_grow_fork <case>    (the cases that must die are listed in CMakeLists.txt)
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "../../tools/host/goldenpatch/hfs_hcopy.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            fprintf(stderr, "line %d: %s\n", __LINE__, #c);                  \
            exit(1);                                                         \
        }                                                                    \
    } while (0)

#define AL     1024u
#define BLOCKS 64u
#define MDB    1024u
#define BITMAP 1536u
#define AB     2048u
#define CT_AT  1u /* allocation blocks: extents tree 0, catalog 1..8, files from 9 */
#define CT_LEN 8192u
#define FIRST  9u

typedef struct {
    const char *name;
    uint32_t lglen;
    uint16_t data[6], rsrc[6];
    uint32_t extra_pylen; /* damage: the record claims this much more than the extents hold */
} Spec;

static ch_buf g_img;
static ch_hfs g_v;
static uint8_t g_reserved[BLOCKS]; /* in use by nobody the catalog knows: the shape of the free space */

static uint8_t fill(uint32_t file, uint32_t i) { return (uint8_t)(file * 37u + i * 11u + i / 251u); }

static uint32_t held(const uint16_t *e) { return (uint32_t)e[1] + e[3] + e[5]; }

static void mark(uint32_t block, int on)
{
    uint8_t bit = (uint8_t)(0x80u >> (block & 7u));

    if (on)
        g_img.p[BITMAP + block / 8u] |= bit;
    else
        g_img.p[BITMAP + block / 8u] &= (uint8_t)~bit;
}

static int marked(uint32_t block) { return (g_img.p[BITMAP + block / 8u] >> (7u - (block & 7u))) & 1; }

/* The bytes of a fork, written or compared through its extents. */
static void fork_bytes(const uint16_t *e, uint32_t len, uint32_t seed, int write)
{
    uint32_t i = 0, k, b, j;

    for (k = 0; k < 3; k++)
        for (b = 0; b < e[2 * k + 1]; b++)
            for (j = 0; j < AL && i < len; j++, i++) {
                uint8_t *p = g_img.p + AB + (size_t)(e[2 * k] + b) * AL + j;

                if (write)
                    *p = fill(seed, i);
                else
                    CHECK(*p == fill(seed, i));
            }
    CHECK(i == len);
}

/* A leaf record: key (parent, name), then `dlen` bytes of data at the returned offset. */
static uint32_t record(uint8_t *node, unsigned n, uint32_t *at, uint32_t parent, const char *name, uint32_t dlen)
{
    size_t len = strlen(name);
    uint32_t data = *at + 1u + 6u + (uint32_t)len;

    node[*at] = (uint8_t)(6u + len);
    ch_wr32(node + *at + 2, parent);
    node[*at + 6] = (uint8_t)len;
    memcpy(node + *at + 7, name, len);
    data += data & 1u;
    ch_wr16(node + 512 - 2 * (n + 1u), (uint16_t)*at);
    *at = data + dlen;
    ch_wr16(node + 512 - 2 * (n + 2u), (uint16_t)*at);
    return data;
}

static void build(const Spec *files, unsigned n, uint32_t clump_blocks, const uint16_t *reserved, unsigned nres)
{
    uint8_t *xt, *ct, *leaf;
    uint32_t at = 14, d, used = 0, i, k, b;

    ch_buf_init(&g_img);
    ch_buf_zero(&g_img, AB + (size_t)BLOCKS * AL + 2048u);
    memset(g_reserved, 0, sizeof g_reserved);
    xt = g_img.p + AB;
    ct = g_img.p + AB + CT_AT * AL;
    xt[8] = 1;
    ch_wr32(xt + 40, 1); /* a free node */

    ct[8] = 1; /* header node */
    ch_wr16(ct + 10, 3);
    ch_wr16(ct + 14, 1);  /* depth */
    ch_wr32(ct + 16, 1);  /* root */
    ch_wr32(ct + 20, n + 1u);
    ch_wr32(ct + 24, 1);
    ch_wr32(ct + 28, 1);
    ch_wr16(ct + 32, 512);
    ch_wr16(ct + 34, 37);
    ch_wr32(ct + 36, CT_LEN / 512u);
    ch_wr32(ct + 40, CT_LEN / 512u - 2u);
    ct[0xf8] = 0xC0;
    ch_wr16(ct + 510, 0x00e);
    ch_wr16(ct + 508, 0x078);
    ch_wr16(ct + 506, 0x0f8);
    ch_wr16(ct + 504, 0x1f8);

    leaf = ct + 512;
    leaf[8] = 0xFF;
    leaf[9] = 1;
    ch_wr16(leaf + 10, (uint16_t)(n + 1u));
    d = record(leaf, 0, &at, 1, "Vol", 70);
    leaf[d] = 1;
    ch_wr32(leaf + d + 6, 2);
    for (i = 0; i < n; i++) {
        const Spec *f = &files[i];
        uint32_t rlen = held(f->rsrc) * AL - 100u;

        d = record(leaf, i + 1u, &at, 2, f->name, 102);
        CHECK(at + 2u * (n + 2u) <= 512u);
        leaf[d] = 2;
        memcpy(leaf + d + 4, "TESTtest", 8);
        ch_wr32(leaf + d + 20, 100u + i);
        ch_wr16(leaf + d + 24, f->data[0]);
        ch_wr32(leaf + d + 26, f->lglen);
        ch_wr32(leaf + d + 30, held(f->data) * AL + f->extra_pylen);
        ch_wr16(leaf + d + 34, f->rsrc[0]);
        ch_wr32(leaf + d + 36, rlen);
        ch_wr32(leaf + d + 40, held(f->rsrc) * AL);
        ch_wr32(leaf + d + 44, 0x11112222u + i);
        ch_wr32(leaf + d + 48, 0x33334444u + i);
        for (k = 0; k < 6; k++) {
            ch_wr16(leaf + d + 74 + 2 * k, f->data[k]);
            ch_wr16(leaf + d + 86 + 2 * k, f->rsrc[k]);
        }
        fork_bytes(f->data, f->lglen, 2u * i, 1);
        fork_bytes(f->rsrc, rlen, 2u * i + 1u, 1);
        for (k = 0; k < 3; k++) {
            for (b = 0; b < f->data[2 * k + 1]; b++)
                mark(f->data[2 * k] + b, 1);
            for (b = 0; b < f->rsrc[2 * k + 1]; b++)
                mark(f->rsrc[2 * k] + b, 1);
        }
    }
    for (b = 0; b < FIRST; b++)
        mark(b, 1);
    for (i = 0; i < nres; i++)
        for (b = 0; b < reserved[2 * i + 1]; b++) {
            g_reserved[reserved[2 * i] + b] = 1;
            mark(reserved[2 * i] + b, 1);
        }
    for (b = 0; b < BLOCKS; b++)
        used += (uint32_t)marked(b);

    ch_wr16(g_img.p + MDB, 0x4244);
    ch_wr16(g_img.p + MDB + 10, 0x0100); /* cleanly unmounted */
    ch_wr16(g_img.p + MDB + 12, (uint16_t)n);
    ch_wr16(g_img.p + MDB + 14, BITMAP / 512u);
    ch_wr16(g_img.p + MDB + 16, FIRST); /* allocation pointer */
    ch_wr16(g_img.p + MDB + 18, BLOCKS);
    ch_wr32(g_img.p + MDB + 20, AL);
    ch_wr32(g_img.p + MDB + 24, clump_blocks * AL);
    ch_wr32(g_img.p + MDB + 30, 200);
    ch_wr16(g_img.p + MDB + 34, (uint16_t)(BLOCKS - used));
    ch_wr32(g_img.p + MDB + 70, 5);

    memset(&g_v, 0, sizeof g_v);
    g_v.hfs_base = 0;
    g_v.ab_base = AB;
    g_v.dr_al_blk_siz = AL;
    g_v.dr_al_bl_st = AB / 512u;
    g_v.dr_nm_al_blks = BLOCKS;
    g_v.dr_vbm_st = BITMAP / 512u;
    g_v.xt_fl_sz = AL;
    g_v.xt_exts[1] = 1;
    g_v.ct_fl_sz = CT_LEN;
    g_v.ct_exts[0] = CT_AT;
    g_v.ct_exts[1] = CT_LEN / AL;
    memcpy(g_v.mdb, g_img.p + MDB, sizeof g_v.mdb);
}

/* The catalog as the volume has it now, and the file `name` in it. */
static ch_hfs_file find(ch_buf *ct, const char *name)
{
    ch_hfs_file *files = NULL, found;
    size_t i, n;
    int hits = 0;

    memset(&found, 0, sizeof found);
    ch_buf_init(ct);
    ch_hfs_read_fork_buf(&g_v, &g_img, g_v.ct_exts, g_v.ct_fl_sz, ct);
    n = ch_hfs_parse_catalog(ct->p, ct->len, &files);
    for (i = 0; i < n; i++)
        if (strcmp(files[i].name, name) == 0) {
            found = files[i];
            hits++;
        }
    CHECK(hits == 1);
    ch_hfs_free_catalog(files, n);
    return found;
}

static void use(uint8_t *users, const uint16_t *e)
{
    uint32_t k, b;

    for (k = 0; k < 3; k++)
        for (b = 0; b < e[2 * k + 1]; b++) {
            CHECK(e[2 * k] + b < BLOCKS);
            users[e[2 * k] + b]++;
        }
}

static void check_volume(const char *const *names, unsigned n)
{
    uint8_t users[BLOCKS];
    uint32_t b, i, free_bits = 0;

    memset(users, 0, sizeof users);
    for (b = 0; b < FIRST; b++)
        users[b]++;
    for (b = 0; b < BLOCKS; b++)
        users[b] = (uint8_t)(users[b] + g_reserved[b]);
    for (i = 0; i < n; i++) {
        ch_buf ct;
        ch_hfs_file f = find(&ct, names[i]);

        use(users, f.d_exts);
        use(users, f.r_exts);
        CHECK(f.d_py_len == held(f.d_exts) * AL && f.r_py_len == held(f.r_exts) * AL);
        ch_buf_free(&ct);
    }
    for (b = 0; b < BLOCKS; b++) {
        CHECK(users[b] <= 1);
        CHECK(marked(b) == users[b]);
        free_bits += (uint32_t)!marked(b);
    }
    CHECK(ch_rd16(g_img.p + MDB + 34) == free_bits);
    CHECK(memcmp(g_v.mdb, g_img.p + MDB, sizeof g_v.mdb) == 0);
    CHECK(ch_rd16(g_img.p + MDB + 10) & 0x0100); /* left cleanly unmounted */
}

static void grow(uint32_t new_len)
{
    static uint8_t data[BLOCKS * AL];
    ch_buf ct;
    ch_hfs_file f = find(&ct, "Grow");
    uint32_t i;

    for (i = 0; i < new_len; i++)
        data[i] = fill(9u, i);
    ch_hcopy_grow_data_fork(&g_img, &g_v, &ct, &f, data, new_len);
    ch_buf_free(&ct);
}

/* Build, grow, check. `extents` is how many the new fork must have. */
static void good(const Spec *grow_spec, uint32_t clump, const uint16_t *reserved, unsigned nres, uint32_t new_len,
                 unsigned extents)
{
    static const char *const names[2] = { "Grow", "Other" };
    Spec files[2];
    ch_buf ct, out, before;
    ch_hfs_file old, now, other_old, other_now;
    uint32_t b, k, count = 0, blocks = (new_len + AL - 1u) / AL;

    files[0] = *grow_spec;
    memset(&files[1], 0, sizeof files[1]);
    files[1].name = "Other";
    files[1].lglen = 1500;
    files[1].data[0] = 60;
    files[1].data[1] = 2;
    files[1].rsrc[0] = 62;
    files[1].rsrc[1] = 1;
    build(files, 2, clump, reserved, nres);
    check_volume(names, 2);
    old = find(&before, "Grow");
    other_old = find(&ct, "Other");
    ch_buf_free(&ct);

    grow(new_len);

    check_volume(names, 2);
    now = find(&ct, "Grow");
    CHECK(now.d_lg_len == new_len && now.d_py_len == blocks * AL);
    for (k = 0; k < 3; k++)
        count += now.d_exts[2 * k + 1] != 0;
    CHECK(count == extents);
    ch_buf_init(&out);
    ch_hfs_read_fork_buf(&g_v, &g_img, now.d_exts, now.d_lg_len, &out);
    for (b = 0; b < new_len; b++)
        CHECK(out.p[b] == fill(9u, b));
    /* the old blocks are free */
    for (k = 0; k < 3; k++)
        for (b = 0; b < old.d_exts[2 * k + 1]; b++)
            CHECK(!marked(old.d_exts[2 * k] + b));
    /* the resource fork, its bytes and the dates are as before; so is everything else in the catalog */
    CHECK(now.r_lg_len == old.r_lg_len && memcmp(now.r_exts, old.r_exts, sizeof now.r_exts) == 0);
    fork_bytes(now.r_exts, now.r_lg_len, 1u, 0);
    {
        size_t rec = (size_t)old.leaf_node * 512u + old.data_off, i;

        CHECK(ch_rd32(ct.p + rec + 44) == 0x11112222u && ch_rd32(ct.p + rec + 48) == 0x33334444u);
        CHECK(ch_rd16(ct.p + rec + 24) == now.d_exts[0]);
        for (i = 0; i < ct.len; i++) {
            int in_data_fields = i >= rec + 24 && i < rec + 34;
            int in_extents = i >= rec + 74 && i < rec + 86;

            CHECK(in_data_fields || in_extents || ct.p[i] == before.p[i]);
        }
    }
    other_now = find(&out, "Other");
    CHECK(memcmp(other_now.d_exts, other_old.d_exts, sizeof other_old.d_exts) == 0);
    fork_bytes(other_now.d_exts, other_now.d_lg_len, 2u, 0);
    fork_bytes(other_now.r_exts, other_now.r_lg_len, 3u, 0);
    CHECK(ch_rd32(g_img.p + MDB + 70) == 6); /* one mount that wrote */
}

/* "Grow" as most cases have it: one block of data at 9, one of resources at 10. */
static const Spec one = { "Grow", 700, { 9, 1 }, { 10, 1 }, 0 };
static const Spec two = { "Grow", 2000, { 9, 1, 12, 1 }, { 10, 1 }, 0 };
static const Spec three = { "Grow", 3000, { 9, 1, 12, 1, 15, 1 }, { 10, 1 }, 0 };

int main(int argc, char **argv)
{
    /* everything from 11 to 59 in use but the runs named */
    static const uint16_t two_gaps[] = { 11, 9, 23, 17, 43, 17 };            /* free: 20..22, 40..42 */
    static const uint16_t three_gaps[] = { 11, 9, 22, 8, 32, 8, 42, 18 };    /* free: 20,21 30,31 40,41 */
    static const uint16_t small_gaps[] = { 11, 9, 21, 9, 31, 9, 41, 9, 51, 9 }; /* free: 20 30 40 50 */
    static const uint16_t nearly_full[] = { 11, 49 };                        /* free: 63 */
    const char *c = argc == 2 ? argv[1] : "";

    ch_set_progname("test_hfs_grow_fork");
    if (strcmp(c, "one_extent") == 0)
        good(&one, 8, 0, 0, 3000, 1);
    else if (strcmp(c, "from_two_extents") == 0)
        good(&two, 8, 0, 0, 5000, 1);
    else if (strcmp(c, "from_three_extents") == 0)
        good(&three, 8, 0, 0, 7000, 1);
    else if (strcmp(c, "block_boundary") == 0)
        good(&one, 8, 0, 0, 4 * AL, 1);
    else if (strcmp(c, "boundary_plus_one") == 0)
        good(&one, 8, 0, 0, 4 * AL + 1, 1);
    else if (strcmp(c, "split_in_two") == 0)
        good(&one, 8, two_gaps, 3, 6 * AL, 2);
    else if (strcmp(c, "split_in_three") == 0)
        good(&one, 8, three_gaps, 4, 5 * AL + 10, 3);
    else if (strcmp(c, "full") == 0)
        good(&one, 8, nearly_full, 1, 2 * AL, 1); /* dies: the old block is not free yet */
    else if (strcmp(c, "fourth_extent") == 0)
        good(&one, 8, small_gaps, 5, 4 * AL, 3); /* dies */
    else if (strcmp(c, "record_too_long") == 0) {
        Spec bad = two;

        bad.extra_pylen = AL;
        build(&bad, 1, 8, 0, 0);
        grow(5000); /* dies */
    } else {
        fprintf(stderr, "usage: test_hfs_grow_fork <case>\n");
        return 2;
    }
    printf("ok %s\n", c);
    return 0;
}
