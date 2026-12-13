/*
 * difftest_c_driver.c — differential driver for ADR-0009 Phase 3.
 *
 * Applies one op to a golden image with the libcoplandhost write primitives and
 * writes the result. This committed copy in build/logs/ is the reproducible
 * source: build/logs/difftest_run.sh compiles it into
 * build/difftest_scratch/difftest_c (a /tmp-only copy is what the 11:08 reboot
 * wiped). The Python reference driver (difftest_py_driver.py) applies the same
 * op spec with b2s_golden_patcher.py; the two output images must be
 * byte-identical (SHA-256 equal).
 *
 * Ops (identical spec on both sides):
 *   1  write_fork installer pattern: payload 40960 B of (i*7+3)&0xFF plus zero
 *      padding to d_py_len, into "Copland HD:SystemLogStore" d_exts.
 *   2  write_fork across an extent boundary: synthetic exts ((480,8),(496,8),
 *      (0,0)), payload 40960 B — first extent takes 32768 B, second takes 8192 B.
 *      (No file in either golden has multiple extents, so the loop-iteration
 *      path needs synthetic extents over known in-bounds blocks.)
 *   3  align no-op control: read ct fork (983040 B, already 4096-aligned),
 *      ch_hfs_align_btree(tree, 4096), write back through ct_exts. Image must
 *      come out byte-identical to the input.
 *   4  align padding + write-back: read ct fork, ch_hfs_align_btree(tree, 7168)
 *      (rem 1024 -> pad 6144 = 12 nodes, len 989184, bthNNodes/bthFree +12),
 *      then ch_hfs_write_fork into "Copland HD:Mac OS Folder:Finder" d_exts
 *      (capacity 1716224 B >= 989184). ct_exts has zero slack so the padded
 *      tree cannot go back through it.
 *
 * Usage: difftest_c IMAGE OP OUT   (OP in 1..4)
 */
#include <stdio.h>
#include <stdlib.h>

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/hfs_write.h"

#define PAYLOAD_LEN 40960

static void build_payload(uint8_t *buf, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        buf[i] = (uint8_t)((i * 7u + 3u) & 0xFFu);
    }
}

static uint32_t rd36(const ch_buf *b)
{
    return ch_rd32(b->p + 36);
}

int main(int argc, char **argv)
{
    const char *img_path;
    const char *out_path;
    int op;
    ch_hfs v;
    ch_buf img;
    ch_hfs_file *files;
    size_t nfiles;

    if (argc != 4) {
        fprintf(stderr, "usage: difftest_c IMAGE OP OUT\n");
        return 2;
    }
    img_path = argv[1];
    op = atoi(argv[2]);
    out_path = argv[3];
    if (op < 1 || op > 4) {
        fprintf(stderr, "op must be 1..4\n");
        return 2;
    }

    ch_set_progname("difftest_c");
    ch_hfs_open(img_path, &v);
    ch_buf_init(&img);
    if (ch_read_file(img_path, &img) != 0) {
        ch_die("cannot read image %s", img_path);
    }
    if (img.len != (size_t)v.size) {
        ch_die("image read %zu bytes, APM says %llu", img.len, (unsigned long long)v.size);
    }
    files = NULL;
    nfiles = ch_hfs_catalog(&v, &files);
    fprintf(stderr, "image=%s op=%d al_blk_siz=%u ct_fl_sz=%u catalog_files=%zu\n",
            img_path, op, v.dr_al_blk_siz, v.ct_fl_sz, nfiles);

    switch (op) {
    case 1: {
        const ch_hfs_file *f = ch_hfs_find(files, nfiles, "Copland HD:SystemLogStore");
        ch_buf payload;
        uint8_t *pat;
        if (f->d_py_len < PAYLOAD_LEN) {
            ch_die("SystemLogStore d_py_len %u < payload %d", f->d_py_len, PAYLOAD_LEN);
        }
        pat = ch_xmalloc_array(PAYLOAD_LEN, 1);
        build_payload(pat, PAYLOAD_LEN);
        ch_buf_init(&payload);
        ch_buf_put(&payload, pat, PAYLOAD_LEN);
        ch_buf_zero(&payload, (size_t)f->d_py_len - PAYLOAD_LEN);
        fprintf(stderr, "op1: file=%s d_py_len=%u payload=%zu (pattern %d + %zu zeros)\n",
                f->path, f->d_py_len, payload.len, PAYLOAD_LEN, payload.len - PAYLOAD_LEN);
        ch_hfs_write_fork(&v, &img, f->d_exts, payload.p, payload.len);
        ch_buf_free(&payload);
        free(pat);
        break;
    }
    case 2: {
        uint16_t exts[6];
        ch_buf payload;
        uint8_t *pat = ch_xmalloc_array(PAYLOAD_LEN, 1);
        build_payload(pat, PAYLOAD_LEN);
        exts[0] = 480; exts[1] = 8;
        exts[2] = 496; exts[3] = 8;
        exts[4] = 0;   exts[5] = 0;
        ch_buf_init(&payload);
        ch_buf_put(&payload, pat, PAYLOAD_LEN);
        fprintf(stderr, "op2: synthetic exts ((480,8),(496,8),(0,0)) payload=%zu "
                        "(extent1 takes %u, extent2 takes %zu)\n",
                payload.len, 8u * v.dr_al_blk_siz,
                (size_t)PAYLOAD_LEN - 8u * v.dr_al_blk_siz);
        ch_hfs_write_fork(&v, &img, exts, payload.p, payload.len);
        ch_buf_free(&payload);
        free(pat);
        break;
    }
    case 3: {
        ch_buf tree;
        ch_buf_init(&tree);
        ch_hfs_read_fork(&v, v.ct_exts, v.ct_fl_sz, &tree);
        fprintf(stderr, "op3: ct tree len=%zu bthNNodes=%u bthFree=%u; aligning to 4096 (expect no-op)\n",
                tree.len, rd36(&tree), ch_rd32(tree.p + 40));
        ch_hfs_align_btree(&tree, 4096);
        fprintf(stderr, "op3: after align len=%zu bthNNodes=%u bthFree=%u\n",
                tree.len, rd36(&tree), ch_rd32(tree.p + 40));
        ch_hfs_write_fork(&v, &img, v.ct_exts, tree.p, tree.len);
        ch_buf_free(&tree);
        break;
    }
    case 4: {
        const ch_hfs_file *f;
        ch_buf tree;
        ch_buf_init(&tree);
        ch_hfs_read_fork(&v, v.ct_exts, v.ct_fl_sz, &tree);
        fprintf(stderr, "op4: ct tree len=%zu bthNNodes=%u bthFree=%u; aligning to 7168\n",
                tree.len, rd36(&tree), ch_rd32(tree.p + 40));
        ch_hfs_align_btree(&tree, 7168);
        fprintf(stderr, "op4: after align len=%zu bthNNodes=%u bthFree=%u\n",
                tree.len, rd36(&tree), ch_rd32(tree.p + 40));
        f = ch_hfs_find(files, nfiles, "Copland HD:Mac OS Folder:Finder");
        fprintf(stderr, "op4: writing aligned tree into %s d_py_len=%u\n", f->path, f->d_py_len);
        ch_hfs_write_fork(&v, &img, f->d_exts, tree.p, tree.len);
        ch_buf_free(&tree);
        break;
    }
    default:
        break; /* unreachable; op range checked above */
    }

    if (ch_write_file(out_path, img.p, img.len) != 0) {
        ch_die("cannot write output %s", out_path);
    }
    fprintf(stderr, "wrote %s (%zu bytes)\n", out_path, img.len);

    /* Validate: the output must still parse (APM + MDB + catalog leaf nodes). */
    {
        ch_hfs v2;
        ch_hfs_file *f2;
        size_t n2;
        ch_hfs_open(out_path, &v2);
        f2 = NULL;
        n2 = ch_hfs_catalog(&v2, &f2);
        fprintf(stderr, "validate: %s parses, catalog %zu files\n", out_path, n2);
        ch_hfs_free_catalog(f2, n2);
        ch_hfs_close(&v2);
    }

    ch_hfs_free_catalog(files, nfiles);
    ch_hfs_close(&v);
    ch_buf_free(&img);
    return 0;
}