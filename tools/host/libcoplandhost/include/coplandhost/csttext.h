/*
 * csttext.h — libcoplandhost: the text handling of the CST host (ADR-0009 Phase 4, third `cstd` slice):
 * run_cst.py's forth_lines() and clean_of_text(), Python's line splitting, and the triaged benign debug
 * messages of the B2-S classifier. Pure logic.
 */
#ifndef COPLANDHOST_CSTTEXT_H
#define COPLANDHOST_CSTTEXT_H

#include <coplandhost/buf.h>

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The lines to type for CST-01/02: "decimal <ram> value cst-ram", then the source (cst_firmware.fs)
 * without blank lines and comments. Each line in out ends with '\n'. Returns 0, or -1 when the source is
 * not ASCII. */
int ch_cst_forth_lines(const void *src, size_t n, unsigned long long ram_bytes, ch_buf *out);

/* Console bytes without the line editor's ANSI sequences and without '\r' (latin1 in and out). */
void ch_cst_clean_of_text(const void *raw, size_t n, ch_buf *out);

/* The next line of latin1 text, as Python's str.splitlines() sees it. Start with *pos = 0; returns 0 at
 * the end. */
int ch_cst_next_line(const char *s, size_t n, size_t *pos, const char **line, size_t *len);

/* len without trailing white space (str.rstrip). */
size_t ch_cst_rstrip(const char *s, size_t len);

/* The KNOWN_BENIGN_PRINTF id whose pattern matches a PrintfMsg, or NULL. msg is NUL-terminated. */
const char *ch_cst_known_benign(const char *msg);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_CSTTEXT_H */
