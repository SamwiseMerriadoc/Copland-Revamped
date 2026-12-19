/* SPDX-License-Identifier: GPL-2.0-or-later
 * gp_fetch.h — Golden Patcher PROTOTYPE: fetch the patch files and the documentation from the
 * project's GitHub repository, on demand (owner, 2026-12-18).
 *
 * Nothing here runs unless a front end calls gp_fetch(): no connection at start-up, none during
 * or after a build. One call makes three GitHub API requests (commit, commit date, file list) and
 * then downloads only the files that are new or changed since the last call.
 */
#ifndef GP_FETCH_H
#define GP_FETCH_H

#include "gp_core.h"

#define GP_REPO_OWNER "SamwiseMerriadoc"
#define GP_REPO_NAME "Copland-Revamped"

typedef struct {
    char commit[41];        /* commit the files were taken from */
    char commit_date[32];   /* its date, ISO 8601 (UTC), e.g. 2026-12-19T01:33:46Z */
    char fetched[32];       /* local time of the download, YYYY-MM-DD HH:MM */
    int patch_files;        /* files in the snapshot the build uses */
    int doc_files;          /* files in the documentation ZIP */
    int downloaded;         /* files actually transferred by this call (the rest were cached) */
    int links_rewritten;    /* documentation links pointed at GitHub because they leave the ZIP */
    char snapshot[4096];    /* <cache>/snapshot: repo-relative patch files (gp_options.files_root) */
    char docs_zip[4096];    /* <cache>/Copland_Documentation_<commit12>.zip */
} gp_snapshot;

typedef void (*gp_progress_fn)(void *ud, double fraction, const char *what);

/* $XDG_CACHE_HOME/copland-patcher or ~/.cache/copland-patcher (malloc'd). */
char *gp_default_cache_dir(void);

/* Connect to GitHub and bring the cache up to date. `cancel` is a GCancellable* or NULL.
 * Returns 0 on success; on failure a reason has been logged and the previous snapshot, if any,
 * is still intact. Blocking: run it on a worker thread. */
int gp_fetch(const char *cache_dir, gp_log_fn log, gp_progress_fn progress, void *ud, void *cancel,
             gp_snapshot *out);

/* Read what the last successful gp_fetch() left in the cache. No network access.
 * Returns 0 if a complete snapshot is there, -1 if not. */
int gp_snapshot_load(const char *cache_dir, gp_snapshot *out);

/* The commit's day (YYYY-MM-DD) in the user's own time zone; commit_date itself is UTC. */
void gp_snapshot_local_day(const gp_snapshot *s, char *out, size_t outn);

#endif
