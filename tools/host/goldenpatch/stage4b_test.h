/*
 * stage4b_test.h — test-only forwarding hooks for the goldenpatch resource-fork guards.
 *
 * Claude ruling 2026-12-14 15:35 (malformed-fork CTest): rsrc_parse / rename_menu_title are
 * static in stage4b.c, and the guards must be exercised as the production code runs them — the
 * functions are NOT copied into the test. These hooks forward a hand-built fork to the real
 * parser. They are defined in stage4b.c only under -DGOLDENPATCH_RSRC_TEST (the test target) and
 * are never compiled into goldenpatch itself.
 *
 * Every bounds guard reached through these hooks calls ch_die, i.e. prints the frozen message and
 * exit(1); a well-formed fork returns normally. tests/unit/test_goldenpatch_rsrc_guard.c runs one
 * case per child process so an exit(1) cannot take the test runner down with it.
 */
#ifndef COPLANDHOST_STAGE4B_TEST_H
#define COPLANDHOST_STAGE4B_TEST_H

#include <stddef.h>
#include <stdint.h>

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "stage4b.h"

/* Parse a classic resource fork exactly as stage 4b does. ch_die (exit 1) on any bounds
 * violation: header past end (:104), type list (:111), type entry (:117), resource entry (:125),
 * data length prefix (:136). */
void ch_stage4b_test_rsrc_parse(const uint8_t *rsrc, size_t rlen);

/* Run the finder-menu-title rename exactly as stage 4b does. ch_die (exit 1) on any bounds
 * violation, including the payload-range check (:277) and the output-too-large check (:353). */
void ch_stage4b_test_rename_menu_title(const uint8_t *rsrc, size_t rlen, const uint8_t *old_ps,
                                       size_t old_ps_len, const uint8_t *new_ps, size_t new_ps_len);

/* Pad a buffer of content_len bytes to a fork's physical length exactly as stage 4b does; returns the
 * padded length. ch_die (exit 1) when the content is longer than the allocation (review A1-12). */
size_t ch_stage4b_test_pad_to_physical(size_t content_len, size_t physical);

/* Apply every ported stage-4b+ op in reference order, but RETURN at the first not-yet-ported op
 * instead of ch_die-ing, so a test can drive the full ported chain on an image whose target files
 * have been relocated. Gated (gossamer_only) ops are skipped exactly as ch_stage4b_apply does.
 * *op is the running op counter: the caller seeds it with the reference number reached before
 * stage 4b (pm7500 = 15, gossamer = 27), it advances by one per op actually run, and the return
 * value is that final op number, so the moved-file CTest can assert the whole ported prefix ran
 * (50 / 63) instead of passing on a silent zero-op no-op (Claude ruling 2026-12-14 21:05).
 * Defined in stage4b.c only under -DGOLDENPATCH_MOVED_TEST (the moved-file CTest target) and never
 * compiled into goldenpatch itself. Claude ruling 2026-12-14 17:05, moved-file CTest. */
int ch_stage4b_test_apply_ported(ch_buf *work, ch_hfs *v, const ch_stage4b_inputs *in, int *op);

/* The files the post-write adds (ops 48-50) create, as catalog path suffixes, so the moved-file
 * CTest can compare them between its baseline and relocated runs. Same build condition. */
extern const char *const ch_stage4b_test_added_files[];
extern const size_t ch_stage4b_test_n_added_files;

#endif /* COPLANDHOST_STAGE4B_TEST_H */