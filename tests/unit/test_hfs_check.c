/*
 * test_hfs_check.c — CTest for libcoplandhost's read-only HFS consistency check (hfs_check.c).
 *
 * Asset-free part (Rule 17): builds a small consistent classic HFS volume in memory (APM + MDB +
 * bitmap + extents tree + a catalog with an index node and two leaves, two files, one subfolder),
 * expects zero problems, then damages it one way at a time and expects the matching problem code.
 *
 * Golden part: every image path on the command line is checked read-only and must come out clean.
 * The CMake rule passes the local goldens only when they exist (assets/ is .gitignore'd).
 *
 * usage: test_hfs_check [golden image ...]
 */
#include "coplandhost/buf.h"
#include "coplandhost/hfs_check.h"
#include "coplandhost/volcheck.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                          \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

enum { ALSZ = 1024, NMAL = 100, HFS_LBA = 4, ALBST = 4, IMG = 2048 + 2048 + NMAL * ALSZ + 1024 };

typedef struct {
    uint8_t *img;
    size_t base, mdb, bm, ab;
    size_t leafA, leafB, index; /* image offsets of the three catalog nodes */
    size_t a_ext, b_ext;        /* image offsets of a.txt / b.txt data extents */
    size_t a_key, b_folder;     /* a.txt key name byte, Docs folder record */
} vol_t;

static size_t leaf_add(uint8_t *node, unsigned *nrec, unsigned *freeoff, uint32_t par, const char *name,
                       const uint8_t *data, unsigned dlen, size_t *name_pos)
{
    unsigned nl = (unsigned)strlen(name), klen = 6 + nl, rec = *freeoff, doff = 1 + klen + ((1 + klen) & 1);
    node[rec] = (uint8_t)klen;
    ch_wr32(node + rec + 2, par);
    node[rec + 6] = (uint8_t)nl;
    memcpy(node + rec + 7, name, nl);
    memcpy(node + rec + doff, data, dlen);
    ch_wr16(node + 510 - 2 * *nrec, (uint16_t)rec);
    (*nrec)++;
    *freeoff = rec + doff + dlen;
    ch_wr16(node + 510 - 2 * *nrec, (uint16_t)*freeoff);
    if (name_pos)
        *name_pos = rec + 7;
    return rec + doff;
}

static void folder_rec(uint8_t *d, unsigned valence, uint32_t id)
{
    memset(d, 0, 70);
    d[0] = 1;
    ch_wr16(d + 4, (uint16_t)valence);
    ch_wr32(d + 6, id);
}

static void file_rec(uint8_t *d, uint32_t id, uint32_t lg, uint32_t py, uint16_t st, uint16_t cnt)
{
    memset(d, 0, 102);
    d[0] = 2;
    ch_wr32(d + 20, id);
    ch_wr32(d + 26, lg);
    ch_wr32(d + 30, py);
    ch_wr16(d + 74, st);
    ch_wr16(d + 76, cnt);
}

static void thread_rec(uint8_t *d, uint8_t type, uint32_t par, const char *name)
{
    memset(d, 0, 46);
    d[0] = type;
    ch_wr32(d + 10, par);
    d[14] = (uint8_t)strlen(name);
    memcpy(d + 15, name, strlen(name));
}

static void tree_header(uint8_t *n, unsigned depth, unsigned root, unsigned nrecs, unsigned fnode, unsigned lnode,
                        unsigned nnodes, unsigned nfree, unsigned used)
{
    unsigned i;
    n[8] = 1;
    ch_wr16(n + 10, 3);
    ch_wr16(n + 14, (uint16_t)depth);
    ch_wr32(n + 16, root);
    ch_wr32(n + 20, nrecs);
    ch_wr32(n + 24, fnode);
    ch_wr32(n + 28, lnode);
    ch_wr16(n + 32, 512);
    ch_wr16(n + 34, 37);
    ch_wr32(n + 36, nnodes);
    ch_wr32(n + 40, nfree);
    ch_wr16(n + 510, 14);
    ch_wr16(n + 508, 120);
    ch_wr16(n + 506, 248);
    ch_wr16(n + 504, 504);
    for (i = 0; i < used; i++)
        n[248 + (i >> 3)] |= (uint8_t)(0x80u >> (i & 7));
}

static void build(vol_t *v)
{
    uint8_t *img, *mdb, d[128];
    unsigned nrec, fr, i;
    memset(v, 0, sizeof *v);
    img = v->img = (uint8_t *)calloc(1, IMG);
    v->base = HFS_LBA * 512;
    v->mdb = v->base + 1024;
    v->bm = v->base + 3 * 512;
    v->ab = v->base + ALBST * 512;
    ch_wr16(img, 0x4552);
    ch_wr16(img + 2, 512);
    ch_wr32(img + 4, IMG / 512);
    ch_wr16(img + 512, 0x504D);
    ch_wr32(img + 512 + 4, 1);
    ch_wr32(img + 512 + 8, HFS_LBA);
    ch_wr32(img + 512 + 12, IMG / 512 - HFS_LBA);
    memcpy(img + 512 + 48, "Apple_HFS", 9);
    mdb = img + v->mdb;
    mdb[0] = 'B';
    mdb[1] = 'D';
    ch_wr16(mdb + 12, 1);   /* drNmFls: files in the root */
    ch_wr16(mdb + 14, 3);   /* drVBMSt */
    ch_wr16(mdb + 18, NMAL);
    ch_wr32(mdb + 20, ALSZ);
    ch_wr16(mdb + 28, ALBST);
    ch_wr32(mdb + 30, 19);  /* drNxtCNID */
    ch_wr16(mdb + 34, NMAL - 9);
    ch_wr16(mdb + 82, 1);   /* drNmRtDirs */
    ch_wr32(mdb + 84, 2);   /* drFilCnt */
    ch_wr32(mdb + 88, 1);   /* drDirCnt */
    ch_wr32(mdb + 130, ALSZ);
    ch_wr16(mdb + 134, 0);
    ch_wr16(mdb + 136, 1);
    ch_wr32(mdb + 146, 4 * ALSZ);
    ch_wr16(mdb + 150, 1);
    ch_wr16(mdb + 152, 4);
    for (i = 0; i < 9; i++)
        img[v->bm + (i >> 3)] |= (uint8_t)(0x80u >> (i & 7));
    /* extents tree: header node only */
    tree_header(img + v->ab, 0, 0, 0, 0, 0, 2, 1, 1);
    /* catalog: node 0 header, 1 index (root), 2 and 3 leaves */
    {
        uint8_t *ct = img + v->ab + ALSZ;
        tree_header(ct, 2, 1, 6, 2, 3, 8, 4, 4);
        v->index = (size_t)(ct - img) + 512;
        v->leafA = (size_t)(ct - img) + 1024;
        v->leafB = (size_t)(ct - img) + 1536;
        /* leaf A */
        {
            uint8_t *n = ct + 1024;
            size_t doff;
            n[8] = 0xFF;
            n[9] = 1;
            ch_wr32(n, 3); /* fLink */
            nrec = 0;
            fr = 14;
            folder_rec(d, 2, 2);
            leaf_add(n, &nrec, &fr, 1, "Vol", d, 70, NULL);
            thread_rec(d, 3, 1, "Vol");
            leaf_add(n, &nrec, &fr, 2, "", d, 46, NULL);
            file_rec(d, 17, 100, ALSZ, 5, 1);
            doff = leaf_add(n, &nrec, &fr, 2, "a.txt", d, 102, &v->a_key);
            v->a_key += v->leafA;
            v->a_ext = v->leafA + doff + 74;
            ch_wr16(n + 10, (uint16_t)nrec);
        }
        /* leaf B */
        {
            uint8_t *n = ct + 1536;
            size_t doff;
            n[8] = 0xFF;
            n[9] = 1;
            ch_wr32(n + 4, 2); /* bLink */
            nrec = 0;
            fr = 14;
            folder_rec(d, 1, 16);
            doff = leaf_add(n, &nrec, &fr, 2, "Docs", d, 70, NULL);
            v->b_folder = v->leafB + doff;
            thread_rec(d, 3, 2, "Docs");
            leaf_add(n, &nrec, &fr, 16, "", d, 46, NULL);
            file_rec(d, 18, 1500, 2 * ALSZ, 6, 2);
            ch_wr32(d + 36, 10);
            ch_wr32(d + 40, ALSZ);
            ch_wr16(d + 86, 8);
            ch_wr16(d + 88, 1);
            doff = leaf_add(n, &nrec, &fr, 16, "b.txt", d, 102, NULL);
            v->b_ext = v->leafB + doff + 74;
            ch_wr16(n + 10, (uint16_t)nrec);
        }
        /* index node: two keys, child pointers 2 and 3 */
        {
            uint8_t *n = ct + 512;
            n[8] = 0;
            n[9] = 2;
            nrec = 0;
            fr = 14;
            ch_wr32(d, 2);
            leaf_add(n, &nrec, &fr, 1, "Vol", d, 4, NULL);
            ch_wr32(d, 3);
            leaf_add(n, &nrec, &fr, 2, "Docs", d, 4, NULL);
            ch_wr16(n + 10, (uint16_t)nrec);
        }
    }
}

static int has_code(const ch_hfs_check *r, const char *code)
{
    size_t i;
    for (i = 0; i < r->n_problems; i++)
        if (strcmp(r->problems[i].code, code) == 0)
            return 1;
    return 0;
}

static void show(const ch_hfs_check *r)
{
    size_t i;
    for (i = 0; i < r->n_problems; i++)
        fprintf(stderr, "    [%s] %s\n", r->problems[i].code, r->problems[i].text);
}

static void expect(const char *name, vol_t *v, const char *code)
{
    ch_hfs_check r;
    int rc = ch_hfs_check_mem(v->img, IMG, &r);
    int ok = rc == 0 && (code ? has_code(&r, code) : r.n_problems == 0);
    if (!ok) {
        fprintf(stderr, "FAIL %s: expected %s, got rc=%d %lu problems\n", name, code ? code : "clean", rc,
                (unsigned long)r.n_problems);
        show(&r);
        failures++;
    } else
        printf("ok   %s%s%s\n", name, code ? " -> " : "", code ? code : "");
    ch_hfs_check_free(&r);
}

/* a second, different fault on top of the free count: a broken leaf link */
static void v_second_fault(vol_t *v)
{
    ch_wr32(v->img + v->leafB + 4, 0);
}

/* volcheck.c: the post-run disk against its source image. The planted fault is in the disk only, then in
 * both (an old problem), then old and grown. */
static void after_run(void)
{
    vol_t src, disk;
    ch_hfs_check a, b;
    ch_vol_check c;
    ch_hfs_msg m = { "bitmap-count", "The volume header says 91 free blocks, but the bitmap shows 90." };
    ch_hfs_msg later = { "bitmap-count", "The volume header says 41 free blocks, but the bitmap shows 40." };
    ch_hfs_msg grown = { "bitmap-count", "The volume header says 42 free blocks, but the bitmap shows 40." };
    char k1[280], k2[280];
    ch_vol_problem_key(&m, k1, sizeof k1);
    ch_vol_problem_key(&later, k2, sizeof k2);
    CHECK(strcmp(k1, k2) == 0);
    ch_vol_problem_key(&grown, k2, sizeof k2);
    CHECK(strcmp(k1, k2) != 0);

    build(&src);
    build(&disk);
    ch_wr16(disk.img + disk.mdb + 34, 50);
    CHECK(ch_hfs_check_mem(src.img, IMG, &a) == 0 && ch_hfs_check_mem(disk.img, IMG, &b) == 0);
    ch_vol_compare(&a, &b, &c);
    CHECK(!c.ok && c.source_problems == 0 && c.n_new == 1 && c.n_lines == 1 && strstr(c.lines[0], "bitmap-count"));
    ch_vol_compare(&b, &b, &c);
    CHECK(c.ok && c.source_problems == 1 && c.disk_problems == 1 && c.n_new == 0);
    ch_vol_compare(&b, &a, &c); /* a problem that went away is not new damage */
    CHECK(c.ok);
    ch_hfs_check_free(&a);
    CHECK(ch_hfs_check_mem(disk.img, IMG, &a) == 0); /* source: the old fault */
    ch_hfs_check_free(&b);
    v_second_fault(&disk);
    CHECK(ch_hfs_check_mem(disk.img, IMG, &b) == 0);
    ch_vol_compare(&a, &b, &c);
    CHECK(!c.ok && c.n_new >= 1);
    ch_hfs_check_free(&a);
    ch_hfs_check_free(&b);
    free(src.img);
    free(disk.img);

    ch_vol_check_images("no-such-image", "no-such-image", &c);
    CHECK(!c.ok && strstr(c.error, "source image"));
}

static void synthetic(void)
{
    vol_t v;
    ch_hfs_check r;

    build(&v);
    CHECK(ch_hfs_check_mem(v.img, IMG, &r) == 0);
    CHECK(r.n_problems == 0 && r.n_files == 2 && r.n_folders == 2 && r.n_alloc_blocks == NMAL);
    if (r.n_problems)
        show(&r);
    ch_hfs_check_free(&r);
    expect("clean volume", &v, NULL);
    free(v.img);

    build(&v);
    v.img[v.mdb] = 'X';
    expect("bad signature", &v, "mdb-signature");
    free(v.img);

    build(&v);
    ch_wr32(v.img + v.mdb + 20, 1000);
    expect("block size not a multiple of 512", &v, "mdb-blocksize");
    free(v.img);

    build(&v);
    ch_wr16(v.img + v.mdb + 18, 60000);
    expect("block count beyond the partition", &v, "mdb-blocks");
    free(v.img);

    build(&v);
    ch_wr16(v.img + v.b_ext, 5); /* b.txt data now starts on a.txt's block */
    expect("overlapping extents", &v, "extent-overlap");
    free(v.img);

    build(&v);
    ch_wr16(v.img + v.b_ext, 200);
    expect("extent outside the volume", &v, "extent-range");
    free(v.img);

    build(&v);
    v.img[v.bm] &= (uint8_t)(0xFFu & ~(0x80u >> 5)); /* block 5 claimed but marked free */
    expect("bitmap: claimed block marked free", &v, "bitmap-free");
    free(v.img);

    build(&v);
    v.img[v.bm + 5] |= 0x80; /* block 40 marked used, claimed by nothing */
    expect("bitmap: used block nobody claims", &v, "bitmap-used");
    free(v.img);

    build(&v);
    ch_wr16(v.img + v.mdb + 34, 50);
    expect("free block count wrong", &v, "bitmap-count");
    free(v.img);

    build(&v);
    ch_wr32(v.img + v.leafB + 4, 0); /* backward link of the second leaf */
    expect("broken leaf link", &v, "leaf-link");
    free(v.img);

    build(&v);
    v.img[v.a_key] = 'z'; /* "a.txt" -> "z.txt": now sorts after "Docs" */
    expect("keys out of order", &v, "key-order");
    free(v.img);

    build(&v);
    ch_wr32(v.img + v.mdb + 84, 3);
    expect("file count mismatch", &v, "mdb-count");
    free(v.img);

    build(&v);
    ch_wr16(v.img + v.b_folder + 4, 5);
    expect("folder valence wrong", &v, "valence");
    free(v.img);

    build(&v);
    ch_wr32(v.img + v.ab + ALSZ + 20, 7);
    expect("leaf record count wrong", &v, "leaf-count");
    free(v.img);

    build(&v);
    ch_wr32(v.img + v.ab + ALSZ + 40, 2); /* free nodes: header says 2, map says 4 */
    expect("free node count wrong", &v, "btree-free");
    free(v.img);

    build(&v);
    v.img[v.leafB + 9] = 3; /* leaf node with the wrong height */
    expect("node height wrong", &v, "node-height");
    free(v.img);

    build(&v);
    ch_wr16(v.img + v.leafA + 510 - 2, 600); /* record offset beyond the node */
    expect("record offsets damaged", &v, "node-offsets");
    free(v.img);

    build(&v);
    {
        /* a thread record gone: turn the folder thread of "Docs" into a file thread of nothing */
        size_t i, found = 0;
        for (i = v.leafB; i < v.leafB + 512 - 20 && !found; i++)
            if (v.img[i] == 3 && v.img[i + 1] == 0 && v.img[i + 14] == 4 && memcmp(v.img + i + 15, "Docs", 4) == 0) {
                v.img[i] = 4;
                found = 1;
            }
        CHECK(found);
        expect("folder without its thread record", &v, "thread");
    }
    free(v.img);

    /* a nonzero start-block field is a note, never a problem */
    build(&v);
    {
        ch_hfs_check r2;
        v.img[v.a_ext - 74 + 24] = 0;
        v.img[v.a_ext - 74 + 25] = 9;
        CHECK(ch_hfs_check_mem(v.img, IMG, &r2) == 0);
        CHECK(r2.n_problems == 0 && r2.n_notes == 1 && r2.n_start_block_recs == 1);
        ch_hfs_check_free(&r2);
    }
    free(v.img);
}

static void goldens(int argc, char **argv)
{
    int i;
    for (i = 1; i < argc; i++) {
        ch_hfs_check r;
        int rc = ch_hfs_check_image(argv[i], &r);
        CHECK(rc == 0);
        CHECK(r.n_problems == 0);
        if (rc == 0 && r.n_problems == 0)
            printf("ok   golden %s: clean (%lu files, %lu folders)\n", argv[i], (unsigned long)r.n_files,
                   (unsigned long)r.n_folders);
        else {
            fprintf(stderr, "golden %s: rc=%d %s\n", argv[i], rc, r.error);
            show(&r);
        }
        ch_hfs_check_free(&r);
    }
}

int main(int argc, char **argv)
{
    ch_set_progname("test_hfs_check");
    synthetic();
    after_run();
    goldens(argc, argv);
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    puts("test_hfs_check: all passed");
    return 0;
}
