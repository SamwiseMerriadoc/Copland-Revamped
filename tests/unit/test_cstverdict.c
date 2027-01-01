/*
 * test_cstverdict.c — CTest for libcoplandhost cstverdict (ADR-0009 Phase 4, first `cstd` slice;
 * Claude, 2026-12-19). Asset-free (Rule 17).
 *
 * Cases A and B are tests/unit/test_cst_host.py's test_classify_separates_expected_and_unexpected and
 * test_result_regex, with the same inputs and expectations (the Python reference's behaviour). The rest
 * check the verdict block of run_cst.py: missing stages, failed stages (also outside 01..15), unexpected
 * exceptions, SUITE END, the --only plan, skipped firmware, the CST-15 host alert rule, the EXPECT parser's
 * edges and the RESULT parser's word boundary and detail trimming.
 */
#include <coplandhost/cstverdict.h>

#include <stdio.h>
#include <string.h>

static int failures;
static const char *g_case = "";
#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d (%s): %s\n", __FILE__, __LINE__, g_case, #cond);             \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

static ch_cst_event ev(uint16_t type, const char *msg, int duplicate, int declined)
{
    ch_cst_event e;
    e.type = type, e.msg = msg, e.duplicate = duplicate, e.declined = declined;
    return e;
}

/* All in-guest stages present and PASS (03..15), optionally the firmware ones too. */
static void all_pass(ch_cst_results *r, int firmware)
{
    memset(r, 0, sizeof *r);
    for (int k = firmware ? 1 : 3; k <= 15; k++)
        r->r[k] = CH_CST_PASS;
}

int main(void)
{
    g_case = "A classify (test_cst_host)";
    {
        ch_cst_event e[9];
        e[0] = ev(0x0451, "[CST] CST-10 BEGIN x", 0, 0);
        e[1] = ev(0x044d, NULL, 0, 1);
        e[2] = ev(0x044d, NULL, 1, 0);
        e[3] = ev(0x0451, "[CST] EXPECT unhandled-task-exception task='CSTs' (stack overflow)", 0, 0);
        e[4] = ev(0x0451, "Unhandled task exception at 0x1, task 'CSTs', type kStackOverflowException", 0, 0);
        e[5] = ev(0x0451, "[CST] EXPECT-END", 0, 0);
        e[6] = ev(0x0451, "Unhandled task exception at 0x2, task 'CSTs', type kAccessException", 0, 0);
        e[7] = ev(0x0451, "Unhandled task exception at 0x3, task 'CSTw', type kTrapException", 1, 0);
        e[8] = ev(0x0451, "some other nub text", 0, 0);
        ch_cst_ev_class cls[9];
        ch_cst_counts c;
        ch_cst_classify(e, 9, cls, &c);
        CHECK(c.halts == 1);
        CHECK(c.halts_declined == 1);
        CHECK(c.expected == 1 && cls[4] == CH_CST_EV_EXPECTED);
        CHECK(c.unexpected == 1 && cls[6] == CH_CST_EV_UNEXPECTED);
        CHECK(c.other == 1 && cls[8] == CH_CST_EV_OTHER);
        CHECK(c.telemetry == 3);
        CHECK(cls[2] == CH_CST_EV_IGNORED && cls[7] == CH_CST_EV_IGNORED);
    }

    g_case = "B result regex (test_cst_host)";
    {
        int stage = -1;
        ch_cst_result r = CH_CST_NONE;
        const char *d = NULL;
        size_t dl = 0;
        CHECK(ch_cst_parse_result("[CST] CST-07 RESULT PASS faults_recovered=0 ms=812", &stage, &r, &d, &dl));
        CHECK(stage == 7 && r == CH_CST_PASS);
        CHECK(d && dl == strlen("faults_recovered=0 ms=812") && strncmp(d, "faults_recovered=0 ms=812", dl) == 0);
        CHECK(!ch_cst_parse_result("cr .\" [CST] CST-07 RESULT PASS", NULL, NULL, NULL, NULL));
    }

    g_case = "C result parser edges";
    {
        int stage;
        ch_cst_result r;
        const char *d;
        size_t dl;
        CHECK(!ch_cst_parse_result("[CST] CST-07 RESULT PASSED", &stage, &r, &d, &dl)); /* \b */
        CHECK(ch_cst_parse_result("[CST] CST-12 RESULT FAIL: x=1", &stage, &r, &d, &dl));
        CHECK(stage == 12 && r == CH_CST_FAIL && dl == 5 && strncmp(d, ": x=1", 5) == 0);
        CHECK(ch_cst_parse_result("[CST] CST-03 RESULT SKIP", &stage, &r, &d, &dl) && r == CH_CST_SKIP && dl == 0);
        CHECK(ch_cst_parse_result("[CST] CST-04 RESULT PASS  a b \r\n", &stage, &r, &d, &dl) && dl == 3);
        CHECK(!ch_cst_parse_result("[CST] CST-04 RESULT PASS a\nb", &stage, &r, &d, &dl));
        CHECK(!ch_cst_parse_result("[CST] CST-4 RESULT PASS", &stage, &r, &d, &dl));
        CHECK(!ch_cst_parse_result("[CST] CST-04 RESULT pass", &stage, &r, &d, &dl));
        CHECK(!ch_cst_parse_result(" [CST] CST-04 RESULT PASS", &stage, &r, &d, &dl)); /* anchored */
    }

    g_case = "D EXPECT window edges";
    {
        ch_cst_event e[6];
        e[0] = ev(0x0451, "[CST] EXPECT x task='AB_9' trailing", 0, 0);
        e[1] = ev(0x0451, "Unhandled non-task exception, task 'AB_9'", 0, 0);   /* expected */
        e[2] = ev(0x0451, "[CST] EXPECT x task='ABC'", 0, 0);                    /* 3 chars: no window change */
        e[3] = ev(0x0451, "Unhandled task exception, task 'AB_9'", 0, 0);       /* still the AB_9 window */
        e[4] = ev(0x0451, "[CST] EXPECT  task='WXYZ'", 0, 0);                    /* empty token: no match */
        e[5] = ev(0x0451, "Unhandled task exception, task 'WXYZ'", 0, 0);       /* unexpected */
        ch_cst_ev_class cls[6];
        ch_cst_counts c;
        ch_cst_classify(e, 6, cls, &c);
        CHECK(cls[1] == CH_CST_EV_EXPECTED && cls[3] == CH_CST_EV_EXPECTED && cls[5] == CH_CST_EV_UNEXPECTED);
        CHECK(c.telemetry == 3 && c.expected == 2 && c.unexpected == 1);
        ch_cst_classify(e, 6, NULL, NULL); /* NULL outputs accepted */
    }

    g_case = "E verdicts";
    {
        ch_cst_results r;
        ch_cst_verdict v;
        int plan3_4[2] = {3, 4};

        all_pass(&r, 1);
        ch_cst_verdict_compute(&r, 1, 0, NULL, 0, 0, 1, &v);
        CHECK(v.pass && v.n_missing == 0 && v.n_failed == 0 && !v.cst15_alert_failed);

        all_pass(&r, 1);
        ch_cst_verdict_compute(&r, 0, 0, NULL, 0, 0, 1, &v); /* no SUITE END */
        CHECK(!v.pass);

        all_pass(&r, 1);
        ch_cst_verdict_compute(&r, 1, 0, NULL, 0, 1, 1, &v); /* one unexpected exception */
        CHECK(!v.pass);

        all_pass(&r, 0); /* no firmware results */
        ch_cst_verdict_compute(&r, 1, 0, NULL, 0, 0, 1, &v);
        CHECK(!v.pass && v.n_missing == 2 && v.missing[1] && v.missing[2]);
        ch_cst_verdict_compute(&r, 1, 1, NULL, 0, 0, 1, &v); /* firmware skipped (pm7100) */
        CHECK(v.pass);

        all_pass(&r, 1);
        r.r[9] = CH_CST_FAIL;
        CHECK(ch_cst_record(&r, "[CST] CST-09 RESULT PASS later line wins") == 1);
        ch_cst_verdict_compute(&r, 1, 0, NULL, 0, 0, 1, &v);
        CHECK(v.pass);
        CHECK(ch_cst_record(&r, "[CST] CST-20 RESULT FAIL stray") == 1);
        ch_cst_verdict_compute(&r, 1, 0, NULL, 0, 0, 1, &v);
        CHECK(!v.pass && v.n_failed == 1 && v.failed[20]);
        CHECK(ch_cst_record(&r, "[CST] SUITE END") == 0);

        memset(&r, 0, sizeof r); /* --only 3 4, firmware skipped */
        r.r[3] = r.r[4] = CH_CST_PASS;
        ch_cst_verdict_compute(&r, 1, 1, plan3_4, 2, 0, -1, &v);
        CHECK(v.pass && v.n_missing == 0);
        r.r[4] = CH_CST_NONE;
        ch_cst_verdict_compute(&r, 1, 1, plan3_4, 2, 0, -1, &v);
        CHECK(!v.pass && v.n_missing == 1 && v.missing[4]);

        all_pass(&r, 1); /* CST-15 rule */
        ch_cst_verdict_compute(&r, 1, 0, NULL, 0, 0, -1, &v);
        CHECK(!v.pass && v.cst15_alert_failed && v.failed[15] && r.r[15] == CH_CST_FAIL);
        all_pass(&r, 1);
        ch_cst_verdict_compute(&r, 1, 0, NULL, 0, 0, 0, &v);
        CHECK(!v.pass && v.cst15_alert_failed);
        all_pass(&r, 1);
        r.r[15] = CH_CST_SKIP; /* not in the plan: stays SKIP */
        ch_cst_verdict_compute(&r, 1, 0, NULL, 0, 0, -1, &v);
        CHECK(v.pass && !v.cst15_alert_failed && r.r[15] == CH_CST_SKIP);
    }

    g_case = "F an expected test must have run (stricter than run_cst.py)";
    {
        ch_cst_results r;
        ch_cst_verdict v;
        char line[64];
        int k, plan1_2[2] = {1, 2}, plan16[1] = {16}, plan5[1] = {5}, plan3[1] = {3};

        memset(&r, 0, sizeof r); /* the runner could not read its plan, or found an old one */
        for (k = 3; k <= 15; k++) {
            snprintf(line, sizeof line, "[CST] CST-%02d RESULT SKIP not in plan", k);
            CHECK(ch_cst_record(&r, line) == 1);
        }
        ch_cst_verdict_compute(&r, 1, 1, NULL, 0, 0, -1, &v);
        CHECK(!v.pass && v.n_missing == 13 && v.missing[3] && v.missing[15]);

        all_pass(&r, 1); /* one asked-for test skipped as "not in plan" */
        CHECK(ch_cst_record(&r, "[CST] CST-03 RESULT SKIP not in plan") == 1);
        ch_cst_verdict_compute(&r, 1, 0, plan3, 1, 0, 1, &v);
        CHECK(!v.pass && v.n_missing == 1 && v.missing[3]);

        all_pass(&r, 0); /* a deliberate SKIP with its reason stays accepted */
        CHECK(ch_cst_record(&r, "[CST] CST-05 RESULT SKIP no floating point unit") == 1);
        ch_cst_verdict_compute(&r, 1, 1, NULL, 0, 0, 1, &v);
        CHECK(v.pass && v.n_missing == 0);
        ch_cst_verdict_compute(&r, 1, 1, plan5, 1, 0, 1, &v); /* but it is all that was asked for */
        CHECK(!v.pass && v.n_missing == 0 && v.n_failed == 0 && v.executed == 0);

        memset(&r, 0, sizeof r); /* --only 1,2 without a firmware stage: nothing to run */
        ch_cst_verdict_compute(&r, 1, 1, plan1_2, 2, 0, -1, &v);
        CHECK(!v.pass);
        ch_cst_verdict_compute(&r, 1, 1, plan16, 1, 0, -1, &v); /* no such test */
        CHECK(!v.pass && v.n_missing == 1 && v.missing[16]);
    }

    if (failures) {
        fprintf(stderr, "test_cstverdict: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_cstverdict: all checks passed\n");
    return 0;
}
