/*
 * test_sdkbuild.c -- CTest for sdkbuild, the developer kit's build command and kit check.
 *
 * Asset-free (Rule 17) and without the cross compiler: the sources are synthetic ELF objects with made-up
 * call names, the kit lists and calling rules are written by the test.
 *   A. allowed calls: a program is checked, turned into PEF and packaged; a data import and a call with a
 *      word on the stack reach the manifest
 *   B. a forbidden call: the first one in the object's order stops the build and is reported with the
 *      file and the kit that has it; a call no kit has; nothing is written
 *   C. a call without a calling rule, a call that cannot be made yet, a rule that contradicts the list
 *   D. a call in several libraries: refused unless "imports" or "prefer" names one
 *   E. two sources for two kits: a call between them is not an outside call; each is checked against its
 *      own kit
 *   F. --no-check: the library comes from "imports" or the rules, and the output says the check was skipped
 *   G. a server gets its 'srvr' resource
 *   H. wrong arguments and a missing kit list are refused
 *
 * usage: test_sdkbuild <sdkbuild binary> <scratch dir>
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

/* ---------- a synthetic PowerPC object ---------- */

/* An object with one function (name entry) that calls each of calls[] in order and, when data is not
 * NULL, takes the address of that data symbol first. */
static void write_object(const char *rel, const char *entry, const char *const *calls, const char *data)
{
    ch_buf text, rela, sym, str, out;
    ch_buf_init(&text);
    ch_buf_init(&rela);
    ch_buf_init(&sym);
    ch_buf_init(&str);
    ch_buf_u8(&str, 0);
    ch_buf_zero(&sym, 16);
    uint32_t nsym = 1;
    size_t ncalls = 0;
    while (calls[ncalls])
        ncalls++;
    uint32_t words = (uint32_t)(ncalls + (data ? 2 : 0) + 1);
    /* the entry, global function in section 1 */
    ch_buf_u32(&sym, (uint32_t)str.len);
    ch_buf_put(&str, entry, strlen(entry) + 1);
    ch_buf_u32(&sym, 0);
    ch_buf_u32(&sym, 4 * words);
    ch_buf_u8(&sym, 0x12);
    ch_buf_u8(&sym, 0);
    ch_buf_u16(&sym, 1);
    nsym++;
    for (size_t i = 0; i < ncalls + (data ? 1 : 0); i++) {
        const char *name = data && i == 0 ? data : calls[i - (data ? 1 : 0)];
        ch_buf_u32(&sym, (uint32_t)str.len);
        ch_buf_put(&str, name, strlen(name) + 1);
        ch_buf_u32(&sym, 0);
        ch_buf_u32(&sym, 0);
        ch_buf_u8(&sym, 0x10); /* global, no type, undefined */
        ch_buf_u8(&sym, 0);
        ch_buf_u16(&sym, 0);
        if (data && i == 0) {
            ch_buf_u32(&text, 0x3D200000u); /* lis r9,data@ha */
            ch_buf_u32(&text, 0x39290000u); /* addi r9,r9,data@l */
            ch_buf_u32(&rela, 2);
            ch_buf_u32(&rela, (nsym << 8) | 6u);
            ch_buf_u32(&rela, 0);
            ch_buf_u32(&rela, 6);
            ch_buf_u32(&rela, (nsym << 8) | 4u);
            ch_buf_u32(&rela, 0);
        } else {
            ch_buf_u32(&rela, (uint32_t)text.len);
            ch_buf_u32(&rela, (nsym << 8) | 10u); /* REL24 */
            ch_buf_u32(&rela, 0);
            ch_buf_u32(&text, 0x48000001u); /* bl */
        }
        nsym++;
    }
    ch_buf_u32(&text, 0x4E800020u); /* blr */

    static const char shstr[] = "\0.text\0.rela.text\0.symtab\0.strtab\0.shstrtab";
    ch_buf_init(&out);
    ch_buf_zero(&out, 52);
    const ch_buf *parts[4] = {&text, &rela, &sym, &str};
    uint32_t off[5], size[5];
    for (int i = 0; i < 4; i++) {
        ch_buf_align(&out, 4);
        off[i] = (uint32_t)out.len;
        size[i] = (uint32_t)parts[i]->len;
        ch_buf_put(&out, parts[i]->p, parts[i]->len);
    }
    off[4] = (uint32_t)out.len;
    size[4] = (uint32_t)sizeof shstr;
    ch_buf_put(&out, shstr, sizeof shstr);
    ch_buf_align(&out, 4);
    uint32_t shoff = (uint32_t)out.len;
    ch_buf_zero(&out, 40);
    /* name, type, flags, link, info, entry size */
    static const uint32_t sec[5][6] = {{1, 1, 6, 0, 0, 0}, {7, 4, 0x40, 3, 1, 12}, {18, 2, 0, 4, 1, 16},
                                       {26, 3, 0, 0, 0, 0}, {34, 3, 0, 0, 0, 0}};
    for (int i = 0; i < 5; i++) {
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
    ch_wr16(out.p + 48, 6);
    ch_wr16(out.p + 50, 5);
    char p[1024];
    path_in(p, sizeof p, rel);
    if (ch_write_file(p, out.p, out.len) != 0)
        ch_die("cannot write %s", p);
    ch_buf_free(&text);
    ch_buf_free(&rela);
    ch_buf_free(&sym);
    ch_buf_free(&str);
    ch_buf_free(&out);
}

static void write_text(const char *rel, const char *text)
{
    char p[1024];
    path_in(p, sizeof p, rel);
    if (ch_write_file(p, text, strlen(text)) != 0)
        ch_die("cannot write %s", p);
}

static int has_file(const char *rel)
{
    char p[1024];
    path_in(p, sizeof p, rel);
    return ch_path_exists(p);
}

static int file_has(const char *rel, const void *bytes, size_t n)
{
    char p[1024];
    path_in(p, sizeof p, rel);
    ch_buf b;
    if (ch_read_file(p, &b) != 0)
        return 0;
    int found = 0;
    for (size_t i = 0; !found && i + n <= b.len; i++)
        found = memcmp(b.p + i, bytes, n) == 0;
    ch_buf_free(&b);
    return found;
}

/* Build description desc with the given options; the kit lists and rules of the test are added. */
static int build(const char *desc, const char *options)
{
    char d[1024], kits[1024], rules[1024], out[1024], args[6144];
    path_in(d, sizeof d, desc);
    path_in(kits, sizeof kits, "kits");
    path_in(rules, sizeof rules, "test.rules");
    path_in(out, sizeof out, "out");
    if (strstr(options, "--no-check"))
        snprintf(args, sizeof args, "%s --rules \"%s\" --build \"%s\" \"%s\"", options, rules, out, d);
    else
        snprintf(args, sizeof args, "%s --kits \"%s\" --rules \"%s\" --build \"%s\" \"%s\"", options, kits, rules, out,
                 d);
    return run(args);
}

static void program(const char *desc, const char *name, const char *kit, const char *sources, const char *more)
{
    char text[1024];
    snprintf(text, sizeof text, "{\"name\": \"%s\", \"kit\": \"%s\", \"sources\": [%s], \"main\": \"Main\"%s}", name,
             kit, sources, more);
    write_text(desc, text);
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_sdkbuild <sdkbuild binary> <scratch dir>\n");
        return 2;
    }
    g_tool = argv[1];
    g_dir = argv[2];
    ch_set_progname("test_sdkbuild");
    char kits[1024];
    path_in(kits, sizeof kits, "kits");
    if (ch_mkdirs(kits) != 0)
        ch_die("cannot create %s", kits);
    path_in(g_log, sizeof g_log, "sdkbuild.log");
    /* what an earlier run left in the output folder would look like a result of this one */
    char out_dir[1024];
    path_in(out_dir, sizeof out_dir, "out");
    char **old = NULL;
    long n_old = ch_list_dir(out_dir, &old);
    for (long i = 0; i < n_old; i++) {
        char *p = ch_path_join(out_dir, old[i]);
        remove(p);
        free(p);
    }
    if (n_old > 0)
        ch_free_names(old, n_old);

    write_text("kits/application.kit", "PaintLib\tStroke\tfunction\nPaintLib\tPalette\tdata\nPaintLib\tSpread\tfunction\n"
                                       "OldPaintLib\tStroke\tfunction\nPaintLib\tMix\tfunction\n"
                                       "PaintLib\tUnruled\tfunction\nPaintLib\tWideNumber\tfunction\n"
                                       "CoreLib\tWake\tfunction\nPaintLib\tLevel\tdata\n");
    write_text("kits/server.kit", "CoreLib\tWake\tfunction\nCoreLib\tSleep\tfunction\n");
    write_text("test.rules", "# made-up calls\nPaintLib Stroke plain\nOldPaintLib Stroke plain\nPaintLib Mix plain\n"
                             "PaintLib Palette data\nPaintLib Spread stack=2 # two words more\n"
                             "PaintLib WideNumber no=a 64-bit value\nPaintLib Level plain\nCoreLib Wake plain\nCoreLib Sleep plain\n");

    g_case = "A build";
    static const char *const good[] = {"Mix", "Spread", "Wake", NULL};
    write_object("good.o", "Main", good, "Palette");
    program("good.json", "Good", "application", "\"good.o\"", ", \"creator\": \"TEST\"");
    CHECK(build("good.json", "") == 0);
    CHECK(log_has("4 outside names, all in their kits"));
    CHECK(has_file("out/Good.pef") && has_file("out/Good.bin"));
    CHECK(file_has("out/Good.manifest.json", "\"Spread\": 2", 11));
    CHECK(file_has("out/Good.manifest.json", "\"data_imports\": [\"Palette\"]", 27));
    CHECK(file_has("out/Good.bin", "APPLTEST", 8));

    g_case = "B forbidden";
    static const char *const bad[] = {"Wake", "Mix", "Stroke", NULL};
    write_object("bad.o", "Main", bad, NULL);
    program("bad.json", "Bad", "server", "\"bad.o\"", "");
    CHECK(build("bad.json", "") == 1);
    CHECK(log_has("bad.o: call Mix is not in the server kit; it is in: application (PaintLib)"));
    CHECK(!log_has("call Stroke"));
    CHECK(!has_file("out/Bad.pef") && !has_file("out/Bad.bin") && !has_file("out/Bad.manifest.json"));
    static const char *const unknown[] = {"Nowhere", NULL};
    write_object("unknown.o", "Main", unknown, NULL);
    program("unknown.json", "Unknown", "server", "\"unknown.o\"", "");
    CHECK(build("unknown.json", "") == 1 && log_has("call Nowhere is not in the server kit; no kit has it"));

    g_case = "C rules";
    static const char *const unruled[] = {"Unruled", NULL}, *const wide[] = {"WideNumber", NULL};
    write_object("unruled.o", "Main", unruled, NULL);
    program("unruled.json", "Unruled", "application", "\"unruled.o\"", "");
    CHECK(build("unruled.json", "") == 1 && log_has("call Unruled (PaintLib) has no calling rule"));
    write_object("wide.o", "Main", wide, NULL);
    program("wide.json", "Wide", "application", "\"wide.o\"", "");
    CHECK(build("wide.json", "") == 1 && log_has("cannot be made yet: a 64-bit value"));
    static const char *const level[] = {"Level", NULL};
    write_object("level.o", "Main", level, NULL);
    program("level.json", "Level", "application", "\"level.o\"", "");
    CHECK(build("level.json", "") == 1 && log_has("Level (PaintLib) is data in the kit list but its rule is"));

    g_case = "D several libraries";
    static const char *const two[] = {"Stroke", NULL};
    write_object("two.o", "Main", two, NULL);
    program("two.json", "Two", "application", "\"two.o\"", "");
    CHECK(build("two.json", "") == 1 && log_has("is in several libraries (PaintLib, OldPaintLib)"));
    program("two.json", "Two", "application", "\"two.o\"", ", \"prefer\": [\"OldPaintLib\"]");
    CHECK(build("two.json", "") == 0 && file_has("out/Two.manifest.json", "\"Stroke\": \"OldPaintLib\"", 23));
    program("two.json", "Two", "application", "\"two.o\"", ", \"imports\": {\"Stroke\": \"PaintLib\"}");
    CHECK(build("two.json", "") == 0 && file_has("out/Two.manifest.json", "\"Stroke\": \"PaintLib\"", 20));

    g_case = "E two kits";
    static const char *const first[] = {"Work", "Mix", NULL}, *const second[] = {"Sleep", NULL};
    write_object("first.o", "Main", first, NULL);
    write_object("second.o", "Work", second, NULL);
    program("pair.json", "Pair", "application", "\"first.o\", {\"file\": \"second.o\", \"kit\": \"server\"}", "");
    CHECK(build("pair.json", "--check-only") == 0 && log_has("2 sources, 2 outside names"));
    CHECK(!has_file("out/Pair.pef"));
    program("pair.json", "Pair", "server", "{\"file\": \"first.o\", \"kit\": \"application\"}, \"second.o\"", "");
    CHECK(build("pair.json", "--check-only") == 0);
    program("pair.json", "Pair", "application", "\"first.o\", \"second.o\"", "");
    CHECK(build("pair.json", "--check-only") == 1 && log_has("second.o: call Sleep is not in the application kit"));

    g_case = "F no check";
    program("bad.json", "Bad", "server", "\"bad.o\"", ", \"prefer\": [\"OldPaintLib\"]");
    CHECK(build("bad.json", "--no-check") == 0 && log_has("KIT CHECK SKIPPED"));
    CHECK(file_has("out/Bad.manifest.json", "\"Stroke\": \"OldPaintLib\"", 23));
    CHECK(build("unknown.json", "--no-check") == 1 && log_has("name its library"));

    /* --sdk: the compiler gets Apple's headers behind the compatibility header. There is no such compiler, so
     * the build stops and names the command. */
    g_case = "F2 headers";
    program("headers.json", "Headers", "server", "\"nothing.c\"", "");
    CHECK(build("headers.json", "--sdk kitdir --cc sdk-no-such-compiler") == 1);
    CHECK(log_has("-DBUILDING_PREEMPTIVE_CODE=1") && log_has("-include sdk/compat.h") && log_has("apple/copland"));
    program("headers.json", "Headers", "application", "\"nothing.c\"", "");
    CHECK(build("headers.json", "--sdk kitdir --cc sdk-no-such-compiler") == 1);
    CHECK(log_has("-include sdk/compat.h") && !log_has("BUILDING_PREEMPTIVE_CODE"));

    g_case = "F3 rules from the headers";
    write_text("kits/headers.rules", "PaintLib Unruled plain\n");
    CHECK(build("unruled.json", "--check-only") == 0);
    write_text("kits/headers.rules", "PaintLib Stroke no=made from the headers\n"); /* the given rules win */
    program("given.json", "Given", "application", "\"two.o\"", ", \"prefer\": [\"OldPaintLib\"]");
    CHECK(build("given.json", "--check-only") == 0);
    char made[1024];
    path_in(made, sizeof made, "kits/headers.rules");
    remove(made);

    g_case = "G server";
    static const char *const serve[] = {"Wake", "Sleep", NULL};
    write_object("serve.o", "Main", serve, NULL);
    program("serve.json", "Serve", "server", "\"serve.o\"",
            ", \"kind\": \"server\", \"server\": {\"task_name\": \"TSrv\", \"stack_size\": 65536}");
    CHECK(build("serve.json", "") == 0);
    /* 'srvr': options 4, task name, task options 0, stack size, name */
    CHECK(file_has("out/Serve.bin", "\0\0\0\x04" "TSrv" "\0\0\0\0" "\0\x01\0\0" "\x05" "Serve", 22));

    g_case = "G2 a server's libraries";
    write_text("kits/server.kit", "CoreLib\tWake\tfunction\nCoreLib\tSleep\tfunction\nDeepLib\tWake\tfunction\n"
                                  "LowMem\tSleep\tfunction\n");
    /* CRLF, and names of which CoreLib is a part or which are a part of CoreLib */
    write_text("kits/server.unsafe", "Core\tCore > LowMem\r\nCoreLibExtra\tCoreLibExtra > LowMem\r\n"
                                     "DeepLib\tDeepLib > MidLib > LowMem\r\nLowMem\tLowMem\r\n");
    program("serve.json", "Serve", "server", "\"serve.o\"",
            ", \"kind\": \"server\", \"imports\": {\"Sleep\": \"LowMem\"}, \"prefer\": [\"CoreLib\"]");
    CHECK(build("serve.json", "--check-only") == 1); /* direct */
    CHECK(log_has("call Sleep comes from LowMem, which a server cannot load"));
    program("serve.json", "Serve", "server", "\"serve.o\"", ", \"kind\": \"server\", \"prefer\": [\"DeepLib\", \"CoreLib\"]");
    CHECK(build("serve.json", "--check-only") == 1); /* through another library */
    CHECK(log_has("call Wake comes from DeepLib, which a server cannot load: it needs LowMem (DeepLib > MidLib > LowMem)"));
    program("serve.json", "Serve", "server", "\"serve.o\"",
            ", \"kind\": \"server\", \"imports\": {\"Wake\": \"TextObjects\"}");
    CHECK(build("serve.json", "--check-only") == 1 && log_has("from TextObjects, which a server cannot load"));
    CHECK(build("serve.json", "--no-check") == 1 && log_has("from TextObjects, which a server cannot load"));
    program("serve.json", "Serve", "server", "\"serve.o\"", ", \"kind\": \"server\", \"prefer\": [\"CoreLib\"]");
    CHECK(build("serve.json", "--check-only") == 0 && !log_has("WARNING"));
    write_text("kits/server.unsafe", ""); /* an empty list */
    CHECK(build("serve.json", "--check-only") == 0 && log_has("WARNING: no usable list"));
    char unsafe[1024];
    path_in(unsafe, sizeof unsafe, "kits/server.unsafe");
    remove(unsafe);
    CHECK(build("serve.json", "--check-only") == 0 && log_has("WARNING: no usable list"));
    write_text("kits/server.kit", "CoreLib\tWake\tfunction\nCoreLib\tSleep\tfunction\n");

    g_case = "H refusals";

    CHECK(run("") == 2);
    CHECK(run("x.json") == 2); /* neither --kits nor --no-check */
    program("nokit.json", "NoKit", "driver-none", "\"good.o\"", "");
    CHECK(build("nokit.json", "") == 1 && log_has("no list for the kit"));

    if (failures) {
        fprintf(stderr, "test_sdkbuild: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_sdkbuild: all checks passed\n");
    return 0;
}
