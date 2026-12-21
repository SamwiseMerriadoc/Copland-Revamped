/*
 * hfs_write.h — libcoplandhost: in-place write primitives for classic HFS images (ADR-0009 Phase 3).
 *
 * Ports b2s_golden_patcher.py write_fork() and _align_btree_to_alblk(); ch_hfs_align_btree is
 * deliberately stricter than the Python on degenerate inputs (divergences enumerated in
 * hfs_write.c). These operate on
 * a whole-image buffer held in memory (the C analogue of the Python bytearray image); the reader in
 * hfs.h stays strictly read-only and never writes the image file (project Rule 15). Callers load the
 * image with ch_read_file(), mutate it here, and persist it with ch_write_file() when done.
 */
#ifndef COPLANDHOST_HFS_WRITE_H
#define COPLANDHOST_HFS_WRITE_H

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Write len bytes of fork data back across the existing (start, count) x 3 extents in exts, in place
 * in the in-memory image img. Mirrors write_fork(): dies if the extents cannot hold all len bytes or
 * if an extent would write past the end of img. img must contain the full image (at least v->size
 * bytes). exts is the three (start, count) allocation-block pairs exactly as read from the catalog. */
void ch_hfs_write_fork(ch_hfs *v, ch_buf *img, const uint16_t exts[6],
                       const void *data, size_t len);

/* Pad the B-tree fork buffer tree in place with zeros until its length is a multiple of al_blk_siz,
 * and add the number of appended 512-byte nodes to bthNNodes (offset 36) and bthFree (offset 40).
 * Mirrors _align_btree_to_alblk(): a no-op when tree is already aligned; dies if the padding is not
 * a whole number of nodes or the resulting node count would exceed the 2048-node header map
 * capacity. tree must hold at least one 512-byte B-tree node; al_blk_siz must be >= 512. */
void ch_hfs_align_btree(ch_buf *tree, uint32_t al_blk_siz);

/* Clear filStBlk (record offset 24) and filRStBlk (offset 34) in every catalog file record (type 2,
 * cdrFilRec) of the whole-image buffer img, in place; v supplies the geometry (open from the same
 * bytes). Apple's fsck_hfs flags nonzero values; hfsutils/libhfs writes them. Nothing else is
 * touched: folder records (1) and thread records (3, 4) stay as they are. Returns the number of
 * records changed; *n_files (if not NULL) receives the number of file records seen. Dies on a
 * catalog it cannot walk. */
size_t ch_hfs_clear_start_blocks(const ch_hfs *v, ch_buf *img, size_t *n_files);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_HFS_WRITE_H */