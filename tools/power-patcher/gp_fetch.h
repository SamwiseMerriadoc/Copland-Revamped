/* SPDX-License-Identifier: GPL-2.0-or-later
 * gp_fetch.h — Power Patcher PROTOTYPE: fetch the patch files and the documentation from the
 * project's GitHub repository, on demand (owner, 2026-12-18).
 *
 * Nothing here runs unless a front end calls gp_fetch(): no connection at start-up, none during
 * or after a build. One call makes three GitHub API requests (commit, commit date, file list; a fourth, the file list of the
 * release commit, when the build is pinned to one that is not the newest) and
 * then downloads only the files that are new or changed since the last call.
 */
#ifndef GP_FETCH_H
#define GP_FETCH_H

#include "gp_core.h"

#define GP_REPO_OWNER "SamwiseMerriadoc"
#define GP_REPO_NAME "Copland-Revamped"

/* The commit the release was built from (40 hex digits), set at build time with
 * -DGP_PATCH_COMMIT=\"<sha>\". The patch files are downloaded at that commit, because the helper
 * programs shipped beside the program compile in the SHA-256 of those files; the documentation
 * always comes from the newest commit. Empty = not pinned (a local build): both from the newest. */
#ifndef GP_PATCH_COMMIT
#define GP_PATCH_COMMIT ""
#endif

/* "GP_PATCH_COMMIT=<sha>" (or "GP_PATCH_COMMIT=" when not pinned), kept in the program so that the
 * release workflow can read the pin from the built file (grep) and `--version` can show it. */
extern const char gp_pin_marker[];

typedef struct {
    char commit[41];        /* the DOCUMENTATION commit: the repository's newest commit at the last call */
    char patch_commit[41];  /* commit the PATCH files (snapshot) came from: GP_PATCH_COMMIT when the build
                             * is pinned to a release, else the same as `commit` */
    char commit_date[32];   /* the documentation commit's date, ISO 8601 (UTC), e.g. 2026-12-19T01:33:46Z */
    char fetched[32];       /* local time of the download, YYYY-MM-DD HH:MM */
    int patch_files;        /* files in the snapshot the build uses */
    int doc_files;          /* files in the documentation ZIP */
    int downloaded;         /* files actually transferred by this call (the rest were cached) */
    int links_rewritten;    /* documentation links pointed at GitHub because they leave the ZIP */
    char snapshot[4096];    /* <cache>/snapshot: repo-relative patch files (gp_options.files_root) */
    char docs_zip[4096];    /* <cache>/Copland_Documentation_<commit12>.zip */
} gp_snapshot;

typedef void (*gp_progress_fn)(void *ud, double fraction, const char *what);

/* $XDG_CACHE_HOME/power-patcher or ~/.cache/power-patcher (malloc'd). */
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
