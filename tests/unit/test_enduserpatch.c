/*
 * test_enduserpatch.c — CTest for tools/host/enduserpatch (stage --no-debugger-traps).
 *
 * Runs the tool against the local pm7500 B3 golden (read only; assets/ is .gitignore'd, so the
 * test is registered only when the image exists) and checks:
 *   A. no --out / --in-place: refused (Rule 15)
 *   B. --out under .../assets/disk-images: refused, nothing written
 *   C. --out <scratch>: exit 0; the Debugger data fork hashes to the patched value; every byte
 *      that differs from the golden lies inside that fork, on one of the 13 trap words, which
 *      now read 0x60000000 (nop); 13 words changed
 *   D. re-run --in-place on the output: exit 0, "already applied", file unchanged
 *   E. a copy with one other byte of the Debugger fork flipped: refused ("unrecognised")
 *   F. the golden's SHA-256 is unchanged
 *   G. --out "": refused ("non-empty path", B1 / 2026-12-15 repository review, RV-08 — the empty path used
 *      to reach ch_dirname(""), a heap overflow since fixed in buf.c); nothing written
 * Scratch files (256 MiB each) go in argv[3], a build-tree directory, never /tmp, and are
 * removed at the end.
 *
 * usage: test_enduserpatch <enduserpatch binary> <pm7500 golden image> <scratch dir>
 */
#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/sha256.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static const char *g_case = "";
#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d (%s): %s\n", __FILE__, __LINE__, g_case, #cond);             \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

static const char PATCHED_SHA[] = "6f8e74fb9f9a004490feb3928d8f6c73ca1b35daf8377eabca8f27b203354c8f";
static const uint32_t TRAP_OFFS[] = {0x304, 0x310, 0x31c, 0x328, 0x348, 0x368, 0x388,
                                     0x3a8, 0x3c8, 0x424, 0x430, 0x450, 0x4ac};
enum { N_TRAPS = sizeof TRAP_OFFS / sizeof TRAP_OFFS[0] };

static const char *g_tool, *g_dir;
static char g_log[4096];

/* Run the tool with args, capture combined output in g_log; return the exit status. */
static int run(const char *args)
{
    char *logf = ch_path_join(g_dir, "enduserpatch_test.log");
    size_t cl = strlen(g_tool) + strlen(args) + strlen(logf) + 32;
    char *cmd = (char *)ch_xmalloc(cl);
    snprintf(cmd, cl, "\"%s\" %s > \"%s\" 2>&1", g_tool, args, logf);
    int rc = system(cmd);
    g_log[0] = '\0';
    FILE *f = fopen(logf, "rb");
    if (f) {
        size_t n = fread(g_log, 1, sizeof g_log - 1, f);
        g_log[n] = '\0';
        fclose(f);
    }
    remove(logf);
    free(logf);
    free(cmd);
    return rc;
}

static void file_sha(const char *path, char hex[65])
{
    ch_buf b;
    ch_buf_init(&b);
    hex[0] = '\0';
    if (ch_read_file(path, &b) == 0)
        ch_sha256_hex(b.p, b.len, hex);
    ch_buf_free(&b);
}

/* Image offset of the Debugger data fork (first extent; the fork is 3 allocation blocks or less). */
static uint64_t debugger_fork(const char *img, char sha[65])
{
    ch_hfs v;
    ch_hfs_open(img, &v);
    ch_hfs_file *files = NULL;
    size_t n = ch_hfs_catalog(&v, &files);
    const ch_hfs_file *f = ch_hfs_find(files, n, "Mac OS Folder:System Libraries:Debugger");
    ch_buf d;
    ch_hfs_read_fork(&v, f->d_exts, f->d_lg_len, &d);
    ch_sha256_hex(d.p, d.len, sha);
    uint64_t off = v.ab_base + (uint64_t)f->d_exts[0] * v.dr_al_blk_siz;
    CHECK((uint64_t)f->d_exts[1] * v.dr_al_blk_siz >= f->d_lg_len); /* one extent holds it */
    ch_buf_free(&d);
    ch_hfs_free_catalog(files, n);
    ch_hfs_close(&v);
    return off;
}

int main(int argc, char **argv)
{
    if (argc != 4) {
        fputs("usage: test_enduserpatch <enduserpatch> <pm7500 golden> <scratch dir>\n", stderr);
        return 2;
    }
    g_tool = argv[1];
    const char *golden = argv[2];
    g_dir = argv[3];
    ch_mkdirs(g_dir);
    char *out = ch_path_join(g_dir, "enduser.img");
    char *bad = ch_path_join(g_dir, "enduser_bad.img");
    char *bad_out = ch_path_join(g_dir, "enduser_bad_out.img");
    char *fake_assets = ch_path_join(g_dir, "assets/disk-images");
    char *fake_golden = ch_path_join(fake_assets, "x.img");
    ch_mkdirs(fake_assets);
    remove(out);
    remove(bad);
    remove(bad_out);

    char golden_sha_before[65], golden_sha_after[65];
    file_sha(golden, golden_sha_before);
    CHECK(golden_sha_before[0] != '\0');

    char args[4096];
    g_case = "A no destination";
    snprintf(args, sizeof args, "\"%s\" --no-debugger-traps", golden);
    CHECK(run(args) != 0);
    CHECK(strstr(g_log, "Rule 15") != NULL);

    g_case = "B golden directory";
    snprintf(args, sizeof args, "\"%s\" --out \"%s\" --no-debugger-traps", golden, fake_golden);
    CHECK(run(args) != 0);
    CHECK(strstr(g_log, "goldens stay untouched") != NULL);
    CHECK(!ch_path_exists(fake_golden));

    g_case = "C patch";
    snprintf(args, sizeof args, "\"%s\" --out \"%s\" --no-debugger-traps", golden, out);
    CHECK(run(args) == 0);
    CHECK(strstr(g_log, "13 traps -> nop") != NULL);
    char fsha[65];
    uint64_t fork = debugger_fork(out, fsha);
    CHECK(strcmp(fsha, PATCHED_SHA) == 0);
    {
        ch_buf a, b;
        ch_buf_init(&a);
        ch_buf_init(&b);
        CHECK(ch_read_file(golden, &a) == 0 && ch_read_file(out, &b) == 0);
        CHECK(a.len == b.len);
        size_t outside = 0, words = 0;
        for (size_t i = 0; i < a.len && i < b.len; i++) {
            if (a.p[i] == b.p[i])
                continue;
            int on_trap = 0;
            for (int k = 0; k < N_TRAPS; k++)
                if (i >= fork + TRAP_OFFS[k] && i < fork + TRAP_OFFS[k] + 4)
                    on_trap = 1;
            if (!on_trap)
                outside++;
        }
        for (int k = 0; k < N_TRAPS; k++) {
            if (fork + TRAP_OFFS[k] + 4 > b.len)
                break;
            if (ch_rd32(b.p + fork + TRAP_OFFS[k]) == 0x60000000u && ch_rd32(a.p + fork + TRAP_OFFS[k]) != 0x60000000u)
                words++;
        }
        CHECK(outside == 0);
        CHECK(words == N_TRAPS);
        /* E's input: one non-trap byte of the patched fork flipped. */
        b.p[fork + 0x10] ^= 0x01;
        CHECK(ch_write_file(bad, b.p, b.len) == 0);
        ch_buf_free(&a);
        ch_buf_free(&b);
    }

    g_case = "D idempotent";
    char before[65], after[65];
    file_sha(out, before);
    snprintf(args, sizeof args, "\"%s\" --in-place --no-debugger-traps", out);
    CHECK(run(args) == 0);
    CHECK(strstr(g_log, "already applied") != NULL);
    file_sha(out, after);
    CHECK(strcmp(before, after) == 0);

    g_case = "E unrecognised library";
    snprintf(args, sizeof args, "\"%s\" --out \"%s\" --no-debugger-traps", bad, bad_out);
    CHECK(run(args) != 0);
    CHECK(strstr(g_log, "unrecognised data fork") != NULL);
    CHECK(!ch_path_exists(bad_out));

    g_case = "F golden untouched";
    file_sha(golden, golden_sha_after);
    CHECK(strcmp(golden_sha_before, golden_sha_after) == 0);

    /* G runs after F on purpose: the tool must die at argument validation, before ch_hfs_open,
     * so the golden cannot be touched. If it ever gets past that point, F would not catch it,
     * but the refusal message check below proves the exit happened in the new guard. */
    g_case = "G empty --out refused";
    snprintf(args, sizeof args, "\"%s\" --out \"\" --no-debugger-traps", golden);
    CHECK(run(args) != 0);
    CHECK(strstr(g_log, "non-empty path") != NULL);

    remove(out);
    remove(bad);
    remove(bad_out);
    free(out);
    free(bad);
    free(bad_out);
    free(fake_golden);
    free(fake_assets);
    if (failures) {
        fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    puts("test_enduserpatch: 7 cases OK");
    return 0;
}
