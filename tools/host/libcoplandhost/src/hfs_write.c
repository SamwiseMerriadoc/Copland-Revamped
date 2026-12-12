/*
 * hfs_write.c — libcoplandhost: in-place HFS write primitives (ADR-0009 Phase 3).
 * Byte-for-byte ports of b2s_golden_patcher.py write_fork() and _align_btree_to_alblk().
 * Both operate on a whole-image ch_buf; the reader in hfs.c stays read-only (project Rule 15).
 */
#include "coplandhost/hfs_write.h"

#include <string.h>

void ch_hfs_write_fork(ch_hfs *v, ch_buf *img, const uint16_t exts[6],
                       const void *data, size_t len)
{
    size_t pos = 0, rem = len;
    for (int i = 0; i < 6; i += 2) {
        uint16_t st = exts[i], cnt = exts[i + 1];
        if (cnt == 0 || rem == 0)
            break;
        uint64_t span = (uint64_t)cnt * v->dr_al_blk_siz;            /* extent capacity */
        uint64_t take = rem < span ? (uint64_t)rem : span;           /* min(rem, cnt * al_blk_siz) */
        uint64_t p_off = v->ab_base + (uint64_t)st * v->dr_al_blk_siz;
        if (p_off + take > (uint64_t)img->len)
            ch_die("Extent (%u, %u) exceeds image bounds (%llu B)",
                   (unsigned)st, (unsigned)cnt, (unsigned long long)img->len);
        memcpy(img->p + p_off, (const uint8_t *)data + pos, (size_t)take);
        pos += (size_t)take;
        rem -= (size_t)take;
    }
    if (rem > 0)
        ch_die("Cannot write fork: %lu trailing bytes exceed inline extents", (unsigned long)rem);
}

void ch_hfs_align_btree(ch_buf *tree, uint32_t al_blk_siz)
{
    if (al_blk_siz < 512)
        ch_die("Invalid target allocation block size %u", (unsigned)al_blk_siz);
    if (tree->len < 512)
        ch_die("B-tree fork shorter than one 512-byte node (%lu bytes)", (unsigned long)tree->len);
    size_t rem = tree->len % al_blk_siz;
    if (rem == 0)
        return;                              /* already aligned: Python returns the tree unchanged */
    size_t pad_bytes = (size_t)al_blk_siz - rem;
    if (pad_bytes % 512 != 0)
        ch_die("Alignment padding %lu is not a multiple of 512-byte B-tree nodes",
               (unsigned long)pad_bytes);
    size_t added_nodes = pad_bytes / 512;
    uint32_t bth_nnodes = ch_rd32(tree->p + 36);
    uint32_t bth_free = ch_rd32(tree->p + 40);
    uint64_t new_nnodes = (uint64_t)bth_nnodes + added_nodes;
    if (new_nnodes > 2048)
        ch_die("B-tree padded node count %llu exceeds header map capacity (2048)",
               (unsigned long long)new_nnodes);
    ch_buf_zero(tree, pad_bytes);            /* appends pad_bytes zeros, grows len */
    ch_wr32(tree->p + 36, (uint32_t)new_nnodes);
    ch_wr32(tree->p + 40, bth_free + (uint32_t)added_nodes);
}