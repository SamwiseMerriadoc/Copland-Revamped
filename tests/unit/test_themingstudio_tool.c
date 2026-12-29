/* Host test of tools/host/themingstudio: --write-recipe then --recipe gives the same bytes as the options
 * given directly; --check and --recipe refuse a damaged fork; a sound base of another sum is used, with a
 * warning. On a synthetic theme (theme_synthetic.h), and on "Default Theme" of a Copland image when one is
 * given and present (read only). Asset-free (rule 17).
 * usage: test_themingstudio_tool TOOL DIRECTORY [IMAGE] */
#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"

#include "../../source/copland/system/theme_recolor.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long g_checks, g_failures;

#define CHECK(x) \
    do { \
        g_checks++; \
        if (!(x)) { \
            g_failures++; \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); \
        } \
    } while (0)

#define T(a, b, c, d) TR_TYPE(a, b, c, d)

#include "theme_synthetic.h"

/* The synthetic theme's pictures use its only color table, so it can take no text color. */
#define CHOICES "--color CC7733 --strength 80"
#define CHOICES_TEXT CHOICES " --text 2255CC"

static const char *g_tool, *g_dir;
static char g_log[1024];

/* A file of the directory; eight at a time. */
static const char *in_dir(const char *name)
{
    static char path[8][1024];
    static int at;
    at = (at + 1) % 8;
    snprintf(path[at], sizeof path[at], "%s/%s", g_dir, name);
    return path[at];
}

/* Runs the tool, its output into g_log: the status of system(). */
static int tool(const char *arguments)
{
    char cmd[8192];
#ifdef _WIN32
    snprintf(cmd, sizeof cmd, "\"\"%s\" %s > \"%s\" 2>&1\"", g_tool, arguments, g_log);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" %s > \"%s\" 2>&1", g_tool, arguments, g_log);
#endif
    return system(cmd);
}

static int said(const char *words)
{
    ch_buf log;
    if (ch_read_file(g_log, &log) != 0)
        return 0;
    size_t n = strlen(words);
    int found = 0;
    for (size_t i = 0; !found && i + n <= log.len; i++)
        found = memcmp(log.p + i, words, n) == 0;
    ch_buf_free(&log);
    return found;
}

static int same_files(const char *a, const char *b)
{
    ch_buf x, y;
    if (ch_read_file(a, &x) != 0)
        return 0;
    if (ch_read_file(b, &y) != 0) {
        ch_buf_free(&x);
        return 0;
    }
    int same = x.len == y.len && x.len > 128 && memcmp(x.p, y.p, x.len) == 0;
    ch_buf_free(&x);
    ch_buf_free(&y);
    return same;
}

static void test_theme(const uint8_t *fork, size_t len, const char *choices)
{
    char args[8192];
    const char *base = in_dir("base"), *direct = in_dir("direct.mbin"), *recipe = in_dir("recipe");
    const char *shared = in_dir("shared.mbin");
    remove(direct);
    remove(recipe);
    remove(shared);
    CHECK(ch_write_file(base, fork, len) == 0);

    snprintf(args, sizeof args, "--check \"%s\"", base);
    CHECK(tool(args) == 0 && said("sound"));
    snprintf(args, sizeof args, "--in \"%s\" --out \"%s\" --name Mine %s", base, direct, choices);
    CHECK(tool(args) == 0);
    snprintf(args, sizeof args, "--write-recipe \"%s\" --in \"%s\" --name Mine --base Base %s", recipe, base,
             choices);
    CHECK(tool(args) == 0);
    snprintf(args, sizeof args, "--recipe \"%s\" --in \"%s\" --out \"%s\"", recipe, base, shared);
    CHECK(tool(args) == 0 && !said("warning"));
    CHECK(same_files(direct, shared));

    /* cut short: refused, and no theme is made */
    const char *cut = in_dir("cut"), *none = in_dir("none.mbin");
    remove(none);
    CHECK(ch_write_file(cut, fork, len / 2) == 0);
    snprintf(args, sizeof args, "--check \"%s\"", cut);
    CHECK(tool(args) != 0 && said("damaged"));
    snprintf(args, sizeof args, "--recipe \"%s\" --in \"%s\" --out \"%s\"", recipe, cut, none);
    CHECK(tool(args) != 0 && !ch_path_exists(none));

    /* a sound base of another sum: a byte of the header's unused room */
    const char *other = in_dir("other"), *made = in_dir("other.mbin");
    remove(made);
    uint8_t *copy = malloc(len);
    memcpy(copy, fork, len);
    copy[200] ^= 1;
    CHECK(ch_write_file(other, copy, len) == 0);
    free(copy);
    snprintf(args, sizeof args, "--recipe \"%s\" --in \"%s\" --out \"%s\"", recipe, other, made);
    CHECK(tool(args) == 0 && said("warning") && said("is different: Base") && ch_path_exists(made));
}

int main(int argc, char **argv)
{
    ch_set_progname("test_themingstudio_tool");
    if (argc < 3) {
        fprintf(stderr, "usage: test_themingstudio_tool TOOL DIRECTORY [IMAGE]\n");
        return 2;
    }
    g_tool = argv[1];
    g_dir = argv[2];
    if (ch_mkdirs(g_dir) != 0)
        return 2;
    snprintf(g_log, sizeof g_log, "%s/log", g_dir);

    Res r[kResources];
    make_resources(r);
    uint32_t len;
    uint8_t *fork = build(r, kResources, &len);
    test_theme(fork, len, CHOICES);
    free(fork);

    FILE *f = argc > 3 ? fopen(argv[3], "rb") : NULL;
    if (f) {
        fclose(f);
        ch_hfs v;
        ch_hfs_file *files;
        ch_hfs_open(argv[3], &v);
        size_t n = ch_hfs_catalog(&v, &files);
        const ch_hfs_file *theme = ch_hfs_find(files, n, ":Themes:Default Theme");
        CHECK(theme != NULL);
        if (theme) {
            ch_buf real;
            ch_hfs_read_fork(&v, theme->r_exts, theme->r_lg_len, &real);
            test_theme(real.p, real.len, CHOICES_TEXT);
            ch_buf_free(&real);
        }
    } else {
        printf("Default Theme: SKIP (no image)\n");
    }
    printf("themingstudio tool: %ld checks, %ld failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
