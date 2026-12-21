/*
 * hfs_write.c — libcoplandhost: in-place HFS write primitives (ADR-0009 Phase 3).
 * Ports of b2s_golden_patcher.py write_fork() and _align_btree_to_alblk(); the extent walk,
 * padding arithmetic and bthNNodes/bthFree updates match the Python exactly. Deliberate
 * divergences — all in ch_hfs_align_btree, all stricter than the Python:
 *   1. al_blk_siz < 512 dies here. The Python has no such check: al_blk_siz 0 raises
 *      ZeroDivisionError, and sizes 1..511 either no-op silently (when they divide len) or
 *      raise ValueError from the 512-multiple padding test.
 *   2. tree->len < 512 dies here. The Python returns an empty tree unchanged (0 % al_blk_siz
 *      == 0 hits the already-aligned early return), raises ValueError from the padding test
 *      for 1..43-byte trees (struct.error only when al_blk_siz ≡ len mod 512), and pads
 *      44..511-byte trees whenever the padding lands on a 512-byte multiple.
 *   3. Both guards run before the "already aligned" early return, so an empty buffer dies here
 *      where the Python returns it unchanged.
 * Why safe: every B-tree fork in a valid HFS volume carries a 512-byte header node, so the
 * stricter guards cannot fire on golden-image data; they replace the Python's degenerate no-ops
 * and crash classes with one loud failure. ch_die() also replaces the Python's exceptions as
 * the failure mechanism throughout (same loud-fail contract, process exit instead of raise).
 * ch_hfs_write_fork has no semantic divergence: the unsigned extent walk covers the same bound
 * violations (the Python's `p_off < 0` test is dead code — extent starts are unsigned in both
 * codebases). The align port grows the buffer in place (ch_buf_zero) where the Python returns a
 * new bytearray; final contents are identical. Both primitives operate on a whole-image ch_buf;
 * the reader in hfs.c stays read-only (project Rule 15).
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
/* Clear filStBlk (+24) and filRStBlk (+34) in every catalog file record (type 2) of the image
 * buffer img, in place. The catalog fork is walked through its three MDB extents; only those
 * four bytes of a record are written (HFS B-tree nodes carry no checksum). */
size_t ch_hfs_clear_start_blocks(const ch_hfs *v, ch_buf *img, size_t *n_files)
{
    ch_buf ct;
    size_t changed = 0, files = 0, node_idx;
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, &ct);
    if (ct.len < 512 || ct.p[8] != 0x01)
        ch_die("Invalid Catalog B-tree node 0 header");
    for (node_idx = 0; node_idx < ct.len / 512; node_idx++) {
        const uint8_t *node = ct.p + node_idx * 512;
        uint64_t fork_off = (uint64_t)node_idx * 512, base = 0;
        uint64_t img_off = 0;
        unsigned num, r, e;
        if (node[8] != 0xFF)
            continue;
        /* image offset of this node: the extent that holds fork byte fork_off */
        for (e = 0; e < 6; e += 2) {
            uint64_t span = (uint64_t)v->ct_exts[e + 1] * v->dr_al_blk_siz;
            if (v->ct_exts[e + 1] != 0 && fork_off < base + span) {
                img_off = v->ab_base + (uint64_t)v->ct_exts[e] * v->dr_al_blk_siz + (fork_off - base);
                break;
            }
            base += span;
        }
        if (e == 6)
            ch_die("catalog node %lu lies outside the catalog extents", (unsigned long)node_idx);
        num = ch_rd16(node + 10);
        for (r = 0; r < num; r++) {
            unsigned ro, klen, doff;
            if (512 < 2 * (r + 1))
                break;
            ro = ch_rd16(node + 512 - 2 * (r + 1));
            if (ro >= 512)
                ch_die("catalog node %lu record %u offset %u out of range", (unsigned long)node_idx, r, ro);
            klen = node[ro];
            if (klen == 0)
                continue;
            if (ro + 7 > 512 || ro + 7 + node[ro + 6] > 512)
                ch_die("catalog node %lu record %u key out of range", (unsigned long)node_idx, r);
            doff = ro + 1 + klen + ((1 + klen) % 2);
            if (doff >= 512 || node[doff] != 2 || doff + 98 > 512)
                continue; /* folder (1), threads (3, 4) and anything else stay untouched */
            files++;
            if (node[doff + 24] || node[doff + 25] || node[doff + 34] || node[doff + 35]) {
                uint8_t *p = img->p + img_off + doff;
                p[24] = p[25] = p[34] = p[35] = 0;
                changed++;
            }
        }
    }
    ch_buf_free(&ct);
    if (n_files)
        *n_files = files;
    return changed;
}
