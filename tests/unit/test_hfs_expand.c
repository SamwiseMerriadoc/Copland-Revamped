/*
 * test_hfs_expand.c — CTest for libcoplandhost's ch_hfs_expand_volume() port of
 * b2s_golden_patcher.py expand_hfs_volume() (ADR-0009 Phase 3, G1).
 *
 * Builds the synthetic 64 KiB classic-HFS APM image of test_hfs_writer.c plus the Extents
 * Overflow tree the writer fixture lacks (one empty header node in allocation block 1, MDB
 * drXtFlSize/xt extents set), expands it to 1 MiB with 4096-byte allocation blocks, and checks:
 *
 *   - geometry: 1 MiB image, DDM sbBlkCount, PM entry start/size, HFS boot blocks copied,
 *     new_nm_al_blks = 254, drAlBlSt = 4, drVBMSt = 3, drClpSiz = 16384, drFreeBks = 250,
 *     xt/ct fork sizes and extents in the MDB, AltMDB identical to the MDB;
 *   - layout: allocation order xt -> zeroed catalog placeholder -> data fork -> resource fork
 *     (blocks 0..3), VBM bits MSB-first (0xF0), zeroed alignment padding in both tree blocks;
 *   - content: the expanded image is written to disk, reopened through ch_hfs_open(), and the
 *     file's data and resource forks are read back through their new extents byte for byte.
 *
 * usage: test_hfs_expand <scratch directory>
 */
#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/hfs_expand.h"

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
enum { NEW_AL_BLK = 4096, TARGET_MB = 1, NEW_SECS = TARGET_MB * 2048 /* 1 MiB / 512 */ };

static size_t put_key(uint8_t *node, size_t rec, uint32_t par, const char *name)
{
    size_t nlen = strlen(name), klen = 6 + nlen;
    node[rec] = (uint8_t)klen;
    ch_wr32(node + rec + 2, par);
    node[rec + 6] = (uint8_t)nlen;
    memcpy(node + rec + 7, name, nlen);
    return rec + 1 + klen + ((1 + klen) % 2); /* data offset */
}

/* test_hfs_writer.c's fixture plus an empty Extents Overflow tree in block 1. */
static void build_image(uint8_t *img, const uint8_t *pef, size_t pef_len, const uint8_t *rsrc,
                        size_t rsrc_len)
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
    ch_wr32(img + mdb + 130, AL_BLK / 4); /* drXtFlSize: the 512-byte xt header node */
    ch_wr16(img + mdb + 134, 1);          /* xt extent (1, 1) */
    ch_wr16(img + mdb + 136, 1);
    ch_wr32(img + mdb + 146, AL_BLK); /* drCTFlSize: one allocation block */
    ch_wr16(img + mdb + 150, 0);
    ch_wr16(img + mdb + 152, 1);
    size_t ab = hfs_base + AL_BL_ST * 512;
    /* Extents Overflow tree: a single empty header node (nrecs at +20 stays 0). */
    uint8_t *xt0 = img + ab + 1 * AL_BLK;
    xt0[8] = 0x01;
    /* Catalog tree: header node 0 + leaf node 1, as in the writer fixture. */
    uint8_t *n0 = img + ab, *n1 = img + ab + 512;
    n0[8] = 0x01;
    ch_wr16(n0 + 10, 3);
    ch_wr32(n0 + 24, 1);
    ch_wr16(n0 + 32, 512);
    n1[8] = 0xFF;
    ch_wr16(n1 + 10, 3);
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
        fprintf(stderr, "usage: test_hfs_expand <scratch dir>\n");
        return 2;
    }
    ch_set_progname("test_hfs_expand");
    if (ch_mkdirs(argv[1]) != 0)
        ch_die("cannot create %s", argv[1]);
    char *src_path = ch_path_join(argv[1], "synthetic_hfs_expand_src.img");
    char *out_path = ch_path_join(argv[1], "synthetic_hfs_expand_out.img");

    uint8_t pef[112], rsrc[35 * 4];
    memcpy(pef, "Joy!peffpwpc", 12);
    memset(pef + 12, 0x11, 100);
    for (int i = 0; i < 4; i++)
        memcpy(rsrc + 35 * i, "CFRG-RESOURCE-FORK-UNTOUCHED-MARKER", 35);
    static uint8_t img_bytes[IMG];
    build_image(img_bytes, pef, sizeof pef, rsrc, sizeof rsrc);
    if (ch_write_file(src_path, img_bytes, sizeof img_bytes) != 0)
        ch_die("cannot write %s", src_path);

    ch_buf img;
    if (ch_read_file(src_path, &img) != 0)
        ch_die("cannot read %s", src_path);
    ch_hfs v;
    ch_hfs_open(src_path, &v);
    CHECK(v.dr_al_blk_siz == AL_BLK);
    CHECK(v.xt_fl_sz == AL_BLK / 4);
    CHECK(v.ct_fl_sz == AL_BLK);

    ch_buf out;
    ch_hfs_expand_info info;
    ch_hfs_expand_volume(&v, &img, TARGET_MB, NEW_AL_BLK, &out, &info);

    /* Geometry summary. */
    CHECK(info.old_size_bytes == IMG);
    CHECK(info.new_size_bytes == (size_t)NEW_SECS * 512);
    CHECK(info.old_al_blk_siz == AL_BLK);
    CHECK(info.new_al_blk_siz == NEW_AL_BLK);
    CHECK(info.new_nm_al_blks == 254);
    CHECK(info.used_al_blks == 4);
    CHECK(info.free_al_blks == 250);
    CHECK(info.free_bytes == 250ull * NEW_AL_BLK);
    CHECK(info.repacked_files == 1);
    CHECK(out.len == (size_t)NEW_SECS * 512);

    uint64_t hfs_base = HFS_LBA * 512;      /* 2048 */
    uint64_t new_ab_base = hfs_base + 4 * 512; /* drAlBlSt = 3 + 1 VBM sector = 4 */

    /* DDM, PM entry, boot blocks, untouched prep sectors. */
    CHECK(ch_rd32(out.p + 4) == NEW_SECS);
    CHECK(ch_rd32(out.p + 512 + 12) == NEW_SECS - HFS_LBA);
    CHECK(ch_rd32(out.p + 512 + 84) == NEW_SECS - HFS_LBA);
    CHECK(memcmp(out.p + hfs_base, img.p + hfs_base, 1024) == 0);
    CHECK(memcmp(out.p + 1024, img.p + 1024, 1024) == 0); /* sectors 2-3 unchanged */

    /* MDB fields. */
    const uint8_t *mdb = out.p + hfs_base + 1024;
    CHECK(mdb[0] == 'B' && mdb[1] == 'D');
    CHECK(ch_rd16(mdb + 14) == 3);    /* drVBMSt */
    CHECK(ch_rd16(mdb + 16) == 4);    /* drAllocPtr */
    CHECK(ch_rd16(mdb + 18) == 254);  /* drNmAlBlks */
    CHECK(ch_rd32(mdb + 20) == NEW_AL_BLK);
    CHECK(ch_rd32(mdb + 24) == 4 * NEW_AL_BLK); /* drClpSiz */
    CHECK(ch_rd16(mdb + 28) == 4);    /* drAlBlSt */
    CHECK(ch_rd16(mdb + 34) == 250);  /* drFreeBks */
    CHECK(ch_rd32(mdb + 74) == NEW_AL_BLK);  /* xt fork size (512 aligned to 4096) */
    CHECK(ch_rd32(mdb + 78) == NEW_AL_BLK);  /* ct fork size (2048 aligned to 4096) */
    CHECK(ch_rd32(mdb + 130) == NEW_AL_BLK);
    CHECK(ch_rd16(mdb + 134) == 0 && ch_rd16(mdb + 136) == 1); /* xt extent (0, 1) */
    CHECK(ch_rd16(mdb + 138) == 0 && ch_rd16(mdb + 140) == 0);
    CHECK(ch_rd16(mdb + 142) == 0 && ch_rd16(mdb + 144) == 0);
    CHECK(ch_rd32(mdb + 146) == NEW_AL_BLK);
    CHECK(ch_rd16(mdb + 150) == 1 && ch_rd16(mdb + 152) == 1); /* ct extent (1, 1) */
    CHECK(ch_rd16(mdb + 154) == 0 && ch_rd16(mdb + 156) == 0);
    CHECK(ch_rd16(mdb + 158) == 0 && ch_rd16(mdb + 160) == 0);
    /* AltMDB identical to the MDB. */
    CHECK(memcmp(out.p + hfs_base + (uint64_t)(NEW_SECS - HFS_LBA - 2) * 512, mdb, 162) == 0);

    /* Volume Bitmap: blocks 0..3 used, MSB-first. */
    uint64_t vbm = hfs_base + 3 * 512;
    CHECK(out.p[vbm] == 0xF0);
    CHECK(out.p[vbm + 1] == 0);

    /* Allocation layout: xt block 0, catalog placeholder block 1 (overwritten below), data block
     * 2, resource block 3 — and the alignment padding of both tree blocks stays zero. */
    CHECK(out.p[new_ab_base + 8] == 0x01); /* xt header node */
    int xt_pad_zero = 1;
    for (size_t i = 512; i < NEW_AL_BLK; i++)
        if (out.p[new_ab_base + i]) { xt_pad_zero = 0; break; }
    CHECK(xt_pad_zero);
    uint64_t ct_off = new_ab_base + NEW_AL_BLK; /* block 1 */
    CHECK(out.p[ct_off + 8] == 0x01);           /* catalog header node */
    CHECK(ch_rd16(out.p + ct_off + 10) == 3);
    CHECK(out.p[ct_off + 512 + 8] == 0xFF);     /* catalog leaf node */
    int ct_pad_zero = 1;
    for (size_t i = 1024; i < NEW_AL_BLK; i++)
        if (out.p[ct_off + i]) { ct_pad_zero = 0; break; }
    CHECK(ct_pad_zero);

    /* Persist, reopen, and read both forks back through their new extents. */
    if (ch_write_file(out_path, out.p, out.len) != 0)
        ch_die("cannot write %s", out_path);
    ch_hfs v2;
    ch_hfs_open(out_path, &v2);
    CHECK(v2.dr_al_blk_siz == NEW_AL_BLK);
    CHECK(v2.dr_nm_al_blks == 254);
    CHECK(v2.xt_fl_sz == NEW_AL_BLK);
    CHECK(v2.ct_fl_sz == NEW_AL_BLK);
    ch_hfs_file *files;
    size_t n = ch_hfs_catalog(&v2, &files);
    CHECK(n == 1);
    if (n == 1) {
        const ch_hfs_file *f = ch_hfs_find(files, n, ":System Libraries:PageAllocator");
        CHECK(f != NULL);
        if (f != NULL) {
            CHECK(f->d_lg_len == sizeof pef);
            CHECK(f->r_lg_len == sizeof rsrc);
            CHECK(f->d_exts[0] == 2 && f->d_exts[1] == 1);
            CHECK(f->r_exts[0] == 3 && f->r_exts[1] == 1);
            ch_buf data, res;
            ch_hfs_read_fork(&v2, f->d_exts, f->d_lg_len, &data);
            ch_hfs_read_fork(&v2, f->r_exts, f->r_lg_len, &res);
            CHECK(data.len == sizeof pef && memcmp(data.p, pef, sizeof pef) == 0);
            CHECK(res.len == sizeof rsrc && memcmp(res.p, rsrc, sizeof rsrc) == 0);
            ch_buf_free(&data);
            ch_buf_free(&res);
        }
    }
    ch_hfs_free_catalog(files, n);
    ch_hfs_close(&v2);
    ch_hfs_close(&v);
    ch_buf_free(&out);
    ch_buf_free(&img);
    free(src_path);
    free(out_path);

    if (failures) {
        fprintf(stderr, "test_hfs_expand: %d failure(s)\n", failures);
        return 1;
    }
    puts("test_hfs_expand: 64 KiB -> 1 MiB expansion, geometry, VBM, MDB and fork round trip verified");
    return 0;
}