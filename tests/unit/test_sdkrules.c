/*
 * test_sdkrules.c -- CTest for sdkrules, the calling rules worked out from headers.
 *
 * Asset-free (Rule 17) and without the cross compiler: made-up prototypes and a synthetic ELF object with
 * the records that the compiler would make from them.
 *   A. probe: one record per function, from the compiler's prototype list
 *   B. rules: plain, stack=N, data and the refusals; calls without a prototype are listed
 *   C. wrong arguments are refused
 *
 * usage: test_sdkrules <sdkrules binary> <scratch dir>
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
    ch_buf_u8(&b, 0);
    int same = strcmp((const char *)b.p, text) == 0;
    if (!same)
        fprintf(stderr, "%s holds:\n%s", rel, (const char *)b.p);
    ch_buf_free(&b);
    return same;
}

/* ---------- a synthetic PowerPC object with read-only records ---------- */

typedef struct {
    const char *name;
    size_t n;
    uint32_t words[20];
} record;

/* sizeof << 8 | kind, as SDK_P in the probe makes them */
#define T_INT 0x401u
#define T_POINTER 0x405u
#define T_STRUCT 0x80Cu
#define T_LONGLONG 0x801u
#define T_DOUBLE 0x808u

static void write_records(const char *rel, const record *r, size_t n)
{
    ch_buf data, sym, str, out;
    ch_buf_init(&data);
    ch_buf_init(&sym);
    ch_buf_init(&str);
    ch_buf_u8(&str, 0);
    ch_buf_zero(&sym, 16);
    for (size_t i = 0; i < n; i++) {
        ch_buf_u32(&sym, (uint32_t)str.len);
        ch_buf_put(&str, "sdkp_", 5);
        ch_buf_put(&str, r[i].name, strlen(r[i].name) + 1);
        ch_buf_u32(&sym, (uint32_t)data.len);
        ch_buf_u32(&sym, (uint32_t)(4 * r[i].n));
        ch_buf_u8(&sym, 0x11); /* global object */
        ch_buf_u8(&sym, 0);
        ch_buf_u16(&sym, 1);
        for (size_t k = 0; k < r[i].n; k++)
            ch_buf_u32(&data, r[i].words[k]);
    }
    static const char shstr[] = "\0.rodata\0.symtab\0.strtab\0.shstrtab";
    ch_buf_init(&out);
    ch_buf_zero(&out, 52);
    const ch_buf *parts[3] = {&data, &sym, &str};
    uint32_t off[4], size[4];
    for (int i = 0; i < 3; i++) {
        ch_buf_align(&out, 4);
        off[i] = (uint32_t)out.len;
        size[i] = (uint32_t)parts[i]->len;
        ch_buf_put(&out, parts[i]->p, parts[i]->len);
    }
    off[3] = (uint32_t)out.len;
    size[3] = (uint32_t)sizeof shstr;
    ch_buf_put(&out, shstr, sizeof shstr);
    ch_buf_align(&out, 4);
    uint32_t shoff = (uint32_t)out.len;
    ch_buf_zero(&out, 40);
    /* name, type, flags, link, info, entry size */
    static const uint32_t sec[4][6] = {{1, 1, 2, 0, 0, 0}, {9, 2, 0, 3, 1, 16}, {17, 3, 0, 0, 0, 0},
                                       {25, 3, 0, 0, 0, 0}};
    for (int i = 0; i < 4; i++) {
        const uint32_t h[10] = {sec[i][0], sec[i][1], sec[i][2], 0, off[i], size[i], sec[i][3], sec[i][4], 4, sec[i][5]};
        for (int k = 0; k < 10; k++)
            ch_buf_u32(&out, h[k]);
    }
    memcpy(out.p, "\x7f" "ELF\x01\x02\x01", 7);
    ch_wr16(out.p + 16, 1);
    ch_wr16(out.p + 18, 20);
    ch_wr32(out.p + 20, 1);
    ch_wr32(out.p + 32, shoff);
    ch_wr16(out.p + 40, 52);
    ch_wr16(out.p + 46, 40);
    ch_wr16(out.p + 48, 5);
    ch_wr16(out.p + 50, 4);
    char p[1024];
    path_in(p, sizeof p, rel);
    if (ch_write_file(p, out.p, out.len) != 0)
        ch_die("cannot write %s", p);
    ch_buf_free(&data);
    ch_buf_free(&sym);
    ch_buf_free(&str);
    ch_buf_free(&out);
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_sdkrules <sdkrules binary> <scratch dir>\n");
        return 2;
    }
    g_tool = argv[1];
    g_dir = argv[2];
    ch_set_progname("test_sdkrules");
    if (ch_mkdirs(g_dir) != 0)
        ch_die("cannot create %s", g_dir);
    path_in(g_log, sizeof g_log, "sdkrules.log");
    char aux[1024], probe[1024], object[1024], kit[1024], rules[1024], missing[1024], args[8192];
    path_in(aux, sizeof aux, "prototypes.txt");
    path_in(probe, sizeof probe, "probe.c");
    path_in(object, sizeof object, "probe.o");
    path_in(kit, sizeof kit, "made.kit");
    path_in(rules, sizeof rules, "made.rules");
    path_in(missing, sizeof missing, "made.norule");

    g_case = "A probe";
    write_text("prototypes.txt", "/* compiled from: x */\n"
                                 "/* h.h:1:NC */ extern Result Plain (Number, const Thing *);\n"
                                 "/* h.h:2:NC */ extern void Nothing (void);\n"
                                 "/* h.h:3:NC */ extern void Call (void (*) (int, int), char[], ...);\n"
                                 "/* h.h:4:NC */ extern Result Plain (Number, const Thing *);\n"
                                 "/* h.h:5:NC */ extern void (*Gives (int)) (int);\n"
                                 "/* h.h:6:NC */ static int hidden (int);\n");
    snprintf(args, sizeof args, "probe --aux \"%s\" --include Made.h --out \"%s\"", aux, probe);
    CHECK(run(args) == 0);
    CHECK(log_has("3 functions probed, 1 left out"));
    CHECK(file_is("probe.c",
                  "/* Made by sdkrules probe: compile only. */\n#include <Made.h>\n"
                  "#define SDK_P(T) ((unsigned long)sizeof(__typeof__(T)) << 8 |"
                  " (unsigned long)__builtin_classify_type(*(__typeof__(T) *)0))\n"
                  "#define SDK_POINTER (4UL << 8 | 5UL)\n"
                  "const unsigned long sdkp_Plain[] = {SDK_P(Result), 2UL, SDK_P(Number), SDK_P(const Thing *)};\n"
                  "const unsigned long sdkp_Nothing[] = {0, 0UL};\n"
                  "const unsigned long sdkp_Call[] = {0, 2147483650UL, SDK_P(void (*) (int, int)), SDK_POINTER};\n"));

    g_case = "B rules";
    static const record made[] = {
        {"Few", 4, {T_INT, 2, T_INT, T_POINTER}},
        {"Nine", 11, {T_INT, 9, T_INT, T_INT, T_INT, T_INT, T_INT, T_INT, T_INT, T_INT, T_INT}},
        {"ByValue", 3, {0, 1, T_STRUCT}},
        {"Gives", 2, {T_STRUCT, 0}},
        {"Wide", 3, {0, 1, T_LONGLONG}},
        {"Real", 3, {0, 1, T_DOUBLE}},
        {"Many", 3, {0, 0x80000001u, T_POINTER}},
    };
    write_records("probe.o", made, sizeof made / sizeof made[0]);
    write_text("made.kit", "Lib\tByValue\tfunction\nLib\tFew\tfunction\nLib\tGives\tfunction\n"
                           "Lib\tMany\tfunction\nLib\tNine\tfunction\nLib\tReal\tfunction\n"
                           "Lib\tTable\tdata\nLib\tUnknown\tfunction\nLib\tWide\tfunction\n"
                           "Other\tFew\tfunction\n");
    snprintf(args, sizeof args,
             "rules --probe \"%s\" --kit \"%s\" --kit \"%s\" --library Lib --out \"%s\" --missing \"%s\"", object, kit,
             kit, rules, missing);
    CHECK(run(args) == 0);
    CHECK(log_has("8 calls ruled, 1 without a prototype"));
    CHECK(file_is("made.rules",
                  "# Calling rules worked out from Apple's headers (tools/sdk/make_rules.sh). Local file.\n"
                  "Lib ByValue no=a structure passed by value\nLib Few plain\n"
                  "Lib Gives no=a structure is returned (not tried with our compiler)\n"
                  "Lib Many no=a variable number of arguments\nLib Nine stack=1\n"
                  "Lib Real no=a floating-point argument\nLib Table data\nLib Wide no=a 64-bit number\n"));
    CHECK(file_is("made.norule", "Lib Unknown\n"));

    g_case = "C refusals";
    CHECK(run("rules --probe x") == 2);
    CHECK(run("probe --aux x") == 2);
    CHECK(run("") == 2);

    if (failures) {
        fprintf(stderr, "test_sdkrules: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_sdkrules: all checks passed\n");
    return 0;
}
