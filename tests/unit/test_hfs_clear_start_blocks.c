/*
 * test_hfs_clear_start_blocks.c — CTest for ch_hfs_clear_start_blocks() and goldenpatch's
 * --clear-start-blocks step (owner-approved catalog clean-up, 2026-12-20; asset-free, Rule 17).
 *
 * A synthetic 64 KiB classic-HFS APM image (the same layout as test_hfs_writer.c) whose catalog is
 * two extents, (5,1) and (9,1): nodes 0-3 and 4-7, with a leaf in node 1 and another in node 5 so
 * the extent walk is exercised. Records:
 *   - node 1: file "A" with filStBlk 0x1234 / filRStBlk 0x5678, file "B" already zero,
 *     a folder record (type 1) with junk at record offsets 24-25 and 34-35, and a thread record
 *     (type 3) with the same junk;
 *   - node 5: file "C" with only filRStBlk nonzero.
 * Expected: the library zeroes exactly those 4+2 bytes (filStBlk/filRStBlk of A and C) and the
 * returned counts are 3 file records seen / 2 changed; every other byte of the image is compared
 * against a hand-built copy, so a stray write anywhere (folder, thread, lengths, extents, the
 * other node) fails. A second run changes nothing (idempotent). The goldenpatch exe (argv[2]) is
 * then run with --clear-start-blocks: its output must equal the expected image, and src == dst
 * must be refused with the source left untouched.
 *
 * usage: test_hfs_clear_start_blocks <scratch dir> <goldenpatch exe>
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
enum { CT0 = 5, CT1 = 9 }; /* catalog extents (start blocks), one block each */

static size_t put_key(uint8_t *node, size_t rec, uint32_t par, const char *name)
{
    size_t nlen = strlen(name), klen = 6 + nlen;
    node[rec] = (uint8_t)klen;
    ch_wr32(node + rec + 2, par);
    node[rec + 6] = (uint8_t)nlen;
    memcpy(node + rec + 7, name, nlen);
    return rec + 1 + klen + ((1 + klen) % 2);
}

/* Add the record at index idx of node (record offset table grows down from the node end). */
static size_t add_rec(uint8_t *node, unsigned idx, size_t rec, uint32_t par, const char *name)
{
    size_t d = put_key(node, rec, par, name);
    ch_wr16(node + 512 - 2 * (idx + 1), (uint16_t)rec);
    return d;
}

static void file_rec(uint8_t *node, size_t d, uint32_t cnid, unsigned st, unsigned rst)
{
    node[d] = 2;
    ch_wr32(node + d + 20, cnid);
    ch_wr16(node + d + 24, (uint16_t)st);
    ch_wr32(node + d + 26, 0x00010203); /* filLgLen: must survive */
    ch_wr32(node + d + 30, 0x00000800);
    ch_wr16(node + d + 34, (uint16_t)rst);
    ch_wr32(node + d + 36, 0x0A0B0C0D);
    ch_wr16(node + d + 74, 2); /* data extent (2,1) */
    ch_wr16(node + d + 76, 1);
}

static void build_image(uint8_t *img)
{
    size_t hfs_base = HFS_LBA * 512, mdb = hfs_base + 1024, ab = hfs_base + AL_BL_ST * 512;
    uint8_t *n0 = img + ab + CT0 * AL_BLK, *n1 = n0 + 512, *n5 = img + ab + CT1 * AL_BLK + 512;
    size_t rec, d;
    int i;
    memset(img, 0, IMG);
    ch_wr16(img, 0x4552);
    ch_wr16(img + 2, 512);
    ch_wr32(img + 4, IMG / 512);
    ch_wr16(img + 512, 0x504D);
    ch_wr32(img + 512 + 4, 1);
    ch_wr32(img + 512 + 8, HFS_LBA);
    ch_wr32(img + 512 + 12, IMG / 512 - HFS_LBA);
    memcpy(img + 512 + 48, "Apple_HFS", 9);
    img[mdb] = 'B';
    img[mdb + 1] = 'D';
    ch_wr32(img + mdb + 20, AL_BLK);
    ch_wr16(img + mdb + 28, AL_BL_ST);
    ch_wr32(img + mdb + 146, 2 * AL_BLK); /* drCTFlSize: two allocation blocks */
    ch_wr16(img + mdb + 150, CT0);
    ch_wr16(img + mdb + 152, 1);
    ch_wr16(img + mdb + 154, CT1);
    ch_wr16(img + mdb + 156, 1);
    n0[8] = 0x01; /* header node */
    ch_wr16(n0 + 10, 3);
    /* node 1: leaf with four records */
    n1[8] = 0xFF;
    ch_wr16(n1 + 10, 4);
    rec = 14;
    d = add_rec(n1, 0, rec, 29, "A");
    file_rec(n1, d, 77, 0x1234, 0x5678);
    rec = d + 102;
    d = add_rec(n1, 1, rec, 29, "B");
    file_rec(n1, d, 78, 0, 0);
    rec = d + 102;
    d = add_rec(n1, 2, rec, 2, "Folder"); /* folder record: junk where a file record has the fields */
    n1[d] = 1;
    ch_wr32(n1 + d + 6, 29);
    for (i = 10; i < 70; i++)
        n1[d + i] = (uint8_t)(0xA0 + i);
    n1[d + 24] = 0x77, n1[d + 25] = 0x66, n1[d + 34] = 0x55, n1[d + 35] = 0x44;
    rec = d + 70;
    d = add_rec(n1, 3, rec, 29, ""); /* thread record (type 3), same junk */
    n1[d] = 3;
    for (i = 1; i < 46; i++)
        n1[d + i] = (uint8_t)(0xC0 + i);
    n1[d + 24] = 0x33, n1[d + 25] = 0x22, n1[d + 34] = 0x11, n1[d + 35] = 0x99;
    /* node 5 (second extent): one file */
    n5[8] = 0xFF;
    ch_wr16(n5 + 10, 1);
    d = add_rec(n5, 0, 14, 29, "C");
    file_rec(n5, d, 79, 0, 0xBEEF);
}

static void expected_from(const uint8_t *img, uint8_t *exp)
{
    size_t ab = HFS_LBA * 512 + AL_BL_ST * 512;
    uint8_t *n1 = exp + ab + CT0 * AL_BLK + 512, *n5 = exp + ab + CT1 * AL_BLK + 512;
    /* a one-letter name: key length 7, data at 14 + 1 + 7 + ((1 + 7) % 2) = 22 in both nodes */
    size_t d = 14 + 1 + 7 + ((1 + 7) % 2);
    memcpy(exp, img, IMG);
    n1[d + 24] = n1[d + 25] = n1[d + 34] = n1[d + 35] = 0; /* A */
    n5[d + 24] = n5[d + 25] = n5[d + 34] = n5[d + 35] = 0; /* C */
}

static int run_cmd(const char *exe, const char *src, const char *out)
{
    char cmd[4096];
#ifdef _WIN32
    snprintf(cmd, sizeof cmd, "\"\"%s\" --clear-start-blocks --src \"%s\" --out \"%s\" >NUL 2>&1\"", exe, src,
             out);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" --clear-start-blocks --src \"%s\" --out \"%s\" >/dev/null 2>&1", exe,
             src, out);
#endif
    return system(cmd);
}

int main(int argc, char **argv)
{
    static uint8_t orig[IMG], exp[IMG];
    char *src, *dst;
    ch_buf img, got;
    ch_hfs v;
    size_t files = 0, changed, i, first_diff = (size_t)-1, ndiff = 0;

    ch_set_progname("test_hfs_clear_start_blocks");
    if (argc != 3) {
        fprintf(stderr, "usage: test_hfs_clear_start_blocks <scratch dir> <goldenpatch exe>\n");
        return 2;
    }
    if (ch_mkdirs(argv[1]) != 0)
        ch_die("cannot create %s", argv[1]);
    src = ch_path_join(argv[1], "synthetic_catclean.img");
    dst = ch_path_join(argv[1], "synthetic_catclean_out.img");
    remove(dst);
    build_image(orig);
    expected_from(orig, exp);
    if (ch_write_file(src, orig, sizeof orig) != 0)
        ch_die("cannot write %s", src);

    /* sanity: the fixture really starts with the fields set */
    ch_hfs_open(src, &v);
    {
        ch_hfs_file *files_arr = NULL;
        size_t n = ch_hfs_catalog(&v, &files_arr);
        CHECK(n == 3); /* A, B, C: the folder and the thread are not file records */
        ch_hfs_free_catalog(files_arr, n);
    }

    /* library, in memory */
    if (ch_read_file(src, &img) != 0)
        ch_die("cannot read %s", src);
    changed = ch_hfs_clear_start_blocks(&v, &img, &files);
    CHECK(files == 3);
    CHECK(changed == 2); /* A and C; B was already zero */
    CHECK(img.len == IMG);
    for (i = 0; i < IMG; i++)
        if (img.p[i] != exp[i]) {
            if (first_diff == (size_t)-1)
                first_diff = i;
            ndiff++;
        }
    if (ndiff)
        fprintf(stderr, "first differing byte at image offset %lu, %lu bytes differ\n",
                (unsigned long)first_diff, (unsigned long)ndiff);
    CHECK(ndiff == 0);
    /* the only bytes that changed against the original: A's four (0x1234, 0x5678) and C's two (0, 0xBEEF) */
    for (i = 0, ndiff = 0; i < IMG; i++)
        if (img.p[i] != orig[i])
            ndiff++;
    CHECK(ndiff == 6);
    /* second pass: nothing left to change */
    changed = ch_hfs_clear_start_blocks(&v, &img, &files);
    CHECK(changed == 0 && files == 3);
    ch_buf_free(&img);
    ch_hfs_close(&v);

    /* goldenpatch --clear-start-blocks: same result through the tool; src == dst refused */
    CHECK(run_cmd(argv[2], src, dst) == 0);
    ch_buf_init(&got);
    CHECK(ch_read_file(dst, &got) == 0);
    CHECK(got.len == IMG && memcmp(got.p, exp, IMG) == 0);
    ch_buf_free(&got);
    CHECK(run_cmd(argv[2], src, src) != 0);
    ch_buf_init(&got);
    CHECK(ch_read_file(src, &got) == 0);
    CHECK(got.len == IMG && memcmp(got.p, orig, IMG) == 0); /* the source is untouched */
    ch_buf_free(&got);

    free(src);
    free(dst);
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("test_hfs_clear_start_blocks: OK\n");
    return 0;
}
