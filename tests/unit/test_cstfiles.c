/*
 * test_cstfiles.c — CTest (POSIX) for a CST run's files: run directory naming, SHA-256 of a file, retention
 * of a small synthetic disk (compressed, deleted, absent, without zstd) and the atomic report write.
 * Usage: test_cstfiles <work directory>
 */
#define _DEFAULT_SOURCE 1
#include <coplandhost/cstfiles.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) {                                                          \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            failures++;                                                         \
        }                                                                       \
    } while (0)

/* 64 KiB of a repeating pattern */
static void make_disk(const char *path)
{
    static unsigned char d[65536];
    size_t i;
    for (i = 0; i < sizeof d; i++)
        d[i] = (unsigned char)(i / 512);
    CHECK(ch_write_file(path, d, sizeof d) == 0);
}

int main(int argc, char **argv)
{
    char runs[1024], a[2048], b[2048], disk[2200], sha[65], want[65];
    ch_cst_retained r;
    ch_buf out;
    const char *old_path;

    if (argc != 2)
        return 2;
    snprintf(runs, sizeof runs, "%s/%ld/runs", argv[1], (long)getpid());
    CHECK(ch_cst_make_run_dir(runs, "20261223_010203", "cst_pm7500_all", a, sizeof a) == 0);
    CHECK(strcmp(ch_basename(a), "20261223_010203_cst_pm7500_all") == 0);
    CHECK(ch_cst_make_run_dir(runs, "20261223_010203", "cst_pm7500_all", b, sizeof b) == 0);
    CHECK(strcmp(ch_basename(b), "20261223_010203_cst_pm7500_all_2") == 0);
    CHECK(ch_cst_make_run_dir(runs, "20261223_010203", "cst_pm7500_all", b, sizeof b) == 0);
    CHECK(strcmp(ch_basename(b), "20261223_010203_cst_pm7500_all_3") == 0);

    snprintf(disk, sizeof disk, "%s/scratch.img", a);
    make_disk(disk);
    CHECK(ch_sha256_path(disk, want) == 0);
    CHECK(ch_sha256_path(a, sha) == -1); /* a directory */

    ch_cst_retain_disk(disk, 1, &r);
    CHECK(r.rec.present && r.rec.size == 65536 && r.rec.sha256 && strcmp(r.rec.sha256, want) == 0);
    if (ch_on_path("zstd")) {
        const char *unpack[] = { "zstd", "-q", "-d", "--long=27", NULL, "-o", NULL, NULL };
        CHECK(!r.rec.error && r.rec.kept && strstr(r.rec.kept, "scratch.img.zst") != NULL);
        CHECK(!ch_path_exists(disk) && !r.rec.deleted);
        unpack[4] = r.kept;
        unpack[6] = disk;
        CHECK(ch_proc_run(unpack, NULL, NULL, NULL) == 0);
        CHECK(ch_sha256_path(disk, sha) == 0 && strcmp(sha, want) == 0);
    }

    /* without zstd the disk is kept as it is */
    make_disk(disk);
    old_path = getenv("PATH");
    snprintf(b, sizeof b, "%s", old_path ? old_path : "");
    CHECK(setenv("PATH", "/nonexistent", 1) == 0);
    ch_cst_retain_disk(disk, 1, &r);
    CHECK(setenv("PATH", b, 1) == 0);
    CHECK(r.rec.present && r.rec.kept && strcmp(r.rec.kept, disk) == 0 && r.rec.note && ch_path_exists(disk));

    ch_cst_retain_disk(disk, 0, &r);
    CHECK(r.rec.present && r.rec.deleted && !r.rec.kept && !ch_path_exists(disk));
    ch_cst_retain_disk(disk, 1, &r);
    CHECK(!r.rec.present);

    snprintf(disk, sizeof disk, "%s/report.json", a);
    CHECK(ch_write_file_atomic(disk, "{}\n", 3) == 0);
    ch_buf_init(&out);
    CHECK(ch_read_file(disk, &out) == 0 && out.len == 3 && memcmp(out.p, "{}\n", 3) == 0);
    ch_buf_free(&out);
    snprintf(disk, sizeof disk, "%s/none/report.json", a);
    CHECK(ch_write_file_atomic(disk, "{}\n", 3) == -1);

    {
        const char *fail[] = { "sh", "-c", "printf out; printf err >&2; exit 3", NULL };
        const char *none[] = { "/nonexistent/program", NULL };
        ch_buf o, e;
        ch_buf_init(&o);
        ch_buf_init(&e);
        CHECK(ch_proc_run(fail, NULL, &o, &e) == 3 && o.len == 3 && e.len == 3);
        CHECK(ch_proc_run(none, NULL, &o, &e) == 127);
        ch_buf_free(&o);
        ch_buf_free(&e);
    }
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures != 0;
}
