/*
 * hfs_expand.h — libcoplandhost: HFS volume expansion (ADR-0009 Phase 3, G1).
 *
 * Ports b2s_golden_patcher.py expand_hfs_volume() (frozen reference @ 6899163): expands an
 * APM + classic HFS volume to target_mb MiB using allocation blocks of new_al_blk_siz, keeping
 * DDM/APM layout, HFS boot blocks, CNIDs and MDB finder blessings, and repacking all file forks
 * contiguously (no hcopy). Byte-for-byte port; see hfs_expand.c for the divergence notes.
 */
#ifndef COPLANDHOST_HFS_EXPAND_H
#define COPLANDHOST_HFS_EXPAND_H

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Geometry summary — the C analogue of the frozen reference's info dict. */
typedef struct {
    uint64_t old_size_bytes;  /* len(img) */
    uint64_t new_size_bytes;  /* len(new_img) */
    uint32_t old_al_blk_siz;  /* MDB drAlBlkSiz before */
    uint32_t new_al_blk_siz;
    uint32_t new_nm_al_blks;
    uint32_t used_al_blks; /* next_blk after repack */
    uint32_t free_al_blks;
    uint64_t free_bytes; /* free_al_blks * new_al_blk_siz */
    uint32_t repacked_files;
} ch_hfs_expand_info;

/* Expand the volume described by v, whose full image bytes are img. Precondition: img holds the
 * entire image the ch_hfs was opened from (img->len >= v->size) — the C analogue of the Python
 * bytearray the frozen function mutates. Writes the expanded image into *out (a fresh ch_buf the
 * caller frees with ch_buf_free) and the geometry summary into info (may be NULL).
 * target_mb >= 1 sets the new size in MiB; target_mb == 0 keeps the current size. Dies via
 * ch_die() on any validation failure, with the frozen reference's message text. */
void ch_hfs_expand_volume(ch_hfs *v, const ch_buf *img, uint32_t target_mb,
                          uint32_t new_al_blk_siz, ch_buf *out, ch_hfs_expand_info *info);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_HFS_EXPAND_H */