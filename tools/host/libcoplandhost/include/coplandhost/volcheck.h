/*
 * volcheck.h — libcoplandhost: did a run damage its disk? (ADR-0009 exit gate, 2026-12-23.) The hfscheck
 * problems of the post-run disk that the source image did not have already. cstd and cmprun fail a run on
 * any of them and keep the disk. Portable.
 */
#ifndef COPLANDHOST_VOLCHECK_H
#define COPLANDHOST_VOLCHECK_H

#include <coplandhost/hfs_check.h>
#include <coplandhost/jsonw.h>

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CH_VOL_LINES 10

typedef struct {
    int ok; /* 1: both images read, nothing new */
    size_t source_problems, disk_problems, n_new;
    char lines[CH_VOL_LINES][272]; /* the first new problems, "[code] text" */
    size_t n_lines;
    char error[240]; /* why the comparison could not be made, or empty */
} ch_vol_check;

/* The key under which a problem counts as the same one: the text; for the volume-wide totals, which move
 * whenever a file is written, the words and the size of the disagreement. */
void ch_vol_problem_key(const ch_hfs_msg *m, char *out, size_t cap);
void ch_vol_compare(const ch_hfs_check *source, const ch_hfs_check *disk, ch_vol_check *out);
/* Both images read only. An image that cannot be read gives ok = 0 with the reason in error. */
void ch_vol_check_images(const char *source, const char *disk, ch_vol_check *out);
/* The "volume_check" object, at the writer's place. */
void ch_vol_write(ch_jsonw *w, const ch_vol_check *v);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_VOLCHECK_H */
