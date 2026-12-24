/*
 * test_sdkheaders.c -- CTest for sdkheaders: header files checked by SHA-256 and converted.
 *
 * Asset-free (Rule 17): made-up files. A: list and install; line ends CR and CR LF; a high byte in a
 * comment becomes UTF-8, in a character or string literal an octal escape; an apostrophe in a comment or
 * after a line end does not open a literal. B: a changed file or a missing one stops everything, and
 * nothing is written. C: a path in the list and wrong arguments are refused.
 *
 * usage: test_sdkheaders <sdkheaders binary> <scratch dir>
 */
#include "coplandhost/buf.h"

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

static void write_text(const char *rel, const char *text)
{
    char p[1024];
    path_in(p, sizeof p, rel);
    if (ch_write_file(p, text, strlen(text)) != 0)
        ch_die("cannot write %s", p);
}

static int file_is(const char *rel, const char *text)
{
    char p[1024];
    path_in(p, sizeof p, rel);
    ch_buf b;
    if (ch_read_file(p, &b) != 0)
        return 0;
    int same = b.len == strlen(text) && (b.len == 0 || memcmp(b.p, text, b.len) == 0);
    if (!same)
        fprintf(stderr, "%s holds:\n%.*s\n", rel, (int)b.len, (const char *)b.p);
    ch_buf_free(&b);
    return same;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_sdkheaders <sdkheaders binary> <scratch dir>\n");
        return 2;
    }
    g_tool = argv[1];
    g_dir = argv[2];
    ch_set_progname("test_sdkheaders");
    char raw[1024], out[1024], list[1024], a[8192], p[1024];
    path_in(raw, sizeof raw, "raw");
    path_in(out, sizeof out, "out");
    path_in(list, sizeof list, "made-up.sha256");
    path_in(g_log, sizeof g_log, "sdkheaders.log");
    if (ch_mkdirs(raw) != 0)
        ch_die("cannot create %s", raw);
    path_in(p, sizeof p, "out/One.h");
    remove(p);
    path_in(p, sizeof p, "out/Two.h");
    remove(p);
    path_in(p, sizeof p, "raw/Pad.h"); /* left by case C2 of an earlier run */
    remove(p);

    g_case = "A convert";
    write_text("raw/One.h", "// it's \xA9\r/* don't \xA9 */\r\nint a = '\xC4" "ab\\'';\rchar *s = \"x\xD2//y\";\r");
    write_text("raw/Two.h", "#error don't\rint b = '\xC4'; // \xD2\r");
    write_text("raw/Align.h", "#pragma options align=mac68k\r #  pragma  options align = power\r"
                              "#pragma options align=reset // end\r#pragma import on\r#pragma options align=packed\r");
    snprintf(a, sizeof a, "list --from \"%s\" --out \"%s\"", raw, list);
    CHECK(run(a) == 0 && log_has("3 files listed"));
    snprintf(a, sizeof a, "install --list \"%s\" --from \"%s\" --to \"%s\"", list, raw, out);
    CHECK(run(a) == 0 && log_has("3 files checked and written"));
    CHECK(file_is("out/One.h", "// it's \xC2\xA9\n/* don't \xC2\xA9 */\nint a = '\\304ab\\'';\nchar *s = \"x\\322//y\";\n"));
    CHECK(file_is("out/Two.h", "#error don't\nint b = '\\304'; // \xE2\x80\x9C\n"));

    CHECK(file_is("out/Align.h", "#include <sdk/align_mac68k.h>\n#include <sdk/align_power.h>\n"
                                 "#include <sdk/align_reset.h>\n#pragma import on\n#pragma options align=packed\n"));

    g_case = "B wrong file";
    path_in(p, sizeof p, "out/One.h");
    remove(p);
    write_text("raw/Two.h", "changed\r");
    CHECK(run(a) == 1 && log_has("Two.h: not the listed file"));
    CHECK(!ch_path_exists(p));
    path_in(p, sizeof p, "raw/Two.h");
    remove(p);
    CHECK(run(a) == 1 && log_has("cannot read"));

    g_case = "C2 padding";
    write_text("raw/Pad.h", "struct Odd {\r    char a[3];\r};\rstruct Oddity {\r    char b;\r};\rtypedef struct Odd Odd;\r");
    write_text("raw/Two.h", "int b;\r");
    char pads[1024], padded[8192];
    path_in(pads, sizeof pads, "odd.txt");
    write_text("odd.txt", "# one a line\nPad.h Odd\nOther.h Missing\n");
    snprintf(padded, sizeof padded, "list --from \"%s\" --out \"%s\"", raw, list);
    CHECK(run(padded) == 0);
    snprintf(padded, sizeof padded, "install --list \"%s\" --from \"%s\" --to \"%s\" --pad \"%s\"", list, raw, out, pads);
    CHECK(run(padded) == 0);
    CHECK(file_is("out/Pad.h", "struct __attribute__((aligned(2))) Odd {\n    char a[3];\n};\nstruct Oddity {\n"
                               "    char b;\n};\ntypedef struct Odd Odd;\n"));
    write_text("odd.txt", "Pad.h Absent\n");
    CHECK(run(padded) == 1 && log_has("0 definitions of struct Absent"));

    g_case = "C refusals";
    write_text("made-up.sha256", "0000000000000000000000000000000000000000000000000000000000000000  ../One.h\n");
    CHECK(run(a) == 1 && log_has("not a plain file name"));
    CHECK(run("install --list x") == 2);
    CHECK(run("list --from") == 2);

    if (failures) {
        fprintf(stderr, "test_sdkheaders: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_sdkheaders: all checks passed\n");
    return 0;
}
