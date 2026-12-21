/*
 * hfs_check.h — libcoplandhost: read-only consistency check of a classic HFS volume inside an
 * Apple Partition Map image (play-mode disk check, owner decision 2026-12-19).
 *
 * Copland never checks a volume after a hard stop, so copland_play runs this before every boot.
 * The check never writes and never exits: every finding is returned in a ch_hfs_check, and the
 * functions return 0 when the check ran (look at n_problems) or -1 when the image could not be
 * read at all (r->error says why).
 *
 * What is checked: the MDB (signature, block size, block counts against the partition, the B-tree
 * files' extents); both B-trees (header fields, free-node map, every reachable node's descriptor and
 * record offsets, key order, leaf links, record counts); the catalog (extents inside the volume,
 * no allocation block claimed twice, folder valences, folder thread records, parents, MDB file and
 * folder counts, the extents-overflow records); the volume bitmap against the claimed blocks and
 * drFreeBks.
 *
 * Catalog key order: parent ID, then the name compared byte by byte after upper-casing (ASCII and
 * the Mac Roman accented lower-case letters). Where the deciding byte is a Mac Roman high byte the
 * Apple table (which puts accents next to their base letters) is not reproduced, so a pair that
 * differs there is accepted in either order.
 *
 * Not a problem, only a note: file records with a nonzero filStBlk/filRStBlk (what fsck.hfs used
 * to complain about; ch_hfs_clear_start_blocks() clears them).
 */
#ifndef COPLANDHOST_HFS_CHECK_H
#define COPLANDHOST_HFS_CHECK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *code; /* short stable identifier, e.g. "mdb-signature" (static string) */
    char text[240];   /* one sentence in plain words */
} ch_hfs_msg;

typedef struct {
    ch_hfs_msg *problems;       /* the first CH_HFS_CHECK_MAX problems */
    size_t n_problems;          /* stored */
    size_t n_dropped;           /* found but not stored (over the limit) */
    size_t cap;
    ch_hfs_msg notes[2];
    size_t n_notes;
    char error[200];            /* set when the check returns -1 */
    uint32_t n_files, n_folders; /* catalog file records, folder records (root included) */
    uint32_t n_start_block_recs; /* file records with a nonzero filStBlk/filRStBlk (note only) */
    uint32_t n_alloc_blocks, n_btree_nodes; /* volume size, nodes checked in both trees */
    uint64_t part_start_sector, part_sectors; /* where the HFS volume was found */
} ch_hfs_check;

#define CH_HFS_CHECK_MAX 100

/* Read callback: fill dst with n bytes at image offset off; return 0 on success. */
typedef int (*ch_hfs_read_fn)(void *ctx, uint64_t off, void *dst, size_t n);

/* Check an image file (read-only). 0 = check ran, -1 = file unreadable. */
int ch_hfs_check_image(const char *path, ch_hfs_check *r);
/* Check an image held in memory. */
int ch_hfs_check_mem(const uint8_t *img, size_t len, ch_hfs_check *r);
/* Check through a read callback; size is the image size in bytes. */
int ch_hfs_check_reader(ch_hfs_read_fn rd, void *ctx, uint64_t size, ch_hfs_check *r);
/* Total problems found (stored + dropped). */
size_t ch_hfs_check_total(const ch_hfs_check *r);
void ch_hfs_check_free(ch_hfs_check *r);

#ifdef __cplusplus
}
#endif
#endif
