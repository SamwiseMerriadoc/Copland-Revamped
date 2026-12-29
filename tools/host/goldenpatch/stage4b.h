/*
 * stage4b.h — goldenpatch: the stage-4b+ golden-path installs (ADR-0009 Phase 3).
 *
 * Port of the remaining build_golden_image() installs in tools/image-analysis/b2s_golden_patcher.py
 * (frozen @ 6899163), install by install in the reference order recorded by
 * build/goldenpatch_src/golden_ops_ref_{pm7500,gossamer}.txt. Each op is gated line-for-line
 * against the reference OP list (C per-op hash == reference line, both machines).
 *
 * The catalog is re-parsed from the current image bytes before every op, mirroring the frozen
 * per-install parse_hfs_volume() + _parse_catalog_raw() (earlier ops may have rewritten the
 * catalog fork, e.g. file-length fields).
 */
#ifndef COPLANDHOST_GOLDEN_STAGE4B_H
#define COPLANDHOST_GOLDEN_STAGE4B_H

#include <stddef.h>

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"

/* Golden-path inputs the stage-4b+ installs consume (already validated against the golden
 * path by goldenpatch.c before any work runs). */
typedef struct {
    const char *finder_title;   /* --finder-menu-title */
    const char *vectors_pef;    /* --blue-box-68k-vectors (canonical) */
    const char *gestalt_pef;    /* --gestalt-hardware (canonical) */
    const char *bss_pef;        /* --block-storage-server (canonical) */
    const char *system_dir;     /* --system-files: the folder with the project's own power, sound and panel PEFs */
    const char *quicktime_library; /* --quicktime-library: data fork of D11E4's complete QuickTimeLib (+ .rsrc) */
    const char *file_exchange_icon; /* --file-exchange-icon: LOCAL picture for the File Exchange panel (NULL: committed drawing) */
    long long ram_ceiling_mb;   /* effective ceiling (explicit value or machine default) */
    int gossamer;
    /* End-user mode (goldenpatch --end-user; zero on the golden path): a volume the end-user
     * patcher built fresh from the release, any RAM ceiling (256 MB and below leave F-28 out, as
     * the frozen `if ceiling > 256`), tracked inputs read below files_root. */
    int end_user;
    const char *files_root;     /* NULL: GOLDENPATCH_SOURCE_ROOT */
} ch_stage4b_inputs;

/* Apply the stage-4b+ installs to *work in reference order, printing one "OP nnn name sha"
 * checkpoint line per applied op (the per-op hash list format). Gated ops that do not apply
 * on this machine are skipped without a checkpoint line. Dies (ch_die) on the first op that
 * is not yet ported, and on every frozen error path with the frozen message. *op is the
 * running checkpoint counter, advanced in place. */
void ch_stage4b_apply(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in, int *op);

#endif /* COPLANDHOST_GOLDEN_STAGE4B_H */