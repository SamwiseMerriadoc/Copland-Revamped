/*
 * hfs.h — libcoplandhost: read-only Apple Partition Map + classic HFS access (ADR-0009 Phase 3, first
 * part). Mirrors tools/image-analysis/b2s_golden_patcher.py parse_hfs_volume(), read_fork(),
 * _parse_catalog_raw() and _find_catalog_file(), including their limits: forks are read through the
 * three extents held in the catalog record / MDB only (no extents-overflow lookup).
 * The image file is opened read-only and never written (project Rule 15).
 */
#ifndef COPLANDHOST_HFS_H
#define COPLANDHOST_HFS_H

#include <stdio.h>

#include "coplandhost/buf.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    FILE *f;
    uint64_t size;
    uint32_t ddm_blk_count;
    unsigned hfs_pm_idx;
    uint32_t hfs_start_sec, hfs_part_secs;
    uint64_t hfs_base, ab_base;
    uint8_t mdb[162];
    uint16_t dr_vbm_st, dr_nm_al_blks, dr_al_bl_st;
    uint32_t dr_al_blk_siz;
    uint32_t xt_fl_sz, ct_fl_sz;
    uint16_t xt_exts[6], ct_exts[6]; /* (start, count) x 3 */
} ch_hfs;

typedef struct {
    char *path;        /* "Volume:Folder:File", MacRoman decoded to UTF-8 */
    char *name;
    uint32_t cnid, par_id;
    uint32_t leaf_node, record_off, data_off;
    uint32_t d_lg_len, d_py_len, r_lg_len, r_py_len;
    uint16_t d_exts[6], r_exts[6];
} ch_hfs_file;

/* Open an image and parse its APM and HFS MDB. Dies (ch_die) on error. */
void ch_hfs_open(const char *image, ch_hfs *v);
void ch_hfs_close(ch_hfs *v);
/* Read length bytes of a fork through its (start, count) x 3 extents. Dies if they do not cover it. */
void ch_hfs_read_fork(ch_hfs *v, const uint16_t exts[6], uint32_t length, ch_buf *out);
/* In-memory twin of ch_hfs_read_fork(): geometry from v, bytes from the image buffer img
 * (Python read_fork(img, vol, ...) over a bytearray). Dies under the same conditions. */
void ch_hfs_read_fork_buf(const ch_hfs *v, const ch_buf *img, const uint16_t exts[6],
                          uint32_t length, ch_buf *out);
/* All file records of the catalog B-tree leaf nodes, in node/record order. */
size_t ch_hfs_catalog(ch_hfs *v, ch_hfs_file **files);
/* Same parse over a raw catalog fork buffer already in memory (ch_hfs_catalog reads the fork
 * from the image first). ch_hfs_expand_volume() shares it so the catalog is parsed from the
 * alignment-padded buffer, exactly as the frozen Python reference does. */
size_t ch_hfs_parse_catalog(const uint8_t *ct, size_t ct_len, ch_hfs_file **files);
void ch_hfs_free_catalog(ch_hfs_file *files, size_t n);
/* The one file whose path ends with suffix (UTF-8); dies if there are zero or several. */
const ch_hfs_file *ch_hfs_find(const ch_hfs_file *files, size_t n, const char *suffix);

#ifdef __cplusplus
}
#endif
#endif
