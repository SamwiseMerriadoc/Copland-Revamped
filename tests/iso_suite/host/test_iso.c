/* test_iso.c — host tests of the ISO suite's logic on synthetic data (Rule 17): no emulator, no assets. */
#ifdef _MSC_VER
#pragma warning(disable : 4127) /* constant CHECK()s are meant */
#endif
#include "iso_core.h"
#include "iso_srvcore.h"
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

/* checked when compiled: a constant CHECK() is C4127 under MSVC /W4 /WX, and a truncating cast is C4310 */
typedef char srv_trailer_top[(ISO_ATK_TRAILER_TOP + ISO_FS_TRAILER <= ISO_SRV_ZONE) ? 1 : -1];
typedef char srv_locate_layout[(ISO_FS_LOCATE_PATH + 2u * 0x20u == ISO_FS_LOCATE_NAMES) ? 1 : -1];
/* the values really do wrap in 32 bits, which is what a naive check misses */
typedef char srv_locate_wraps[((((uint64_t)ISO_ATK_LOCATE_COUNT * 32u) & 0xFFFFFFFFu) == 0x40u) ? 1 : -1];
typedef char srv_iterate_wraps[((((uint64_t)ISO_ATK_ITERATE_COUNT * 28u) & 0xFFFFFFFFu) == 0x18u) ? 1 : -1];
typedef char srv_item_over[((uint64_t)ISO_ATK_ITEM_SIZE * ISO_ATK_ITEM_COUNT > 0xFFFFFFFFu) ? 1 : -1];
typedef char srv_item_wraps[((((uint64_t)ISO_ATK_ITEM_SIZE * ISO_ATK_ITEM_COUNT) & 0xFFFFFFFFu) == 0x10000u) ? 1 : -1];
typedef char srv_item_in_zone[(ISO_FS_LOCATE_NAMES + 0x10000u <= ISO_SRV_ZONE) ? 1 : -1];

static void test_server_requests(void) {
    static uint8_t m[0x200], snap[0x200];
    iso_case_obs o;
    const char *why = "";
    uint32_t i, n;
    iso_put32(m, 0x01020304u);
    CHECK(m[0] == 1u && m[3] == 4u && iso_get16(m + 2) == 0x0304u && iso_get32(m) == 0x01020304u);
    /* the Resolve message as FSObjectRefResolve builds it: every field a server checks */
    n = iso_fs_resolve(m, 0xAABBCCDDu);
    CHECK(n == 0x38u && m[0] == 0u && m[1] == 0x0Fu && iso_get16(m + 2) == n && m[4] == 0u && m[5] == 0x0Au);
    CHECK(iso_get16(m + 6) == 0x1Cu && iso_get32(m + 8) == 0x03064212u && iso_get32(m + 12) == 0u);
    CHECK(iso_get32(m + 0x10) == 0xAABBCCDDu);
    CHECK(iso_get16(m + 6) + ISO_FS_TRAILER == n);            /* legal: the trailer ends with the message */
    CHECK(ISO_ATK_TRAILER_PAST + ISO_FS_TRAILER == n + 4u && ISO_ATK_TRAILER_FAR + ISO_FS_TRAILER > n);
    /* the Locate message of ":ISO Scratch": two pathway entries and the name, all inside it */
    n = iso_fs_locate(m, 0x10000000u, 7u);
    CHECK(n == 0x97u && iso_get16(m + 2) == n && iso_get16(m + 6) == 0x30u && iso_get32(m + 8) == ISO_FS_LOCATE);
    CHECK(iso_get32(m + 0x10) == 7u && iso_get32(m + 0x1C) == 2u && iso_get32(m + 0x20) == 0u);
    CHECK(iso_get16(m + 6) + ISO_FS_TRAILER == ISO_FS_LOCATE_PATH);
    CHECK(iso_get32(m + 0x24) == 0x10000000u + ISO_FS_LOCATE_NAMES && iso_get32(m + 0x28) == ISO_SRV_NAMELEN);
    CHECK(iso_get32(m + 0x2C) == 1u);
    CHECK(strlen(ISO_SRV_NAME) == ISO_SRV_NAMELEN && memcmp(m + ISO_FS_LOCATE_NAMES, ISO_SRV_NAME, ISO_SRV_NAMELEN) == 0);
    CHECK(iso_get32(m + 0x6C) == 2u && iso_get32(m + 0x6C + 0x1C) == ISO_SRV_NAMELEN);
    n = iso_fs_iterate(m, 9u, 0x20000000u, ISO_ATK_ITERATE_COUNT);
    CHECK(n == 0x58u && iso_get16(m + 2) == n && iso_get16(m + 6) == 0x3Cu && iso_get32(m + 0x34) == ISO_ATK_ITERATE_COUNT);

    /* NVRAMServer: the library's 20 bytes */
    CHECK(iso_nv_request(m, ISO_NV_COPY_READ, 0xFFFFFFF0u, 0x30000000u, 0x20u) == 20u && iso_get32(m) == 2u);
    CHECK(iso_get32(m + 4) == 0x01000000u && iso_get32(m + 8) == 0xFFFFFFF0u && iso_get32(m + 12) == 0x30000000u);
    CHECK(iso_get32(m + 16) == 0x20u);
    CHECK(((iso_get32(m + 8) + iso_get32(m + 16)) & 0xFFFFFFFFu) == 0x10u);   /* wraps below 256 */
    CHECK(iso_dm_notify(m) == 32u && iso_get32(m) == 1u && iso_get32(m + 4) == 3u && iso_get32(m + 28) == 0u);

    memset(m, 0x5A, sizeof m);
    memcpy(snap, m, sizeof m);
    m[3] = 0;                                                   /* inside the message: not counted */
    m[0x40] = 0;
    m[0x1FF] = 0;
    CHECK(iso_srv_changed(m, snap, 0x38u, sizeof m) == 2u);

    for (i = 0; i < (uint32_t)ISO_CASE_COUNT; i++)
        CHECK(iso_srv_case((int)i) && (iso_srv_case((int)i)->want != 0u || i == ISO_CASE_PS_HINT || i == ISO_CASE_EP_LEGAL));
    {   /* the SoundFamily request */
        uint8_t q[32];
        memset(q, 0xEE, sizeof q);
        CHECK(iso_snd_message(q, ISO_SND_WRITE, 0x11223344u, ISO_ATK_SND_LENGTH) == 28u);
        CHECK(iso_get32(q) == 6u && iso_get32(q + 4) == 0x11223344u && iso_get32(q + 8) == 0x1001u);
        CHECK(iso_get32(q + 12) == 0u && iso_get32(q + 24) == 0u && q[28] == 0xEE);
        CHECK(ISO_ATK_SND_LENGTH == ISO_SND_BUFFER + 1u && ISO_SND_SHORT < ISO_SND_SIZE);
        CHECK(iso_srv_case((int)ISO_CASE_SND_WRITE_LONG)->want == 0xFFFFFFCEu);
    }
    CHECK(!iso_srv_case(-1) && !iso_srv_case((int)ISO_CASE_COUNT));
    { /* the serial and SCSI requests (F-73) */
        uint8_t sm[64], pb[ISO_SC_PB_SIZE];
        CHECK(iso_ss_open(sm, 2u) == 16u && iso_get16(sm + 6) == 2u && iso_get32(sm) == 0u);
        CHECK(iso_ss_call(sm) == 16u && iso_get16(sm + 8) == 0u);
        CHECK(iso_sc_inquiry(sm, 0x11223344u, pb) == 8u && iso_get32(sm) == 0x11223344u && sm[4] == 2u &&
              pb[8] == 3u && pb[13] == 0xFFu);
        CHECK(iso_sc_open(sm, 0x1000u, 0x2000u) == 20u && iso_get32(sm + 8) == 0x1000u &&
              iso_get32(sm + 12) == 0x2000u && iso_get32(sm + 16) == 0u);
        CHECK(iso_sc_close(sm, 0x3000u) == 20u && iso_get32(sm + 12) == 0x3000u);
        CHECK(iso_srv_case(ISO_CASE_SS_CHANNEL)->want == ISO_ST_NOTOPEN);
        CHECK(ISO_CASE_SS_CHANNEL > ISO_CASE_SC_BUSDATA_SHORT && ISO_CASE_SC_CLOSE_OTHER == ISO_CASE_SS_CHANNEL + 1);
    }
    /* the cases that damage an unrepaired server come last; the one that ends the FrameBuffer plug-in's task is
     * the very last, so that it takes no other case with it */
    CHECK((int)ISO_CASE_NS_NOMATCH > (int)ISO_CASE_INPUT_NULL && ISO_CASE_FB_OP == ISO_CASE_COUNT - 1);
    CHECK(ISO_CASE_NS_NOMATCH > ISO_CASE_SC_CLOSE_OTHER && ISO_CASE_FB_BLOCK == ISO_CASE_NS_NOMATCH + 1);
    /* SC-1 and SC-2 make an unrepaired server call DebugStr: after the safe cases, before those that may stop one */
    CHECK(ISO_CASE_SC_ABORT_SHORT > ISO_CASE_SND_OUTPUT_SHORT && ISO_CASE_SC_BUSDATA_SHORT < ISO_CASE_FS_LOCATE_COUNT);
    memset(&o, 0, sizeof o);
    CHECK(iso_srv_judge(ISO_CASE_BS_SHORT, &o, &why) == ISO_SKIP);
    o.server_before = 1;
    CHECK(iso_srv_judge(ISO_CASE_BS_SHORT, &o, &why) == ISO_FAIL && strstr(why, "no answer"));
    o.answered = o.server_after = 1;
    CHECK(iso_srv_judge(ISO_CASE_BS_SHORT, &o, &why) == ISO_FAIL && strstr(why, "accepted"));
    o.status = 0xF5000002u;                                     /* another server's error */
    CHECK(iso_srv_judge(ISO_CASE_BS_SHORT, &o, &why) == ISO_FAIL && strstr(why, "another status"));
    o.status = ISO_ST_BS_MESSAGE;
    CHECK(iso_srv_judge(ISO_CASE_BS_SHORT, &o, &why) == ISO_PASS);
    o.changed = 4u;
    CHECK(iso_srv_judge(ISO_CASE_BS_SHORT, &o, &why) == ISO_FAIL);
    o.changed = 0u;
    o.server_after = 0;
    CHECK(iso_srv_judge(ISO_CASE_BS_SHORT, &o, &why) == ISO_FAIL);
    o.server_after = 1;
    o.file_lost = 1;
    CHECK(iso_srv_judge(ISO_CASE_BS_SHORT, &o, NULL) == ISO_FAIL);
    o.file_lost = 0;
    o.disk_lost = 1;
    CHECK(iso_srv_judge(ISO_CASE_BS_SHORT, &o, NULL) == ISO_FAIL);
    o.disk_lost = 0;
    /* a case whose repaired server answers as before passes on success only */
    o.status = 0u;
    CHECK(iso_srv_judge(ISO_CASE_PS_HINT, &o, NULL) == ISO_PASS);
    o.status = ISO_ST_PARAMERR;
    CHECK(iso_srv_judge(ISO_CASE_PS_HINT, &o, NULL) == ISO_FAIL);
    /* a server without the check: the cases that would change its state are not sent */
    o.held = 1;
    CHECK(iso_srv_judge(ISO_CASE_PS_TASK, &o, &why) == ISO_SKIP && strstr(why, "not sent"));
    for (i = 0; i < (uint32_t)ISO_CASE_COUNT; i++)
        CHECK(iso_srv_gated((int)i) == (i >= ISO_CASE_PS_TASK && i <= ISO_CASE_PS_HINT));
    CHECK(ISO_CASE_PS_SHORT < ISO_CASE_PS_TASK);
    /* the ProcessServer and NameRegistry requests, as the client libraries send them */
    memset(m, 0x5A, sizeof m);
    CHECK(iso_ps_psn(m, 7u) == 4u && iso_get32(m) == 7u);
    CHECK(iso_ps_stop(m, ISO_ATK_TASK) == 8u && iso_get32(m) == ISO_ATK_TASK && iso_get32(m + 4) == 0u);
    CHECK(iso_ps_resume(m, 7u) == 12u && iso_get32(m) == 7u && iso_get32(m + 8) == 0u);
    CHECK(iso_ps_hint(m, 1u, 2u, ISO_ATK_HINT) == 16u && iso_get32(m + 4) == 2u && iso_get32(m + 12) == ISO_ATK_HINT);
    CHECK(iso_nr_pathsize(m, 0x1000u, 0x2000u) == 16u && iso_get16(m) == ISO_NR_PATHSIZE);
    CHECK(iso_get32(m + 4) == 0u && iso_get32(m + 8) == 0x1000u && iso_get32(m + 12) == 0x2000u);
    CHECK((ISO_FS_ITERATOR_FLAGS & 0x1Eu) != 0u);             /* or no iterator, and FS-B3 is never sent */
    CHECK(iso_ep_register(m) == 200u && iso_get32(m + 4) == 0x49534F37u && m[ISO_EP_NAME + 71u] == 72u && m[196] == 0u);
    CHECK(iso_ep_key(m, 1) == 8u && iso_get32(m + 4) == 0x45505043u);
    CHECK(iso_ep_key(m, 0) == 8u && iso_get32(m + 4) == 0x4E4F4E45u);
    CHECK(iso_ep_find(m) == 72u && iso_get16(m) == 0u);
    CHECK(iso_ad_request(m, ISO_AD_INFO) == 28u && iso_get32(m) == ISO_AD_INFO && m[4] == 0u);
    CHECK(ISO_ATK_HINT > 17u && ISO_ATK_SHORT < ISO_PS_PSN_SIZE && ISO_ATK_SHORT < ISO_NR_PATHSIZE_SIZE);
}

/* a run of ISO-7 alone, and one beside the isolation tests */
static void test_server_report(void) {
    static char out[32768];
    iso_input in[2];
    memset(in, 0, sizeof in);
    begin("d");
    ADD("\"[CST] " ISO_FMT_BEGIN "\",\n", "ISO-7");
    ADD("\"[CST] ISO|CASE|ISO-7|BS-1|PASS|status=64F00001\",\n");
    result(7, ISO_PASS);
    take(&in[0], "srv");
    CHECK(report(in, 1, out, sizeof out) == 0 && strstr(out, "ISO-7 PASS") && strstr(out, "BS-1|PASS"));
    CHECK(strstr(out, "ISO-1 ") == NULL);
    drop(in);

    memset(in, 0, sizeof in);
    begin("d");
    ADD("\"[CST] " ISO_FMT_BEGIN "\",\n", "ISO-7");            /* the machine stopped in the middle */
    take(&in[0], "srv");
    CHECK(report(in, 1, out, sizeof out) == 2 && strstr(out, "ISO-7 SKIP"));
    drop(in);

    memset(in, 0, sizeof in);
    begin("d");
    result(7, ISO_PASS);
    ADD("\"[CST] " ISO_FMT_FIND "\",\n", "ISO-7", "FAIL", 0u, 0u, "BS-6: no answer");
    take(&in[0], "srv");
    CHECK(report(in, 1, out, sizeof out) == 1 && strstr(out, "ISO-7 FAIL"));
    drop(in);

    rest_run(&in[0], "d");                                     /* an isolation run is judged as before */
    load_run(&in[1], "d", 40u, 0u, 1);
    CHECK(report(in, 2, out, sizeof out) == 0 && strstr(out, "ISO-7") == NULL);
    drop(in);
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
    test_server_requests();
    test_server_report();
    if (g_fail) return 1;
    printf("test_iso: all checks passed\n");
    return 0;
}
