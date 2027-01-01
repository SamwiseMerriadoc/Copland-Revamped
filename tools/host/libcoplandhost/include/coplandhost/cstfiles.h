/*
 * cstfiles.h — libcoplandhost: a CST run's files and helper processes (ADR-0009 Phase 4, third `cstd`
 * slice). POSIX only. Port of the run directory, hashing, git provenance, results read-back and disk
 * retention code of the Python harness.
 */
#ifndef COPLANDHOST_CSTFILES_H
#define COPLANDHOST_CSTFILES_H

#include <coplandhost/buf.h>
#include <coplandhost/cstreport.h>

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Runs argv (found on PATH) to its end. home, when not NULL, replaces HOME. out receives stdout and errout
 * stderr; a NULL one is inherited. Returns the exit status, 128 + signal, or -1 when it could not start. */
int ch_proc_run(const char *const *argv, const char *home, ch_buf *out, ch_buf *errout);
/* The same, but the program is killed after seconds (0 = no limit); -1 then. */
int ch_proc_run_limited(const char *const *argv, const char *home, ch_buf *out, ch_buf *errout,
                        double seconds);

/* 1 when name is an executable file on PATH. */
int ch_on_path(const char *name);

/* SHA-256 of a regular file as 64 hex digits. Returns 0, or -1. */
int ch_sha256_path(const char *path, char out[65]);

/* Creates <runs_dir>/<stamp>_<name>, or ..._2, _3 when taken (mkdir decides, so two runs never share a
 * directory). Returns 0 with the path in out, or -1 with errno set. */
int ch_cst_make_run_dir(const char *runs_dir, const char *stamp, const char *name, char *out, size_t cap);

/* commit and branch (empty when unknown) and dirty (1, 0, -1 unknown) of the checkout at repo. */
void ch_cst_git(const char *repo, char commit[64], char branch[256], int *dirty);

/* The guest-written "CST Results" file of the image (hfsutils, HOME in a new folder under scratch_dir).
 * Returns 0 with the file in out (MacRoman), or -1 when there is none. */
int ch_cst_read_results(const char *image, const char *scratch_dir, ch_buf *out);

typedef struct {
    ch_cst_disk rec; /* for the report; points into this struct */
    char disk[4096], kept[4100], sha[65], error[512];
} ch_cst_retained;

/* Post-run disk retention: keep (zstd -12 --long=27, the original removed only after the test and the
 * size check pass) or delete one disk image. rec.present is 0 when there is no such file. On an error the
 * disk stays where it is and the record says why. */
void ch_cst_retain_disk(const char *path, int keep, ch_cst_retained *r);

/* Writes path through path.tmp and a rename. Returns 0, or -1 with errno set and no partial file. */
int ch_write_file_atomic(const char *path, const void *data, size_t n);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_CSTFILES_H */
