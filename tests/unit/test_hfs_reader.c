/*
 * test_hfs_reader.c — CTest for libcoplandhost's read-only APM/HFS layer (ADR-0009 Phase 3).
 * Builds the synthetic 64 KiB classic-HFS APM image of tests/unit/test_binary_tools_fixture.py
 * (build_synthetic_hfs_image: one file "PageAllocator", data fork in allocation blocks 2..3,
 * resource fork in block 4) plus two folder records ("System Libraries" CNID 29 in the root
 * "Vol" CNID 2), then reads it back and checks the volume fields, the catalog, the path, both forks,
 * the suffix lookup and that the image file is unchanged.
 *
 * usage: test_hfs_reader <scratch directory>
 */
#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"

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
        fprintf(stderr, "usage: test_hfs_reader <scratch dir>\n");
        return 2;
    }
    ch_set_progname("test_hfs_reader");
    if (ch_mkdirs(argv[1]) != 0)
        ch_die("cannot create %s", argv[1]);
    char *path = ch_path_join(argv[1], "synthetic_hfs.img");

    uint8_t pef[112], rsrc[35 * 4];
    memcpy(pef, "Joy!peffpwpc", 12);
    memset(pef + 12, 0x11, 100);
    for (int i = 0; i < 4; i++)
        memcpy(rsrc + 35 * i, "CFRG-RESOURCE-FORK-UNTOUCHED-MARKER", 35);
    static uint8_t img[IMG];
    build_image(img, pef, sizeof pef, rsrc, sizeof rsrc);
    if (ch_write_file(path, img, sizeof img) != 0)
        ch_die("cannot write %s", path);

    ch_hfs v;
    ch_hfs_open(path, &v);
    CHECK(v.hfs_pm_idx == 1 && v.hfs_start_sec == HFS_LBA && v.dr_al_blk_siz == AL_BLK);
    CHECK(v.ab_base == (uint64_t)HFS_LBA * 512 + AL_BL_ST * 512 && v.ct_exts[1] == 1 && v.ddm_blk_count == IMG / 512);
    ch_hfs_file *files;
    size_t n = ch_hfs_catalog(&v, &files);
    CHECK(n == 1);
    if (n == 1) {
        CHECK(strcmp(files[0].name, "PageAllocator") == 0);
        CHECK(strcmp(files[0].path, "Vol:System Libraries:PageAllocator") == 0);
        CHECK(files[0].cnid == 77 && files[0].par_id == 29 && files[0].leaf_node == 1 && files[0].record_off == 14);
        CHECK(files[0].d_lg_len == sizeof pef && files[0].r_lg_len == sizeof rsrc);
        const ch_hfs_file *f = ch_hfs_find(files, n, ":System Libraries:PageAllocator");
        ch_buf data, res;
        ch_hfs_read_fork(&v, f->d_exts, f->d_lg_len, &data);
        ch_hfs_read_fork(&v, f->r_exts, f->r_lg_len, &res);
        CHECK(data.len == sizeof pef && memcmp(data.p, pef, sizeof pef) == 0);
        CHECK(res.len == sizeof rsrc && memcmp(res.p, rsrc, sizeof rsrc) == 0);
        ch_buf_free(&data);
        ch_buf_free(&res);
    }
    ch_hfs_free_catalog(files, n);
    ch_hfs_close(&v);

    ch_buf after;
    CHECK(ch_read_file(path, &after) == 0 && after.len == sizeof img && memcmp(after.p, img, sizeof img) == 0);
    ch_buf_free(&after);
    free(path);
    if (failures) {
        fprintf(stderr, "test_hfs_reader: %d failure(s)\n", failures);
        return 1;
    }
    puts("test_hfs_reader: synthetic APM/HFS image read back correctly (image unchanged)");
    return 0;
}
