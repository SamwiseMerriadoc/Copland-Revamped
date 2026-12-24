/*
 * test_mkcfmapp_flags.c — CTest for tools/host/mkcfmapp --size-flags (added 2026-12-18 for the
 * background-only Debugger Switch 'appe'; owner decisions 2026-12-18, Study C addendum).
 *
 * Asset-free (Rule 17): a synthetic 16-byte "PEF" (the tool only checks the 12-byte magic) in a
 * build-tree directory. Checks:
 *   A. no --size-flags: the SIZE -1 flags word is still 0x58E0 (output unchanged for existing callers)
 *   B. --size-flags 0x1480 --type appe --creator CpDS --size-kb 256: flags 0x1480, sizes 256 KiB,
 *      MacBinary type/creator appe/CpDS, data fork = the input
 *   C. --size-flags=5248 (decimal, '=' form): flags 0x1480
 *   D. --size-flags 0x10000 and --size-flags zz: refused, no output written
 *   E. --library (2026-12-18, for the OpenCarbon library): type/creator shlb/CSTS by default, no SIZE
 *      resource, cfrg member usage 0 (import library) with a zero stack-size field and the fragment
 *      name from --name; case A's cfrg keeps usage 1 (application)
 *   F. --file-name (2026-12-23, OpenCarbon): the MacBinary header's file name is OpenCarbon while the cfrg
 *      member keeps the fragment name CarbonLib; empty, over 31 bytes and non-ASCII names are refused and
 *      nothing is written; without the option the bytes equal those with --file-name equal to --name
 *   G. --resource TYPE ID FILE (2026-12-23), twice: 'cfrg' and 'SIZE' as without it, both added resources
 *      byte for byte; a clash (also with 'cfrg' 0 and 'SIZE' -1), an empty or too large file, a type that
 *      is not 4 characters and a bad ID are refused and nothing is written
 *   H. --server: a library with 'cfrg' and 'srvr' 0; a server option without --server is refused
 *
 * usage: test_mkcfmapp_flags <mkcfmapp binary> <scratch dir>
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

static int run(const char *args)
{
    char cmd[16384];
#ifdef _WIN32
    /* cmd.exe /c drops the first and last quote of a line that starts with one, so wrap it in one more
     * pair (as test_elf2pef_synthetic.c). Without it every call failed on Windows (CI, 2026-12-18). */
    snprintf(cmd, sizeof cmd, "\"\"%s\" %s > \"%s/mkcfmapp_test.log\" 2>&1\"", g_tool, args, g_dir);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" %s > \"%s/mkcfmapp_test.log\" 2>&1", g_tool, args, g_dir);
#endif
    return system(cmd);
}

/* SIZE -1 body (10 bytes) from a MacBinary II file built by mkcfmapp: returns 0 and fills body. */
static int size_resource(const ch_buf *mb, uint8_t body[10])
{
    if (mb->len < 128)
        return -1;
    uint32_t dlen = ch_rd32(mb->p + 83), rlen = ch_rd32(mb->p + 87);
    size_t roff = 128 + (((size_t)dlen + 127) & ~(size_t)127);
    if (roff + rlen > mb->len || rlen < 16)
        return -1;
    const uint8_t *r = mb->p + roff;
    uint32_t doff = ch_rd32(r), moff = ch_rd32(r + 4);
    if (moff + 30 > rlen)
        return -1;
    const uint8_t *m = r + moff;
    const uint8_t *tl = m + ch_rd16(m + 24);
    unsigned ntypes = ch_rd16(tl) + 1u;
    for (unsigned i = 0; i < ntypes; i++) {
        const uint8_t *te = tl + 2 + 8 * i;
        if (memcmp(te, "SIZE", 4) != 0)
            continue;
        const uint8_t *ref = tl + ch_rd16(te + 6);
        uint32_t off = ch_rd32(ref + 4) & 0xFFFFFFu;
        if ((int16_t)ch_rd16(ref) != -1 || doff + off + 14 > rlen || ch_rd32(r + doff + off) != 10)
            return -1;
        memcpy(body, r + doff + off + 4, 10);
        return 0;
    }
    return -1;
}

/* Body of resource type/id from a MacBinary II file: returns its length (0 if absent) and sets *body. */
static uint32_t resource_body(const ch_buf *mb, const char *type, int16_t id, const uint8_t **body)
{
    if (mb->len < 128)
        return 0;
    uint32_t dlen = ch_rd32(mb->p + 83), rlen = ch_rd32(mb->p + 87);
    size_t roff = 128 + (((size_t)dlen + 127) & ~(size_t)127);
    if (roff + rlen > mb->len || rlen < 16)
        return 0;
    const uint8_t *r = mb->p + roff, *m = r + ch_rd32(r + 4), *tl = m + ch_rd16(m + 24);
    uint32_t doff = ch_rd32(r);
    for (unsigned i = 0; i < ch_rd16(tl) + 1u; i++) {
        const uint8_t *te = tl + 2 + 8 * i;
        if (memcmp(te, type, 4) != 0)
            continue;
        for (unsigned k = 0; k < ch_rd16(te + 4) + 1u; k++) {
            const uint8_t *ref = tl + ch_rd16(te + 6) + 12 * k;
            if ((int16_t)ch_rd16(ref) != id)
                continue;
            uint32_t off = doff + (ch_rd32(ref + 4) & 0xFFFFFFu);
            *body = r + off + 4;
            return ch_rd32(r + off);
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_mkcfmapp_flags <mkcfmapp binary> <scratch dir>\n");
        return 2;
    }
    g_tool = argv[1];
    g_dir = argv[2];
    if (ch_mkdirs(g_dir) != 0) {
        fprintf(stderr, "cannot create %s\n", g_dir);
        return 2;
    }
    char pef[1024], out[1024], args[8192];
    snprintf(pef, sizeof pef, "%s/synthetic.pef", g_dir);
    static const uint8_t PEF[16] = {'J', 'o', 'y', '!', 'p', 'e', 'f', 'f', 'p', 'w', 'p', 'c', 0, 0, 0, 1};
    if (ch_write_file(pef, PEF, sizeof PEF) != 0) {
        fprintf(stderr, "cannot write %s\n", pef);
        return 2;
    }
    ch_buf mb;
    uint8_t s[10];

    g_case = "A default flags";
    snprintf(out, sizeof out, "%s/a.bin", g_dir);
    snprintf(args, sizeof args, "\"%s\" --name \"Test App\" --out \"%s\"", pef, out);
    CHECK(run(args) == 0);
    CHECK(ch_read_file(out, &mb) == 0 && size_resource(&mb, s) == 0 && ch_rd16(s) == 0x58E0u);
    CHECK(mb.len >= 128 && memcmp(mb.p + 65, "APPLCSTS", 8) == 0);
    const uint8_t *cf = NULL;
    CHECK(resource_body(&mb, "cfrg", 0, &cf) >= 32 + 43 && cf[32 + 22] == 1 && ch_rd32(cf + 32 + 16) == 0x10000u);
    ch_buf_free(&mb);

    g_case = "B background appe";
    snprintf(out, sizeof out, "%s/b.bin", g_dir);
    snprintf(args, sizeof args,
             "\"%s\" --name \"Debugger Switch\" --type appe --creator CpDS --size-kb 256 --size-flags 0x1480 --out \"%s\"",
             pef, out);
    CHECK(run(args) == 0);
    CHECK(ch_read_file(out, &mb) == 0 && size_resource(&mb, s) == 0);
    CHECK(ch_rd16(s) == 0x1480u && ch_rd32(s + 2) == 256u * 1024u && ch_rd32(s + 6) == 256u * 1024u);
    CHECK(mb.len >= 128 + sizeof PEF && memcmp(mb.p + 65, "appeCpDS", 8) == 0);
    CHECK(mb.len >= 128 + sizeof PEF && ch_rd32(mb.p + 83) == sizeof PEF && memcmp(mb.p + 128, PEF, sizeof PEF) == 0);
    ch_buf_free(&mb);

    g_case = "C decimal '=' form";
    snprintf(out, sizeof out, "%s/c.bin", g_dir);
    snprintf(args, sizeof args, "\"%s\" --name \"Test App\" --size-flags=5248 --out \"%s\"", pef, out);
    CHECK(run(args) == 0);
    CHECK(ch_read_file(out, &mb) == 0 && size_resource(&mb, s) == 0 && ch_rd16(s) == 0x1480u);
    ch_buf_free(&mb);

    g_case = "D invalid values";
    snprintf(out, sizeof out, "%s/d.bin", g_dir);
    remove(out);
    snprintf(args, sizeof args, "\"%s\" --name \"Test App\" --size-flags 0x10000 --out \"%s\"", pef, out);
    CHECK(run(args) != 0);
    CHECK(!ch_path_exists(out));
    snprintf(args, sizeof args, "\"%s\" --name \"Test App\" --size-flags zz --out \"%s\"", pef, out);
    CHECK(run(args) != 0);
    CHECK(!ch_path_exists(out));

    g_case = "E shared library";
    snprintf(out, sizeof out, "%s/e.bin", g_dir);
    snprintf(args, sizeof args, "\"%s\" --name CarbonLib --library --out \"%s\"", pef, out);
    CHECK(run(args) == 0);
    CHECK(ch_read_file(out, &mb) == 0 && mb.len >= 128 && memcmp(mb.p + 65, "shlbCSTS", 8) == 0);
    CHECK(size_resource(&mb, s) != 0);
    cf = NULL;
    CHECK(resource_body(&mb, "cfrg", 0, &cf) >= 32 + 43 && cf[32 + 22] == 0 && cf[32 + 23] == 1);
    CHECK(cf && ch_rd32(cf + 32 + 16) == 0 && cf[32 + 42] == 9 && memcmp(cf + 32 + 43, "CarbonLib", 9) == 0);
    ch_buf_free(&mb);

    g_case = "F file name apart from fragment name";
    snprintf(out, sizeof out, "%s/f.bin", g_dir);
    snprintf(args, sizeof args, "\"%s\" --name CarbonLib --file-name OpenCarbon --library --out \"%s\"", pef, out);
    CHECK(run(args) == 0);
    CHECK(ch_read_file(out, &mb) == 0 && mb.len >= 128 && mb.p[1] == 10 && memcmp(mb.p + 2, "OpenCarbon", 10) == 0);
    cf = NULL;
    CHECK(resource_body(&mb, "cfrg", 0, &cf) >= 32 + 43 && cf[32 + 42] == 9 && memcmp(cf + 32 + 43, "CarbonLib", 9) == 0);
    ch_buf_free(&mb);

    /* refused: empty, 32 bytes, non-ASCII (a byte >= 0x80) */
    static const char *const bad[] = {"\"\"", "abcdefghijklmnopqrstuvwxyz012345", "Open\x80" "Carbon"};
    snprintf(out, sizeof out, "%s/g.bin", g_dir);
    remove(out);
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        snprintf(args, sizeof args, "\"%s\" --name CarbonLib --file-name %s --library --out \"%s\"", pef, bad[i], out);
        CHECK(run(args) != 0);
        CHECK(!ch_path_exists(out));
    }

    /* without the option == with --file-name equal to --name */
    ch_buf same;
    snprintf(out, sizeof out, "%s/h.bin", g_dir);
    snprintf(args, sizeof args, "\"%s\" --name CarbonLib --file-name=CarbonLib --library --out \"%s\"", pef, out);
    CHECK(run(args) == 0);
    CHECK(ch_read_file(out, &same) == 0);
    snprintf(out, sizeof out, "%s/e.bin", g_dir);
    CHECK(ch_read_file(out, &mb) == 0 && mb.len == same.len && memcmp(mb.p, same.p, mb.len) == 0);
    ch_buf_free(&mb);
    ch_buf_free(&same);

    g_case = "G added resources";
    char one[1024], two[1024], none[1024], big[1024];
    static uint8_t bytes[32769];
    for (size_t i = 0; i < sizeof bytes; i++)
        bytes[i] = (uint8_t)(i * 7 + 1);
    snprintf(one, sizeof one, "%s/one.dat", g_dir);
    snprintf(two, sizeof two, "%s/two.dat", g_dir);
    snprintf(none, sizeof none, "%s/none.dat", g_dir);
    snprintf(big, sizeof big, "%s/big.dat", g_dir);
    CHECK(ch_write_file(one, bytes, 321) == 0 && ch_write_file(two, bytes + 1, 32768) == 0);
    CHECK(ch_write_file(none, bytes, 0) == 0 && ch_write_file(big, bytes, 32769) == 0);
    snprintf(out, sizeof out, "%s/f.bin", g_dir);
    snprintf(args, sizeof args,
             "\"%s\" --name \"Test App\" --resource CpPD 128 \"%s\" --resource CpPD 129 \"%s\" --out \"%s\"", pef,
             one, two, out);
    CHECK(run(args) == 0);
    CHECK(ch_read_file(out, &mb) == 0 && size_resource(&mb, s) == 0 && ch_rd16(s) == 0x58E0u);
    cf = NULL;
    CHECK(resource_body(&mb, "cfrg", 0, &cf) >= 32 + 43 && cf[32 + 22] == 1);
    const uint8_t *body = NULL;
    CHECK(resource_body(&mb, "CpPD", 128, &body) == 321 && body && memcmp(body, bytes, 321) == 0);
    body = NULL;
    CHECK(resource_body(&mb, "CpPD", 129, &body) == 32768 && body && memcmp(body, bytes + 1, 32768) == 0);
    ch_buf_free(&mb);
    snprintf(out, sizeof out, "%s/g.bin", g_dir);
    remove(out);
    const struct {
        const char *what, *first, *second;
    } refused[] = {{"cfrg 0", "cfrg 0", NULL},       {"SIZE -1", "SIZE -1", NULL}, {"twice", "CpPD 128", "CpPD 128"},
               {"short type", "CpP 128", NULL},  {"long type", "CpPDx 128", NULL}, {"ID", "CpPD 40000", NULL},
               {"ID words", "CpPD x", NULL}};
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        g_case = refused[i].what;
        int n = snprintf(args, sizeof args, "\"%s\" --name \"Test App\" --out \"%s\" --resource %s \"%s\"", pef, out,
                         refused[i].first, one);
        if (refused[i].second)
            snprintf(args + n, sizeof args - (size_t)n, " --resource %s \"%s\"", refused[i].second, one);
        CHECK(run(args) != 0);
        CHECK(!ch_path_exists(out));
    }
    g_case = "G empty and large files";
    snprintf(args, sizeof args, "\"%s\" --name \"Test App\" --out \"%s\" --resource CpPD 128 \"%s\"", pef, out, none);
    CHECK(run(args) != 0);
    snprintf(args, sizeof args, "\"%s\" --name \"Test App\" --out \"%s\" --resource CpPD 128 \"%s\"", pef, out, big);
    CHECK(run(args) != 0);
    CHECK(!ch_path_exists(out));

    g_case = "H server";
    snprintf(out, sizeof out, "%s/f.bin", g_dir);
    snprintf(args, sizeof args,
             "\"%s\" --name \"Test Server\" --server \"Test Server\" --task-name TSrv --stack-size 0x10000 --out \"%s\"",
             pef, out);
    CHECK(run(args) == 0);
    CHECK(ch_read_file(out, &mb) == 0 && mb.len >= 128 && memcmp(mb.p + 65, "shlbCSTS", 8) == 0);
    CHECK(size_resource(&mb, s) != 0);
    cf = NULL;
    CHECK(resource_body(&mb, "cfrg", 0, &cf) >= 32 + 43 && cf[32 + 22] == 0);
    const uint8_t *sv = NULL;
    CHECK(resource_body(&mb, "srvr", 0, &sv) == 16 + 1 + 11);
    CHECK(sv && ch_rd32(sv) == 0x04u && memcmp(sv + 4, "TSrv", 4) == 0 && ch_rd32(sv + 8) == 0 &&
          ch_rd32(sv + 12) == 0x10000u && sv[16] == 11 && memcmp(sv + 17, "Test Server", 11) == 0);
    ch_buf_free(&mb);
    remove(out);
    snprintf(args, sizeof args, "\"%s\" --name \"Test App\" --task-name TSrv --out \"%s\"", pef, out);
    CHECK(run(args) != 0);
    CHECK(!ch_path_exists(out));

    char f[1024];
    static const char *const files[] = {
        "one.dat", "two.dat", "none.dat", "big.dat", "f.bin", "synthetic.pef", "a.bin", "b.bin", "c.bin", "e.bin", "h.bin", "mkcfmapp_test.log"};
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
        snprintf(f, sizeof f, "%s/%s", g_dir, files[i]);
        remove(f);
    }
    if (failures) {
        fprintf(stderr, "test_mkcfmapp_flags: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_mkcfmapp_flags: all checks passed\n");
    return 0;
}
