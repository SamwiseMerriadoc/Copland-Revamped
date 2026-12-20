/*
 * shotarchive.h — libcoplandhost: copy a captured guest screenshot into the central screenshots/ repository
 * and index it (ADR-0009 Phase 4, second `cstd` slice; Claude, 2026-12-19). POSIX only.
 *
 * Port of tools/screenshots/screenshot_archive.py (the reference until the Phase 4 gate; owner directive
 * 2026-11-30: every screenshot is archived). Layout: <root>/<YYYY-MM-DD>/<run-id>[_<machine>]/<name>.png
 * plus one row per image in <root>/index.csv (date,run,machine,cpu,ram_mb,verdict,file,source,sha256).
 * An identical copy already archived under the name is not copied or indexed again; a changed one gets
 * <stem>_2<suffix>, _3, ... Archiving never stops a test run: errors are reported on stderr.
 *
 * Environment (as the reference):
 *   COPLAND_SCREENSHOT_ROOT        overrides the root the caller passes
 *   COPLAND_NO_SCREENSHOT_ARCHIVE  "1" disables archiving
 */
#ifndef COPLANDHOST_SHOTARCHIVE_H
#define COPLANDHOST_SHOTARCHIVE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Values for the index row; NULL fields are written empty. */
typedef struct {
    const char *cpu;
    const char *ram_mb;
    const char *verdict;
} ch_shot_meta;

/* Archives png.
 *   run_id:    the run's name; NULL takes the folder holding png (or the one above it when that folder is
 *              named "screenshots"). A name that does not start with YYYYMMDD_HHMMSS gets this process's
 *              start stamp in front.
 *   machine:   NULL or "" looks for "pm7500" or "pmg3dt" in the run name, then in png's path; else "unknown".
 *   root:      the screenshots/ folder (COPLAND_SCREENSHOT_ROOT wins over it).
 *   workspace: the folder that holds the repository; the index's "source" column is png's path relative
 *              to it (absolute when png lies outside). May be NULL.
 *   dest/dest_cap: receives the archived path.
 * Returns 1 when archived (or an identical copy was there already), 0 when archiving is disabled or png is
 * not a regular file, -1 on an error (message on stderr). */
int ch_shot_archive(const char *png, const char *run_id, const char *machine, const ch_shot_meta *meta,
                    const char *root, const char *workspace, char *dest, size_t dest_cap);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_SHOTARCHIVE_H */
