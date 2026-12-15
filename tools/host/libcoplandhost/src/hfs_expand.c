/*
 * hfs_expand.c — libcoplandhost: HFS volume expansion (ADR-0009 Phase 3, G1).
 *
 * Byte-for-byte port of b2s_golden_patcher.py expand_hfs_volume() (frozen reference @ 6899163,
 * lines 282-410). Allocation order, record updates, VBM bit order, MDB/AltMDB field offsets and
 * every die message match the frozen text.
 *
 * Divergences (none reachable from the golden path):
 *  - Degenerate partitions (< ~10 sectors) can yield a non-positive block count. Python floors
 *    into a negative count and later raises ZeroDivisionError on `next_blk % new_nm_al_blks`;
 *    this port keeps the same negative-count geometry but dies with an explicit message instead
 *    of dividing by zero. The smallest real partition is 125,894,656 B (65,517 blocks).
 *  - Fork/MDB size fields are packed as u32, assuming forks fit 32 bits (Python would raise
 *    struct.error otherwise); real forks here are one to a few KiB.
 *  - Fork reads go through the shared ch_hfs_read_fork_buf() (libcoplandhost hfs.c), the
 *    in-memory twin of ch_hfs_read_fork() and of Python's read_fork(img, ...); bounds are
 *    checked against the image buffer, as in the frozen reference.
 */

#include "coplandhost/hfs_expand.h"
#include "coplandhost/hfs.h"       /* ch_hfs_read_fork_buf */
#include "coplandhost/hfs_write.h" /* ch_hfs_align_btree */

#include <stdlib.h>
#include <string.h>

/* Python floor division (toward -inf) for the geometry math, where the numerator can be
 * negative on degenerate inputs; C integer division truncates toward zero. */
static int64_t floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0)))
        q--;
    return q;
}

/* Python's alloc_and_write() closure: contiguous allocation from next_blk, payload written into
 * the new image, returns the physical size (cnt * new_al_blk_siz) for the catalog record. */
typedef struct {
    ch_buf *new_img;
    uint64_t ab_base;
    uint64_t al_blk;
    int64_t nm; /* new_nm_al_blks; int64 so degenerate negative counts compare like Python */
    uint64_t *next_blk;
} alloc_state;

static uint64_t alloc_and_write(alloc_state *st, const void *payload, size_t len, uint64_t *out_st,
                                uint64_t *out_cnt)
{
    if (len == 0) {
        *out_st = 0;
        *out_cnt = 0;
        return 0;
    }
    uint64_t cnt = ((uint64_t)len + st->al_blk - 1u) / st->al_blk; /* math.ceil(len/al_blk) */
    if ((int64_t)(*st->next_blk) + (int64_t)cnt > st->nm)
        ch_die("Expanded HFS volume ran out of space at block %llu > %lld",
               (unsigned long long)(*st->next_blk + cnt), (long long)st->nm);
    uint64_t start = *st->next_blk;
    size_t dst_off = (size_t)(st->ab_base + start * st->al_blk);
    memcpy(st->new_img->p + dst_off, payload, len);
    *st->next_blk += cnt;
    *out_st = start;
    *out_cnt = cnt;
    return cnt * st->al_blk;
}

void ch_hfs_expand_volume(ch_hfs *v, const ch_buf *img, uint32_t target_mb,
                          uint32_t new_al_blk_siz, ch_buf *out, ch_hfs_expand_info *info)
{
    if (new_al_blk_siz < 512 || (new_al_blk_siz & (new_al_blk_siz - 1)) != 0)
        ch_die("Invalid target allocation block size %u", (unsigned)new_al_blk_siz);

    /* Extents Overflow fork: aligned, header-valid, and empty (lossless-repack requirement). */
    ch_buf xt;
    ch_hfs_read_fork_buf(v, img, v->xt_exts, v->xt_fl_sz, &xt);
    ch_hfs_align_btree(&xt, new_al_blk_siz);
    if (xt.len < 512 || xt.p[8] != 0x01)
        ch_die("Invalid Extents Overflow B-tree header node");
    uint32_t xt_nrecs = ch_rd32(xt.p + 20);
    if (xt_nrecs != 0)
        ch_die("Extents Overflow B-tree is non-empty (%u records); cannot lossless-repack without "
               "overflow split",
               (unsigned)xt_nrecs);

    /* Catalog fork: aligned, then parsed from the aligned buffer (as the frozen reference does). */
    ch_buf ct;
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, &ct);
    ch_hfs_align_btree(&ct, new_al_blk_siz);
    ch_hfs_file *files = NULL;
    size_t nfiles = ch_hfs_parse_catalog(ct.p, ct.len, &files);

    /* Geometry — mirrors expand_hfs_volume() exactly. */
    uint64_t new_total_secs = target_mb >= 1 ? ((uint64_t)target_mb * 1024u * 1024u) / 512u
                                             : img->len / 512u;
    int64_t new_part_secs = (int64_t)new_total_secs - (int64_t)v->hfs_start_sec;
    uint64_t secs_per_blk = new_al_blk_siz / 512u;
    int64_t est_blks = floor_div(new_part_secs - 6, (int64_t)secs_per_blk);
    if (est_blks < 1)
        est_blks = 1; /* max(1, ...) */
    int64_t vbm_secs = (est_blks + 4095) / 4096; /* max(1, ceil(est/4096)); est >= 1 */
    int64_t new_al_bl_st = 3 + vbm_secs;
    int64_t avail_secs = new_part_secs - new_al_bl_st - 2;
    int64_t new_nm_al_blks = floor_div(avail_secs, (int64_t)secs_per_blk);
    if (new_nm_al_blks > 65535)
        ch_die("Target %u MiB with %u B blocks yields %lld alloc blocks (> 65535 classic HFS limit)",
               (unsigned)target_mb, (unsigned)new_al_blk_siz, (long long)new_nm_al_blks);
    if (new_nm_al_blks > vbm_secs * 4096) {
        vbm_secs = (new_nm_al_blks + 4095) / 4096;
        new_al_bl_st = 3 + vbm_secs;
        new_nm_al_blks = floor_div(new_part_secs - new_al_bl_st - 2, (int64_t)secs_per_blk);
    }

    /* New image: zeroed, DDM/APM + prep partitions copied, boot blocks copied. */
    ch_buf_init(out);
    ch_buf_zero(out, (size_t)(new_total_secs * 512u));
    memcpy(out->p, img->p, (size_t)v->hfs_base);
    ch_wr32(out->p + 4, (uint32_t)new_total_secs); /* DDM sbBlkCount */
    uint64_t pm_off = (uint64_t)v->hfs_pm_idx * 512u;
    ch_wr32(out->p + pm_off + 12, (uint32_t)new_part_secs);
    ch_wr32(out->p + pm_off + 84, (uint32_t)new_part_secs);
    memcpy(out->p + v->hfs_base, img->p + v->hfs_base, 1024); /* HFS boot blocks */

    uint64_t new_ab_base = v->hfs_base + (uint64_t)new_al_bl_st * 512u;
    uint64_t next_blk = 0;
    alloc_state alloc = {out, new_ab_base, new_al_blk_siz, new_nm_al_blks, &next_blk};

    /* Extents tree first, then a zeroed catalog placeholder (records rewritten over it below). */
    uint64_t xt_st, xt_cnt, ct_st, ct_cnt;
    alloc_and_write(&alloc, xt.p, xt.len, &xt_st, &xt_cnt);
    ch_buf ct_pad;
    ch_buf_init(&ct_pad);
    ch_buf_zero(&ct_pad, ct.len);
    alloc_and_write(&alloc, ct_pad.p, ct_pad.len, &ct_st, &ct_cnt);
    ch_buf_free(&ct_pad);

    /* Repack every file fork contiguously and rewrite its catalog record. */
    uint32_t repacked = 0;
    for (size_t i = 0; i < nfiles; i++) {
        ch_buf d_pl, r_pl;
        if (files[i].d_lg_len > 0)
            ch_hfs_read_fork_buf(v, img, files[i].d_exts, files[i].d_lg_len, &d_pl);
        else
            ch_buf_init(&d_pl);
        if (files[i].r_lg_len > 0)
            ch_hfs_read_fork_buf(v, img, files[i].r_exts, files[i].r_lg_len, &r_pl);
        else
            ch_buf_init(&r_pl);
        uint64_t d_st, d_cnt, r_st, r_cnt;
        uint32_t d_py = (uint32_t)alloc_and_write(&alloc, d_pl.p, d_pl.len, &d_st, &d_cnt);
        uint32_t r_py = (uint32_t)alloc_and_write(&alloc, r_pl.p, r_pl.len, &r_st, &r_cnt);
        size_t rec_base = (size_t)files[i].leaf_node * 512u + files[i].data_off;
        ch_wr32(ct.p + rec_base + 30, d_py); /* data fork physical size */
        ch_wr32(ct.p + rec_base + 40, r_py); /* resource fork physical size */
        ch_wr16(ct.p + rec_base + 74, (uint16_t)d_st);
        ch_wr16(ct.p + rec_base + 76, (uint16_t)d_cnt);
        ch_wr16(ct.p + rec_base + 78, 0);
        ch_wr16(ct.p + rec_base + 80, 0);
        ch_wr16(ct.p + rec_base + 82, 0);
        ch_wr16(ct.p + rec_base + 84, 0);
        ch_wr16(ct.p + rec_base + 86, (uint16_t)r_st);
        ch_wr16(ct.p + rec_base + 88, (uint16_t)r_cnt);
        ch_wr16(ct.p + rec_base + 90, 0);
        ch_wr16(ct.p + rec_base + 92, 0);
        ch_wr16(ct.p + rec_base + 94, 0);
        ch_wr16(ct.p + rec_base + 96, 0);
        repacked++;
        ch_buf_free(&d_pl);
        ch_buf_free(&r_pl);
    }

    /* Repacked catalog replaces the zeroed placeholder. */
    size_t ct_dst = (size_t)(new_ab_base + ct_st * new_al_blk_siz);
    memcpy(out->p + ct_dst, ct.p, ct.len);

    /* Volume Bitmap (MSB-first bit order per classic HFS spec). */
    uint64_t vbm_off = v->hfs_base + 3u * 512u;
    for (uint64_t b = 0; b < next_blk; b++)
        out->p[vbm_off + (b >> 3)] |= (uint8_t)(0x80u >> (b & 7u));

    /* MDB + AltMDB updates. */
    uint8_t mdb[162];
    memcpy(mdb, v->mdb, sizeof mdb);
    if (new_nm_al_blks <= 0)
        ch_die("Degenerate volume: %lld allocation blocks (frozen reference divides by zero here)",
               (long long)new_nm_al_blks);
    uint64_t free_bks = (uint64_t)new_nm_al_blks - next_blk;
    ch_wr16(mdb + 14, 3);                            /* drVBMSt */
    ch_wr16(mdb + 16, (uint16_t)(next_blk % (uint64_t)new_nm_al_blks)); /* drAllocPtr */
    ch_wr16(mdb + 18, (uint16_t)new_nm_al_blks);     /* drNmAlBlks */
    ch_wr32(mdb + 20, new_al_blk_siz);               /* drAlBlkSiz */
    uint64_t clp = (uint64_t)new_al_blk_siz * 4u;
    if (clp > 0x7FFFFFFFu)
        clp = 0x7FFFFFFFu;
    ch_wr32(mdb + 24, (uint32_t)clp); /* drClpSiz */
    ch_wr16(mdb + 28, (uint16_t)new_al_bl_st); /* drAlBlSt */
    ch_wr16(mdb + 34, (uint16_t)free_bks);     /* drFreeBks */
    ch_wr32(mdb + 74, (uint32_t)xt.len);
    ch_wr32(mdb + 78, (uint32_t)ct.len);
    ch_wr32(mdb + 130, (uint32_t)xt.len);
    ch_wr16(mdb + 134, (uint16_t)xt_st);
    ch_wr16(mdb + 136, (uint16_t)xt_cnt);
    ch_wr16(mdb + 138, 0);
    ch_wr16(mdb + 140, 0);
    ch_wr16(mdb + 142, 0);
    ch_wr16(mdb + 144, 0);
    ch_wr32(mdb + 146, (uint32_t)ct.len);
    ch_wr16(mdb + 150, (uint16_t)ct_st);
    ch_wr16(mdb + 152, (uint16_t)ct_cnt);
    ch_wr16(mdb + 154, 0);
    ch_wr16(mdb + 156, 0);
    ch_wr16(mdb + 158, 0);
    ch_wr16(mdb + 160, 0);
    memcpy(out->p + v->hfs_base + 1024, mdb, sizeof mdb);
    size_t alt_mdb_off = (size_t)(v->hfs_base + (uint64_t)(new_part_secs - 2) * 512u);
    memcpy(out->p + alt_mdb_off, mdb, sizeof mdb);

    if (info) {
        info->old_size_bytes = img->len;
        info->new_size_bytes = out->len;
        info->old_al_blk_siz = v->dr_al_blk_siz;
        info->new_al_blk_siz = new_al_blk_siz;
        info->new_nm_al_blks = (uint32_t)new_nm_al_blks;
        info->used_al_blks = (uint32_t)next_blk;
        info->free_al_blks = (uint32_t)free_bks;
        info->free_bytes = free_bks * new_al_blk_siz;
        info->repacked_files = repacked;
    }
    ch_buf_free(&xt);
    ch_buf_free(&ct);
    ch_hfs_free_catalog(files, nfiles);
}