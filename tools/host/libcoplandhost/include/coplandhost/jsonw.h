/*
 * jsonw.h — libcoplandhost: a streaming JSON writer whose text is byte for byte Python's
 * json.dumps(value, indent=2): the CST run reports are read by tools written against the Python harness.
 */
#ifndef COPLANDHOST_JSONW_H
#define COPLANDHOST_JSONW_H

#include <coplandhost/buf.h>
#include <coplandhost/json.h>

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CH_JW_DEPTH 32

typedef struct {
    ch_buf *out;
    int depth;
    int after_key;
    size_t count[CH_JW_DEPTH];
} ch_jsonw;

void ch_jw_init(ch_jsonw *w, ch_buf *out);
void ch_jw_obj(ch_jsonw *w);
void ch_jw_end_obj(ch_jsonw *w);
void ch_jw_arr(ch_jsonw *w);
void ch_jw_end_arr(ch_jsonw *w);
void ch_jw_key(ch_jsonw *w, const char *utf8);
/* NULL writes null. Bytes that are not UTF-8 are written as Python's surrogateescape would. */
void ch_jw_str(ch_jsonw *w, const char *utf8);
void ch_jw_latin1(ch_jsonw *w, const void *s, size_t n);   /* guest nub and console text */
void ch_jw_macroman(ch_jsonw *w, const void *s, size_t n); /* a file from the guest's disk */
void ch_jw_int(ch_jsonw *w, long long v);
void ch_jw_double(ch_jsonw *w, double v); /* as Python's repr of a float; NaN and infinity as null */
void ch_jw_bool(ch_jsonw *w, int v);
void ch_jw_null(ch_jsonw *w);
void ch_jw_value(ch_jsonw *w, const cj_value *v); /* a parsed value; NULL writes null */

/* UTF-8 to Mac OS Roman (names for hfsutils). Appends to out; returns -1 on a character MacRoman lacks. */
int ch_utf8_to_macroman(const char *utf8, ch_buf *out);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_JSONW_H */
