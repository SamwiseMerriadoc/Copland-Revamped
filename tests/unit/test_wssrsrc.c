/*
 * test_wssrsrc.c — CTest for WS-R's host tool (wssrsrc, WSS, ADR-0012; 2026-12-20). Asset-free (Rule 17).
 *   A. gen: every case file is a MacBinary II file (type 'rsrc', creator 'RSED', no data fork) whose
 *      resource fork hashes to the value in cases.tsv; every fork differs from every other one.
 *   B. The resource under test is where cases.tsv says: for type, compressed and control cases the map
 *      is valid and ch_rsrc_get returns the payload of the listed length; the font cases carry a FOND
 *      that names the font; the control's 'STR ' 128 is "WS-R control".
 *   C. The map cases are malformed where they say: the host reader (ch_rsrc_count) refuses the ones
 *      whose header, map or references point outside the fork, and accepts the valid-looking ones.
 *   D. The 'lang' cases sit on the right side of the F-33 check (CoreResources stub, F-33 deep dive §3).
 *   E. Determinism: the same seed gives the same bytes; another seed changes only the random cases.
 *   F. --exclude drops a case from the files and the list and marks it in cases.tsv; an unknown name
 *      and bad arguments are refused (exit 2). The guest list is CR-separated, control first excluded.
 *   G. verdict: a synthetic cst_report.json that passes; one per failure kind (a FAIL line, a file the
 *      system died in, a nub halt, a TCoreServer line, no SUITE END, a control test that failed) -> 1;
 *      unreadable input -> 2.
 *
 * usage: test_wssrsrc <wssrsrc binary> <scratch dir>
 */
#include "coplandhost/buf.h"
#include "coplandhost/rsrc.h"
#include "coplandhost/sha256.h"

#include <stdio.h>
#include <stdlib.h>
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

static const char *g_tool, *g_dir;
static char g_log[4096];

static int run(const char *args)
{
    char cmd[8192];
#ifdef _WIN32
    snprintf(cmd, sizeof cmd, "\"\"%s\" %s > \"%s\" 2>&1\"", g_tool, args, g_log);
    return system(cmd);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" %s > \"%s\" 2>&1", g_tool, args, g_log);
    int st = system(cmd);
    return (st >= 0 && (st & 0x7F) == 0) ? (st >> 8) & 0xFF : -1;
#endif
}

static int log_has(const char *s)
{
    ch_buf b;
    if (ch_read_file(g_log, &b) != 0)
        return 0;
    ch_buf_u8(&b, 0);
    int found = strstr((const char *)b.p, s) != NULL;
    ch_buf_free(&b);
    return found;
}

static void path_in(char *out, size_t n, const char *a, const char *b)
{
    if (b)
        snprintf(out, n, "%s/%s/%s", g_dir, a, b);
    else
        snprintf(out, n, "%s/%s", g_dir, a);
}

/* ---------- cases.tsv ---------- */

typedef struct {
    char name[40], family[16], type[8], id[8], status[12], sha[65];
    long len;
} row;

static int load_rows(const char *dir, row **out)
{
    char p[1024];
    path_in(p, sizeof p, dir, "cases.tsv");
    ch_buf b;
    if (ch_read_file(p, &b) != 0)
        return -1;
    ch_buf_u8(&b, 0);
    int n = 0, cap = 0;
    row *rows = NULL;
    for (char *s = (char *)b.p, *nl; s && *s; s = nl ? nl + 1 : NULL) {
        nl = strchr(s, '\n');
        if (nl)
            *nl = 0;
        if (*s == '#')
            continue;
        char *f[8];
        int k = 0;
        for (char *t = s; k < 8; k++) {
            f[k] = t;
            char *tab = strchr(t, '\t');
            if (!tab)
                break;
            *tab = 0;
            t = tab + 1;
        }
        if (k < 7)
            continue;
        if (n == cap) {
            cap = cap ? 2 * cap : 64;
            rows = (row *)realloc(rows, (size_t)cap * sizeof *rows);
        }
        row *r = &rows[n++];
        snprintf(r->name, sizeof r->name, "%s", f[0]);
        snprintf(r->family, sizeof r->family, "%s", f[1]);
        snprintf(r->type, sizeof r->type, "%s", f[2]);
        snprintf(r->id, sizeof r->id, "%s", f[3]);
        r->len = atol(f[4]);
        snprintf(r->status, sizeof r->status, "%s", f[5]);
        snprintf(r->sha, sizeof r->sha, "%s", f[6]);
    }
    ch_buf_free(&b);
    *out = rows;
    return n;
}

static const row *find_row(const row *rows, int n, const char *name)
{
    for (int i = 0; i < n; i++)
        if (!strcmp(rows[i].name, name))
            return &rows[i];
    return NULL;
}

/* The resource fork of a case's MacBinary file (copied into fork); 0, or -1 if absent or not MacBinary. */
static int read_fork(const char *dir, const char *name, ch_buf *fork, char type[5], char creator[5],
                     uint32_t *dlen)
{
    char p[1024], fn[64];
    snprintf(fn, sizeof fn, "%s.bin", name);
    path_in(p, sizeof p, dir, fn);
    ch_buf b;
    if (ch_read_file(p, &b) != 0)
        return -1;
    int rc = -1;
    if (b.len >= 128 && b.p[1] == strlen(name) && !memcmp(b.p + 2, name, b.p[1])) {
        uint32_t d = ch_rd32(b.p + 83), r = ch_rd32(b.p + 87);
        size_t roff = 128 + ((d + 127u) & ~127u);
        if (roff + r <= b.len) {
            memcpy(type, b.p + 65, 4);
            type[4] = 0;
            memcpy(creator, b.p + 69, 4);
            creator[4] = 0;
            *dlen = d;
            ch_buf_init(fork);
            ch_buf_put(fork, b.p + roff, r);
            rc = 0;
        }
    }
    ch_buf_free(&b);
    return rc;
}

/* ---------- A-D: one generation ---------- */

static void test_gen(void)
{
    g_case = "gen";
    char out[1024], args[2048];
    path_in(out, sizeof out, "g1", NULL);
    snprintf(args, sizeof args, "gen \"%s\"", out);
    CHECK(run(args) == 0);
    row *rows = NULL;
    int n = load_rows("g1", &rows);
    CHECK(n >= 100);
    if (n <= 0)
        return;
    CHECK(!strcmp(rows[0].name, "control"));
    int nt = 0, nm = 0, nc = 0;
    for (int i = 0; i < n; i++) {
        const row *r = &rows[i];
        g_case = r->name;
        CHECK(strlen(r->name) >= 1 && strlen(r->name) <= 31 && !strchr(r->name, ':'));
        CHECK(!strcmp(r->status, "run"));
        ch_buf fork;
        char type[5], creator[5];
        uint32_t dlen = 1;
        int readable = read_fork("g1", r->name, &fork, type, creator, &dlen) == 0;
        CHECK(readable);
        if (!readable)
            continue;
        CHECK(!strcmp(type, "rsrc") && !strcmp(creator, "RSED") && dlen == 0);
        char hex[65];
        ch_sha256_hex(fork.p, fork.len, hex);
        CHECK(!strcmp(hex, r->sha));
        for (int j = 0; j < i; j++)
            CHECK(strcmp(rows[j].sha, r->sha) != 0);
        const uint8_t *d;
        size_t len;
        if (!strcmp(r->family, "map")) {
            nm++;
        } else {
            /* B: the resource under test is there, with the listed length */
            char t4[4];
            memcpy(t4, r->type, 4);
            CHECK(ch_rsrc_get(fork.p, fork.len, t4, (int16_t)atoi(r->id), &d, &len) == 1);
            CHECK((long)len == r->len);
            if (!strcmp(r->family, "type"))
                nt++;
            if (!strcmp(r->family, "compressed")) {
                nc++;
                CHECK(ch_rsrc_count(fork.p, fork.len, "STR ", NULL) == 1);
            }
            if (!strcmp(r->type, "FONT") || !strcmp(r->type, "sfnt")) {
                /* a valid FOND with the same ID names the font: association entry at 54..59 */
                const uint8_t *fd;
                size_t fl;
                CHECK(ch_rsrc_get(fork.p, fork.len, "FOND", (int16_t)atoi(r->id), &fd, &fl) == 1 && fl == 60);
                if (fl == 60) {
                    CHECK(ch_rd16(fd + 58) == (uint16_t)atoi(r->id));
                    CHECK(ch_rd16(fd + 54) == (!strcmp(r->type, "sfnt") ? 0 : 12));
                }
            }
        }
        ch_buf_free(&fork);
    }
    CHECK(nt >= 70 && nm >= 25 && nc >= 15);

    /* B: control */
    g_case = "control";
    ch_buf fork;
    char type[5], creator[5];
    uint32_t dlen;
    const uint8_t *d;
    size_t len;
    CHECK(read_fork("g1", "control", &fork, type, creator, &dlen) == 0);
    CHECK(ch_rsrc_get(fork.p, fork.len, "STR ", 128, &d, &len) == 1 && len == 13 && !memcmp(d, "\x0cWS-R control", 13));
    ch_buf_free(&fork);

    /* B: FOND-ok carries a FONT; FOND-f-private is ID -128 */
    g_case = "FOND-ok";
    const row *ok = find_row(rows, n, "FOND-ok");
    CHECK(ok && read_fork("g1", "FOND-ok", &fork, type, creator, &dlen) == 0);
    if (ok) {
        CHECK(ch_rsrc_get(fork.p, fork.len, "FONT", (int16_t)atoi(ok->id), &d, &len) == 1 && len == 40);
        ch_buf_free(&fork);
    }
    g_case = "FOND-f-private";
    const row *pv = find_row(rows, n, "FOND-f-private");
    CHECK(pv && !strcmp(pv->id, "-128") && pv->len == 60);

    /* C: the map cases against the host reader */
    static const struct {
        const char *name;
        int malformed; /* 1: ch_rsrc_count refuses; 0: reads */
    } k_map[] = {
        {"map-dataoff-past", 1}, {"map-mapoff-past", 1}, {"map-maplen-huge", 1}, {"map-datalen-huge", 1},
        {"map-maplen-small", 1}, {"map-tl-off", 1},       {"map-reflist-off", 1}, {"map-ref-data-past", 1},
        {"map-ref-len-huge", 1}, {"map-tiny", 1},         {"map-refcount-max", 1},
        {"map-readonly", 0},     {"map-attrs-all", 0},    {"map-dup-ids", 0},     {"map-typecount-none", 0},
        {"map-name-off-past", 0}, {"map-copy-differs", 0}, {"map-nl-off", 0},
    };
    for (size_t i = 0; i < sizeof k_map / sizeof k_map[0]; i++) {
        g_case = k_map[i].name;
        CHECK(read_fork("g1", k_map[i].name, &fork, type, creator, &dlen) == 0);
        long c = ch_rsrc_count(fork.p, fork.len, "STR ", NULL);
        if (k_map[i].malformed)
            CHECK(c == -1);
        else
            CHECK(c >= 0);
        ch_buf_free(&fork);
    }
    g_case = "map-empty";
    CHECK(read_fork("g1", "map-empty", &fork, type, creator, &dlen) == 0 && fork.len == 0);
    g_case = "map-dup-ids";
    CHECK(read_fork("g1", "map-dup-ids", &fork, type, creator, &dlen) == 0);
    CHECK(ch_rsrc_count(fork.p, fork.len, "STR ", NULL) == 2);
    ch_buf_free(&fork);
    g_case = "map-typecount-none";
    CHECK(read_fork("g1", "map-typecount-none", &fork, type, creator, &dlen) == 0);
    CHECK(ch_rsrc_count(fork.p, fork.len, "STR ", NULL) == 0);
    ch_buf_free(&fork);

    /* D: 'lang' against the F-33 check: n >= 0x34; count at 0x28 (0 = nothing to walk); p = 0x2C + the
     * word at 0x30; p < n, n - p >= 0x1C, u16(p+0x18) + 10 <= n - p, u16(p+0x1A) <= n - p. */
    static const struct {
        const char *name;
        int passes;
    } k_lang[] = {
        {"lang-a-empty", 0}, {"lang-b-short", 0}, {"lang-c-offfar", 0}, {"lang-c-offjust", 0},
        {"lang-c-passff", 1}, {"lang-d-countmax", 1}, {"lang-f-text", 0},
    };
    for (size_t i = 0; i < sizeof k_lang / sizeof k_lang[0]; i++) {
        g_case = k_lang[i].name;
        CHECK(read_fork("g1", k_lang[i].name, &fork, type, creator, &dlen) == 0);
        int r = ch_rsrc_get(fork.p, fork.len, "lang", 128, &d, &len);
        CHECK(r == 1);
        int pass = 0;
        if (r == 1 && len >= 0x34) {
            uint32_t cnt = ch_rd32(d + 0x28);
            uint64_t p = 0x2Cull + ch_rd32(d + 0x30);
            pass = cnt == 0 || (p < len && len - p >= 0x1C && ch_rd16(d + p + 0x18) + 10u <= len - p &&
                                ch_rd16(d + p + 0x1A) <= len - p);
        }
        CHECK(pass == k_lang[i].passes);
        ch_buf_free(&fork);
    }
    free(rows);
}

/* ---------- E: determinism ---------- */

static void test_seed(void)
{
    g_case = "seed";
    char out[1024], args[2048];
    path_in(out, sizeof out, "g2", NULL);
    snprintf(args, sizeof args, "gen \"%s\"", out);
    CHECK(run(args) == 0);
    path_in(out, sizeof out, "g3", NULL);
    snprintf(args, sizeof args, "gen \"%s\" --seed 1", out);
    CHECK(run(args) == 0);
    char p1[1024], p2[1024];
    path_in(p1, sizeof p1, "g1", "cases.tsv");
    path_in(p2, sizeof p2, "g2", "cases.tsv");
    ch_buf a = {0}, b = {0}; /* b is not read when a fails: MSVC C4701 */
    CHECK(ch_read_file(p1, &a) == 0 && ch_read_file(p2, &b) == 0);
    CHECK(a.len == b.len && !memcmp(a.p, b.p, a.len));
    ch_buf_free(&a);
    ch_buf_free(&b);
    row *r1 = NULL, *r3 = NULL;
    int n1 = load_rows("g1", &r1), n3 = load_rows("g3", &r3);
    CHECK(n1 == n3 && n1 > 0);
    int changed = 0;
    for (int i = 0; i < n1 && i < n3; i++) {
        g_case = r1[i].name;
        int random = strstr(r1[i].name, "-e-") || strstr(r1[i].name, "-g-") || strstr(r1[i].name, "random") ||
                     !strcmp(r1[i].name, "map-tiny") || !strncmp(r1[i].name, "cmp", 3);
        int same = !strcmp(r1[i].sha, r3[i].sha);
        if (!random)
            CHECK(same);
        changed += !same;
        if (!strcmp(r1[i].name, "lang-e-rand128") || !strcmp(r1[i].name, "map-random-fork"))
            CHECK(!same);
    }
    CHECK(changed >= 20);
    free(r1);
    free(r3);
}

/* ---------- F: --exclude, the list, usage ---------- */

static void test_exclude(void)
{
    g_case = "exclude";
    char out[1024], args[2048], p[1024];
    path_in(out, sizeof out, "g4", NULL);
    snprintf(args, sizeof args, "gen \"%s\" --exclude lang-b-short --exclude map-tl-off", out);
    CHECK(run(args) == 0);
    CHECK(log_has("2 excluded"));
    row *rows = NULL;
    int n = load_rows("g4", &rows);
    const row *r = find_row(rows, n, "lang-b-short");
    CHECK(r && !strcmp(r->status, "excluded"));
    path_in(p, sizeof p, "g4", "lang-b-short.bin");
    CHECK(!ch_path_exists(p));
    path_in(p, sizeof p, "g4", "lang-c-offfar.bin");
    CHECK(ch_path_exists(p));
    /* the guest list: MacBinary TEXT, names CR-separated, no control, no excluded case */
    path_in(p, sizeof p, "g4", "WSR List.bin");
    ch_buf b;
    CHECK(ch_read_file(p, &b) == 0);
    if (b.len >= 128) {
        CHECK(!memcmp(b.p + 65, "TEXT", 4));
        uint32_t dl = ch_rd32(b.p + 83);
        CHECK(128 + dl <= b.len);
        char *list = (char *)malloc(dl + 2);
        memcpy(list + 1, b.p + 128, dl);
        list[0] = '\r';
        list[dl + 1] = 0;
        CHECK(strstr(list, "\rlang-b-short\r") == NULL && strstr(list, "\rmap-tl-off\r") == NULL);
        CHECK(strstr(list, "\rcontrol\r") == NULL);
        CHECK(strstr(list, "\rlang-a-empty\r") != NULL && strstr(list, "\rcmp-notcmp\r") != NULL);
        int lines = 0;
        for (uint32_t i = 0; i < dl; i++)
            lines += list[1 + i] == '\r';
        CHECK(lines == n - 1 - 2);
        free(list);
    }
    ch_buf_free(&b);
    free(rows);
    snprintf(args, sizeof args, "gen \"%s\" --exclude no-such-case", out);
    CHECK(run(args) == 2 && log_has("no such case"));
    snprintf(args, sizeof args, "gen \"%s\" --exclude control", out);
    CHECK(run(args) == 2);
    /* --only: just the named cases and the control */
    path_in(p, sizeof p, "g5", NULL);
    snprintf(args, sizeof args, "gen \"%s\" --only lang-d-countmax --only cmp-ver7", p);
    CHECK(run(args) == 0 && log_has("3 files (") && log_has("124 excluded"));
    row *r5 = NULL;
    int n5 = load_rows("g5", &r5);
    int run5 = 0;
    for (int i = 0; i < n5; i++)
        run5 += !strcmp(r5[i].status, "run");
    CHECK(run5 == 3);
    free(r5);
    snprintf(args, sizeof args, "gen \"%s\" --only lang-d-countmax --exclude cmp-ver7", p);
    CHECK(run(args) == 2);
    snprintf(args, sizeof args, "gen \"%s\" --only nope", p);
    CHECK(run(args) == 2 && log_has("--only nope: no such case"));
    CHECK(run("gen") == 2);
    CHECK(run("bogus") == 2);
    snprintf(args, sizeof args, "gen \"%s\" --seed xyz", out);
    CHECK(run(args) == 2);
    CHECK(run("list") == 0 && log_has("lang-c-passff") && log_has("cmp9-table"));
}

/* ---------- G: verdict ---------- */

enum { R_OK, R_FAILLINE, R_DIED, R_HALT, R_TCORE, R_NOEND, R_CONTROL };

static void put_json_str(ch_buf *b, const char *s)
{
    ch_buf_u8(b, '"');
    for (; *s; s++) {
        if (*s == '"' || *s == '\\')
            ch_buf_u8(b, '\\');
        ch_buf_u8(b, (uint8_t)*s);
    }
    ch_buf_u8(b, '"');
}

/* A cst_report.json for a WS-R run over the cases of g1 (all run). */
static void write_report(const char *file, int kind)
{
    row *rows = NULL;
    int n = load_rows("g1", &rows);
    ch_buf b;
    ch_buf_init(&b);
    const char *head = "{\"suite\": \"CST\", \"telemetry\": [";
    ch_buf_put(&b, head, strlen(head));
    char line[256];
    int first = 1;
#define TEL(...)                                                                                     \
    do {                                                                                             \
        snprintf(line, sizeof line, __VA_ARGS__);                                                    \
        if (!first)                                                                                  \
            ch_buf_put(&b, ", ", 2);                                                                 \
        first = 0;                                                                                   \
        put_json_str(&b, line);                                                                      \
    } while (0)
    TEL("[CST] SUITE BEGIN tests=3");
    TEL("[CST] WSR-01 BEGIN Control resource fork opens and reads back");
    TEL("[CST] WSR-01 BEGIN-FILE control");
    TEL("[CST] WSR-01 FILE control open=0 ref=12 types=2 res=2 loaded=2 bytes=21 lasterr=0 control=ok -> PASS");
    TEL("[CST] WSR-01 RESULT PASS faults_recovered=0 ms=40");
    TEL("[CST] WSR-02 BEGIN Every case: open read-only, load each resource, close");
    for (int i = 1; i < n; i++) {
        TEL("[CST] WSR-02 BEGIN-FILE %s", rows[i].name);
        if (kind == R_DIED && i == 5)
            break;
        if (kind == R_FAILLINE && i == 3)
            TEL("[CST] WSR-02 FILE %s fault=kDataAccessException stage=loading pc=741C0000 addr=89000000 -> FAIL",
                rows[i].name);
        else
            TEL("[CST] WSR-02 FILE %s open=-39 ref=-1 types=0 res=0 loaded=0 bytes=0 lasterr=0 -> PASS", rows[i].name);
    }
    if (kind != R_DIED) {
        TEL("[CST] WSR-02 files=%d faults=0 FreeMem before=1 after=1", n - 1);
        TEL("[CST] WSR-02 RESULT %s faults_recovered=0 ms=900", kind == R_FAILLINE ? "FAIL" : "PASS");
        TEL("[CST] WSR-03 BEGIN Control resource fork still opens and reads back");
        TEL("[CST] WSR-03 RESULT %s faults_recovered=0 ms=40", kind == R_CONTROL ? "FAIL" : "PASS");
        if (kind != R_NOEND)
            TEL("[CST] SUITE END pass=3 fail=0 skip=0 ms=1000");
    }
    snprintf(line, sizeof line, "], \"suite_end_seen\": %s, \"task_halts_reported\": %d, \"unexpected\": [], "
             "\"other_nub_messages\": [",
             kind == R_DIED || kind == R_NOEND ? "false" : "true", kind == R_HALT ? 1 : 0);
    ch_buf_put(&b, line, strlen(line));
    if (kind == R_TCORE)
        put_json_str(&b, "Unhandled Exception in TCoreServer::HandleRequest");
    ch_buf_put(&b, "]}\n", 3);
    char p[1024];
    path_in(p, sizeof p, file, NULL);
    CHECK(ch_write_file(p, b.p, b.len) == 0);
    ch_buf_free(&b);
    free(rows);
#undef TEL
}

static void test_verdict(void)
{
    static const struct {
        const char *file;
        int kind, rc;
        const char *says;
    } k[] = {
        {"rep_ok.json", R_OK, 0, "VERDICT PASS"},
        {"rep_failline.json", R_FAILLINE, 1, "fault=kDataAccessException"},
        {"rep_died.json", R_DIED, 1, "the system died or hung here"},
        {"rep_halt.json", R_HALT, 1, "task halts reported to the nub: 1"},
        {"rep_tcore.json", R_TCORE, 1, "TCoreServer"},
        {"rep_noend.json", R_NOEND, 1, "SUITE END not seen"},
        {"rep_control.json", R_CONTROL, 1, "WSR-03 FAIL"},
    };
    char tsv[1024], rep[1024], args[2600];
    path_in(tsv, sizeof tsv, "g1", "cases.tsv");
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        g_case = k[i].file;
        write_report(k[i].file, k[i].kind);
        path_in(rep, sizeof rep, k[i].file, NULL);
        snprintf(args, sizeof args, "verdict \"%s\" \"%s\"", tsv, rep);
        CHECK(run(args) == k[i].rc);
        CHECK(log_has(k[i].says));
        if (k[i].rc)
            CHECK(log_has("VERDICT FAIL"));
    }
    g_case = "verdict-io";
    snprintf(args, sizeof args, "verdict \"%s\" \"%s/missing.json\"", tsv, g_dir);
    CHECK(run(args) == 2);
    path_in(rep, sizeof rep, "rep_bad.json", NULL);
    CHECK(ch_write_file(rep, "{not json", 9) == 0);
    snprintf(args, sizeof args, "verdict \"%s\" \"%s\"", tsv, rep);
    CHECK(run(args) == 2);
    /* result.json beside the report: a panic line and a task halt are pinned on the files begun last */
    g_case = "verdict-attribution";
    char adir[1024], res[1024];
    path_in(adir, sizeof adir, "attr", NULL);
    CHECK(ch_mkdirs(adir) == 0);
    write_report("attr/cst_report.json", R_OK);
    static const char k_events[] =
        "{\"events\": ["
        "{\"type_hex\": \"0x0451\", \"msg\": \"[CST] WSR-02 BEGIN-FILE lang-a-empty\"},"
        "{\"type_hex\": \"0x0451\", \"msg\": \"PANIC: CoreResources PANIC: Unhandled Exception in TCoreServer::HandleRequest\"},"
        "{\"type_hex\": \"0x0451\", \"msg\": \"PANIC: CoreResources PANIC: Unhandled Exception in TCoreServer::HandleRequest\", \"duplicate\": true},"
        "{\"type_hex\": \"0x0451\", \"msg\": \"[CST] WSR-02 FILE lang-a-empty open=0 -> PASS\"},"
        "{\"type_hex\": \"0x0451\", \"msg\": \"[CST] WSR-02 BEGIN-FILE lang-b-short\"},"
        "{\"type_hex\": \"0x0451\", \"msg\": \"Assert Failed, Component \\\"rsrc\\\" Assert \\\"type != 0\\\"\"},"
        "{\"type_hex\": \"0x0451\", \"msg\": \"[CST] WSR-02 BEGIN-FILE cmp-ver7\"},"
        "{\"type_hex\": \"0x044d\"},"
        "{\"type_hex\": \"0x0451\", \"msg\": \"[CST] WSR-02 BEGIN-FILE cmp-verff\"}"
        "]}";
    path_in(res, sizeof res, "attr", "result.json");
    CHECK(ch_write_file(res, k_events, sizeof k_events - 1) == 0);
    path_in(rep, sizeof rep, "attr", "cst_report.json");
    snprintf(args, sizeof args, "verdict \"%s\" \"%s\"", tsv, rep);
    CHECK(run(args) == 1);
    CHECK(log_has("lang-a-empty         FAIL  the runner passed it, but the system reported a panic or task halt meanwhile"));
    CHECK(log_has("nub: 1 message(s) (1 panic or unhandled), 0 task halt(s); first: PANIC: CoreResources"));
    CHECK(log_has("nub: 0 message(s) (0 panic or unhandled), 1 task halt(s)"));
    /* a debug assert alone is 0x0451 traffic, not a failure (Rule 14, design section 4.2) */
    CHECK(log_has("lang-b-short         PASS  with 1 debug message(s), not a failure; first: Assert Failed"));
    CHECK(!log_has("lang-b-short         FAIL"));
    CHECK(log_has("(1 of them with debug messages)"));
    CHECK(!log_has("cmp-verff            FAIL"));
    CHECK(!log_has("no result.json beside the report"));
    /* an excluded case needs no line */
    char tsv4[1024];
    path_in(tsv4, sizeof tsv4, "g4", "cases.tsv");
    path_in(rep, sizeof rep, "rep_ok.json", NULL);
    snprintf(args, sizeof args, "verdict \"%s\" \"%s\"", tsv4, rep);
    CHECK(run(args) == 0 && log_has("EXCLUDED") && log_has("2 excluded"));
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_wssrsrc <wssrsrc binary> <scratch dir>\n");
        return 2;
    }
    g_tool = argv[1];
    g_dir = argv[2];
    if (ch_mkdirs(g_dir) != 0) {
        fprintf(stderr, "cannot create %s\n", g_dir);
        return 2;
    }
    snprintf(g_log, sizeof g_log, "%s/wssrsrc_test.log", g_dir);
    test_gen();
    test_seed();
    test_exclude();
    test_verdict();
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("test_wssrsrc: all checks passed\n");
    return 0;
}
