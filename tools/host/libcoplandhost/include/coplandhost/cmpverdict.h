/*
 * cmpverdict.h — libcoplandhost: PASS / FAIL / INVALID of a comparison run, from its result.json and its
 * screenshots. Port of program_verdict() and run_verdict() of run_compare.py. Pure logic apart from
 * allocation.
 *
 * INVALID = the test did not happen as scripted (not completed, no boot, a screenshot missing). FAIL = task
 * halts or "Unhandled" nub messages (Copland), no extracted file holding the recipe's 'contains' text, or a
 * Stop alert on a screenshot not named "expected_stop", for a program that is not
 * meant to crash; BusErrProbe (bep, bep_cw) is meant to crash and fails if its alert never shows.
 */
#ifndef COPLANDHOST_CMPVERDICT_H
#define COPLANDHOST_CMPVERDICT_H

#include <coplandhost/buf.h>
#include <coplandhost/json.h>
#include <coplandhost/jsonw.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { CH_CMP_PASS, CH_CMP_INVALID, CH_CMP_FAIL } ch_cmp_result; /* in order of badness */

extern const char *const ch_cmp_result_names[3];

/* Looks at one screenshot: 1 the Stop alert is on it, 0 it is not, -1 no such file, -2 unreadable. */
typedef int (*ch_cmp_shot_fn)(void *user, const char *file_name);

/* Searches a stored run's extracted file (the path its record names): 1 it holds text, 0 not, -1 unreadable. */
typedef int (*ch_cmp_find_fn)(void *user, const char *macbinary, const char *text);

typedef struct {
    ch_cmp_result result;
    ch_buf reasons;       /* NUL-separated */
    size_t nreasons;
    long long task_halts;
    ch_buf alert_shots;   /* NUL-separated file names */
    size_t nalerts;
    int crash_expected;
} ch_cmp_verdict;

/* entry is one value of result.json's "programs"; contains is its recipe's 'contains' text ("^text": every
 * file begins with it), or NULL; find may be NULL. Returns 0, or -1 when a screenshot cannot be read. Free v
 * with ch_cmp_verdict_free() either way. */
int ch_cmp_program_verdict(const char *key, const cj_value *entry, const char *contains, const char *machine,
                           ch_cmp_shot_fn shot, ch_cmp_find_fn find, void *user, ch_cmp_verdict *v);
void ch_cmp_verdict_free(ch_cmp_verdict *v);

/* The "verdict" object of a program entry, at the writer's place. */
void ch_cmp_verdict_write(ch_jsonw *w, const ch_cmp_verdict *v);
/* "reason; reason" */
void ch_cmp_reasons(const ch_cmp_verdict *v, ch_buf *out);
/* "verdict_basis" for a machine. */
const char *ch_cmp_basis(const char *machine);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_CMPVERDICT_H */
