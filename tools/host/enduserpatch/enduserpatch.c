/*
 * enduserpatch.c — end-user image stages (C99, ADR-0009 conventions).
 *
 * Applies changes that belong ONLY on end-user images: the images people install and run
 * themselves, with no debugger host on the serial port. Developer goldens and CST images must keep
 * the D11E4 debugger behaviour, so this tool refuses to write anywhere under assets/disk-images
 * (project Rule 15) and is never part of the golden path (goldenpatch).
 *
 * Stage --no-debugger-traps (owner decision 2026-12-15, Study C option (b);
 * documentation/research/findings/Study_C_Debugger_Free_Options_2026-12-15.md):
 *   In "Mac OS Folder:System Libraries:Debugger" (D11E4, 4,432 B, SHA-256 0309ad75…), the 13
 *   trap stubs behind DebugStr / DebugAssert / Debugger / SysBreak* end in `tw 20,r1,r1`
 *   (0x7e810808) or `tw 28,r1,r1` (0x7f810808) followed by `blr`. Each trap becomes `nop`
 *   (0x60000000), so the stub returns instead of entering the kernel's low-level debugger nub.
 *   With no host attached, that nub waits forever in ConnectToHost (the byte wait never times out
 *   in D11E4), which freezes the whole machine. Cost: assert and DebugStr messages are discarded.
 *   Kernel-internal breaks (KernelCore's own traps and forced breaks) are not affected.
 *
 * The library is accepted only when its data fork is byte-exact: the stock D11E4 hash (patched
 * here) or the already-patched hash (left as is, so the stage can be re-run). Anything else is
 * refused. Every site's old word is checked before it is written, the patched fork must hash to the
 * expected value, and the resource fork must be unchanged.
 *
 * usage: enduserpatch <src_img> (--out <dst_img> | --in-place) --no-debugger-traps
 */
#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/hfs_write.h"
#include "coplandhost/sha256.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char DEBUGGER_PATH[] = "Mac OS Folder:System Libraries:Debugger";
static const char DEBUGGER_STOCK_SHA[] = "0309ad75601d87f1661bd65ccf006aad170377a718a2b2f828224275e005e188";
static const char DEBUGGER_PATCHED_SHA[] = "6f8e74fb9f9a004490feb3928d8f6c73ca1b35daf8377eabca8f27b203354c8f";
enum { DEBUGGER_LEN = 4432 };

/* Data-fork offsets of the trap words (code section at file offset 0x300) and the word expected there. */
static const struct {
    uint32_t off, old;
} TRAPS[] = {
    {0x304, 0x7e810808}, {0x310, 0x7e810808}, {0x31c, 0x7e810808}, {0x328, 0x7e810808},
    {0x348, 0x7e810808}, {0x368, 0x7e810808}, {0x388, 0x7e810808}, {0x3a8, 0x7e810808},
    {0x3c8, 0x7e810808}, {0x424, 0x7e810808}, {0x430, 0x7f810808}, {0x450, 0x7f810808},
    {0x4ac, 0x7f810808},
};
enum { N_TRAPS = sizeof TRAPS / sizeof TRAPS[0] };
static const uint32_t PPC_NOP = 0x60000000u;

/* Rule 15: end-user output must never land among the goldens. */
static void refuse_golden_dir(const char *dst)
{
    char *dir = ch_dirname(dst);
    char *abs = ch_abspath(dir);
    for (char *p = abs; *p; p++)
        if (*p == '\\')
            *p = '/';
    if (strstr(abs, "/assets/disk-images") != NULL)
        ch_die("refusing to write an end-user image into %s (goldens stay untouched, Rule 15)", abs);
    free(abs);
    free(dir);
}

static int stage_no_debugger_traps(ch_hfs *v, ch_buf *img)
{
    ch_hfs_file *files = NULL;
    size_t n = ch_hfs_catalog(v, &files);
    const ch_hfs_file *f = ch_hfs_find(files, n, DEBUGGER_PATH); /* dies on zero or several */
    if (f->d_lg_len != DEBUGGER_LEN)
        ch_die("%s: data fork is %u B, expected %u B (not the D11E4 library)", DEBUGGER_PATH,
               (unsigned)f->d_lg_len, (unsigned)DEBUGGER_LEN);

    ch_buf data, rsrc_before, rsrc_after;
    ch_hfs_read_fork_buf(v, img, f->d_exts, f->d_lg_len, &data);
    ch_hfs_read_fork_buf(v, img, f->r_exts, f->r_lg_len, &rsrc_before);

    char sha[65], rsha_before[65], rsha_after[65];
    ch_sha256_hex(data.p, data.len, sha);
    ch_sha256_hex(rsrc_before.p, rsrc_before.len, rsha_before);
    int changed = 0;
    if (strcmp(sha, DEBUGGER_PATCHED_SHA) == 0) {
        printf("[no-debugger-traps] already applied: %s sha=%.16s\n", DEBUGGER_PATH, sha);
    } else if (strcmp(sha, DEBUGGER_STOCK_SHA) == 0) {
        for (int i = 0; i < N_TRAPS; i++) {
            uint32_t w = ch_rd32(data.p + TRAPS[i].off);
            if (w != TRAPS[i].old)
                ch_die("%s +0x%x: found 0x%08x, expected 0x%08x", DEBUGGER_PATH, (unsigned)TRAPS[i].off,
                       (unsigned)w, (unsigned)TRAPS[i].old);
            ch_wr32(data.p + TRAPS[i].off, PPC_NOP);
        }
        ch_sha256_hex(data.p, data.len, sha);
        if (strcmp(sha, DEBUGGER_PATCHED_SHA) != 0)
            ch_die("%s: patched fork hashes to %s, expected %s", DEBUGGER_PATH, sha, DEBUGGER_PATCHED_SHA);
        ch_hfs_write_fork(v, img, f->d_exts, data.p, data.len);
        changed = 1;
        printf("[no-debugger-traps] %d traps -> nop in %s: sha %.16s -> %.16s\n", N_TRAPS, DEBUGGER_PATH,
               DEBUGGER_STOCK_SHA, sha);
    } else {
        ch_die("%s: unrecognised data fork (sha256 %s); refusing to patch", DEBUGGER_PATH, sha);
    }

    /* The write must have touched the data fork only. */
    ch_hfs_read_fork_buf(v, img, f->r_exts, f->r_lg_len, &rsrc_after);
    ch_sha256_hex(rsrc_after.p, rsrc_after.len, rsha_after);
    if (strcmp(rsha_before, rsha_after) != 0)
        ch_die("%s: resource fork changed during the data-fork write", DEBUGGER_PATH);
    ch_buf data2;
    ch_hfs_read_fork_buf(v, img, f->d_exts, f->d_lg_len, &data2);
    ch_sha256_hex(data2.p, data2.len, sha);
    if (strcmp(sha, DEBUGGER_PATCHED_SHA) != 0)
        ch_die("%s: read-back hash %s differs from %s", DEBUGGER_PATH, sha, DEBUGGER_PATCHED_SHA);

    ch_buf_free(&data2);
    ch_buf_free(&rsrc_after);
    ch_buf_free(&rsrc_before);
    ch_buf_free(&data);
    ch_hfs_free_catalog(files, n);
    return changed;
}

int main(int argc, char **argv)
{
    ch_set_progname("enduserpatch");
    const char *src = NULL, *out = NULL;
    int in_place = 0, no_traps = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--out") == 0) {
            if (i + 1 >= argc)
                ch_die("--out requires a value");
            out = argv[++i];
        } else if (strcmp(a, "--in-place") == 0) {
            in_place = 1;
        } else if (strcmp(a, "--no-debugger-traps") == 0) {
            no_traps = 1;
        } else if (a[0] == '-' && a[1] != '\0') {
            ch_die("unknown option %s", a);
        } else if (!src) {
            src = a;
        } else {
            ch_die("unexpected argument %s", a);
        }
    }
    if (!src || !no_traps) {
        fputs("usage: enduserpatch <src_img> (--out <dst_img> | --in-place) --no-debugger-traps\n", stderr);
        return 2;
    }
    if (!out && !in_place)
        ch_die("Refusing in-place write without --in-place or distinct --out path (Rule 15)");
    /* B1 / 2026-12-15 repository review, RV-08: an empty --out used to flow into ch_dirname("") (a heap
     * overflow, since fixed in buf.c) and then try to write to "". Refuse it here. */
    if (out && out[0] == '\0')
        ch_die("--out requires a non-empty path");
    const char *dst = out ? out : src;
    char *src_abs = ch_abspath(src), *dst_abs = ch_abspath(dst);
    if (out && strcmp(src_abs, dst_abs) == 0 && !in_place)
        ch_die("Refusing src == dst write without explicit --in-place (Rule 15)");
    refuse_golden_dir(dst);

    ch_hfs v;
    ch_hfs_open(src, &v);
    ch_buf img;
    ch_buf_init(&img);
    if (ch_read_file(src, &img) != 0)
        ch_die("cannot read %s", src);
    if (img.len < v.size)
        ch_die("%s: short read", src);

    int changed = stage_no_debugger_traps(&v, &img);
    ch_hfs_close(&v);

    if (changed || strcmp(src_abs, dst_abs) != 0) {
        if (ch_write_file(dst, img.p, img.len) != 0)
            ch_die("cannot write %s", dst);
    }
    char isha[65];
    ch_sha256_hex(img.p, img.len, isha);
    printf("[ENDUSER OK] %s sha256=%s\n", dst, isha);
    ch_buf_free(&img);
    free(src_abs);
    free(dst_abs);
    return 0;
}
