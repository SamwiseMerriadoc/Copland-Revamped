/*
 * test_wslinks.c — CTest for WS-L link closure (wsscorpus links, WSS step 0c, ADR-0012) and the library
 * readers it uses: ch_cfrg_read (rsrc.h), ch_pef_linkage_read (pef.h), ch_list_dir (buf.h).
 *
 * Asset-free (Rule 17): synthetic PEF fragments with 'cfrg' 0 resources, as MacBinary II files in a
 * build-tree directory; the "system" is a host folder (--system) instead of a golden image.
 *   A. ch_cfrg_read: members read; no 'cfrg' 0 is 0; a garbage 'cfrg' is -1; a bad memberSize on the
 *      last member is tolerated (Graphing Calculator 1.0b13), on an earlier member it is -1.
 *   B. ch_pef_linkage_read: libraries, imports (weak flags), exports; truncated, not PEF, and an export
 *      name past the loader section are -1, never a crash.
 *   C. ch_list_dir: sorted, without "." and ".."; a missing folder is -1.
 *   D. links: loads; -2807 missing symbol; -2804 missing library two levels down with the "from"
 *      chain; weak library and weak symbol; a library importing from its own program; the 1993
 *      memberSize; an unreadable library (INFO, imports unverified); a 68K program; M3 counts only the
 *      corpus's own imports -> exit 0.
 *   E. links: a prediction against expect (DIFFERS), a 68K file the manifest calls ppc, a copy whose
 *      hash differs, a missing copy (SKIP) and an HFS row without --golden -> exit 1; usage errors -> 2.
 *
 * usage: test_wslinks <wsscorpus binary> <scratch dir>
 */
#include "coplandhost/buf.h"
#include "coplandhost/pef.h"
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

static void path_in(char *out, size_t n, const char *rel)
{
    snprintf(out, n, "%s/%s", g_dir, rel);
}

/* ---------- synthetic fragments ---------- */

/* One import library: its name, weak or not, and its symbols ("?" prefix = weak symbol), NULL-ended. */
typedef struct {
    const char *name;
    int weak;
    const char *syms[6];
} lib_spec;

static void put_str(ch_buf *strs, const char *s, uint32_t *off)
{
    *off = (uint32_t)strs->len;
    ch_buf_put(strs, s, strlen(s) + 1);
}

/* A PEF container with one loader section: the imports of libs[] and the exports exps[] (NULL-ended). */
static void build_pef(const lib_spec *libs, size_t nlibs, const char *const *exps, ch_buf *out)
{
    size_t nimp = 0, nexp = 0;
    for (size_t i = 0; i < nlibs; i++)
        for (size_t k = 0; libs[i].syms[k]; k++)
            nimp++;
    while (exps && exps[nexp])
        nexp++;
    ch_buf strs, body;
    ch_buf_init(&strs);
    ch_buf_init(&body);
    uint32_t lib_off[8], imp_off[32], exp_off[16];
    size_t ii = 0;
    for (size_t i = 0; i < nlibs; i++) {
        put_str(&strs, libs[i].name, &lib_off[i]);
        for (size_t k = 0; libs[i].syms[k]; k++) {
            const char *s = libs[i].syms[k];
            put_str(&strs, s[0] == '?' ? s + 1 : s, &imp_off[ii++]);
        }
    }
    for (size_t i = 0; i < nexp; i++)
        put_str(&strs, exps[i], &exp_off[i]);
    ch_buf_align(&strs, 4);
    uint32_t str_off = (uint32_t)(56 + 24 * nlibs + 4 * nimp), hash_off = str_off + (uint32_t)strs.len;
    /* loader header */
    for (int k = 0; k < 6; k++)
        ch_buf_u32(&body, k % 2 == 0 ? 0xFFFFFFFFu : 0); /* main/init/term: none */
    ch_buf_u32(&body, (uint32_t)nlibs);
    ch_buf_u32(&body, (uint32_t)nimp);
    ch_buf_u32(&body, 0);        /* relocation headers */
    ch_buf_u32(&body, hash_off); /* relocation instructions (none) */
    ch_buf_u32(&body, str_off);
    ch_buf_u32(&body, hash_off);
    ch_buf_u32(&body, 0); /* hash table power: one slot */
    ch_buf_u32(&body, (uint32_t)nexp);
    ii = 0;
    for (size_t i = 0; i < nlibs; i++) {
        size_t cnt = 0;
        while (libs[i].syms[cnt])
            cnt++;
        ch_buf_u32(&body, lib_off[i]);
        ch_buf_u32(&body, 0);
        ch_buf_u32(&body, 0);
        ch_buf_u32(&body, (uint32_t)cnt);
        ch_buf_u32(&body, (uint32_t)ii);
        ch_buf_u32(&body, libs[i].weak ? 0x40000000u : 0);
        ii += cnt;
    }
    ii = 0;
    for (size_t i = 0; i < nlibs; i++)
        for (size_t k = 0; libs[i].syms[k]; k++, ii++)
            ch_buf_u32(&body, ((libs[i].syms[k][0] == '?' ? 0x82u : 0x02u) << 24) | imp_off[ii]);
    ch_buf_put(&body, strs.p, strs.len);
    ch_buf_u32(&body, (uint32_t)(nexp << 18)); /* the one hash slot: every export */
    for (size_t i = 0; i < nexp; i++)
        ch_buf_u32(&body, ch_pef_hash_word((const uint8_t *)exps[i], strlen(exps[i])));
    for (size_t i = 0; i < nexp; i++) {
        ch_buf_u32(&body, (2u << 24) | exp_off[i]);
        ch_buf_u32(&body, 0);
        ch_buf_u16(&body, 0);
    }
    ch_buf_init(out);
    ch_buf_put(out, "Joy!peffpwpc", 12);
    ch_buf_u32(out, 1);
    for (int k = 0; k < 4; k++)
        ch_buf_u32(out, 0);
    ch_buf_u16(out, 1); /* one section */
    ch_buf_u16(out, 0);
    ch_buf_u32(out, 0);
    ch_buf_u32(out, 0xFFFFFFFFu); /* section header: no name */
    ch_buf_u32(out, 0);
    ch_buf_u32(out, (uint32_t)body.len);
    ch_buf_u32(out, (uint32_t)body.len);
    ch_buf_u32(out, (uint32_t)body.len);
    ch_buf_u32(out, 68);
    ch_buf_u32(out, 0x04000400u); /* kind 4 (loader), share 0, alignment 4 */
    ch_buf_put(out, body.p, body.len);
    ch_buf_free(&strs);
    ch_buf_free(&body);
}

/* 'cfrg' 0 with one member per name; usage per member; bad_size puts 0x6B7E in member 'bad_size - 1'. */
static void build_cfrg(const char *const *names, const uint8_t *usage, size_t n, int bad_size, ch_buf *out)
{
    ch_buf_init(out);
    ch_buf_zero(out, 10);
    ch_buf_u16(out, 1); /* version */
    ch_buf_zero(out, 18);
    ch_buf_u16(out, (uint16_t)n);
    for (size_t i = 0; i < n; i++) {
        size_t nl = strlen(names[i]), size = (43 + nl + 3) & ~(size_t)3;
        size_t start = out->len;
        ch_buf_put(out, "pwpc", 4);
        ch_buf_zero(out, 18);
        ch_buf_u8(out, usage[i]);
        ch_buf_u8(out, 1); /* data fork */
        ch_buf_zero(out, 16);
        ch_buf_u16(out, (bad_size && (size_t)bad_size - 1 == i) ? 0x6B7E : (uint16_t)size);
        ch_buf_u8(out, (uint8_t)nl);
        ch_buf_put(out, names[i], nl);
        while (out->len < start + size)
            ch_buf_u8(out, 0);
    }
}

static char g_hex[16][2][65]; /* per program index: data, rsrc */

/* rel: MacBinary file holding PEF 'pef' (may be NULL: data fork "68K") with a 'cfrg' 0 for the given
 * member (none when name is NULL). */
static void write_frag(const char *rel, const char *name, uint8_t usage, int bad_size, const ch_buf *pef, int idx)
{
    char p[1024], dir[1024];
    path_in(p, sizeof p, rel);
    snprintf(dir, sizeof dir, "%s", p);
    char *slash = strrchr(dir, '/');
    if (slash)
        *slash = '\0';
    CHECK(ch_mkdirs(dir) == 0);
    ch_buf fork, mb;
    ch_buf_init(&fork);
    if (name) {
        ch_buf c;
        const char *names[1] = { name };
        build_cfrg(names, &usage, 1, bad_size, &c);
        ch_resource res = { { 'c', 'f', 'r', 'g' }, 0, c.p, c.len };
        ch_rsrc_build(&res, 1, &fork);
        ch_buf_free(&c);
    }
    static const uint8_t m68k[] = "68K code";
    const uint8_t *d = pef ? pef->p : m68k;
    size_t dl = pef ? pef->len : sizeof m68k - 1;
    CHECK(ch_macbinary2("F", "APPL", "TeSt", d, dl, fork.p, fork.len, &mb) == 0);
    CHECK(ch_write_file(p, mb.p, mb.len) == 0);
    if (idx >= 0) {
        ch_sha256_hex(d, dl, g_hex[idx][0]);
        ch_sha256_hex(fork.p, fork.len, g_hex[idx][1]);
    }
    ch_buf_free(&mb);
    ch_buf_free(&fork);
}

/* ---------- A-C: the library readers ---------- */

static void test_cfrg(void)
{
    g_case = "A cfrg";
    const char *names[2] = { "MacIE (Release)", "RadioStream" };
    const uint8_t usage[2] = { 1, 0 };
    ch_buf c, fork;
    build_cfrg(names, usage, 2, 0, &c);
    ch_resource res = { { 'c', 'f', 'r', 'g' }, 0, c.p, c.len };
    ch_rsrc_build(&res, 1, &fork);
    ch_cfrg_member *m = NULL;
    size_t n = 0;
    CHECK(ch_cfrg_read(fork.p, fork.len, &m, &n) == 1 && n == 2);
    if (n == 2) {
        CHECK(memcmp(m[0].arch, "pwpc", 4) == 0 && m[0].usage == 1 && m[0].where == 1);
        CHECK(strcmp((const char *)m[1].name, "RadioStream") == 0 && m[1].usage == 0 && m[1].name_len == 11);
    }
    free(m);
    ch_buf_free(&fork);
    ch_buf_free(&c);
    /* no 'cfrg' 0 */
    static const uint8_t v[8] = { 1 };
    ch_resource other = { { 'v', 'e', 'r', 's' }, 1, v, sizeof v };
    ch_rsrc_build(&other, 1, &fork);
    CHECK(ch_cfrg_read(fork.p, fork.len, &m, &n) == 0 && n == 0 && m == NULL);
    ch_buf_free(&fork);
    /* garbage: a member count far past the resource */
    static uint8_t junk[32];
    memset(junk, 0xC1, sizeof junk);
    ch_resource bad = { { 'c', 'f', 'r', 'g' }, 0, junk, sizeof junk };
    ch_rsrc_build(&bad, 1, &fork);
    CHECK(ch_cfrg_read(fork.p, fork.len, &m, &n) == -1);
    ch_buf_free(&fork);
    /* bad memberSize: tolerated on the last member, refused on an earlier one */
    build_cfrg(names, usage, 2, 2, &c);
    res.data = c.p;
    res.len = c.len;
    ch_rsrc_build(&res, 1, &fork);
    CHECK(ch_cfrg_read(fork.p, fork.len, &m, &n) == 1 && n == 2);
    free(m);
    ch_buf_free(&fork);
    ch_buf_free(&c);
    build_cfrg(names, usage, 2, 1, &c);
    res.data = c.p;
    res.len = c.len;
    ch_rsrc_build(&res, 1, &fork);
    CHECK(ch_cfrg_read(fork.p, fork.len, &m, &n) == -1);
    ch_buf_free(&fork);
    ch_buf_free(&c);
}

static void test_linkage(void)
{
    g_case = "B linkage";
    lib_spec libs[2] = { { "InterfaceLib", 0, { "Foo", "?Gone", NULL } }, { "WeakLib", 1, { "W1", NULL } } };
    const char *exps[] = { "Alpha", "Beta", NULL };
    ch_buf pef;
    build_pef(libs, 2, exps, &pef);
    ch_pef_linkage lk;
    char err[200];
    CHECK(ch_pef_linkage_read(pef.p, pef.len, &lk, err, sizeof err) == 0);
    CHECK(lk.n_libs == 2 && lk.n_imps == 3 && lk.n_exps == 2);
    if (lk.n_libs == 2 && lk.n_imps == 3 && lk.n_exps == 2) {
        CHECK(strcmp(lk.libs[0].name, "InterfaceLib") == 0 && !lk.libs[0].weak && lk.libs[0].count == 2);
        CHECK(strcmp(lk.libs[1].name, "WeakLib") == 0 && lk.libs[1].weak && lk.libs[1].first == 2);
        CHECK(strcmp(lk.imps[1].name, "Gone") == 0 && lk.imps[1].weak && !lk.imps[0].weak);
        CHECK(lk.imps[0].cls == 2);
        CHECK(strcmp(lk.exps[0].name, "Alpha") == 0 && strcmp(lk.exps[1].name, "Beta") == 0);
    }
    ch_pef_linkage_free(&lk);
    CHECK(ch_pef_linkage_read(pef.p, 50, &lk, err, sizeof err) == -1);
    static const uint8_t m68[52] = "Joy!peffm68k"; /* a 68K container, not PowerPC */
    CHECK(ch_pef_linkage_read(m68, sizeof m68, &lk, err, sizeof err) == -1);
    /* an export name longer than the loader section */
    ch_buf bad;
    ch_buf_init(&bad);
    ch_buf_put(&bad, pef.p, pef.len);
    size_t key0 = bad.len - 2 * 10 - 2 * 4; /* first key word */
    ch_wr32(bad.p + key0, 0x7FFF0000u);
    CHECK(ch_pef_linkage_read(bad.p, bad.len, &lk, err, sizeof err) == -1 && strstr(err, "export 0") != NULL);
    ch_buf_free(&bad);
    ch_buf_free(&pef);
}

static void test_list_dir(void)
{
    g_case = "C list_dir";
    char p[1024];
    path_in(p, sizeof p, "ls");
    CHECK(ch_mkdirs(p) == 0);
    const char *files[] = { "b.bin", "a.bin", "c" };
    for (int i = 0; i < 3; i++) {
        char f[1100];
        snprintf(f, sizeof f, "%s/%s", p, files[i]);
        CHECK(ch_write_file(f, "x", 1) == 0);
    }
    char **names;
    long n = ch_list_dir(p, &names);
    CHECK(n == 3);
    if (n == 3)
        CHECK(strcmp(names[0], "a.bin") == 0 && strcmp(names[1], "b.bin") == 0 && strcmp(names[2], "c") == 0);
    if (n >= 0)
        ch_free_names(names, n);
    path_in(p, sizeof p, "no-such-folder");
    CHECK(ch_list_dir(p, &names) == -1);
}

/* ---------- D-E: links ---------- */

static const char HEADER[] = "# test manifest\n";

static void row(ch_buf *m, const char *id, const char *kind, const char *main_, int idx, const char *expect)
{
    char r[1200];
    snprintf(r, sizeof r, "%s\t%s\ttest-source\tA Program\t1.0\t%s\t%s\t%s\t%s\t-\tsynthetic\n", id, kind, main_,
             g_hex[idx][0], g_hex[idx][1], expect);
    ch_buf_put(m, r, strlen(r));
}

static void make_world(void)
{
    ch_buf pef;
    /* the system: InterfaceLib (Foo, Bar, Baz), MathLib (sqrt; imports Baz), BrokenLib (not PEF), Read Me */
    const char *ie[] = { "Foo", "Bar", "Baz", NULL };
    build_pef(NULL, 0, ie, &pef);
    write_frag("sys/InterfaceLib.bin", "InterfaceLib", 0, 0, &pef, -1);
    ch_buf_free(&pef);
    lib_spec ml[1] = { { "InterfaceLib", 0, { "Baz", NULL } } };
    const char *me[] = { "sqrt", NULL };
    build_pef(ml, 1, me, &pef);
    write_frag("sys/MathLib.bin", "MathLib", 0, 0, &pef, -1);
    ch_buf_free(&pef);
    write_frag("sys/Broken.bin", "BrokenLib", 0, 0, NULL, -1);
    write_frag("sys/Read Me.bin", NULL, 0, 0, NULL, -1);

    /* 0: loads */
    lib_spec a1[2] = { { "InterfaceLib", 0, { "Foo", "Bar", NULL } }, { "MathLib", 0, { "sqrt", NULL } } };
    build_pef(a1, 2, NULL, &pef);
    write_frag("corp/a1/App.bin", "App One", 1, 0, &pef, 0);
    ch_buf_free(&pef);
    /* 1: -2807 */
    lib_spec a2[1] = { { "InterfaceLib", 0, { "Foo", "Missing", NULL } } };
    build_pef(a2, 1, NULL, &pef);
    write_frag("corp/a2/App.bin", "App Two", 1, 0, &pef, 1);
    ch_buf_free(&pef);
    /* 2: -2804 two levels down, through its own library */
    lib_spec a3[1] = { { "LocalLib", 0, { "L1", NULL } } };
    build_pef(a3, 1, NULL, &pef);
    write_frag("corp/a3/App.bin", "App Three", 1, 0, &pef, 2);
    ch_buf_free(&pef);
    lib_spec l3[1] = { { "NoSuchLib", 0, { "X", NULL } } };
    const char *l3e[] = { "L1", NULL };
    build_pef(l3, 1, l3e, &pef);
    write_frag("corp/a3/Local.bin", "LocalLib", 0, 0, &pef, -1);
    ch_buf_free(&pef);
    /* 3: weak library and weak symbol */
    lib_spec a4[2] = { { "WeakLib", 1, { "W1", NULL } }, { "InterfaceLib", 0, { "Foo", "?Gone", NULL } } };
    build_pef(a4, 2, NULL, &pef);
    write_frag("corp/a4/App.bin", "App Four", 1, 0, &pef, 3);
    ch_buf_free(&pef);
    /* 4: a library importing from its own program */
    lib_spec a5[1] = { { "PlugLib", 0, { "P1", NULL } } };
    const char *a5e[] = { "AppCallback", NULL };
    build_pef(a5, 1, a5e, &pef);
    write_frag("corp/a5/App.bin", "App Five", 1, 0, &pef, 4);
    ch_buf_free(&pef);
    lib_spec p5[1] = { { "App Five", 0, { "AppCallback", NULL } } };
    const char *p5e[] = { "P1", NULL };
    build_pef(p5, 1, p5e, &pef);
    write_frag("corp/a5/Plug.bin", "PlugLib", 0, 0, &pef, -1);
    ch_buf_free(&pef);
    /* 5: the 1993 memberSize */
    lib_spec a6[1] = { { "InterfaceLib", 0, { "Foo", NULL } } };
    build_pef(a6, 1, NULL, &pef);
    write_frag("corp/a6/App.bin", "", 1, 1, &pef, 5);
    ch_buf_free(&pef);
    /* 6: an unreadable library */
    lib_spec a7[1] = { { "BrokenLib", 0, { "B", NULL } } };
    build_pef(a7, 1, NULL, &pef);
    write_frag("corp/a7/App.bin", "App Seven", 1, 0, &pef, 6);
    ch_buf_free(&pef);
    /* 7: 68K */
    write_frag("corp/a8/Tool.bin", NULL, 0, 0, NULL, 7);
}

static void test_links(void)
{
    char args[4096], mp[1024], root[1024], sys[1024];
    path_in(root, sizeof root, "corp");
    path_in(sys, sizeof sys, "sys");
    ch_buf m;

    g_case = "D links";
    ch_buf_init(&m);
    ch_buf_put(&m, HEADER, strlen(HEADER));
    row(&m, "a1", "ppc", "a1/App.bin", 0, "runs");
    row(&m, "a2", "ppc", "a2/App.bin", 1, "loader");
    row(&m, "a3", "ppc", "a3/App.bin", 2, "loader");
    row(&m, "a4", "fat", "a4/App.bin", 3, "alert");
    row(&m, "a5", "ppc", "a5/App.bin", 4, "crash");
    row(&m, "a6", "ppc", "a6/App.bin", 5, "runs");
    row(&m, "a7", "ppc", "a7/App.bin", 6, "unknown");
    row(&m, "a8", "68k", "a8/Tool.bin", 7, "runs");
    path_in(mp, sizeof mp, "links.tsv");
    CHECK(ch_write_file(mp, m.p, m.len) == 0);
    ch_buf_free(&m);
    snprintf(args, sizeof args, "links \"%s\" --system \"%s\" --root \"%s\" --fragments", mp, sys, root);
    CHECK(run(args) == 0);
    CHECK(log_has("OK       a1                   LOADS   2 libraries, 4 imports resolved")); /* + MathLib's Baz */
    CHECK(log_has("OK       a2                   LOADER  -2807 Can't resolve Missing from InterfaceLib"));
    CHECK(log_has("OK       a3                   LOADER  -2804 Can't load NoSuchLib, from LocalLib, from App Three"));
    CHECK(log_has("OK       a4                   LOADS") && log_has("weak unresolved: 2 imports (1 libraries)"));
    CHECK(log_has("OK       a5                   LOADS   1 libraries, 2 imports resolved"));
    CHECK(log_has("OK       a6                   LOADS"));
    CHECK(log_has("INFO     a7                   LOADS") && log_has("1 libraries unreadable, 1 imports unverified"));
    CHECK(log_has("OK       a8                   68K"));
    CHECK(log_has("fragment BrokenLib\tlibrary\tUNREADABLE (no PowerPC PEF container"));
    CHECK(log_has("system: 3 files with 'cfrg' 0, 3 importable fragments (2 readable, 0 duplicate names), 4 exports"));
    CHECK(log_has("M3: the corpus imports 3 of the 4 exports (75.0%)")); /* Baz: only MathLib imports it */
    CHECK(log_has("8 rows: 7 OK, 0 DIFFERS, 1 INFO (expect unknown), 0 SKIP"));

    g_case = "D links verbose";
    snprintf(args, sizeof args, "links \"%s\" --system \"%s\" --root \"%s\" --verbose", mp, sys, root);
    CHECK(run(args) == 0);
    CHECK(log_has("weak library missing: WeakLib (1 imports)") && log_has("weak symbol missing: Gone from InterfaceLib"));
    CHECK(log_has("library missing: NoSuchLib (1 imports, from LocalLib)"));
    CHECK(log_has("symbol missing: Missing from InterfaceLib (imported by App Two)"));

    g_case = "E links differs";
    ch_buf_init(&m);
    ch_buf_put(&m, HEADER, strlen(HEADER));
    row(&m, "a1", "ppc", "a1/App.bin", 0, "loader");     /* loads, but expected to stop */
    row(&m, "a2", "ppc", "a2/App.bin", 1, "runs");       /* stops, but expected to run */
    row(&m, "a8", "ppc", "a8/Tool.bin", 7, "runs");      /* 68K, but the manifest says ppc */
    row(&m, "a6", "68k", "a6/App.bin", 5, "runs");       /* PowerPC, but the manifest says 68k */
    row(&m, "hash", "ppc", "a1/App.bin", 1, "runs");     /* the copy does not match */
    row(&m, "gone", "ppc", "zz/Gone.bin", 0, "runs");    /* missing: SKIP */
    row(&m, "hfs", "ppc", ":Apple Menu Items:Chooser", 0, "runs"); /* no --golden: SKIP */
    path_in(mp, sizeof mp, "differs.tsv");
    CHECK(ch_write_file(mp, m.p, m.len) == 0);
    ch_buf_free(&m);
    snprintf(args, sizeof args, "links \"%s\" --system \"%s\" --root \"%s\"", mp, sys, root);
    CHECK(run(args) == 1);
    CHECK(log_has("DIFFERS  a1                   LOADS") && log_has("DIFFERS  a2                   LOADER"));
    CHECK(log_has("DIFFERS  a8                   68K     no PowerPC application fragment (the manifest says it has one)"));
    CHECK(log_has("DIFFERS  a6                   LOADS"));
    CHECK(log_has("DIFFERS  hash") && log_has("does not match the manifest's hashes"));
    CHECK(log_has("SKIP (asset missing) gone") && log_has("SKIP     hfs") && log_has("no --golden given"));
    CHECK(log_has("7 rows: 0 OK, 5 DIFFERS, 0 INFO (expect unknown), 2 SKIP"));
    CHECK(log_has("*** 2 programs SKIPPED: asset missing ***"));

    g_case = "E links usage";
    snprintf(args, sizeof args, "links \"%s\" --root \"%s\"", mp, root);
    CHECK(run(args) == 2);
    snprintf(args, sizeof args, "links \"%s\" --system \"%s\" --golden x.img", mp, sys);
    CHECK(run(args) == 2);
    path_in(sys, sizeof sys, "no-such-folder");
    snprintf(args, sizeof args, "links \"%s\" --system \"%s\"", mp, sys);
    CHECK(run(args) == 2 && log_has("cannot list"));
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_wslinks <wsscorpus binary> <scratch dir>\n");
        return 2;
    }
    g_tool = argv[1];
    g_dir = argv[2];
    if (ch_mkdirs(g_dir) != 0) {
        fprintf(stderr, "cannot create %s\n", g_dir);
        return 2;
    }
    snprintf(g_log, sizeof g_log, "%s/wslinks_test.log", g_dir);
    test_cfrg();
    test_linkage();
    test_list_dir();
    make_world();
    test_links();
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("test_wslinks: all checks passed\n");
    return 0;
}
