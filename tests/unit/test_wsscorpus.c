/*
 * test_wsscorpus.c — CTest for the WSS corpus manifest checker (tools/host/wsscorpus, ADR-0012, step 0b)
 * and the resource-fork reader it uses (ch_rsrc_get / ch_rsrc_count, libcoplandhost).
 *
 * Asset-free (Rule 17): synthetic MacBinary II files and manifests in a build-tree directory.
 *   A. ch_rsrc_get / ch_rsrc_count on a built fork: found, absent, counts and sizes; an empty fork holds
 *      nothing; a truncated fork, a map offset past the end and a reference past the data are -1.
 *   B. info: fork hashes, type/creator, the 'vers' 1 short string, the cfrg and CODE counts.
 *   C. check: two matching copies (OK) and one absent copy (SKIP, loudly) -> exit 0.
 *   D. check: a wrong data-fork hash (MISMATCH) -> exit 1; a copy with a bad header CRC (BAD) -> exit 1.
 *   E. lint: the good manifest passes; each malformed row is refused with exit 2 (bad kind, id used
 *      twice, short hash, a path leaving the corpus, ten fields, bad known token, bad expect, an HFS
 *      path naming a folder); a missing manifest is exit 2.
 *
 * usage: test_wsscorpus <wsscorpus binary> <scratch dir>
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

/* Run the tool; returns its exit status (or -1 if it did not exit normally). */
static int run(const char *args)
{
    char cmd[8192];
#ifdef _WIN32
    /* cmd.exe /c drops the first and last quote of a line that starts with one (as test_mkcfmapp_flags.c). */
    snprintf(cmd, sizeof cmd, "\"\"%s\" %s > \"%s\" 2>&1\"", g_tool, args, g_log);
    return system(cmd);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" %s > \"%s\" 2>&1", g_tool, args, g_log);
    int st = system(cmd);
    return (st >= 0 && (st & 0x7F) == 0) ? (st >> 8) & 0xFF : -1;
#endif
}

/* Does the last run's output contain s? */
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

static void write_text(const char *rel, const char *text)
{
    char p[1024];
    path_in(p, sizeof p, rel);
    CHECK(ch_write_file(p, text, strlen(text)) == 0);
}

/* The synthetic resource fork: 'vers' 1 ("1.2.3"), 'cfrg' 0 (32 bytes), 'CODE' 0 (16) and 1 (40). */
static void build_fork(ch_buf *fork)
{
    static uint8_t vers[16] = { 0x01, 0x23, 0x80, 0x00, 0x00, 0x00, 5, '1', '.', '2', '.', '3', 3, 'A', 'p', 'p' };
    static uint8_t cfrg[32], code0[16], code1[40];
    memset(cfrg, 0xC1, sizeof cfrg);
    memset(code0, 0x00, sizeof code0);
    memset(code1, 0x4E, sizeof code1);
    ch_resource res[4] = {
        { { 'v', 'e', 'r', 's' }, 1, vers, sizeof vers },
        { { 'c', 'f', 'r', 'g' }, 0, cfrg, sizeof cfrg },
        { { 'C', 'O', 'D', 'E' }, 0, code0, sizeof code0 },
        { { 'C', 'O', 'D', 'E' }, 1, code1, sizeof code1 },
    };
    ch_rsrc_build(res, 4, fork);
}

static void test_rsrc_reader(void)
{
    g_case = "A rsrc reader";
    ch_buf fork;
    build_fork(&fork);
    const uint8_t *d = NULL;
    size_t dl = 0, total = 0;
    CHECK(ch_rsrc_get(fork.p, fork.len, "vers", 1, &d, &dl) == 1);
    CHECK(dl == 16 && d[6] == 5 && memcmp(d + 7, "1.2.3", 5) == 0);
    CHECK(ch_rsrc_get(fork.p, fork.len, "vers", 2, &d, &dl) == 0);
    CHECK(ch_rsrc_get(fork.p, fork.len, "STR ", 1, &d, &dl) == 0);
    CHECK(ch_rsrc_count(fork.p, fork.len, "CODE", &total) == 2 && total == 56);
    CHECK(ch_rsrc_count(fork.p, fork.len, "cfrg", &total) == 1 && total == 32);
    CHECK(ch_rsrc_count(fork.p, fork.len, "STR#", &total) == 0 && total == 0);
    CHECK(ch_rsrc_count(fork.p, 0, "CODE", &total) == 0);
    CHECK(ch_rsrc_count(fork.p, 10, "CODE", NULL) == -1);       /* shorter than the header */
    CHECK(ch_rsrc_get(fork.p, fork.len - 8, "vers", 1, &d, &dl) == -1); /* map cut short */
    ch_buf bad;
    ch_buf_init(&bad);
    ch_buf_put(&bad, fork.p, fork.len);
    ch_wr32(bad.p + 4, 0x7FFFFFF0u); /* map offset past the end */
    CHECK(ch_rsrc_count(bad.p, bad.len, "CODE", NULL) == -1);
    memcpy(bad.p, fork.p, fork.len);
    ch_wr32(bad.p + 8, 8); /* data area too small for the bodies the references point at */
    CHECK(ch_rsrc_count(bad.p, bad.len, "CODE", NULL) == -1);
    ch_buf_free(&bad);
    ch_buf_free(&fork);
}

static char g_dhex_app[65], g_rhex_app[65], g_dhex_inst[65], g_rhex_inst[65];

/* root/prog/App.bin (ppc-ish app with the fork above) and root/inst/Setup.bin (data fork only). */
static void make_copies(void)
{
    char p[1024];
    path_in(p, sizeof p, "root/prog");
    CHECK(ch_mkdirs(p) == 0);
    path_in(p, sizeof p, "root/inst");
    CHECK(ch_mkdirs(p) == 0);
    ch_buf fork, mb;
    build_fork(&fork);
    static const uint8_t data[] = "hello, corpus";
    CHECK(ch_macbinary2("App", "APPL", "TeSt", data, sizeof data - 1, fork.p, fork.len, &mb) == 0);
    path_in(p, sizeof p, "root/prog/App.bin");
    CHECK(ch_write_file(p, mb.p, mb.len) == 0);
    ch_sha256_hex(data, sizeof data - 1, g_dhex_app);
    ch_sha256_hex(fork.p, fork.len, g_rhex_app);
    ch_buf_free(&mb);
    static const uint8_t idata[300] = { 1, 2, 3 };
    CHECK(ch_macbinary2("Setup", "APPL", "InSt", idata, sizeof idata, NULL, 0, &mb) == 0);
    path_in(p, sizeof p, "root/inst/Setup.bin");
    CHECK(ch_write_file(p, mb.p, mb.len) == 0);
    ch_sha256_hex(idata, sizeof idata, g_dhex_inst);
    ch_sha256_hex(NULL, 0, g_rhex_inst);
    /* the same file with its header CRC broken */
    mb.p[2] ^= 0x20;
    path_in(p, sizeof p, "root/inst/Broken.bin");
    CHECK(ch_write_file(p, mb.p, mb.len) == 0);
    ch_buf_free(&mb);
    ch_buf_free(&fork);
}

static const char HEADER[] = "# test manifest\n"
                             "# id\tkind\tsource\tname\tversion\tmain\tdata\trsrc\texpect\tknown\tevidence\n";

static void row(char *out, size_t n, const char *id, const char *kind, const char *main_, const char *dhex,
                const char *rhex, const char *expect, const char *known)
{
    snprintf(out, n, "%s\t%s\ttest-source\tA Program\t1.0\t%s\t%s\t%s\t%s\t%s\tsynthetic\n", id, kind, main_, dhex,
             rhex, expect, known);
}

static void test_info(void)
{
    g_case = "B info";
    char args[4096], p[1024];
    path_in(p, sizeof p, "root/prog/App.bin");
    snprintf(args, sizeof args, "info \"%s\"", p);
    CHECK(run(args) == 0);
    CHECK(log_has("name\t\"App\""));
    CHECK(log_has("type\tAPPL/TeSt"));
    CHECK(log_has(g_dhex_app) && log_has(g_rhex_app));
    CHECK(log_has("vers\t\"1.2.3\""));
    CHECK(log_has("cfrg\t1") && log_has("CODE\t2\t56"));
}

static void test_check(void)
{
    char m[8192], r1[1024], r2[1024], r3[1024], args[4096], mp[1024], root[1024];
    path_in(root, sizeof root, "root");
    path_in(mp, sizeof mp, "good.tsv");

    g_case = "C check ok + skip";
    row(r1, sizeof r1, "app1", "ppc", "prog/App.bin", g_dhex_app, g_rhex_app, "runs", "-");
    row(r2, sizeof r2, "setup.1", "installer", "inst/Setup.bin", g_dhex_inst, g_rhex_inst, "crash", "F-32,FBB-14");
    row(r3, sizeof r3, "gone", "68k", "gone/Gone.bin", g_dhex_inst, g_rhex_inst, "unknown", "unnumbered");
    snprintf(m, sizeof m, "%s%s\n%s%s", HEADER, r1, r2, r3);
    write_text("good.tsv", m);
    snprintf(args, sizeof args, "check \"%s\" --root \"%s\"", mp, root);
    CHECK(run(args) == 0);
    CHECK(log_has("OK       app1") && log_has("OK       setup.1"));
    CHECK(log_has("SKIP (asset missing) gone"));
    CHECK(log_has("2 OK, 1 SKIP (asset missing), 0 MISMATCH, 0 BAD"));
    CHECK(log_has("*** 1 program SKIPPED: asset missing ***"));
    /* an HFS-path row without --golden is skipped too */
    row(r3, sizeof r3, "bundled", "ppc", ":Apple Menu Items:Chooser", g_dhex_inst, g_rhex_inst, "runs", "F-30");
    snprintf(m, sizeof m, "%s%s%s", HEADER, r1, r3);
    write_text("golden.tsv", m);
    path_in(mp, sizeof mp, "golden.tsv");
    snprintf(args, sizeof args, "check \"%s\" --root \"%s\"", mp, root);
    CHECK(run(args) == 0);
    CHECK(log_has("SKIP (asset missing) bundled") && log_has("no --golden given"));

    g_case = "D check mismatch";
    char wrong[65];
    memcpy(wrong, g_dhex_app, sizeof wrong);
    wrong[0] = wrong[0] == '0' ? '1' : '0';
    row(r1, sizeof r1, "app1", "ppc", "prog/App.bin", wrong, g_rhex_app, "runs", "-");
    snprintf(m, sizeof m, "%s%s", HEADER, r1);
    write_text("mismatch.tsv", m);
    path_in(mp, sizeof mp, "mismatch.tsv");
    snprintf(args, sizeof args, "check \"%s\" --root \"%s\"", mp, root);
    CHECK(run(args) == 1);
    CHECK(log_has("MISMATCH app1: data fork ") && log_has(g_dhex_app));

    g_case = "D check bad copy";
    row(r1, sizeof r1, "broken", "installer", "inst/Broken.bin", g_dhex_inst, g_rhex_inst, "runs", "-");
    snprintf(m, sizeof m, "%s%s", HEADER, r1);
    write_text("broken.tsv", m);
    path_in(mp, sizeof mp, "broken.tsv");
    snprintf(args, sizeof args, "check \"%s\" --root \"%s\"", mp, root);
    CHECK(run(args) == 1);
    CHECK(log_has("BAD      broken") && log_has("not MacBinary II"));
}

static void lint_refuses(const char *name, const char *bad_row, const char *expect_msg)
{
    char m[8192], r1[1024], args[4096], mp[1024];
    g_case = name;
    row(r1, sizeof r1, "app1", "ppc", "prog/App.bin", g_dhex_app, g_rhex_app, "runs", "-");
    snprintf(m, sizeof m, "%s%s%s", HEADER, r1, bad_row);
    write_text("lint.tsv", m);
    path_in(mp, sizeof mp, "lint.tsv");
    snprintf(args, sizeof args, "lint \"%s\"", mp);
    CHECK(run(args) == 2);
    CHECK(log_has(expect_msg));
}

static void test_lint(void)
{
    char args[4096], mp[1024], r[1024];
    g_case = "E lint good";
    path_in(mp, sizeof mp, "good.tsv");
    snprintf(args, sizeof args, "lint \"%s\"", mp);
    CHECK(run(args) == 0);
    CHECK(log_has("3 rows, format OK"));

    row(r, sizeof r, "x", "cdev", "prog/App.bin", g_dhex_app, g_rhex_app, "runs", "-");
    lint_refuses("E bad kind", r, "kind must be");
    row(r, sizeof r, "app1", "ppc", "prog/App.bin", g_dhex_app, g_rhex_app, "runs", "-");
    lint_refuses("E duplicate id", r, "id is used twice");
    row(r, sizeof r, "x", "ppc", "prog/App.bin", "abc123", g_rhex_app, "runs", "-");
    lint_refuses("E short hash", r, "64 lower-case hex");
    row(r, sizeof r, "x", "ppc", "prog/../../etc/App.bin", g_dhex_app, g_rhex_app, "runs", "-");
    lint_refuses("E leaves corpus", r, "must not leave the corpus");
    row(r, sizeof r, "x", "ppc", "/abs/App.bin", g_dhex_app, g_rhex_app, "runs", "-");
    lint_refuses("E absolute path", r, "relative path");
    row(r, sizeof r, "x", "ppc", "prog/App", g_dhex_app, g_rhex_app, "runs", "-");
    lint_refuses("E not .bin", r, "ending in .bin");
    row(r, sizeof r, "x", "ppc", "prog/App.bin", g_dhex_app, g_rhex_app, "maybe", "-");
    lint_refuses("E bad expect", r, "expect must be");
    row(r, sizeof r, "x", "ppc", "prog/App.bin", g_dhex_app, g_rhex_app, "runs", "F-3x");
    lint_refuses("E bad known", r, "known must be");
    row(r, sizeof r, "x", "ppc", ":Apple Menu Items:", g_dhex_app, g_rhex_app, "runs", "-");
    lint_refuses("E HFS folder", r, "must name a file");
    row(r, sizeof r, "Bad_Id", "ppc", "prog/App.bin", g_dhex_app, g_rhex_app, "runs", "-");
    lint_refuses("E bad id", r, "id must be");
    lint_refuses("E ten fields", "x\tppc\ts\tn\tv\tprog/App.bin\ta\tb\truns\t-\n", "10 fields, expected 11");

    g_case = "E missing manifest";
    path_in(mp, sizeof mp, "no-such.tsv");
    snprintf(args, sizeof args, "lint \"%s\"", mp);
    CHECK(run(args) == 2);
    CHECK(log_has("cannot open"));
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_wsscorpus <wsscorpus binary> <scratch dir>\n");
        return 2;
    }
    g_tool = argv[1];
    g_dir = argv[2];
    if (ch_mkdirs(g_dir) != 0) {
        fprintf(stderr, "cannot create %s\n", g_dir);
        return 2;
    }
    snprintf(g_log, sizeof g_log, "%s/wsscorpus_test.log", g_dir);
    test_rsrc_reader();
    make_copies();
    test_info();
    test_check();
    test_lint();
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("test_wsscorpus: all checks passed\n");
    return 0;
}
