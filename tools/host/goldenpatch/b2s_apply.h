/*
 * b2s_apply.h — goldenpatch: apply the generated B2-S baseline patch tables (ADR-0009 Phase 3).
 *
 * Ports the frozen b2s_golden_patcher.apply_b2s_patches() (b2s_golden_patcher.py @ 6899163,
 * lines 496-708) against the generated batch table golden_b2s.{h,c} (extractor-produced; never
 * hand-edited). Fork reads/writes happen against the in-memory work image; volume geometry
 * (catalog + extents) is supplied by the caller, which must have re-parsed it from the CURRENT
 * image bytes (post-expansion) — see goldenpatch.c's stage-4 wiring.
 */
#ifndef COPLANDHOST_B2S_APPLY_H
#define COPLANDHOST_B2S_APPLY_H

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Apply every non-gated batch (plus the BASE-PermPool-* batch when perm_pool_2mb != 0) to
 * *work. v2/files describe the expanded volume; each applied batch mutates one fork of *work,
 * prints "OP nnn <op_name> <sha256>" (nnn from *op, incremented), and advances *op by one.
 * Gated batches skipped by perm_pool_2mb == 0 consume no checkpoint. Dies (exit 1) on any
 * pattern-count or structural mismatch, with the frozen ValueError text as the message body. */
void ch_b2s_apply(ch_buf *work, ch_hfs *v2, const ch_hfs_file *files, size_t n_files,
                  int perm_pool_2mb, int *op);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_B2S_APPLY_H */