/*
 * test_hfs_writer.c — CTest for libcoplandhost's in-place HFS write primitives (ADR-0009 Phase 3).
 * Builds the same synthetic 64 KiB classic-HFS APM image as tests/unit/test_hfs_reader.c (one file
 * "PageAllocator", data fork in allocation blocks 2..3, resource fork in block 4), then exercises
 * the two ports of b2s_golden_patcher.py:
 *
 *   A2. ch_hfs_write_fork across the custom extents (5,1),(6,1),(7,1): 3000 bytes split into
 *       2048 + 952; the whole image is then compared byte for byte against a hand-built expected
 *       copy, so a stray write anywhere in the image fails the test, and the third extent's block
 *       is verified still zero.
 *   A.  both catalog forks rewritten in place with new content, the image persisted, reopened and
 *       read back through the extents (round trip).
 *   B.  ch_hfs_align_btree on standalone B-tree fork buffers: 512 -> 2048 pads three 512-byte
 *       nodes (bthNNodes 2 -> 5, bthFree 1 -> 4, zero padding), 1024 -> 2048 pads two, 1024 ->
 *       4096 pads six, and already-aligned buffers (2048 and 4096) are left untouched.
 *
 * Both primitives exit through ch_die() on bad input (an extent past the end of the image, trailing
 * bytes that do not fit the extents, padding that is not a whole number of nodes). The ch_die
 * paths are not covered by any test at this commit (UNKNOWN).
 *
 * usage: test_hfs_writer <scratch directory>
 */
#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/hfs_write.h"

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

enum { AL_BLK = 2048, HFS_LBA = 4, AL_BL_ST = 4, IMG = 65536 };

static size_t put_key(uint8_t *node, size_t rec, uint32_t par, const char *name)
{
    size_t nlen = strlen(name), klen = 6 + nlen;
    node[rec] = (uint8_t)klen;
    ch_wr32(node + rec + 2, par);
    node[rec + 6] = (uint8_t)nlen;
    memcpy(node + rec + 7, name, nlen);
    return rec + 1 + klen + ((1 + klen) % 2); /* data offset */
}

static void build_image(uint8_t *img, const uint8_t *pef, size_t pef_len, const uint8_t *rsrc, size_t rsrc_len)
{
    memset(img, 0, IMG);
    ch_wr16(img, 0x4552); /* "ER" */
    ch_wr16(img + 2, 512);
    ch_wr32(img + 4, IMG / 512);
    ch_wr16(img + 512, 0x504D); /* "PM" */
    ch_wr32(img + 512 + 4, 1);
    ch_wr32(img + 512 + 8, HFS_LBA);
    ch_wr32(img + 512 + 12, IMG / 512 - HFS_LBA);
    memcpy(img + 512 + 48, "Apple_HFS", 9);
    size_t hfs_base = HFS_LBA * 512, mdb = hfs_base + 1024;
    img[mdb] = 'B';
    img[mdb + 1] = 'D';
    ch_wr32(img + mdb + 20, AL_BLK);
    ch_wr16(img + mdb + 28, AL_BL_ST);
    ch_wr32(img + mdb + 146, AL_BLK); /* drCTFlSize: one allocation block (the Python fixture leaves it 0) */
    ch_wr16(img + mdb + 150, 0);
    ch_wr16(img + mdb + 152, 1);
    size_t ab = hfs_base + AL_BL_ST * 512;
    uint8_t *n0 = img + ab, *n1 = img + ab + 512;
    n0[8] = 0x01;
    ch_wr16(n0 + 10, 3);
    ch_wr32(n0 + 24, 1);
    ch_wr16(n0 + 32, 512);
    n1[8] = 0xFF;
    ch_wr16(n1 + 10, 3);
    /* record 0: file "PageAllocator" in folder 29 (as the Python fixture) */
    size_t rec = 14, d = put_key(n1, rec, 29, "PageAllocator");
    ch_wr16(n1 + 512 - 2, (uint16_t)rec);
    n1[d] = 2;
    ch_wr32(n1 + d + 20, 77); /* CNID */
    ch_wr32(n1 + d + 26, (uint32_t)pef_len);
    ch_wr32(n1 + d + 30, AL_BLK);
    ch_wr32(n1 + d + 36, (uint32_t)rsrc_len);
    ch_wr16(n1 + d + 74, 2);
    ch_wr16(n1 + d + 76, 2);
    ch_wr16(n1 + d + 86, 4);
    ch_wr16(n1 + d + 88, 1);
    /* record 1: folder "System Libraries" (CNID 29) in the root; record 2: root "Vol" (CNID 2, parent 1) */
    rec = d + 102;
    d = put_key(n1, rec, 2, "System Libraries");
    ch_wr16(n1 + 512 - 4, (uint16_t)rec);
    n1[d] = 1;
    ch_wr32(n1 + d + 6, 29);
    rec = d + 70;
    d = put_key(n1, rec, 1, "Vol");
    ch_wr16(n1 + 512 - 6, (uint16_t)rec);
    n1[d] = 1;
    ch_wr32(n1 + d + 6, 2);
    memcpy(img + ab + 2 * AL_BLK, pef, pef_len);
    memcpy(img + ab + 4 * AL_BLK, rsrc, rsrc_len);
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: test_hfs_writer <scratch dir>\n");
        return 2;
    }
    ch_set_progname("test_hfs_writer");
    if (ch_mkdirs(argv[1]) != 0)
        ch_die("cannot create %s", argv[1]);
    char *path = ch_path_join(argv[1], "synthetic_hfs_writer.img");

    uint8_t pef[112], rsrc[35 * 4];
    memcpy(pef, "Joy!peffpwpc", 12);
    memset(pef + 12, 0x11, 100);
    for (int i = 0; i < 4; i++)
        memcpy(rsrc + 35 * i, "CFRG-RESOURCE-FORK-UNTOUCHED-MARKER", 35);
    static uint8_t img_bytes[IMG];
    build_image(img_bytes, pef, sizeof pef, rsrc, sizeof rsrc);
    if (ch_write_file(path, img_bytes, sizeof img_bytes) != 0)
        ch_die("cannot write %s", path);

    uint8_t new_d[300], new_r[200];
    for (size_t i = 0; i < sizeof new_d; i++)
        new_d[i] = (uint8_t)(0xC0 + (i & 0x3F));
    for (size_t i = 0; i < sizeof new_r; i++)
        new_r[i] = (uint8_t)(0x30 + (i & 0x0F));

    ch_buf img;
    if (ch_read_file(path, &img) != 0)
        ch_die("cannot read %s", path);
    ch_hfs v;
    ch_hfs_open(path, &v);
    CHECK(v.dr_al_blk_siz == AL_BLK);
    CHECK(v.ab_base == (uint64_t)(HFS_LBA + AL_BL_ST) * 512);

    /* A2: one 3000-byte fork across extents (5,1),(6,1),(7,1): 2048 bytes land in block 5, the
     * remaining 952 in block 6; block 7 (the third extent) must stay zero. The expected image is
     * built by hand — a copy of the original with the payload memcpy'd into blocks 5 and 6 — and
     * the whole image is compared against it, so a stray write anywhere in the image fails. */
    uint8_t big[3000];
    for (size_t i = 0; i < sizeof big; i++)
        big[i] = (uint8_t)(i * 7 + 1);
    const uint16_t exts_multi[6] = { 5, 1, 6, 1, 7, 1 };
    static uint8_t expected[IMG];
    memcpy(expected, img_bytes, IMG);
    uint64_t off5 = v.ab_base + 5 * (uint64_t)AL_BLK;
    uint64_t off6 = v.ab_base + 6 * (uint64_t)AL_BLK;
    uint64_t off7 = v.ab_base + 7 * (uint64_t)AL_BLK;
    memcpy(expected + off5, big, AL_BLK);
    memcpy(expected + off6, big + AL_BLK, sizeof big - AL_BLK);
    ch_hfs_write_fork(&v, &img, exts_multi, big, sizeof big);
    CHECK(img.len == (size_t)IMG);
    CHECK(memcmp(img.p, expected, IMG) == 0);
    CHECK(memcmp(img.p + off5, big, AL_BLK) == 0);
    CHECK(memcmp(img.p + off6, big + AL_BLK, sizeof big - AL_BLK) == 0);
    int tail_zero = 1;
    for (size_t i = sizeof big - AL_BLK; i < (size_t)AL_BLK; i++)
        if (img.p[off6 + i]) { tail_zero = 0; break; }
    CHECK(tail_zero);
    int blk7_zero = 1;
    for (size_t i = 0; i < (size_t)AL_BLK; i++)
        if (img.p[off7 + i]) { blk7_zero = 0; break; }
    CHECK(blk7_zero);

    /* A: rewrite both catalog forks in place, persist the image, reopen it and read the forks
     * back through their extents (round trip). */
    ch_hfs_file *files;
    size_t n = ch_hfs_catalog(&v, &files);
    CHECK(n == 1);
    if (n == 1) {
        const ch_hfs_file *f = ch_hfs_find(files, n, ":System Libraries:PageAllocator");
        CHECK(f != NULL);
        if (f != NULL) {
            ch_hfs_write_fork(&v, &img, f->d_exts, new_d, sizeof new_d);
            ch_hfs_write_fork(&v, &img, f->r_exts, new_r, sizeof new_r);
            uint64_t off2 = v.ab_base + 2 * (uint64_t)AL_BLK;
            uint64_t off4 = v.ab_base + 4 * (uint64_t)AL_BLK;
            CHECK(memcmp(img.p + off2, new_d, sizeof new_d) == 0);
            CHECK(memcmp(img.p + off4, new_r, sizeof new_r) == 0);
            int d_tail_zero = 1;
            for (size_t i = sizeof new_d; i < 2 * (size_t)AL_BLK; i++)
                if (img.p[off2 + i]) { d_tail_zero = 0; break; }
            CHECK(d_tail_zero);
            if (ch_write_file(path, img.p, img.len) != 0)
                ch_die("cannot persist %s", path);
        }
    }
    ch_hfs_free_catalog(files, n);
    ch_hfs_close(&v);

    ch_hfs v2;
    ch_hfs_open(path, &v2);
    ch_hfs_file *files2;
    size_t n2 = ch_hfs_catalog(&v2, &files2);
    CHECK(n2 == 1);
    if (n2 == 1) {
        const ch_hfs_file *f2 = ch_hfs_find(files2, n2, ":System Libraries:PageAllocator");
        CHECK(f2 != NULL);
        if (f2 != NULL) {
            ch_buf data, res;
            ch_hfs_read_fork(&v2, f2->d_exts, (uint32_t)sizeof new_d, &data);
            ch_hfs_read_fork(&v2, f2->r_exts, (uint32_t)sizeof new_r, &res);
            CHECK(data.len == sizeof new_d && memcmp(data.p, new_d, sizeof new_d) == 0);
            CHECK(res.len == sizeof new_r && memcmp(res.p, new_r, sizeof new_r) == 0);
            ch_buf_free(&data);
            ch_buf_free(&res);
        }
    }
    ch_hfs_free_catalog(files2, n2);
    ch_hfs_close(&v2);
    ch_buf_free(&img);
    free(path);

    /* B1: a single 512-byte node aligned to 2048 pads three nodes; the header node counts go up
     * by three and the padding is zeros. */
    ch_buf tree;
    ch_buf_init(&tree);
    ch_buf_zero(&tree, 512);
    ch_wr32(tree.p + 36, 2);
    ch_wr32(tree.p + 40, 1);
    ch_hfs_align_btree(&tree, AL_BLK);
    CHECK(tree.len == 2048);
    CHECK(ch_rd32(tree.p + 36) == 5);
    CHECK(ch_rd32(tree.p + 40) == 4);
    int pad_zero = 1;
    for (size_t i = 512; i < 2048; i++)
        if (tree.p[i]) { pad_zero = 0; break; }
    CHECK(pad_zero);
    ch_buf_free(&tree);

    /* B2: two nodes (1024 B) aligned to 2048 pad two nodes. */
    ch_buf t2;
    ch_buf_init(&t2);
    ch_buf_zero(&t2, 1024);
    ch_wr32(t2.p + 36, 4);
    ch_wr32(t2.p + 40, 2);
    ch_hfs_align_btree(&t2, AL_BLK);
    CHECK(t2.len == 2048);
    CHECK(ch_rd32(t2.p + 36) == 6);
    CHECK(ch_rd32(t2.p + 40) == 4);
    ch_buf_free(&t2);

    /* B3: an already-aligned buffer is a no-op; the header is untouched. */
    ch_buf t3;
    ch_buf_init(&t3);
    ch_buf_zero(&t3, 2048);
    ch_wr32(t3.p + 36, 9);
    ch_wr32(t3.p + 40, 7);
    ch_hfs_align_btree(&t3, AL_BLK);
    CHECK(t3.len == 2048);
    CHECK(ch_rd32(t3.p + 36) == 9);
    CHECK(ch_rd32(t3.p + 40) == 7);
    ch_buf_free(&t3);

    /* B4: a 1024-byte tree aligned to 4096 pads six 512-byte nodes — the target allocation block
     * size is larger than the synthetic image's own 2048. */
    ch_buf t4;
    ch_buf_init(&t4);
    ch_buf_zero(&t4, 1024);
    ch_wr32(t4.p + 36, 3);
    ch_wr32(t4.p + 40, 1);
    ch_hfs_align_btree(&t4, 4096);
    CHECK(t4.len == 4096);
    CHECK(ch_rd32(t4.p + 36) == 9);
    CHECK(ch_rd32(t4.p + 40) == 7);
    ch_buf_free(&t4);

    /* B5: a buffer already aligned to 4096 is a no-op; the header is untouched. */
    ch_buf t5;
    ch_buf_init(&t5);
    ch_buf_zero(&t5, 4096);
    ch_wr32(t5.p + 36, 12);
    ch_wr32(t5.p + 40, 10);
    ch_hfs_align_btree(&t5, 4096);
    CHECK(t5.len == 4096);
    CHECK(ch_rd32(t5.p + 36) == 12);
    CHECK(ch_rd32(t5.p + 40) == 10);
    ch_buf_free(&t5);

    if (failures) {
        fprintf(stderr, "test_hfs_writer: %d failure(s)\n", failures);
        return 1;
    }
    puts("test_hfs_writer: fork writes, extent split, and B-tree alignment verified");
    return 0;
}