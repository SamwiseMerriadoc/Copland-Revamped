/* test_iso.c — host tests of the ISO suite's logic on synthetic data (Rule 17): no emulator, no assets. */
#include "iso_core.h"
#include "isoreport.h"

#include <string.h>

static int g_fail;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)

static void test_ranges(void) {
    iso_range store[4];
    iso_ranges s;
    s.r = store;
    s.n = 0;
    s.cap = 4;
    CHECK(iso_ranges_add(&s, 100, 199));
    CHECK(iso_ranges_add(&s, 300, 399));
    CHECK(iso_ranges_add(&s, 10, 19));
    CHECK(s.n == 3u && s.r[0].lo == 10u && s.r[2].lo == 300u);
    CHECK(iso_ranges_add(&s, 200, 299));                       /* bridges two neighbours */
    CHECK(s.n == 2u && s.r[1].lo == 100u && s.r[1].hi == 399u);
    CHECK(iso_ranges_add(&s, 500, 599) && iso_ranges_add(&s, 700, 799));
    CHECK(!iso_ranges_add(&s, 900, 999) && s.n == 4u);         /* full: refused, unchanged */
    CHECK(iso_ranges_add(&s, 0, 0xFFFFFFFFu) && s.n == 1u && s.r[0].lo == 0u && s.r[0].hi == 0xFFFFFFFFu);
    CHECK(iso_ranges_contains(&s, 0xFFFFFFFFu));
    CHECK(!iso_ranges_add(&s, 5, 4));
    CHECK(iso_near(0x1000u).lo == 0u && iso_near(0x1000u).hi == 0x1000u + ISO_NEAR - 1u);
    CHECK(iso_near(0x05843010u).lo == 0x05743000u && iso_near(0x05843010u).hi == 0x05942FFFu);
    CHECK(iso_near(0xFFFFF000u).hi == 0xFFFFFFFFu);
}

static iso_area area(uint32_t id, uint32_t base, uint32_t len, uint32_t user, uint32_t usage) {
    iso_area a;
    memset(&a, 0, sizeof a);
    a.id = id;
    a.base = base;
    a.len = len;
    a.user = user;
    a.usage = usage;
    return a;
}

static void test_areas(void) {
    iso_area a[3];
    a[0] = area(3, 0xFFF00000u, 0x100000u, 1, ISO_USAGE_ROM);
    a[1] = area(1, 0, 0x3000u, 2, ISO_USAGE_RAM);
    a[2] = area(2, 0x10000u, 0x1000u, 0, ISO_USAGE_RAM);
    iso_areas_sort(a, 3);
    CHECK(a[0].id == 1u && a[1].id == 2u && a[2].id == 3u);
    CHECK(iso_area_find(a, 3, 0) == 0 && iso_area_find(a, 3, 0x2FFFu) == 0 && iso_area_find(a, 3, 0x3000u) == -1);
    CHECK(iso_area_find(a, 3, 0x10FFFu) == 1 && iso_area_find(a, 3, 0xFFFFFFFFu) == 2);
    CHECK(iso_area_find(a, 0, 0) == -1);
    CHECK(iso_area_find_id(a, 3, 3) == 2 && iso_area_find_id(a, 3, 9) == -1);
}

static void test_classify(void) {
    iso_area rw = area(1, 0, 0x1000u, 2, ISO_USAGE_RAM), ex = area(2, 0, 0x1000u, 0, ISO_USAGE_RAM);
    CHECK(iso_classify(0, NULL, 0, 0) == ISO_PG_UNMAPPED);
    CHECK(iso_classify(0, &ex, 0, 0) == ISO_PG_UNMAPPED);
    CHECK(iso_classify(0, &rw, 1, 1) == ISO_PG_DECLARED_FAULT);
    CHECK(iso_classify(1, NULL, 1, 0) == ISO_PG_OUTSIDE);
    CHECK(iso_classify(1, &ex, 0, 0) == ISO_PG_REFUSED);
    CHECK(iso_classify(1, &rw, 1, 0) == ISO_PG_READONLY);
    CHECK(iso_classify(1, &rw, 1, 1) == ISO_PG_READWRITE);
    CHECK(iso_judge_foreign(0, 0, 0, 0) == ISO_FG_ISOLATED);
    CHECK(iso_judge_foreign(1, 1, 1, 0) == ISO_FG_OWN);
    CHECK(iso_judge_foreign(1, 0, 0, 0) == ISO_FG_READABLE);
    CHECK(iso_judge_foreign(1, 0, 1, 0) == ISO_FG_WRITABLE);
    CHECK(iso_judge_foreign(1, 0, 0, 1) == ISO_FG_WRITABLE);
    CHECK(iso_sweep_verdict(0, 1) == ISO_PASS && iso_sweep_verdict(0, 0) == ISO_SKIP);
    CHECK(iso_sweep_verdict(1, 0) == ISO_FAIL);
}

static void test_exclusion(void) {
    iso_options o;
    const char *plan = "highprobe=0\rbudget1=60 skip=71000000-7FFFFFFF nonsense=1 budget2=x\n";
    iso_area io = area(1, 0x1000u, 0x1000u, 2, ISO_USAGE_IO), closed = area(2, 0x1000u, 0x1000u, 0, ISO_USAGE_IO);
    iso_area ram = area(3, 0xF0000000u, 0x1000u, 2, ISO_USAGE_RAM);
    iso_options_default(&o);
    CHECK(o.foreignstore == 1 && o.budget1 == 1800u && !o.highprobe);
    CHECK(iso_options_parse(&o, plan, (uint32_t)strlen(plan)) == 2u);
    CHECK(o.budget1 == 60u && o.budget2 == 600u && o.nskip == 1u);
    CHECK(iso_exclusion(&o, 0x72000000u, NULL) != NULL);
    CHECK(iso_exclusion(&o, 0x1000u, &io) != NULL);
    CHECK(iso_exclusion(&o, 0x1000u, &closed) == NULL);         /* the MMU protects it */
    CHECK(iso_exclusion(&o, 0x80000000u, NULL) != NULL);
    CHECK(iso_exclusion(&o, 0xF3000000u, NULL) != NULL);
    CHECK(iso_exclusion(&o, 0x7FFF0000u, NULL) != NULL);        /* the skip= range */
    CHECK(iso_exclusion(&o, 0x60000000u, NULL) == NULL);
    CHECK(iso_exclusion(&o, 0xF0000000u, &ram) == NULL);
    o.highprobe = 1;
    CHECK(iso_exclusion(&o, 0x80000000u, NULL) == NULL);
}

static void test_canary(void) {
    uint8_t buf[256], masked[8];
    uint32_t i;
    for (i = 0; i < 8u; i++) masked[i] = (uint8_t)((i * 37u + 11u) ^ 0x5Au);
    memset(buf, 0, sizeof buf);
    CHECK(iso_find_masked(buf, sizeof buf, masked, 8, 0x5Au) == -1);
    for (i = 0; i < 8u; i++) buf[248u + i] = (uint8_t)(i * 37u + 11u);
    CHECK(iso_find_masked(buf, sizeof buf, masked, 8, 0x5Au) == 248);
    CHECK(iso_find_masked(buf, 255, masked, 8, 0x5Au) == -1);   /* one byte short */
    CHECK(iso_find_masked(masked, 8, masked, 8, 0x5Au) == -1);  /* the masked copy is not a match */
    CHECK(iso_find_masked(buf, 4, masked, 8, 0x5Au) == -1);
}

static void test_runs(void) {
    static const char a[] = "a", b[] = "b";
    iso_run r, out;
    memset(&r, 0, sizeof r);
    CHECK(!iso_run_push(&r, a, 0x1000u, ISO_PAGE, &out));
    CHECK(!iso_run_push(&r, a, 0x2000u, ISO_PAGE, &out));
    CHECK(iso_run_push(&r, a, 0x4000u, ISO_PAGE, &out) && out.lo == 0x1000u && out.hi == 0x2000u);
    CHECK(iso_run_push(&r, b, 0x5000u, ISO_PAGE, &out) && out.lo == 0x4000u);
    CHECK(iso_run_flush(&r, &out) && out.lo == 0x5000u && out.what == b);
    CHECK(!iso_run_flush(&r, &out));
}

/* the guest's own format strings, wrapped as the harness stores them in cst_report.json */
static char g_text[16384];
static int g_len;

#define ADD(...) (g_len += snprintf(g_text + g_len, sizeof g_text - (size_t)g_len, __VA_ARGS__))

static void begin(const char *disk) {
    g_len = 0;
    ADD("{\"machine\": \"pm7500\", \"ram_mb\": 128, \"provenance\": {\"source_image_sha256\": \"%s\", "
        "\"runner_sha256\": \"r\", \"rom_sha256\": \"m\", \"emulator_sha256\": \"e\"}, \"telemetry\": [\n", disk);
    ADD("\"[CST] ISO|NOTE|space=%x global=%x\",\n", 0x414Bu, 0xFFFFFFFFu);
}

static void result(int t, iso_verdict v) {
    char name[8];
    snprintf(name, sizeof name, "ISO-%d", t);
    ADD("\"[CST] " ISO_FMT_RESULT "\",\n", name, iso_verdict_name(v), "why");
}

static void take(iso_input *in, const char *name) {
    ADD("\"[CST] SUITE END\"]}\n");
    memset(in, 0, sizeof *in);
    in->name = name;
    iso_meta_read(&in->meta, g_text, (size_t)g_len);
    CHECK(in->meta.present);
    CHECK(iso_log_add(&in->log, g_text, (size_t)g_len) == 0);
}

#define AREA(fmt, base, len, options) \
    ADD("\"[CST] " fmt "\",\n", 0xFFFFFFFFu, 1u, (unsigned)(base), (unsigned)(len), 2u, 2u, 1u, (unsigned)(options), 0u, "krnl", "rw")
#define FIND(test, lo, hi) \
    ADD("\"[CST] " ISO_FMT_FIND "\",\n", test, "REPORT", (unsigned)(lo), (unsigned)(hi), ISO_WHAT_DECLFAULT)

static void rest_run(iso_input *in, const char *disk) {
    unsigned a;
    begin(disk);
    AREA(ISO_FMT_AREA, 0x68200000u, 0x100000u, 0x16u);        /* sparse */
    AREA(ISO_FMT_AREA, 0x70000000u, 0x10000u, 0x0u);
    for (a = 0; a < 5u; a++) FIND("ISO-1", 0x68202000u + a * 0x2000u, 0x68202FFFu + a * 0x2000u);
    result(1, ISO_PASS);
    take(in, "rest");
}

static unsigned g_create_errors, g_fs_failed;              /* planted into the next load_run */

static void load_run(iso_input *in, const char *disk, unsigned tasks, unsigned extra_find, int larea) {
    int t;
    begin(disk);
    if (larea) {
        AREA(ISO_FMT_LAREA, 0x68200000u, 0x100000u, 0x16u);
        AREA(ISO_FMT_LAREA, 0x70000000u, 0x10000u, 0x0u);
        AREA(ISO_FMT_LAREA, 0x71000000u, 0x1000u, 0x0u);      /* only under load: listed, no failure */
    }
    FIND("ISO-6", 0x68202000u, 0x68202FFFu);                  /* fewer than at rest: sparse, no failure */
    if (extra_find) FIND("ISO-6", extra_find, extra_find + 0xFFFu);
    ADD("\"[CST] ISO|NOTE|" ISO_NOTE_LOAD "\",\n", tasks, g_create_errors, 0, 1u, 3u, g_fs_failed);
    ADD("\"[CST] ISO|NOTE|" ISO_NOTE_SWEEPS "\",\n", "PASS", "PASS", "not-run", "PASS");
    for (t = 2; t <= 5; t++) result(t, t == 4 ? ISO_NA : ISO_PASS);
    result(6, ISO_SKIP);
    take(in, "load");
}

static int report(iso_input *in, int n, char *out, size_t cap) {
    FILE *f = tmpfile();
    size_t got;
    int rc;
    CHECK(f != NULL);
    if (!f) return -1;
    rc = iso_report(in, n, f);
    rewind(f);
    got = fread(out, 1, cap - 1u, f);
    out[got] = '\0';
    fclose(f);
    return rc;
}

static void drop(iso_input *in) {
    iso_log_free(&in[0].log);
    iso_log_free(&in[1].log);
}

static void test_report(void) {
    static char out[32768];
    iso_input in[2];
    char f[32];
    int found;

    rest_run(&in[0], "d");
    load_run(&in[1], "d", 40u, 0u, 1);
    CHECK(iso_field(in[0].log.line[1], 4, f, sizeof f) && strcmp(f, "68200000") == 0);
    CHECK(!iso_field(in[0].log.line[1], 30, f, sizeof f));
    CHECK(iso_log_verdict(&in[0].log, 1, &found) == ISO_PASS && found);
    CHECK(report(in, 1, out, sizeof out) == 2);                /* tests missing */
    CHECK(report(in, 2, out, sizeof out) == 0);
    CHECK(strstr(out, "ISO-6 PASS") && strstr(out, "only under load: area") && strstr(out, "sparse area"));
    CHECK(strstr(out, "every 2000 bytes to 6820a000 (5 ranges)") != NULL);
    CHECK(strstr(out, "ISO-1 DESIGN") != NULL);
    drop(in);

    rest_run(&in[0], "d");                                     /* a new report in a plain area */
    load_run(&in[1], "d", 40u, 0x70001000u, 1);
    CHECK(report(in, 2, out, sizeof out) == 1 && strstr(out, "DIFFERS"));
    drop(in);

    rest_run(&in[0], "d");                                     /* the older runner: no LAREA records */
    load_run(&in[1], "d", 40u, 0u, 0);
    CHECK(report(in, 2, out, sizeof out) == 0 && strstr(out, "areas NOT compared"));
    drop(in);

    rest_run(&in[0], "d");
    load_run(&in[1], "d", 1u, 0u, 1);                          /* the load did not run */
    CHECK(report(in, 2, out, sizeof out) == 2 && strstr(out, "load did not run"));
    CHECK(!strstr(out, "no rest result"));
    drop(in);

    rest_run(&in[0], "d");
    load_run(&in[1], "other", 40u, 0u, 1);
    CHECK(report(in, 2, out, sizeof out) == 3 && strstr(out, "disk hash differs"));
    in[1].meta.present = 0;
    CHECK(report(in, 2, out, sizeof out) == 3);
    drop(in);

    rest_run(&in[0], "d");                                     /* a FAIL finding beats a PASS line */
    CHECK(iso_log_add(&in[0].log, "ISO|FIND|ISO-1|FAIL|00001000|00001fff|x\n", 40) == 0);
    CHECK(iso_log_verdict(&in[0].log, 1, &found) == ISO_FAIL);
    CHECK(report(in, 1, out, sizeof out) == 1);
    iso_log_free(&in[0].log);
}

static void test_truncated(void) {
    static char out[32768];
    iso_input in[2];
    rest_run(&in[0], "d");
    load_run(&in[1], "d", 40u, 0u, 1);
    CHECK(iso_log_add(&in[0].log, "ISO|NOTE|ISO-1 finding lines not printed: 7\n", 45) == 0);
    CHECK(report(in, 2, out, sizeof out) == 0 && strstr(out, "cut off"));
    drop(in);
}

/* planted: a failed file system pass, and create errors; also over a runner result line that said PASS */
static void test_load_findings(void) {
    static char out[32768];
    iso_input in[2];
    int old_pass;
    for (old_pass = 0; old_pass < 2; old_pass++) {
        rest_run(&in[0], "d");
        g_fs_failed = 1u;
        load_run(&in[1], "d", 40u, 0u, 1);
        g_fs_failed = 0u;
        if (old_pass) CHECK(iso_log_add(&in[1].log, "ISO|RESULT|ISO-6|PASS|x\n", 24) == 0);
        CHECK(report(in, 2, out, sizeof out) == 1);
        CHECK(strstr(out, "failed under load: 1 of 3") && strstr(out, "ISO-6 FAIL"));
        drop(in);

        rest_run(&in[0], "d");
        g_create_errors = 2u;
        load_run(&in[1], "d", 40u, 0u, 1);
        g_create_errors = 0u;
        if (old_pass) CHECK(iso_log_add(&in[1].log, "ISO|RESULT|ISO-6|PASS|x\n", 24) == 0);
        CHECK(report(in, 2, out, sizeof out) == 2);
        CHECK(strstr(out, "create errors (2)") && strstr(out, "ISO-6 SKIP"));
        drop(in);
    }
}

/* one reading as the runner takes it: area before, probe still as found, area after */
static iso_reading reading(uint32_t before, int bad, uint32_t after) {
    iso_reading r;
    r.before = before;
    r.bad = bad;
    r.after = after;
    return r;
}

static void test_confirm(void) {
    iso_confirm c;
    char text[96], small[4];
    uint32_t i;

    /* the gap on the G3: no area in any look-up, readable in every probe */
    iso_confirm_start(&c, 0, 1000u);
    CHECK(iso_confirm_due(&c, 1000u));
    CHECK(iso_confirm_add(&c, reading(0, 1, 0)) == ISO_CF_WAIT);
    CHECK(!iso_confirm_due(&c, 1059u) && iso_confirm_due(&c, 1060u));
    CHECK(iso_confirm_add(&c, reading(0, 1, 0)) == ISO_CF_WAIT);
    CHECK(!iso_confirm_due(&c, 1299u) && iso_confirm_due(&c, 1300u));
    CHECK(iso_confirm_add(&c, reading(0, 1, 0)) == ISO_CF_STANDS);
    iso_confirm_text(&c, text, sizeof text);
    CHECK(strcmp(text, "0/L/0 0/L/0 0/L/0") == 0);
    iso_confirm_text(&c, small, sizeof small);
    CHECK(strlen(small) == 3u);

    /* a task's stack: the area is there at the next look-up */
    iso_confirm_start(&c, 0, 0);
    CHECK(iso_confirm_add(&c, reading(0, 1, 0x424Du)) == ISO_CF_CHANGED);
    iso_confirm_start(&c, 0, 0);
    CHECK(iso_confirm_add(&c, reading(0x424Du, 1, 0)) == ISO_CF_CHANGED);
    iso_confirm_text(&c, text, sizeof text);
    CHECK(strcmp(text, "424d/L/0") == 0);

    /* it came and went between look-up and probe: the first reading sees neither, a later one no load */
    for (i = 1; i < ISO_CONFIRM_READINGS; i++) {
        uint32_t k;
        iso_confirm_start(&c, 0, 0);
        for (k = 0; k < i; k++) CHECK(iso_confirm_add(&c, reading(0, 1, 0)) == ISO_CF_WAIT);
        CHECK(iso_confirm_add(&c, reading(0, 0, 0)) == ISO_CF_CHANGED);
        iso_confirm_start(&c, 0, 0);
        for (k = 0; k < i; k++) CHECK(iso_confirm_add(&c, reading(0, 1, 0)) == ISO_CF_WAIT);
        CHECK(iso_confirm_add(&c, reading(7u, 1, 7u)) == ISO_CF_CHANGED);
    }

    /* judged against an area (declared but faulted, refused): the same area must stay, a vanished or
     * replaced one is a change */
    iso_confirm_start(&c, 5u, 0);
    CHECK(iso_confirm_add(&c, reading(5u, 1, 5u)) == ISO_CF_WAIT);
    CHECK(iso_confirm_add(&c, reading(0, 1, 0)) == ISO_CF_CHANGED);
    iso_confirm_start(&c, 5u, 0);
    CHECK(iso_confirm_add(&c, reading(6u, 1, 6u)) == ISO_CF_CHANGED);

    iso_confirm_start(&c, 0, 0xFFFFFFF0u);                     /* the tick counter wraps */
    CHECK(iso_confirm_add(&c, reading(0, 1, 0)) == ISO_CF_WAIT);
    CHECK(!iso_confirm_due(&c, 0x0000002Bu) && iso_confirm_due(&c, 0x0000002Cu));
}

static void test_causes(void) {
    CHECK(iso_load_causes(ISO_PASS, ISO_PASS, 1, ISO_PASS, 1, ISO_PASS, 1, 0) == 0u);
    CHECK(iso_load_causes(ISO_SKIP, ISO_PASS, 1, ISO_PASS, 1, ISO_PASS, 1, 0) == ISO_WHY_PARTIAL);
    CHECK(iso_load_causes(ISO_PASS, ISO_PASS, 0, ISO_SKIP, 1, ISO_PASS, 1, 0) == ISO_WHY_NO_REST);
    CHECK(iso_load_causes(ISO_PASS, ISO_PASS, 1, ISO_PASS, 1, ISO_PASS, 0, 0) == ISO_WHY_NO_LOAD);
    CHECK(iso_load_causes(ISO_PASS, ISO_PASS, 1, ISO_PASS, 1, ISO_PASS, 1, 2) == ISO_WHY_CREATE);
    CHECK(iso_load_ran(4, 0, 1) && !iso_load_ran(3, 0, 1) && !iso_load_ran(4, -1, 1) && !iso_load_ran(4, 0, 0));
    CHECK(iso_load_verdict(ISO_PASS, ISO_PASS, ISO_PASS, ISO_PASS, 0, 0) == ISO_PASS);
    CHECK(iso_load_verdict(ISO_PASS, ISO_PASS, ISO_PASS, ISO_PASS, 0, 1) == ISO_FAIL);
    CHECK(iso_load_verdict(ISO_PASS, ISO_PASS, ISO_PASS, ISO_PASS, ISO_WHY_CREATE, 0) == ISO_SKIP);
    CHECK(iso_load_verdict(ISO_PASS, ISO_PASS, ISO_PASS, ISO_PASS, ISO_WHY_CREATE, 1) == ISO_FAIL);
}

static void test_design(void) {
    iso_area sparse = area(1, 0, 0x1000u, 2, ISO_USAGE_RAM), plain = sparse;
    sparse.options = ISO_OPTION_SPARSE;
    CHECK(iso_fault_as_designed(&sparse, 4));
    CHECK(!iso_fault_as_designed(&sparse, 5) && !iso_fault_as_designed(&plain, 4) && !iso_fault_as_designed(NULL, 4));
}

int main(void) {
    test_ranges();
    test_areas();
    test_classify();
    test_exclusion();
    test_canary();
    test_runs();
    test_report();
    test_truncated();
    test_load_findings();
    test_confirm();
    test_causes();
    test_design();
    if (g_fail) return 1;
    printf("test_iso: all checks passed\n");
    return 0;
}
