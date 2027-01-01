/*
 * cstverdict.h — libcoplandhost: Copland Stress Suite run classification and verdict (ADR-0009 Phase 4,
 * first slice of the C99 CST harness `cstd`; Claude, 2026-12-19).
 *
 * Host C99 port of three pieces of tests/b3_stress_suite/run_cst.py (the reference until the Phase 4 gate):
 *   - classify(): Rule 14's separation of the nub traffic into CST telemetry, unhandled-exception
 *     messages the suite expected (inside an "[CST] EXPECT ... task='xxxx'" window for that task),
 *     unexpected ones, other nub messages, and the count of task halts (0x044d);
 *   - RESULT_RE: "[CST] CST-nn RESULT PASS|FAIL|SKIP<detail>";
 *   - the run verdict: PASS only with SUITE END seen, no expected stage missing, no stage FAIL, no
 *     unexpected unhandled exception and at least one expected test executed (PASS or FAIL); CST-15 (when
 *     run) also needs the host's alert check.
 * Stricter than run_cst.py, on purpose (2026-12-24): there an expected test that comes back "SKIP not in
 * plan" counts as run, and a run that executed nothing passes. Here both fail, for every suite. A SKIP with
 * any other reason stays accepted.
 * Pure logic: no I/O, no allocation. The caller owns every string.
 */
#ifndef COPLANDHOST_CSTVERDICT_H
#define COPLANDHOST_CSTVERDICT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CH_CST_TYPE_PRINTF 0x0451u /* TLLNub PrintfMsg / DebugAssert */
#define CH_CST_TYPE_HALT 0x044Du   /* TLLNub TaskHalted */
#define CH_CST_STAGES 15           /* CST-01 .. CST-15 */
#define CH_CST_NUMBERS 100         /* a test number is two digits: 00 .. 99 */

/* One nub event as the session recorded it. */
typedef struct {
    uint16_t type;     /* TLLNub message type */
    const char *msg;   /* decoded 0x0451 text, or NULL */
    int duplicate;     /* the same (seq, type) seen again: not counted */
    int declined;      /* 0x044d passed to the task's own handler */
} ch_cst_event;

typedef enum {
    CH_CST_EV_IGNORED = 0,  /* duplicates and types other than 0x0451 / 0x044d */
    CH_CST_EV_HALT,         /* a counted 0x044d */
    CH_CST_EV_TELEMETRY,    /* "[CST] ..." */
    CH_CST_EV_EXPECTED,     /* unhandled exception inside an EXPECT window for its task */
    CH_CST_EV_UNEXPECTED,   /* any other unhandled exception message */
    CH_CST_EV_OTHER         /* any other 0x0451 text */
} ch_cst_ev_class;

typedef struct {
    size_t telemetry, expected, unexpected, other;
    size_t halts, halts_declined;
} ch_cst_counts;

/* Classifies n events in order (the EXPECT window is stateful). out[i] gets each event's class; out may
 * be NULL. counts is filled from zero. */
void ch_cst_classify(const ch_cst_event *ev, size_t n, ch_cst_ev_class *out, ch_cst_counts *counts);

typedef enum { CH_CST_NONE = 0, CH_CST_PASS, CH_CST_FAIL, CH_CST_SKIP } ch_cst_result;

/* RESULT_RE. Returns 1 when line matches, with *stage (0..99, the two digits of "CST-nn"), *result and
 * *detail (the text after the verdict word, leading and trailing white space removed; length in
 * *detail_len); 0 otherwise. Any of the out pointers may be NULL. */
int ch_cst_parse_result(const char *line, int *stage, ch_cst_result *result, const char **detail,
                        size_t *detail_len);

/* The suite's results by stage number 0..99 (the reference keeps any "CST-nn" it sees, so a stray
 * "CST-20 RESULT FAIL" fails the run there too); later lines win, as in the reference's dict. */
typedef struct {
    ch_cst_result r[100];
    unsigned char not_in_plan[100]; /* r[k] is SKIP "not in plan": the runner did not run it */
    char suite[4]; /* "" for CST itself; "ISO", "LPR", ... for another runner's tests */
    int declared;  /* that runner's "SUITE BEGIN tests=N", 0 if not seen */
} ch_cst_results;

/* As ch_cst_parse_result, for any runner built on the CST runtime: "[CST] XXX-nn RESULT ...", with the
 * three capital letters returned in suite. */
int ch_cst_parse_suite_result(const char *line, char suite[4], int *stage, ch_cst_result *result,
                              const char **detail, size_t *detail_len);

/* Records one RESULT line's verdict and detail for a test number. */
void ch_cst_set_result(ch_cst_results *res, int stage, ch_cst_result result, const char *detail, size_t detail_len);

/* Records one line of firmware output or telemetry into res if it is a RESULT line; returns 1 if it was. */
int ch_cst_record(ch_cst_results *res, const char *line);

typedef struct {
    int pass;                         /* the run verdict */
    int missing[CH_CST_NUMBERS];      /* missing[k] = 1: test k expected, no result or "SKIP not in plan" */
    int failed[100];                  /* failed[k] = 1: stage k FAIL (after the CST-15 alert rule) */
    size_t n_missing, n_failed;
    size_t executed;                  /* expected tests that came back PASS or FAIL; 0 is never a PASS */
    int cst15_alert_failed;           /* CST-15 ran (not SKIP) and the host alert check did not pass:
                                         its result is FAIL, as the reference sets it (whatever it was) */
} ch_cst_verdict;

/* The run verdict.
 *   skip_firmware: CST-01/02 not expected (no Open Firmware, or --no-firmware);
 *   plan / plan_len: the in-guest stages asked for (--only), NULL for all of CST-03..15;
 * A run in which no expected test was executed is never PASS.
 * For another runner (res->suite set) the stages expected are the plan's, or 1..res->declared without
 * one; the CST-01/02 and CST-15 rules do not apply.
 *   alert_check_pass: 1 PASS, 0 FAIL, -1 marker not seen (used only when CST-15 ran and is not SKIP).
 * res is updated: a CST-15 PASS without a passing alert check becomes FAIL, as in the reference. */
void ch_cst_verdict_compute(ch_cst_results *res, int suite_end, int skip_firmware, const int *plan, size_t plan_len,
                            size_t unexpected, int alert_check_pass, ch_cst_verdict *v);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_CSTVERDICT_H */
