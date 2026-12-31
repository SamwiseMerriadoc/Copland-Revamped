/*
 * test_goldenpatch_moved_file.c — moved-file CTest for the goldenpatch port (ADR-0009 Phase 3).
 *
 * Claude ruling 2026-12-14 17:05, moved-file requirement (verbatim): "for each patch op, run it on
 * an image where the target file was moved (copy file, delete original, rename), so allocation
 * layout differs; the op must still find its target and patch it identically at file level. A delta
 * replay can never pass that; a real port does." Make it a CTest, so it runs on every build.
 *
 * What this proves. The frozen b2s_golden_patcher.py resolves every stage-4b+ install target through
 * the HFS catalog B-tree (parse_hfs_volume + _parse_catalog_raw per install), never through a fixed
 * byte offset. A port that replayed a delta (or resolved targets by offset) would only pass on an
 * image byte-identical to the one the delta was captured from. This test relocates every ported-op
 * target to fresh allocation blocks — copy, delete the original's blocks, rename (catalog extents
 * now point at the new location) — so the allocation layout genuinely differs, then runs the full
 * ported op chain and compares each target's file-level content against the same chain run on the
 * untouched image. Identical content at a different allocation layout is only possible if the port
 * is truly catalog-driven.
 *
 * Additional guards (Claude ruling 2026-12-14 18:35). (a) Old-location check: after the ops run, every
 * file's former extents are re-read and compared against a pre-move snapshot, so an op that patched
 * BOTH the old and the new location fails. (b) Single-extent assertion: the catalog is re-parsed and
 * each relocated fork must live in exactly one fresh extent covering it and differing from the former
 * location, so a silently skipped move cannot pass. (c) Coverage note: the test prints the explicit
 * list of frozen reference ops it exercises under relocation and the ones it does not, with reasons.
 * The move itself is two-phase — every target is allocated and snapshotted first, then all former
 * extents are freed — so no relocation can ever land in a former extent.
 *
 * Method. Replicates goldenpatch.c stages 1 -> 4a for BOTH machines in one binary:
 *  - pm7500 (gossamer = 0, perm_pool_2mb = 0): read the B2 source, expand to 256 MiB with
 *    4096-byte allocation blocks, write the expanded image to a temp file so ch_hfs_open can parse
 *    its new geometry, then apply the b2s batches.
 *  - gossamer (gossamer = 1): the same, but the twelve winref prepatches are applied to the staging
 *    buffer pre-expansion first (goldenpatch.c stage 2). Four of them rewrite PSMotherboard, which
 *    gossamer_identity's SHA guard requires, so this pass also exercises op 28 (gossamer_identity)
 *    plus the ten shared stage-4b ops — gossamer ops 26-38, the newest code (Claude 2026-12-14).
 * For each machine the baseline run applies the ported stage-4b+ ops to an untouched copy; the moved
 * run first relocates every target (two-phase: allocate + snapshot all targets, then free all former
 * extents), asserts the single-extent invariant, applies the same ops, runs the old-location check,
 * and extracts each target's data + resource fork through a fresh catalog parse to memcmp against the
 * baseline. --corrupt is a canary: it feeds the moved run
 * a different Finder title so the comparison must catch a genuine content difference (proves the check
 * is not vacuous); the test then exits non-zero.
 *
 * Op-count guard (Claude ruling 2026-12-14 21:05): the stage-4b+ hook returns the final reference op
 * number and each machine's baseline AND moved runs must reach the full reference list (pm7500 = 50,
 * gossamer = 63), so a run in which no ported op applies can never pass silently; the gossamer pass
 * also prints the twelve winref prepatches it applied and verified.
 *
 * Exit codes: 0 = all checks passed (targets identical after relocation, former extents untouched,
 * moves valid, op counts reached), 1 = a check failed or an op ch_die'd, 2 = usage error. The B2
 * source path is argv[1] (registered by CMake against the local asset); argv[2] (optional) is the
 * on-disk staging dir for the geometry temps — CTest passes a build-tree dir, never /tmp.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/hfs_expand.h"
#include "coplandhost/hfs_write.h"
#include "coplandhost/sha256.h"

#include "../../tools/host/goldenpatch/b2s_apply.h"
#include "../../tools/host/goldenpatch/golden_prepatches.h"
#include "../../tools/host/goldenpatch/stage4b_test.h"

/* The 35 distinct target files the stage-4b+ ops patch (34 shared + PSMotherboard). These
 * are the exact path suffixes the ops resolve targets with (stage4b.c path macros and literals), so
 * ch_hfs_find resolves each uniquely. PSMotherboard is patched only by gossamer_identity
 * (gossamer-gated), so it is a no-op comparison on the pm7500 pass and load-bearing on the gossamer
 * pass. MemAllocatorGlobals and MemAllocators are also b2s targets (patched before relocation);
 * early_pool_for_ceiling patches them again after it. */
static const char *const moved_targets[] = {
    ":Mac OS Folder:Finder",
    ":System Libraries:QuickTimeLib",
    ":System Libraries:68kEnvironment:68kEnvironment",
    ":Server Libraries:ProcessServer",
    ":System Libraries:HIPanelsBundle:HILists",
    ":System Libraries:Files",
    ":System Libraries:HFSFileSystem",
    ":System Libraries:Processes",
    ":System Libraries:Resources",
    ":System Libraries:Windows:Windows",
    ":Hardware Support:PSMotherboard",
    ":System Libraries:AppleEventsBundle:AppleEventsLib",
    ":System Libraries:68kEnvironment:MixedMode",
    ":System Libraries:TextCommon",
    ":System Libraries:MenusBundle",
    ":System Libraries:Memory",
    ":System Libraries:PatchesServer",
    ":System Libraries:RuntimeBundle:Patches",
    ":System Libraries:68kEnvironment:IntermediateLibsBundle",
    ":System Libraries:Dialogs",
    ":System Libraries:Quickdraw",
    ":System Libraries:Navigation",
    ":System Libraries:FSCommon",
    ":System Libraries:FontObjectsBundle",
    ":System Libraries:SoundBundle",
    ":System Libraries:Retrace",
    ":Hardware Support:InputDevicesServer",
    ":System Libraries:Devices",
    ":System Libraries:KernelCore",
    ":System Libraries:MemAllocatorGlobals",
    ":System Libraries:MemAllocators",
    ":System Libraries:Gestalt",
    ":Hardware Support:BlockStorageServer",
    ":Mac OS Folder:Apple Menu Items:Chooser",
    ":System Libraries:AEDataModel",
    ":System Libraries:CoreMenusAndControls:CoreMenu",
    ":System Libraries:RuntimeBundle:InterfaceLib",
    ":System Libraries:Drag",
    ":System Libraries:CommToolbox",
    ":System Libraries:LowMem",
    ":System Libraries:68kEnvironment:Emulator",
};
static const size_t n_moved_targets = sizeof moved_targets / sizeof moved_targets[0];

/* Geometry temp files (post-expansion image ch_hfs_open parses); one per machine, staged on disk
 * under the CTest-provided staging dir (build tree, never /tmp — Claude ruling 2026-12-14 22:05,
 * same rule as goldenpatch's portability item) and removed by the atexit handler. */
static char *g_geom_tmp_pm;
static char *g_geom_tmp_gs;
static void cleanup_geom(void)
{
    if (g_geom_tmp_pm) { remove(g_geom_tmp_pm); free(g_geom_tmp_pm); }
    if (g_geom_tmp_gs) { remove(g_geom_tmp_gs); free(g_geom_tmp_gs); }
}

/* ------------------------------------------------------------------ allocation-bitmap helpers
 * The volume allocation bitmap sits at hfs_base + drVBMSt*512 (drVBMSt = 3 on this volume, read from
 * the MDB) and is MSB-first: block b is bit (0x80 >> (b & 7)) of byte (b >> 3); a set bit means the
 * block is used. This is exactly the convention ch_hfs_expand_volume writes. */

static uint64_t vbm_off(ch_hfs *v) { return v->hfs_base + (uint64_t)v->dr_vbm_st * 512u; }

static int block_used(ch_buf *img, ch_hfs *v, uint64_t b)
{
    return (img->p[vbm_off(v) + (b >> 3)] & (uint8_t)(0x80u >> (b & 7u))) != 0;
}

static void mark_used(ch_buf *img, ch_hfs *v, uint64_t b)
{
    img->p[vbm_off(v) + (b >> 3)] |= (uint8_t)(0x80u >> (b & 7u));
}

static void mark_free(ch_buf *img, ch_hfs *v, uint64_t b)
{
    img->p[vbm_off(v) + (b >> 3)] &= (uint8_t)~(0x80u >> (b & 7u));
}

/* First run of >= need free allocation blocks, or ch_die. Scans from block 0 so the relocation is
 * deterministic; after expansion the free region is the tail [next_blk, drNmAlBlks), so this lands
 * in genuinely unallocated space and never overlaps a live file, the catalog fork, or the extents
 * overflow fork. */
static uint64_t find_free_run(ch_buf *img, ch_hfs *v, uint64_t need)
{
    uint64_t nm = v->dr_nm_al_blks;
    uint64_t run_start = 0, run_len = 0, b;
    if (vbm_off(v) + (nm + 7u) / 8u > img->len)
        ch_die("moved-file test: volume bitmap past end of image");
    for (b = 0; b < nm; b++) {
        if (!block_used(img, v, b)) {
            if (run_len == 0u)
                run_start = b;
            run_len++;
            if (run_len >= need)
                return run_start;
        } else {
            run_len = 0u;
        }
    }
    ch_die("moved-file test: no free run of %llu allocation blocks for relocation",
           (unsigned long long)need);
    /* noreturn: no return statement needed (MSVC C4702) */
}

/* Free every block of a (start, count) extent list (up to three extents, six uint16 as read from a
 * catalog record). Called after the new location is allocated and marked used, so freeing can never
 * hand out a block the relocation still owns. */
static void free_extent(ch_buf *img, ch_hfs *v, const uint16_t exts[6])
{
    int e;
    for (e = 0; e < 3; e++) {
        uint64_t st = exts[2 * e];
        uint64_t cnt = exts[2 * e + 1];
        uint64_t b;
        for (b = st; b < st + cnt; b++)
            mark_free(img, v, b);
    }
}

/* ------------------------------------------------------------------ relocation records
 * One record per moved target. snap_d/snap_r capture the former extents' bytes during allocation,
 * before the old blocks are freed; the old-location check re-reads those extents after the ops run and
 * requires them unchanged, so an op that patched BOTH the old and the new location fails here. The
 * single-extent assert re-parses the catalog and requires each relocated fork to live in exactly one
 * fresh extent that differs from the former location, so a silently skipped move cannot pass. */
typedef struct {
    const char *name;
    uint16_t old_d[6];                 /* former data extents (start,count) x3 */
    uint16_t old_r[6];                 /* former resource extents (start,count) x3 */
    uint32_t d_py, r_py;               /* physical fork sizes (unchanged by the move) */
    uint64_t new_d_st, new_d_cnt, new_r_st, new_r_cnt;
    ch_buf snap_d, snap_r;             /* former-extent bytes; freed after the old-location check */
    int has_d, has_r;
} move_rec;

#define MAX_MOVE_TARGETS 48
static move_rec g_moves[MAX_MOVE_TARGETS];
static size_t g_n_moves = 0;

/* ------------------------------------------------------------------ file move, phase 1 (allocate)
 * Relocate one file's data + resource forks to fresh allocation blocks and update its catalog record
 * in place. Classic HFS file record lives at leaf_node*512 + data_off within the catalog fork; data
 * extents at +74 and resource extents at +86 (six uint16 BE, three (start, count) pairs). Logical and
 * physical sizes (d_lg_len/d_py_len/r_lg_len/r_py_len) are untouched — only the file's location
 * moves — so every op that resolves the file through the catalog behaves exactly as it did at the
 * original location. The former extents' bytes are snapshotted into the record for the old-location
 * check. The old blocks are NOT freed here: the caller allocates EVERY target first and frees all old
 * extents only afterwards, so no relocation can ever land in a former extent. */
static void move_alloc(ch_buf *img, ch_hfs *v, const char *suffix)
{
    ch_buf ct;
    ch_hfs_file *files = NULL;
    size_t n_files;
    const ch_hfs_file *f;
    uint32_t rec_base, d_py, r_py;
    uint16_t d_exts[6], r_exts[6];
    uint64_t al = v->dr_al_blk_siz;
    uint64_t new_d_st = 0, new_d_cnt = 0, new_r_st = 0, new_r_cnt = 0;
    move_rec *rec;
    int e;

    ch_buf_init(&ct);
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    f = ch_hfs_find(files, n_files, suffix);
    rec_base = (uint32_t)(f->leaf_node * 512u + f->data_off);
    d_py = f->d_py_len;
    r_py = f->r_py_len;
    memcpy(d_exts, f->d_exts, sizeof d_exts);
    memcpy(r_exts, f->r_exts, sizeof r_exts);
    ch_hfs_free_catalog(files, n_files);
    if (rec_base + 98u > ct.len)
        ch_die("moved-file test: catalog record past end of catalog fork for %s", suffix);

    if (g_n_moves >= MAX_MOVE_TARGETS)
        ch_die("moved-file test: more moved targets than move_rec slots");
    rec = &g_moves[g_n_moves];
    g_n_moves++;
    rec->name = suffix;
    memcpy(rec->old_d, d_exts, sizeof d_exts);
    memcpy(rec->old_r, r_exts, sizeof r_exts);
    rec->d_py = d_py;
    rec->r_py = r_py;
    rec->has_d = d_py > 0u;
    rec->has_r = r_py > 0u;
    ch_buf_init(&rec->snap_d);
    ch_buf_init(&rec->snap_r);

    /* Snapshot the current forks (full physical sizes) — these are the former extents' bytes that
     * the old-location check compares against after the ops run. */
    if (rec->has_d)
        ch_hfs_read_fork_buf(v, img, d_exts, d_py, &rec->snap_d);
    if (rec->has_r)
        ch_hfs_read_fork_buf(v, img, r_exts, r_py, &rec->snap_r);

    /* Relocate the data fork: allocate a fresh contiguous run, copy, mark used. */
    if (d_py > 0u) {
        uint64_t need = (d_py + al - 1u) / al;
        uint64_t st = find_free_run(img, v, need);
        uint64_t dst = v->ab_base + st * al;
        if (dst + need * al > img->len)
            ch_die("moved-file test: data relocation past end of image for %s", suffix);
        memset(img->p + dst, 0, (size_t)(need * al));
        memcpy(img->p + dst, rec->snap_d.p, d_py);
        for (e = 0; e < (int)need; e++)
            mark_used(img, v, st + e);
        new_d_st = st;
        new_d_cnt = need;
    }
    /* Relocate the resource fork the same way. */
    if (r_py > 0u) {
        uint64_t need = (r_py + al - 1u) / al;
        uint64_t st = find_free_run(img, v, need);
        uint64_t dst = v->ab_base + st * al;
        if (dst + need * al > img->len)
            ch_die("moved-file test: resource relocation past end of image for %s", suffix);
        memset(img->p + dst, 0, (size_t)(need * al));
        memcpy(img->p + dst, rec->snap_r.p, r_py);
        for (e = 0; e < (int)need; e++)
            mark_used(img, v, st + e);
        new_r_st = st;
        new_r_cnt = need;
    }

    /* Rename: rewrite the catalog record's extents to the new run (sizes unchanged). */
    ch_wr16(ct.p + rec_base + 74, (uint16_t)new_d_st);
    ch_wr16(ct.p + rec_base + 76, (uint16_t)new_d_cnt);
    for (e = 2; e < 6; e++)
        ch_wr16(ct.p + rec_base + 74 + 2 * e, 0);
    ch_wr16(ct.p + rec_base + 86, (uint16_t)new_r_st);
    ch_wr16(ct.p + rec_base + 88, (uint16_t)new_r_cnt);
    for (e = 2; e < 6; e++)
        ch_wr16(ct.p + rec_base + 86 + 2 * e, 0);
    ch_hfs_write_fork(v, img, v->ct_exts, ct.p, ct.len);

    rec->new_d_st = new_d_st;
    rec->new_d_cnt = new_d_cnt;
    rec->new_r_st = new_r_st;
    rec->new_r_cnt = new_r_cnt;
    ch_buf_free(&ct);
    printf("moved %-46s data[%llu..%llu) resource[%llu..%llu)\n", suffix,
           (unsigned long long)new_d_st, (unsigned long long)(new_d_st + new_d_cnt),
           (unsigned long long)new_r_st, (unsigned long long)(new_r_st + new_r_cnt));
}

/* ------------------------------------------------------------------ file move, phase 2 (delete original)
 * Free this record's former extents. The caller runs phase 2 for EVERY record only after ALL phase-1
 * allocations, so a freed former extent is never handed back out by a later find_free_run — which is
 * what keeps the old-location check meaningful. */
static void move_free_old(ch_buf *img, ch_hfs *v, move_rec *rec)
{
    if (rec->has_d)
        free_extent(img, v, rec->old_d);
    if (rec->has_r)
        free_extent(img, v, rec->old_r);
}

/* ------------------------------------------------------------------ single-extent + moved assert
 * Re-parse the catalog and confirm every relocated fork now lives in exactly one fresh extent that
 * covers the fork and differs from its former location. Catches a move that was silently skipped
 * (fork still multi-extent, or still at the old blocks) instead of passing vacuously. Returns the
 * number of failing fork checks. */
static int assert_moves_valid(ch_buf *img, ch_hfs *v)
{
    ch_buf ct;
    ch_hfs_file *files = NULL;
    size_t n_files, t;
    uint64_t al = v->dr_al_blk_siz;
    int failures = 0;

    ch_buf_init(&ct);
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    for (t = 0; t < g_n_moves; t++) {
        move_rec *rec = &g_moves[t];
        const ch_hfs_file *f = ch_hfs_find(files, n_files, rec->name);
        if (rec->has_d) {
            uint64_t st = f->d_exts[0], cnt = f->d_exts[1];
            if (f->d_exts[2] != 0u || st != rec->new_d_st || cnt != rec->new_d_cnt ||
                cnt * al < rec->d_py || st == rec->old_d[0]) {
                printf("FAIL: %s data fork is not a single fresh extent (start %llu count %llu, "
                       "former start %llu)\n", rec->name, (unsigned long long)st,
                       (unsigned long long)cnt, (unsigned long long)rec->old_d[0]);
                failures++;
            }
        }
        if (rec->has_r) {
            uint64_t st = f->r_exts[0], cnt = f->r_exts[1];
            if (f->r_exts[2] != 0u || st != rec->new_r_st || cnt != rec->new_r_cnt ||
                cnt * al < rec->r_py || st == rec->old_r[0]) {
                printf("FAIL: %s resource fork is not a single fresh extent (start %llu count %llu, "
                       "former start %llu)\n", rec->name, (unsigned long long)st,
                       (unsigned long long)cnt, (unsigned long long)rec->old_r[0]);
                failures++;
            }
        }
    }
    ch_hfs_free_catalog(files, n_files);
    ch_buf_free(&ct);
    return failures;
}

/* ------------------------------------------------------------------ old-location check
 * The ops resolve every file through the catalog, so they must NOT have written to any former extent.
 * Re-read each former extent and compare against the pre-move snapshot; a difference means an op
 * patched both the old and the new location (the bug this check exists to catch). Returns 1 if any
 * former extent was modified. */
static int check_old_unchanged(ch_buf *img, ch_hfs *v, move_rec *rec)
{
    ch_buf after_d, after_r;
    int bad = 0;
    ch_buf_init(&after_d);
    ch_buf_init(&after_r);
    if (rec->has_d) {
        ch_hfs_read_fork_buf(v, img, rec->old_d, rec->d_py, &after_d);
        if (after_d.len != rec->snap_d.len ||
            (after_d.len != 0 && memcmp(after_d.p, rec->snap_d.p, after_d.len) != 0)) {
            printf("FAIL: %s former data extent was modified by the ops (old-location check)\n",
                   rec->name);
            bad = 1;
        }
    }
    if (rec->has_r) {
        ch_hfs_read_fork_buf(v, img, rec->old_r, rec->r_py, &after_r);
        if (after_r.len != rec->snap_r.len ||
            (after_r.len != 0 && memcmp(after_r.p, rec->snap_r.p, after_r.len) != 0)) {
            printf("FAIL: %s former resource extent was modified by the ops (old-location check)\n",
                   rec->name);
            bad = 1;
        }
    }
    ch_buf_free(&after_d);
    ch_buf_free(&after_r);
    return bad;
}

/* ------------------------------------------------------------------ fork extraction
 * Read a target's full physical forks (data + resource) from an image, resolving it through a fresh
 * catalog parse — exactly how a catalog-driven patcher sees the file. d_py_len/r_py_len are unchanged
 * by the ops and by the move, so the same byte counts are extracted from both runs. */
static void extract_forks(ch_buf *img, ch_hfs *v, const char *suffix, ch_buf *d_out, ch_buf *r_out)
{
    ch_buf ct;
    ch_hfs_file *files = NULL;
    size_t n_files;
    const ch_hfs_file *f;
    ch_buf_init(&ct);
    ch_buf_init(d_out);
    ch_buf_init(r_out);
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    f = ch_hfs_find(files, n_files, suffix);
    if (f->d_py_len > 0u)
        ch_hfs_read_fork_buf(v, img, f->d_exts, f->d_py_len, d_out);
    if (f->r_py_len > 0u)
        ch_hfs_read_fork_buf(v, img, f->r_exts, f->r_py_len, r_out);
    ch_hfs_free_catalog(files, n_files);
    ch_buf_free(&ct);
}

/* ------------------------------------------------------------------ files added by ops 48-50
 * The post-write adds create new files, so there is nothing to relocate; their siblings are moved
 * targets and the new files' blocks land at a different place in the moved run. hfsutils writes
 * fork data in place with no zero fill, so the bytes past each fork's logical end are whatever the
 * blocks held before and legitimately differ by location: the comparison covers the logical
 * length only. */
#define MAX_ADDED 96 /* 71 files since the network group (2026-12-26) */

/* gossamer: the last ch_stage4b_test_n_added_not_gossamer files (the network group's) must NOT be on the disk. */
static int g_failures_added;

static void extract_added(ch_buf *img, ch_hfs *v, ch_buf *out, int gossamer)
{
    ch_buf ct;
    ch_hfs_file *files = NULL;
    size_t n_files, i;
    if (ch_stage4b_test_n_added_files > MAX_ADDED)
        ch_die("more added files than MAX_ADDED");
    ch_buf_init(&ct);
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    for (i = 0; i < ch_stage4b_test_n_added_files; i++) {
        const ch_hfs_file *f;
        ch_buf_init(&out[2 * i]);
        ch_buf_init(&out[2 * i + 1]);
        if (gossamer && i >= ch_stage4b_test_n_added_files - ch_stage4b_test_n_added_not_gossamer) {
            size_t k, sl = strlen(ch_stage4b_test_added_files[i]);
            for (k = 0; k < n_files; k++) {
                size_t pl = strlen(files[k].path);
                if (pl >= sl && strcmp(files[k].path + pl - sl, ch_stage4b_test_added_files[i]) == 0) {
                    printf("FAIL: the Beige G3 disk has %s (the network group is not for it)\n",
                           ch_stage4b_test_added_files[i]);
                    g_failures_added++;
                }
            }
            continue;
        }
        f = ch_hfs_find(files, n_files, ch_stage4b_test_added_files[i]);
        if (f->d_lg_len > 0u)
            ch_hfs_read_fork_buf(v, img, f->d_exts, f->d_lg_len, &out[2 * i]);
        if (f->r_lg_len > 0u)
            ch_hfs_read_fork_buf(v, img, f->r_exts, f->r_lg_len, &out[2 * i + 1]);
    }
    ch_hfs_free_catalog(files, n_files);
    ch_buf_free(&ct);
}

/* The Beige G3 after the whole op list (198 ops): the network group did nothing to the two files it would change on the other machines.
 * "Control Panels Startup" must be the ordinary build (26,696 B, sha 0f82c3f4..., not ControlPanelsStartupNet) and "InputDevices" the ordinary
 * canonical build (29,800 B, sha e65c7329..., not InputDevicesEntropy). Compared on the logical length of the data fork. */
static int check_g3_old_files(ch_buf *img, ch_hfs *v)
{
    static const struct { const char *path; size_t len; const char *sha; } want[] = {
        { ":Extensions:Control Panels Startup", 26696u, "0f82c3f42cf1777cafdf45c8aeba1743df711c5b2c984ece3a4ab8bc3e67de59" },
        { ":System Libraries:InputDevices", 29800u, "e65c732955c1548d79b9ebf808c4f11d969c2c5f8c33631d55d6d225184d9edf" },
    };
    ch_buf ct;
    ch_hfs_file *files = NULL;
    size_t n_files, i;
    int bad = 0;
    ch_buf_init(&ct);
    ch_hfs_read_fork_buf(v, img, v->ct_exts, v->ct_fl_sz, &ct);
    n_files = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    for (i = 0; i < sizeof want / sizeof want[0]; i++) {
        const ch_hfs_file *f = ch_hfs_find(files, n_files, want[i].path);
        ch_buf d;
        char hex[65];
        ch_buf_init(&d);
        if (f->d_lg_len > 0u) ch_hfs_read_fork_buf(v, img, f->d_exts, f->d_lg_len, &d);
        ch_sha256_hex(d.p, d.len, hex);
        if (d.len != want[i].len || strcmp(hex, want[i].sha) != 0) {
            printf("FAIL: the Beige G3 disk has a changed %s (%zu B, %s): the network group is not for it\n", want[i].path, d.len, hex);
            bad++;
        } else {
            printf("ok: the Beige G3 keeps the ordinary %s (%zu B, %.8s)\n", want[i].path, d.len, hex);
        }
        ch_buf_free(&d);
    }
    ch_hfs_free_catalog(files, n_files);
    ch_buf_free(&ct);
    return bad;
}

static int compare_added(const ch_buf *base, const ch_buf *mov)
{
    size_t i;
    int failures = 0;
    for (i = 0; i < 2 * ch_stage4b_test_n_added_files; i++) {
        if (base[i].len != mov[i].len || (base[i].len != 0 && memcmp(base[i].p, mov[i].p, base[i].len) != 0)) {
            printf("FAIL: added file %zu %s fork differs (baseline %zu B vs moved %zu B)\n", i / 2,
                   (i % 2) ? "resource" : "data", base[i].len, mov[i].len);
            failures++;
        } else {
            printf("ok: added file %zu %s fork identical after relocation (%zu B)\n", i / 2,
                   (i % 2) ? "resource" : "data", base[i].len);
        }
    }
    return failures;
}

static void free_added(ch_buf *b)
{
    size_t i;
    for (i = 0; i < 2 * ch_stage4b_test_n_added_files; i++)
        ch_buf_free(&b[i]);
}

/* ------------------------------------------------------------------ stages 1 -> 4a (both machines)
 * Mirror goldenpatch.c: read the B2 source, optionally apply the twelve winref prepatches (gossamer
 * only, stage 2), expand to 256 MiB / 4096-byte allocation blocks, persist the expanded image to
 * geom_tmp so ch_hfs_open can parse the NEW geometry (the original source's MDB alloc fields are
 * stale after expansion), catalog it, and apply the b2s batches with perm_pool_2mb = 0 (the golden
 * parameter set for both machines; neither passes --perm-pool-2mb). *work holds the post-b2s image;
 * *v2 the expanded geometry. */
/* Gossamer stage 2 (goldenpatch.c:372-393): the twelve winref prepatches, verify-then-write at each
 * raw offset into the staging buffer, applied BEFORE expansion. Four of them (F-15A, F-21, F-22 x2)
 * rewrite PSMotherboard, which gossamer_identity's SHA guard requires; a short read or a mismatch is
 * fatal, exactly as in the golden path (probe apply_patches_non_destructive semantics). */
static void apply_winref_prepatches(ch_buf *work)
{
    size_t k;
    for (k = 0; k < ch_golden_prepatches_n; k++) {
        const ch_golden_prepatch *pp = &ch_golden_prepatches[k];
        size_t avail = pp->offset < work->len ? work->len - pp->offset : 0;
        size_t cmp = avail < pp->expected_len ? avail : pp->expected_len;
        if (cmp != pp->expected_len || memcmp(work->p + pp->offset, pp->expected, cmp) != 0)
            ch_die("winref prepatch mismatch at 0x%llx (%s): expected %u bytes, image has %zu",
                   (unsigned long long)pp->offset, pp->label,
                   (unsigned)pp->expected_len, cmp);
        memcpy(work->p + pp->offset, pp->replacement, pp->replacement_len);
    }
}

static void build_stage4a(const char *src, ch_buf *work, ch_hfs *v2, const char *geom_tmp, int *op,
                          int gossamer)
{
    ch_buf img;
    ch_buf_init(&img);
    if (ch_read_file(src, &img) != 0)
        ch_die("cannot read source image: %s", src);
    ch_buf_init(work);
    ch_buf_put(work, img.p, img.len);
    ch_buf_free(&img);
    (*op)++; /* OP 01 staging_copy: source copied into the working buffer */

    if (gossamer) {
        apply_winref_prepatches(work);
        *op += (int)ch_golden_prepatches_n; /* OP 02-13: the twelve winref prepatch sites */
        printf("stage 2: %d winref prepatches applied and verified (gossamer path)\n",
               (int)ch_golden_prepatches_n);
    }

    /* Stage 3: expansion. Geometry is read from the original source, as goldenpatch.c does. */
    {
        ch_hfs v;
        ch_buf out;
        ch_hfs_expand_info info;
        ch_buf_init(&out);
        ch_hfs_open(src, &v);
        ch_hfs_expand_volume(&v, work, 256u, 4096u, &out, &info);
        ch_hfs_close(&v);
        ch_buf_free(work);
        *work = out;
        (*op)++; /* OP 02 (pm7500) / OP 14 (gossamer): expand */
        printf("stage 3: expanded %llu -> %llu bytes, al %u, %u free blocks\n",
               (unsigned long long)info.old_size_bytes, (unsigned long long)info.new_size_bytes,
               info.new_al_blk_siz, info.free_al_blks);
    }

    /* Stage 4a: the expanded geometry must be parsed from a file (ch_hfs_open takes a path), so write
     * the post-expansion image to a temp file, open it, catalog it, and apply b2s. */
    if (ch_write_file(geom_tmp, work->p, work->len) != 0)
        ch_die("cannot write geometry temp: %s", geom_tmp);
    ch_hfs_open(geom_tmp, v2);
    {
        ch_hfs_file *files = NULL;
        size_t n = ch_hfs_catalog(v2, &files);
        ch_b2s_apply(work, v2, files, n, 0, op); /* +13: OP 03-15 (pm7500) / OP 15-27 (gossamer) */
        ch_hfs_free_catalog(files, n);
    }
    printf("stage 4a: b2s batches applied (reference op counter %d)\n", *op);
}

/* ------------------------------------------------------------------ one machine's full comparison
 * Runs stages 1 -> 4a for one machine, relocates every target (two-phase move + single-extent
 * assert), applies the ported ops to an untouched baseline copy and to the relocated copy, then checks
 * (a) the ops left every former extent untouched and (b) every target's data + resource forks are
 * identical between the two runs. Returns the number of failing checks (0 = clean). */
static int run_machine(const char *src, int gossamer, int corrupt, const char *geom_tmp)
{
    ch_buf work, base;
    ch_hfs v2;
    ch_stage4b_inputs in;
    ch_buf *base_d, *base_r, *mov_d, *mov_r;
    ch_buf added_base[2 * MAX_ADDED], added_mov[2 * MAX_ADDED];
    size_t t;
    int failures = 0;
    int op = 0;
    /* Full reference list: pm7500 = 53 numbered ops (staging + b2s batch + every stage-4b
     * install through op 53 add_keepsake), gossamer = 66 numbered ops (same installs plus
     * gossamer_identity; expand is numbered there). The hook must run the whole list, not
     * silently apply nothing. (50/63 until 2026-12-19, when B4 batch 1 added two library
     * fixes: F-31, F-33; 53/66 with F-34; 54/67 with F-30; 55/68 with F-32; 57/70 with the About and CoreMenu ops; system_menus_add deferred 2026-12-20; 59/72 with the batch-3 interfacelib_newgestaltvalue and draglib_tegethiliteregion ops; 60/73 with menus_divider_leading_hyphen, FBB-18; 63/76 with soundbundle_queue_full_interrupts, menus_showmenu_once and commtoolbox_c_order_glue, FBB-16/17/15; 64/77 with memory_purge_debugger_and_memazerr, FBB-19, 2026-12-21; 65/78 with files_getdiraccess_enable, F-39, 2026-12-21; 67/80 with fscommon_mapped_eof_growth and coreresources_exact_length, FBB-20, 2026-12-21; 68/81 with appleeventslib_null_target, F-40, 2026-12-21; 71/84 with coreresources_map_body_check, fontobjects_directory_check and patches_unimplemented_trap_set, F-35/36, F-37 and FBB-14, 2026-12-22; 72/85 with lowmem_hwcfgflags, FBB-14, 2026-12-22; 73/86 with appleeventslib_handler_result_sign, FBB-21, 2026-12-22; 74/87 with emulator_ostrap_spelling_retry, FBB-23, 2026-12-22; 75/88 with patches_shared_record_copy, FBB-22, 2026-12-22; 80/93 with windows_context_layer_type, windows_float_wdef_class, resources_rejoin_chain_priority, privateinterfacelib_fragregisterfilelibs and appleeventslib_desc_info_owner, F-41 to F-45, 2026-12-22; 81/94 with resources_decompress_limits, F-38, 2026-12-22; 82/95 with finder_keep_start_folder, F-46, 2026-12-22; 91/104 with fbufati_setsyncs_crtc, menus_item_title_release, gx_reset_public_entry_depth, nvram_heathrow_direct, files_async_record_release, displays_apply_saved_prefs, quickdrawtext_narrow_glyphs, theme_bw_picture_lists and appearancebundle_frame_rings; 93/106 with sound_family_output_info and sound_component_volume (B4 batch 12 merge); 96/109 with power_family_install, sound_output_install and sounds_monitors_install; 97/110 with systemprocess_one_finder, F-55, 2026-12-22; 98/111 with quickdraw_clip_row_end, F-59; 100/113 with shutdown_helper_install and finder_shutdown_asks, F-58; 101/114 with quickdraw_16to32_left_out_dots, 2026-12-23; 102/115 with disk_rest, B4 batch 14.) 103/116 with files_allocate_count; 105/118 with components_connection_list and sound_shared_output; 107/120 with sleep_helper_install and finder_sleep_item; 108/121 with energy_install; then B4 batch 15: hfsfs_busy_unmount_mark, lists_missing_cell_length, resources_map_changed, coreresources_tree_links, resources_renamed_lookup, lists_last_click_glue and intermediatelibs_struct_results: 116/129; quicktime_library_install, item L14: 117/130.) Then psmotherboard_gc_bat_supervisor, gossamer only: 117/131. Then placeholder_panels_install, the 23 placeholder control panels: 118/132; aedatamodel_list_coercion, X1: 119/133; finder_resolve_alias_tokens, F-70: 120/134; small_panels_install, 2026-12-24, one more (both counts). themes_default_menu_scroll_arrows, 2026-12-24, one more (both counts); old_monitors_panel_remove, one more; usb_family_install, one more; palettes_unlock_ctable, one more; start_library_install, shutdown_warning_install, navigation_documents_folder and nvram_server_read_reply, four more; gx_window_clip_follows_visrgn, one more. Then hfsfs_paging_limit_protect (L19 and X4), one more (both counts). F-75: components_moved_table and components_moved_instances, two more (both counts). F-73 (B4 batch 20): ProcessServer's request checks, one more (both counts). NameRegistryServer's size check, one more (both counts). With nvram_server_read_reply, one more. With the NVRAMServer and DeviceManagerServer request checks, two more. With soundfamily_request_checks, one more. The F-73 checks of FrameBufferServer and NotificationServer add two. The F-73 checks of EPPCServer and ADBServer add two. The F-73 checks of SimpleSerialServer and SCSIServer add two. B4 batch 20 input package: 2 more. B4 batch 20 libs: 1 more. B4 batch 20 clock and Control Strip: 2 more. B4 batch 20 Recent Items: 2 more. B4 batch 20 disks: 1 more. B4 batch 20 Startup Disk: 1 more. F-82: synchronization_waiter_leave, one more (both counts). B4 batch 21: panel_icons_install, one more (both counts); finder_about_layout (the About This Macintosh window), last, one more (both counts). */
    /* B4 batch 22: the network group (F-80 and the TCP/IP panel among it) has the gate "not Gossamer", so the pm7500 gets
     * all eight (184 + 8 = 192) and the G3 none (198); kernelcore_stack_pop_atomic is one more on both;
     * page_allocator_rebuild is one more on both. */
    const int expect_ops = gossamer ? 200 : 194;

    printf("=== machine=%s (gossamer=%d) ===\n", gossamer ? "gossamer" : "pm7500", gossamer);
    build_stage4a(src, &work, &v2, geom_tmp, &op, gossamer);

    /* Baseline: apply the ported ops to an untouched copy of the post-b2s image. */
    ch_buf_init(&base);
    ch_buf_put(&base, work.p, work.len);
    memset(&in, 0, sizeof in);
    in.finder_title = "Appalachia";
    in.gossamer = gossamer;
    in.bss_pef = GOLDENPATCH_TEST_BSS_PEF; /* canonical PEFs, paths from CMake */
    in.vectors_pef = GOLDENPATCH_TEST_VECTORS_PEF;
    in.gestalt_pef = GOLDENPATCH_TEST_GESTALT_PEF;
    in.system_dir = GOLDENPATCH_TEST_SYSTEM_DIR;
    in.quicktime_library = GOLDENPATCH_TEST_QUICKTIME_LIB;
    in.ram_ceiling_mb = gossamer ? 768 : 1024; /* the machine default goldenpatch.c accepts (frozen F28_DEFAULT_CEILING) */
    {
        int op_n = op; /* seed with the post-4a reference number (15 pm7500 / 27 gossamer) */
        int fin = ch_stage4b_test_apply_ported(&base, &v2, &in, &op_n);
        printf("stage 4b baseline: ops applied through %d (expect %d)\n", fin, expect_ops);
        if (fin != expect_ops) {
            printf("FAIL: baseline ran through op %d, expected %d (op count mismatch)\n",
                   fin, expect_ops);
            failures++;
        }
    }

    base_d = ch_xmalloc_array(n_moved_targets, sizeof(ch_buf));
    base_r = ch_xmalloc_array(n_moved_targets, sizeof(ch_buf));
    mov_d = ch_xmalloc_array(n_moved_targets, sizeof(ch_buf));
    mov_r = ch_xmalloc_array(n_moved_targets, sizeof(ch_buf));
    for (t = 0; t < n_moved_targets; t++)
        extract_forks(&base, &v2, moved_targets[t], &base_d[t], &base_r[t]);
    extract_added(&base, &v2, added_base, gossamer);
    if (gossamer)
        failures += check_g3_old_files(&base, &v2);
    ch_buf_free(&base);

    /* Moved: two-phase relocation. Phase 1 allocates every target's new location and snapshots the
     * former extents; phase 2 frees all former extents only AFTER every allocation, so no relocation
     * ever lands in a former extent (which would invalidate the old-location check). Then assert each
     * fork is a single fresh extent, run the ops, and verify the ops left every former extent alone. */
    g_n_moves = 0;
    for (t = 0; t < n_moved_targets; t++)
        move_alloc(&work, &v2, moved_targets[t]);
    for (t = 0; t < n_moved_targets; t++)
        move_free_old(&work, &v2, &g_moves[t]);
    failures += assert_moves_valid(&work, &v2);
    if (corrupt) {
        /* Canary: a different Finder title makes the moved run's Finder fork genuinely differ, so the
         * comparison must catch it — this run is EXPECTED to fail, proving the check is not vacuous. */
        in.finder_title = "Zppalachia";
        printf("canary: moved run uses a different Finder title; failure is expected\n");
    }
    {
        int op_n = op; /* same post-4a reference seed as the baseline run */
        int fin = ch_stage4b_test_apply_ported(&work, &v2, &in, &op_n);
        printf("stage 4b moved: ops applied through %d (expect %d)\n", fin, expect_ops);
        if (fin != expect_ops) {
            printf("FAIL: moved run applied through op %d, expected %d "
                   "(op count mismatch under relocation)\n",
                   fin, expect_ops);
            failures++;
        }
    }
    for (t = 0; t < g_n_moves; t++)
        failures += check_old_unchanged(&work, &v2, &g_moves[t]);
    for (t = 0; t < n_moved_targets; t++)
        extract_forks(&work, &v2, moved_targets[t], &mov_d[t], &mov_r[t]);
    extract_added(&work, &v2, added_mov, gossamer);
    ch_hfs_close(&v2);

    /* File-level comparison: identical content at a different allocation layout. */
    for (t = 0; t < n_moved_targets; t++) {
        if (base_d[t].len != mov_d[t].len ||
            (base_d[t].len != 0 && memcmp(base_d[t].p, mov_d[t].p, base_d[t].len) != 0)) {
            printf("FAIL: %s data fork differs (baseline %zu B vs moved %zu B)\n", moved_targets[t],
                   base_d[t].len, mov_d[t].len);
            failures++;
        } else if (base_r[t].len != mov_r[t].len ||
                   (base_r[t].len != 0 && memcmp(base_r[t].p, mov_r[t].p, base_r[t].len) != 0)) {
            printf("FAIL: %s resource fork differs (baseline %zu B vs moved %zu B)\n", moved_targets[t],
                   base_r[t].len, mov_r[t].len);
            failures++;
        } else {
            printf("ok: %-46s identical after relocation (data %zu B, resource %zu B)\n",
                   moved_targets[t], base_d[t].len, base_r[t].len);
        }
    }

    failures += compare_added(added_base, added_mov) + g_failures_added;
    g_failures_added = 0;
    free_added(added_base);
    free_added(added_mov);

    for (t = 0; t < n_moved_targets; t++) {
        ch_buf_free(&base_d[t]);
        ch_buf_free(&base_r[t]);
        ch_buf_free(&mov_d[t]);
        ch_buf_free(&mov_r[t]);
    }
    free(base_d);
    free(base_r);
    free(mov_d);
    free(mov_r);
    for (t = 0; t < g_n_moves; t++) {   /* release the old-location snapshots */
        ch_buf_free(&g_moves[t].snap_d);
        ch_buf_free(&g_moves[t].snap_r);
    }
    ch_buf_free(&work);
    return failures;
}

/* ------------------------------------------------------------------ coverage transparency
 * Prints the explicit list of frozen reference ops this test exercises under relocation and the ones
 * it does not, with the reason for each — the reviewer's requested uncovered-ops list. Names are taken
 * verbatim from golden_ops_ref_pm7500.txt / golden_ops_ref_gossamer.txt. */
static void print_coverage_note(void)
{
    printf("relocation coverage:\n");
    printf("  covered under relocation (ported stage4b ops whose targets are the moved files):\n");
    printf("    finder_menu_title, blue_box_vectors, obit_interaction, hilists_menuproc_guard,\n");
    printf("    files_zero_write, hfsfs_mapped_append, processes_exit_hook, resources_term_close,\n");
    printf("    resources_shadow_map, windows_dead_stack_windows, aelib_coercion_fix,\n");
    printf("    mixedmode_zero_fill, textcommon_nil_out_guard, menus_nil_out_guard, menus_mdef0_menuproc,\n");
    printf("    memory_handle_check, patchesserver_nil_guard, patches_trap_hook, qtdil_weak_import,\n");
    printf("    dialogs_classic_focus, quickdraw_gqg_guard, navigation_default_location,\n");
    printf("    navigation_putname_select, fscommon_trash_closed_buffers, fontobjects_keep_family_set,\n");
    printf("    interrupt_wrappers_full_context, inputdevices_name_from_record, devices_refnum0_badunit,\n");
    printf("    sound_family_output_info, sound_component_volume,\n");
    printf("    kernelcore_evnt_max, kernelcore_msg_timer_cancel, kernelcore_stack_pop_atomic, early_pool_for_ceiling, gestalt_hardware_hook, block_storage_server,\n");
    printf("    add_vectors_file, add_gestalt_library, add_keepsake (the files they add are compared\n");
    printf("    by logical fork content: their siblings are relocated and their blocks land elsewhere)\n");
    printf("    (plus gossamer_identity, gossamer only)\n");
    printf("  NOT covered under relocation:\n");
    printf("    - staging_copy, expand: structural stages that run before relocation by design\n");
    printf("    - b2s_Timer, b2s_OpenTptATalk, b2s_MemAllocatorGlobals, b2s_MemAllocators,\n");
    printf("      b2s_Quickdraw_F01, b2s_Quickdraw_F24q, b2s_Finder, b2s_Windows_F04, b2s_IconServer,\n");
    printf("      b2s_Navigation, b2s_Dialogs, b2s_Windows_F23a, b2s_Windows_F23b (13 b2s ops):\n");
    printf("      applied in stage 4a BEFORE relocation; verified by the normal gate's per-op hashes\n");
    printf("    - the 12 gossamer winref prepatch sites: pre-expansion, before relocation by design\n");
}

int main(int argc, char **argv)
{
    const char *src;
    const char *stage_dir = NULL;
    int corrupt = 0;
    int failures;
    int i;

    ch_set_progname("test_goldenpatch_moved_file");
    if (argc < 2) {
        fprintf(stderr, "usage: %s <b2-source.img> [stage-dir] [--corrupt]\n", argv[0]);
        return 2;
    }
    src = argv[1];
    for (i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--corrupt") == 0) {
            corrupt = 1;
        } else if (stage_dir == NULL) {
            stage_dir = argv[i];
        } else {
            fprintf(stderr, "usage: %s <b2-source.img> [stage-dir] [--corrupt]\n", argv[0]);
            return 2;
        }
    }
    if (stage_dir == NULL)
        stage_dir = ".";

    /* Stage the 256 MiB geometry temps on disk under the build tree (CTest passes a build-dir path),
     * never /tmp, so a crash that bypasses atexit leaves the leak on disk, not in RAM (Claude ruling
     * 2026-12-14 22:05, same rule as goldenpatch's portability item). Fixed names, no getpid (MSVC
     * portability): CTest gives this test a dedicated staging dir, so the names cannot collide. */
    if (ch_mkdirs(stage_dir) != 0)
        ch_die("cannot create staging dir: %s", stage_dir);
    g_geom_tmp_pm = ch_path_join(stage_dir, "goldenpatch-moved-pm.img");
    g_geom_tmp_gs = ch_path_join(stage_dir, "goldenpatch-moved-gs.img");
    atexit(cleanup_geom);

    /* Both machines in one binary: pm7500 (no prepatches) then gossamer (twelve winref prepatches
     * pre-expansion, so gossamer_identity's SHA guard sees the patched PSMotherboard). */
    failures = run_machine(src, 0, corrupt, g_geom_tmp_pm);
    failures += run_machine(src, 1, corrupt, g_geom_tmp_gs);

    print_coverage_note();

    if (failures != 0) {
        printf("MOVED-FILE TEST FAILED: %d check(s) failed\n", failures);
        return 1;
    }
    printf("MOVED-FILE TEST PASSED: both machines, all %zu targets identical after relocation "
           "(old locations untouched)\n", n_moved_targets);
    return 0;
}