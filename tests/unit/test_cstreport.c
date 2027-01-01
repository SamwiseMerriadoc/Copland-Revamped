/*
 * test_cstreport.c — CTest for the pure CST host modules: jsonw (against Python's json.dumps), csttext
 * (against run_cst.py's forth_lines and clean_of_text), the event records, the telemetry and result
 * parsing, both report writers, the run name and the plan file. Expected texts were produced with the
 * Python host on 2026-12-23 (asset-free; no emulator).
 */
#include <coplandhost/cstreport.h>
#include <coplandhost/csttext.h>
#include <coplandhost/json.h>
#include <coplandhost/jsonw.h>

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) {                                                          \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            failures++;                                                         \
        }                                                                       \
    } while (0)

static int same(const ch_buf *b, const char *want)
{
    size_t n = strlen(want);
    int ok = b->len == n && (n == 0 || memcmp(b->p, want, n) == 0);
    if (!ok)
        fprintf(stderr, "got:\n%.*s\nwant:\n%s\n", (int)b->len, b->len ? (const char *)b->p : "", want);
    return ok;
}

static void test_json(void)
{
    ch_jsonw w;
    ch_buf out;
    static const double v[] = { 0.0, 20.19, 100.0, 66.6667, 1.05 };
    size_t i;
    ch_buf_init(&out);
    ch_jw_init(&w, &out);
    ch_jw_obj(&w);
    ch_jw_key(&w, "a");
    ch_jw_arr(&w);
    ch_jw_end_arr(&w);
    ch_jw_key(&w, "b");
    ch_jw_obj(&w);
    ch_jw_end_obj(&w);
    ch_jw_key(&w, "c");
    ch_jw_arr(&w);
    ch_jw_int(&w, 1);
    ch_jw_obj(&w);
    ch_jw_key(&w, "d");
    ch_jw_str(&w, NULL);
    ch_jw_end_obj(&w);
    ch_jw_end_arr(&w);
    ch_jw_key(&w, "e");
    ch_jw_latin1(&w, "\x01\x7f\x80\xe9\"\\\n", 7);
    ch_jw_key(&w, "f");
    ch_jw_str(&w, "\xf0\x9f\x8d\x8e");
    ch_jw_key(&w, "m");
    ch_jw_macroman(&w, "\x80\xa5\xdb\xf0\xff", 5);
    ch_jw_end_obj(&w);
    CHECK(same(&out, "{\n  \"a\": [],\n  \"b\": {},\n  \"c\": [\n    1,\n    {\n      \"d\": null\n    }\n  ],\n"
                     "  \"e\": \"\\u0001\\u007f\\u0080\\u00e9\\\"\\\\\\n\",\n  \"f\": \"\\ud83c\\udf4e\",\n"
                     "  \"m\": \"\\u00c4\\u2022\\u20ac\\uf8ff\\u02c7\"\n}"));
    out.len = 0;
    ch_jw_init(&w, &out);
    ch_jw_arr(&w);
    for (i = 0; i < sizeof v / sizeof v[0]; i++)
        ch_jw_double(&w, v[i]);
    ch_jw_str(&w, "bad\xff"); /* a path that is not UTF-8: Python's surrogateescape */
    ch_jw_end_arr(&w);
    CHECK(same(&out, "[\n  0.0,\n  20.19,\n  100.0,\n  66.6667,\n  1.05,\n  \"bad\\udcff\"\n]"));
    ch_buf_free(&out);
}

static void test_text(void)
{
    static const char fs[] = "\\ a comment\r\n\ndecimal\n: a ( n -- ) \\ why\n   : b .\" x\" ;   \n  \\ more\nhex\n";
    static const char raw[] = "ok\r\n\x1b[1@P\x1b[12@A\x1b[KSS\x1b[0;1m\x1b[2J x\x1b[@z \xe9\r\n\x1b[5 q";
    ch_buf out;
    const char *line;
    size_t pos = 0, len, n = 0;
    static const char split[] = "a\rb\r\nc\x0b" "d\x85" "e\x1c" "f\n\ng";
    ch_buf_init(&out);
    CHECK(ch_cst_forth_lines(fs, sizeof fs - 1, 134217728ULL, &out) == 0);
    CHECK(same(&out, "decimal 134217728 value cst-ram\ndecimal\n: a ( n -- )\n   : b .\" x\" ;\nhex\n"));
    out.len = 0;
    CHECK(ch_cst_forth_lines("\xe9", 1, 1, &out) == -1);
    out.len = 0;
    ch_cst_clean_of_text(raw, sizeof raw - 1, &out);
    CHECK(same(&out, "ok\nPASS xz \xe9\n\x1b[5 q"));
    while (ch_cst_next_line(split, sizeof split - 1, &pos, &line, &len))
        n++;
    CHECK(n == 8);
    CHECK(ch_cst_rstrip("x \t\xa0\x85", 5) == 1);
    ch_buf_free(&out);

    CHECK(ch_cst_known_benign("about to adjust") != NULL);
    CHECK(ch_cst_known_benign("about to adjust\n") != NULL);
    CHECK(ch_cst_known_benign("x about to adjust") == NULL);
    CHECK(ch_cst_known_benign("\"!EmptyRgn(rgnToUpdate)\" foo exception_PostUpdateEvent_rgnToUpdate, "
                              "\":Source:WindowEvents.c\"; Line 976 x") != NULL);
    CHECK(ch_cst_known_benign("Assert  \"false\" in :CoreClassicButtons.c\"; Line 590 y") != NULL);
    CHECK(ch_cst_known_benign("Assert\"false\":CoreClassicButtons.c\"; Line 590 ") == NULL);
    CHECK(ch_cst_known_benign("") == NULL);
}

static void add_msg(ch_cst_log *log, double t, unsigned seq, const char *msg, int dup)
{
    uint8_t pay[300];
    size_t n = strlen(msg);
    memset(pay, 0, sizeof pay);
    ch_wr16(pay, (uint16_t)seq);
    ch_wr16(pay + 2, 0x0451);
    pay[26] = (uint8_t)n;
    memcpy(pay + 27, msg, n);
    ch_cst_log_nub(log, t, pay, 27 + n)->duplicate = dup;
}

/* The events of a short run: telemetry, an expected halt, a duplicate and an unexpected message. */
static void sample_log(ch_cst_log *log)
{
    uint8_t halt[14] = { 0x00, 0x05, 0x04, 0x4D, 0, 0, 0, 0x12, 0x07, 0x00, 0, 0, 0, 0x5C };
    ch_cst_rec *r;
    add_msg(log, 0.5, 1, "[CST] EXPECT bus task='abcd'", 0);
    r = ch_cst_log_nub(log, ch_cst_round2(1.00499), halt, sizeof halt);
    r->declined = 1;
    r->reply = "propagate";
    add_msg(log, 2.0, 7, "Unhandled task exception in task 'abcd'", 0);
    add_msg(log, 2.25, 9, "[CST] EXPECT-END", 0);
    add_msg(log, 3.0, 11, "[CST] CST-03 RESULT FAIL first", 0);
    add_msg(log, 3.0, 11, "[CST] CST-03 RESULT FAIL first", 1);
    add_msg(log, 4.0, 13, "[CST] CST-03 RESULT PASS  second ", 0);
    add_msg(log, 5.0, 15, "about to adjust", 0);
    ch_cst_log_timeout(log, 5.5, 14);
}

static const char *const RESULT_TAIL =
    "  \"snapshots\": [],\n  \"fb_faults\": [],\n  \"probe\": \"cst\"";

static void add_halt(ch_cst_log *log, unsigned seq, unsigned vector, int declined, int dup)
{
    uint8_t halt[14] = { 0, 0, 0x04, 0x4D, 0, 0, 0, 0x12, 0, 0, 0, 0, 0, 0x5C };
    ch_cst_rec *r;
    ch_wr16(halt, (uint16_t)seq);
    ch_wr16(halt + 8, (uint16_t)vector);
    r = ch_cst_log_nub(log, 1.0, halt, sizeof halt);
    r->declined = declined;
    r->reply = declined ? "decline" : NULL;
    r->duplicate = dup;
}

static size_t array_size(const cj_value *v, const char *key)
{
    const cj_value *a = cj_get(v, key);
    return a ? a->count : 0;
}

/* --compact-result: the same verdict and fault_count, the halts thinned, the one that was not declined kept */
static void test_compact(void)
{
    ch_cst_log log;
    ch_cst_run run;
    ch_cst_eval e;
    ch_buf full, cut;
    cj_value *a, *b;
    char err[128];
    const uint8_t zero[4] = { 0, 1, 0, 0 };
    unsigned i;

    memset(&log, 0, sizeof log);
    add_msg(&log, 0.5, 1, "[CST] CST-05 BEGIN halts", 0);
    ch_cst_log_nub(&log, 0.6, zero, sizeof zero);
    for (i = 0; i < 500; i++) {
        unsigned seq = 100 + i;
        if (i == 250)
            add_halt(&log, 9000, 0x0300, 0, 0); /* the planted one */
        add_halt(&log, seq, i % 2 ? 0x0300 : 0x0700, 1, 0);
        add_halt(&log, seq, i % 2 ? 0x0300 : 0x0700, 1, 1);
    }
    add_msg(&log, 2.0, 2, "[CST] CST-06 BEGIN few", 0);
    for (i = 0; i < 3; i++)
        add_halt(&log, 2000 + i, 0x0600, 1, 0);

    memset(&run, 0, sizeof run);
    run.machine = "pm7500";
    run.run_name = "compact";
    run.prov.dirty = -1;
    ch_buf_init(&full);
    ch_buf_init(&cut);
    ch_cst_evaluate(&run, &log, &e);
    ch_cst_eval_free(&e);
    ch_cst_write_result(&run, &log, NULL, &full);
    run.compact_result = 1;
    ch_cst_write_result(&run, &log, NULL, &cut);
    a = cj_parse((const char *)full.p, full.len, err, sizeof err);
    b = cj_parse((const char *)cut.p, cut.len, err, sizeof err);
    CHECK(a != NULL && b != NULL);
    if (a && b) {
        const cj_value *counts = cj_get(b, "halt_counts");
        CHECK(cj_str(cj_get(a, "verdict")) && cj_str(cj_get(b, "verdict")) &&
              strcmp(cj_str(cj_get(a, "verdict")), cj_str(cj_get(b, "verdict"))) == 0);
        CHECK(cj_get(a, "fault_count")->number == cj_get(b, "fault_count")->number);
        CHECK(cj_get(a, "halt_counts") == NULL);
        CHECK(array_size(a, "events") == 1007);
        /* two BEGIN lines, 100 + 100 and the planted halt, then the three of CST-06 */
        CHECK(array_size(b, "events") == 2 + 201 + 3);
        CHECK(array_size(b, "faults") == 201 + 3 + 2); /* and the two BEGIN messages */
        CHECK(cj_get(cj_get(b, "compact"), "halts_omitted")->number == 800);
        CHECK(cj_get(cj_get(b, "compact"), "type_0000_events")->number == 1);
        CHECK(counts && counts->count == 2);
    }
    ch_buf_u8(&cut, 0);
    CHECK(strstr((const char *)cut.p, "\"seq\": 9000,") != NULL);
    CHECK(strstr((const char *)cut.p, "words_off6") == NULL);
    CHECK(strstr((const char *)cut.p, "\"total\": 1001,\n      \"repeats\": 500,\n      \"declined\": 500,") != NULL);
    CHECK(strstr((const char *)cut.p, "\"0x0300\": 251") != NULL);
    cj_free(a);
    cj_free(b);
    ch_buf_free(&full);
    ch_buf_free(&cut);
    ch_cst_log_free(&log);
}

static void test_reports(void)
{
    ch_cst_log log;
    ch_cst_run run;
    ch_cst_eval e;
    ch_buf out;
    char *fw[1];
    static char fw0[] = "[CST] CST-01 RESULT PASS ms=1  ok";
    static const int plan[] = { 3, 4 };
    char err[128];
    cj_value *v;
    const cj_value *x;
    size_t faults[16], n_faults;
    static const char halt_json[] =
        "    {\n      \"t\": 1.0,\n      \"seq\": 5,\n      \"type_hex\": \"0x044d\",\n      \"len\": 14,\n"
        "      \"decoded_044d\": {\n        \"raw_len\": 14,\n        \"raw_hex\": \"0005044d0000001207000000005c\",\n"
        "        \"seq\": 5,\n        \"ptype\": \"0x044d\",\n        \"hdr_word0\": \"0x00000012\",\n"
        "        \"exc_vector\": \"0x0700\",\n        \"sub_code\": \"0x0000005c\",\n        \"words_off6\": [\n"
        "          {\n            \"off\": \"+0x06\",\n            \"val\": \"0x00120700\"\n          },\n"
        "          {\n            \"off\": \"+0x0a\",\n            \"val\": \"0x0000005c\"\n          }\n"
        "        ]\n      },\n      \"declined_to_task_handler\": true,\n"
        "      \"task_exception_reply\": \"propagate\"\n    }";

    memset(&log, 0, sizeof log);
    sample_log(&log);
    CHECK(log.n == 9);
    CHECK(strcmp(ch_cst_session_verdict(&log, NULL, 0, faults, &n_faults), "FATAL_EXCEPTION") == 0);
    /* the halt, then the asserts in order (duplicates count, benign ones do not), then the timeout */
    CHECK(n_faults == 8 && faults[0] == 1 && faults[1] == 0 && faults[7] == 8);

    memset(&run, 0, sizeof run);
    run.machine = "pm7500";
    run.ram_mb = 128;
    run.cpu = "601";
    run.run_name = "cst_pm7500_only_3_4";
    run.prepared_image = "/r/cst_source.img";
    run.golden_image = "/g.img";
    run.plan = plan;
    run.plan_n = 2;
    run.run_dir = "/r";
    run.reply = "propagate";
    run.prov.dirty = -1;
    fw[0] = fw0;
    run.fw_lines = fw;
    run.fw_n = 1;
    run.transcript = "0 > ok\n";
    run.transcript_len = 7;
    run.suite_end = 1;
    run.results_file = "CST\n\xa5";
    run.results_file_len = 5;
    run.disk.present = 1;
    run.disk.disk = "/r/scratch.img";
    run.disk.sha256 = "ab";
    run.disk.size = 5;
    run.disk.deleted = 1;

    ch_cst_evaluate(&run, &log, &e);
    CHECK(e.counts.halts == 1 && e.counts.halts_declined == 1 && e.counts.expected == 1);
    CHECK(e.counts.unexpected == 0 && e.counts.telemetry == 4 && e.counts.other == 1);
    /* CST-02 and CST-04 are missing; the later CST-03 line wins and the duplicate is not read */
    CHECK(!e.pass && e.v.n_missing == 2 && e.v.missing[2] && e.v.missing[4] && e.v.n_failed == 0);
    ch_buf_init(&out);
    ch_cst_write_report(&run, &log, &e, &out);
    CHECK(out.len && out.p[out.len - 1] == '\n');
    v = cj_parse((const char *)out.p, out.len, err, sizeof err);
    CHECK(v != NULL);
    if (v) {
        static const char *const keys[] = {
            "suite", "standard", "machine", "model", "ram_mb", "golden_image", "plan", "run_dir",
            "task_exception_reply", "provenance", "firmware_lines", "firmware_transcript", "telemetry",
            "expected_unhandled", "unexpected", "other_nub_messages", "task_halts_reported",
            "task_halts_declined", "results", "suite_end_seen", "results_file", "verdict", "missing",
            "failed", "post_run_disk",
        };
        size_t i;
        CHECK(v->count == sizeof keys / sizeof keys[0]);
        for (i = 0; i < v->count && i < sizeof keys / sizeof keys[0]; i++)
            CHECK(strcmp(v->keys[i], keys[i]) == 0);
        x = cj_get(cj_get(v, "results"), "CST-03");
        CHECK(cj_str(cj_get(x, "detail")) && strcmp(cj_str(cj_get(x, "detail")), "second") == 0);
        CHECK(cj_str(cj_get(v, "results_file")) &&
              strcmp(cj_str(cj_get(v, "results_file")), "CST\n\xe2\x80\xa2") == 0);
        CHECK(cj_str(cj_get(v, "verdict")) && strcmp(cj_str(cj_get(v, "verdict")), "FAIL") == 0);
        CHECK(cj_get(v, "model") && cj_get(v, "model")->type == CJ_NULL);
        CHECK(cj_get(cj_get(v, "post_run_disk"), "deleted") != NULL);
        CHECK(cj_get(cj_get(v, "provenance"), "source_image") != NULL);
        cj_free(v);
    }
    ch_cst_eval_free(&e);

    /* result.json: the session's verdict first, then the reconciled form */
    out.len = 0;
    ch_cst_write_result(&run, &log, NULL, &out);
    ch_buf_u8(&out, 0);
    CHECK(strstr((const char *)out.p, halt_json) != NULL);
    CHECK(strstr((const char *)out.p, RESULT_TAIL) != NULL);
    CHECK(strstr((const char *)out.p, "\"provenance\": {},") != NULL);
    CHECK(strstr((const char *)out.p, "\"verdict\": \"FATAL_EXCEPTION\"") != NULL);
    CHECK(strstr((const char *)out.p, "\"detail\": \"TimeoutError: 14 B send blocked > 5 s\"") != NULL);
    CHECK(strstr((const char *)out.p, "\"known_benign\": \"DM_RedrawAll-about-to-adjust\"") != NULL);
    CHECK(strstr((const char *)out.p, "verdict_source") == NULL);
    out.len = 0;
    ch_cst_write_result(&run, &log, "PASS", &out);
    ch_buf_u8(&out, 0);
    CHECK(strstr((const char *)out.p, "\"verdict\": \"PASS\"") != NULL);
    CHECK(strstr((const char *)out.p, "\"session_classifier_verdict\": \"FATAL_EXCEPTION\"") != NULL);
    CHECK(strstr((const char *)out.p, "\"verdict_source\": \"cst_report.json\"\n}") != NULL);

    /* a host error fails a run whose stages all passed; so does the unimplemented CST-15 check */
    {
        static const int one[] = { 3 };
        static const char stub[] = "{\"verdict\": \"FAIL\", \"reason\": \"not implemented\"}";
        cj_value *alert = cj_parse(stub, sizeof stub - 1, err, sizeof err);
        run.plan = one;
        run.plan_n = 1;
        run.skip_firmware = 1;
        ch_cst_evaluate(&run, &log, &e);
        CHECK(e.pass);
        ch_cst_eval_free(&e);
        run.host_error = "the emulator exited";
        ch_cst_evaluate(&run, &log, &e);
        CHECK(e.v.pass && !e.pass);
        ch_cst_eval_free(&e);
        run.host_error = NULL;
        add_msg(&log, 6.0, 17, "[CST] CST-15 RESULT PASS guest", 0);
        run.alert_check = alert;
        ch_cst_evaluate(&run, &log, &e);
        CHECK(!e.pass && e.v.cst15_alert_failed && e.res.r[15] == CH_CST_FAIL);
        out.len = 0;
        ch_cst_write_report(&run, &log, &e, &out);
        ch_buf_u8(&out, 0);
        CHECK(strstr((const char *)out.p, "\"detail\": \"guest [host alert check: not implemented]\"") != NULL);
        CHECK(strstr((const char *)out.p, "\"cst15_alert_check\": {") != NULL);
        CHECK(strstr((const char *)out.p, "\"failed\": [\n    \"CST-15\"\n  ]") != NULL);
        ch_cst_eval_free(&e);
        cj_free(alert);
    }
    ch_buf_free(&out);
    ch_cst_log_free(&log);
}

/* Runners built on the CST runtime have their own IDs; the verdict is against the tests that ran. The ISO
 * lines are those of the pmg3dt run 20261223_185821 (--only 1,2,6 --no-firmware). */
static void test_other_suites(void)
{
    static const char *const iso[] = {
        "[CST] SUITE BEGIN tests=6 kp=1000B space=413F task=206A stack=63612",
        "[CST] ISO-01 RESULT PASS faults_recovered=41354 ms=44998",
        "[CST] ISO-02 RESULT PASS faults_recovered=18273 ms=13879",
        "[CST] ISO-03 RESULT SKIP not in plan",
        "[CST] ISO-05 RESULT SKIP not in plan",
        "[CST] ISO-06 RESULT PASS faults_recovered=59449 ms=425645",
        "[CST] ISO-04 RESULT SKIP not in plan",
        "[CST] SUITE END pass=3 fail=0 skip=3 ms=486560",
    };
    static const int plan[] = { 1, 2, 6 }, more[] = { 1, 2, 3, 6 };
    ch_cst_log log;
    ch_cst_run run;
    ch_cst_eval e;
    ch_buf out;
    size_t i;
    memset(&log, 0, sizeof log);
    memset(&run, 0, sizeof run);
    for (i = 0; i < sizeof iso / sizeof iso[0]; i++)
        add_msg(&log, 1.0 + (double)i, (unsigned)i + 1, iso[i], 0);
    run.machine = "pmg3dt";
    run.reply = "propagate";
    run.skip_firmware = 1;
    run.suite_end = 1;
    run.plan = plan;
    run.plan_n = 3;
    ch_cst_evaluate(&run, &log, &e); /* SUITE END, but no results file was read back: not a pass */
    CHECK(e.v.pass && e.no_results_file && !e.pass);
    ch_cst_eval_free(&e);
    run.results_file = "x";
    run.results_file_len = 1;
    ch_cst_evaluate(&run, &log, &e);
    CHECK(e.pass && e.v.n_missing == 0 && strcmp(e.res.suite, "ISO") == 0 && e.res.declared == 6);
    ch_buf_init(&out);
    ch_cst_write_report(&run, &log, &e, &out);
    ch_buf_u8(&out, 0);
    CHECK(strstr((const char *)out.p, "\"ISO-06\": {") != NULL && strstr((const char *)out.p, "CST-0") == NULL);
    ch_buf_free(&out);
    ch_cst_eval_free(&e);
    run.plan = more; /* ISO-03 came back "SKIP not in plan": a plan naming it did not get it run */
    run.plan_n = 4;
    ch_cst_evaluate(&run, &log, &e);
    CHECK(!e.pass && e.v.n_missing == 1 && e.v.missing[3]);
    ch_cst_eval_free(&e);
    ch_cst_log_free(&log);

    /* no plan: all the tests the runner declares; one missing, then one failed */
    memset(&log, 0, sizeof log);
    add_msg(&log, 1.0, 1, "[CST] SUITE BEGIN tests=2 kp=1000B", 0);
    add_msg(&log, 2.0, 2, "[CST] LPR-01 RESULT PASS faults_recovered=0 ms=10551", 0);
    run.plan = NULL;
    run.plan_n = 0;
    ch_cst_evaluate(&run, &log, &e);
    CHECK(!e.pass && e.v.n_missing == 1 && e.v.missing[2]);
    ch_cst_eval_free(&e);
    add_msg(&log, 3.0, 3, "[CST] LPR-02 RESULT FAIL faults_recovered=0 ms=10214", 0);
    ch_cst_evaluate(&run, &log, &e);
    CHECK(!e.pass && e.v.n_missing == 0 && e.v.n_failed == 1 && e.v.failed[2]);
    ch_cst_eval_free(&e);
    ch_cst_log_free(&log);
}

/* a firmware CST-nn FAIL fails the run whatever suite ran in the guest, and is listed */
static void test_firmware_fail_other_suite(void)
{
    static const char *const fw[] = { "[CST] CST-01 RESULT PASS", "[CST] CST-02 RESULT FAIL claim=0" };
    char *lines[2];
    ch_cst_log log;
    ch_cst_run run;
    ch_cst_eval e;
    ch_buf out;
    memset(&log, 0, sizeof log);
    memset(&run, 0, sizeof run);
    add_msg(&log, 1.0, 1, "[CST] SUITE BEGIN tests=1 kp=1000B", 0);
    add_msg(&log, 2.0, 2, "[CST] LPR-01 RESULT PASS", 0);
    lines[0] = (char *)fw[0];
    lines[1] = (char *)fw[1];
    run.machine = "pm7500";
    run.reply = "propagate";
    run.suite_end = 1;
    run.fw_lines = lines;
    run.fw_n = 2;
    ch_cst_evaluate(&run, &log, &e);
    CHECK(!e.pass);
    ch_buf_init(&out);
    ch_cst_write_report(&run, &log, &e, &out);
    ch_buf_u8(&out, 0);
    CHECK(strstr((const char *)out.p, "\"CST-02\": {") != NULL);
    CHECK(strstr((const char *)out.p, "\"failed\": [\n    \"CST-02\"") != NULL);
    CHECK(strstr((const char *)out.p, "\"verdict\": \"FAIL\"") != NULL);
    ch_buf_free(&out);
    ch_cst_eval_free(&e);
    ch_cst_log_free(&log);
}

static void test_names_and_plan(void)
{
    static const int plan[] = { 3, 15 };
    ch_buf b;
    ch_buf_init(&b);
    ch_cst_run_name("pm7500", NULL, 0, &b);
    CHECK(same(&b, "cst_pm7500_all"));
    b.len = 0;
    ch_cst_run_name("pmg3dt", plan, 2, &b);
    CHECK(same(&b, "cst_pmg3dt_only_3_15"));
    ch_buf_free(&b);
    CHECK(ch_cst_plan_file(plan, 2, &b) == 0);
    /* MacBinary II as make_cfm_app.macbinary2("CST Plan", b"TEXT", b"CSTS", b"3 15\r", b"") */
    CHECK(b.len == 256 && b.p[1] == 8 && memcmp(b.p + 2, "CST Plan", 8) == 0);
    CHECK(memcmp(b.p + 65, "TEXTCSTS", 8) == 0 && ch_rd32(b.p + 83) == 5 && ch_rd32(b.p + 87) == 0);
    CHECK(memcmp(b.p + 128, "3 15\r\0", 6) == 0 && b.p[122] == 129 && b.p[123] == 129);
    ch_buf_free(&b);
}

int main(void)
{
    test_json();
    test_text();
    test_reports();
    test_compact();
    test_other_suites();
    test_firmware_fail_other_suite();
    test_names_and_plan();
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures != 0;
}
