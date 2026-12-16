/*
 * test_coplandhost.c — unit tests for libcoplandhost (ADR-0009 Phase 2): the PEF export hash
 * (reference values computed with tools/binary-analysis/elf2pef.py pef_compute_hash_word /
 * pef_hash_index), big-endian buffers, the JSON reader and the path helpers.
 */
#include "coplandhost/buf.h"
#include "coplandhost/json.h"
#include "coplandhost/pef.h"
#include "coplandhost/rsrc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <sys/stat.h> /* mkdir() for the ch_abspath symlink-resolution case (POSIX only) */
#include <unistd.h>   /* symlink(), rmdir() */
#endif

static int failures;

#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                          \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

static void test_hash(void)
{
    static const struct {
        const char *name;
        size_t len;
        uint32_t hw, idx3, idx5;
    } v[] = {
        {"", 0, 0x0u, 0x0u, 0x0u},
        {"a", 1, 0x10061u, 0x5u, 0x2u},
        {"main", 4, 0x40250u, 0x2u, 0x2u},
        {"PageAllocatorExports", 20, 0x14b2d6u, 0x4u, 0x0u},
        {"PageAllocator_NewFixedAligned", 29, 0x1d683cu, 0x3u, 0x1du},
        {"ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`abcdefgh", 40, 0x2818f3u, 0x5u, 0x14u},
        {"\xff\xfe\x80zz", 5, 0x50a8eu, 0x7u, 0x1au}, /* bytes >= 0x80: signed-shift path */
    };
    for (size_t k = 0; k < sizeof v / sizeof v[0]; k++) {
        uint32_t hw = ch_pef_hash_word((const uint8_t *)v[k].name, v[k].len);
        CHECK(hw == v[k].hw);
        CHECK(ch_pef_hash_index(hw, 0) == 0);
        CHECK(ch_pef_hash_index(hw, 3) == v[k].idx3);
        CHECK(ch_pef_hash_index(hw, 5) == v[k].idx5);
    }
}

static void test_buf(void)
{
    ch_buf b;
    ch_buf_init(&b);
    ch_buf_u8(&b, 0x12);
    ch_buf_u16(&b, 0x3456);
    ch_buf_u32(&b, 0x789ABCDEu);
    CHECK(b.len == 7);
    CHECK(ch_rd16(b.p + 1) == 0x3456);
    CHECK(ch_rd32(b.p + 3) == 0x789ABCDEu);
    ch_buf_align(&b, 16);
    CHECK(b.len == 16 && b.p[15] == 0);
    ch_buf_align(&b, 16);
    CHECK(b.len == 16);
    for (int i = 0; i < 10000; i++)
        ch_buf_u32(&b, (uint32_t)i);
    CHECK(b.len == 16 + 40000 && ch_rd32(b.p + 16 + 4 * 9999) == 9999);
    ch_buf_free(&b);
    CHECK(strcmp(ch_thousands(0), "0") == 0);
    CHECK(strcmp(ch_thousands(999), "999") == 0);
    CHECK(strcmp(ch_thousands(9424), "9,424") == 0);
    CHECK(strcmp(ch_thousands(1234567), "1,234,567") == 0);
}

static void test_rsrc(void)
{
    CHECK(ch_crc_ccitt((const uint8_t *)"123456789", 9) == 0x31C3u); /* CRC-16/XMODEM check value */
    static const uint8_t one[2] = {0xAB, 0xCD};
    ch_resource r[3] = {{{'T', 'E', 'S', 'T'}, 128, one, 2}, {{'S', 'I', 'Z', 'E'}, -1, one, 1},
                        {{'T', 'E', 'S', 'T'}, 129, one, 0}};
    ch_buf f;
    ch_rsrc_build(r, 3, &f);
    CHECK(ch_rd32(f.p) == 256 && ch_rd32(f.p + 8) == 4 + 2 + 4 + 1 + 4); /* data offset, data length */
    uint32_t map = ch_rd32(f.p + 4), maplen = ch_rd32(f.p + 12);
    CHECK(f.len == map + maplen && memcmp(f.p, f.p + map, 16) == 0);
    const uint8_t *tl = f.p + map + 28;
    CHECK(ch_rd16(tl) == 1 && memcmp(tl + 2, "TEST", 4) == 0 && ch_rd16(tl + 6) == 1);
    CHECK(memcmp(tl + 10, "SIZE", 4) == 0 && ch_rd16(tl + 14) == 0);
    const uint8_t *ref = tl + ch_rd16(tl + 8); /* TEST refs: ids 128 and 129 */
    CHECK((int16_t)ch_rd16(ref) == 128 && (int16_t)ch_rd16(ref + 12) == 129 && ch_rd32(ref + 16) == 11);
    ch_buf_free(&f);
    ch_buf mb;
    CHECK(ch_macbinary2("", "APPL", "CSTS", one, 2, one, 0, &mb) == -1);
    CHECK(ch_macbinary2("Hi", "APPL", "CSTS", one, 2, one, 1, &mb) == 0);
    CHECK(mb.len == 128 * 3 && mb.p[1] == 2 && memcmp(mb.p + 65, "APPLCSTS", 8) == 0 && mb.p[122] == 129);
    CHECK(ch_rd16(mb.p + 124) == ch_crc_ccitt(mb.p, 124) && mb.p[128] == 0xAB && mb.p[256] == 0xAB);
    ch_buf_free(&mb);
}

static void test_pidata(void)
{
    /* one instruction of each opcode (pef_dump.py unpack_pidata semantics), then zero padding */
    static const uint8_t prog[] = {
        0x03,                         /* Zero 3                                  -> 00 00 00         */
        0x22, 'A', 'B',               /* BlockCopy 2                             -> 41 42            */
        0x41, 0x02, 'x',              /* RepeatedBlock 1, repeat 2+1             -> 78 78 78         */
        0x61, 0x01, 0x02, 'c', 'p', 'q', /* Interleave common 'c', custom 1 x2   -> 63 70 63 71 63   */
        0x82, 0x01, 0x01, 'z',        /* InterleaveWithZero common 00 00, 1 x1   -> 00 00 7a 00 00   */
        0x00, 0x81, 0x00};            /* Zero with a 2-byte count of 128 */
    static const uint8_t want[] = {0, 0, 0, 'A', 'B', 'x', 'x', 'x', 'c', 'p', 'c', 'q', 'c', 0, 0, 'z', 0, 0};
    ch_buf out;
    ch_pef_unpack_pidata(prog, sizeof prog, sizeof want + 128 + 7, &out);
    CHECK(out.len == sizeof want + 128 + 7 && memcmp(out.p, want, sizeof want) == 0);
    int zeros = 1;
    for (size_t k = sizeof want; k < out.len; k++)
        zeros &= out.p[k] == 0;
    CHECK(zeros);
    ch_buf_free(&out);
    ch_pef_unpack_pidata(prog, sizeof prog, 4, &out); /* truncated to total */
    CHECK(out.len == 4 && out.p[3] == 'A');
    ch_buf_free(&out);
}

static void test_json(void)
{
    const char *txt = "\xEF\xBB\xBF{ \"elf\": \"build/x.o\", \"n\": -12, \"f\": 1.5e2, \"t\": true, \"z\": null,\n"
                      "  \"imports\": {\"A\": \"LibA\", \"B\": \"LibB\", \"A\": \"LibC\"},\n"
                      "  \"exports\": [\"x\", \"\\u00e9\\ud83d\\ude00\\n\"] }";
    char err[128];
    cj_value *v = cj_parse(txt, strlen(txt), err, sizeof err);
    CHECK(v != NULL);
    if (!v)
        return;
    CHECK(strcmp(cj_str(cj_get(v, "elf")), "build/x.o") == 0);
    const cj_value *n = cj_get(v, "n");
    CHECK(n && n->type == CJ_NUMBER && n->is_integer && n->number == -12);
    const cj_value *f = cj_get(v, "f");
    CHECK(f && !f->is_integer && f->number == 150.0);
    CHECK(cj_get(v, "t")->type == CJ_TRUE);
    CHECK(cj_get(v, "z")->type == CJ_NULL && cj_str(cj_get(v, "z")) == NULL);
    const cj_value *imp = cj_get(v, "imports");
    CHECK(imp && imp->count == 3);
    CHECK(strcmp(cj_str(cj_get(imp, "A")), "LibC") == 0); /* duplicate key: last wins */
    const cj_value *ex = cj_get(v, "exports");
    CHECK(ex && ex->type == CJ_ARRAY && ex->count == 2);
    CHECK(ex && ex->count == 2 && strcmp(ex->items[1].string, "\xC3\xA9\xF0\x9F\x98\x80\n") == 0);
    CHECK(cj_get(v, "missing") == NULL);
    cj_free(v);

    static const char *const bad[] = {"", "{", "{\"a\":}", "[1,]", "{\"a\":1} x", "\"\\q\"", "01", "{\"a\" 1}",
                                      "\"tab\there\"", "-", "1.", "1e"};
    for (size_t k = 0; k < sizeof bad / sizeof bad[0]; k++) {
        cj_value *b = cj_parse(bad[k], strlen(bad[k]), err, sizeof err);
        CHECK(b == NULL);
        cj_free(b);
    }
}

static void test_paths(void)
{
    char *d = ch_dirname("/a/b/c.json");
    CHECK(strcmp(d, "/a/b") == 0);
    char *d2 = ch_dirname(d);
    CHECK(strcmp(d2, "/a") == 0);
    char *d3 = ch_dirname("c.json");
    CHECK(strcmp(d3, ".") == 0);
    char *d4 = ch_dirname("/x");
    CHECK(strcmp(d4, "/") == 0);
    /* B1 / 2026-12-15 repository review, RV-08: the empty path used to write "." into the one-byte copy
     * ch_xstrdup("") makes (heap overflow). It must return a fresh "." instead. The root's
     * parent is "/" (matching POSIX dirname("/")); pinned here. */
    char *d5 = ch_dirname("");
    CHECK(d5 != NULL && strcmp(d5, ".") == 0);
    free(d5);
    char *d6 = ch_dirname("/");
    CHECK(d6 != NULL && strcmp(d6, "/") == 0);
    free(d6);
    CHECK(strcmp(ch_basename("/a/b/c.pef"), "c.pef") == 0);
    char *j = ch_path_join("/a/b", "build/x.o");
    CHECK(strcmp(j, "/a/b/build/x.o") == 0);
    char *a = ch_abspath("/a/./b/../c//d.json");
    CHECK(strcmp(a, "/a/c/d.json") == 0);
    char *r = ch_abspath("x.json");
    CHECK(ch_path_is_absolute(r) && strcmp(ch_basename(r), "x.json") == 0);
    CHECK(ch_path_is_absolute("/x") && !ch_path_is_absolute("x/y"));
#ifndef _WIN32
    /* Symlink resolution (Path.resolve() semantics, goldenpatch.c header): where the path
     * exists, ch_abspath follows file and directory symlinks; the lexical cases above cover
     * nonexistent paths. MSVC _fullpath is lexical — the case is skipped on Windows. */
    {
        remove("ch_abspath_target.tmp");
        remove("ch_abspath_link.tmp");
        remove("ch_abspath_dirlink.tmp");
        remove("ch_abspath_dir.tmp/inner.tmp");
        rmdir("ch_abspath_dir.tmp");
        FILE *tf = fopen("ch_abspath_target.tmp", "w");
        CHECK(tf != NULL);
        if (tf) {
            fputc('x', tf);
            fclose(tf);
        }
        CHECK(symlink("ch_abspath_target.tmp", "ch_abspath_link.tmp") == 0);
        char *sl = ch_abspath("ch_abspath_link.tmp");
        CHECK(ch_path_is_absolute(sl) && strcmp(ch_basename(sl), "ch_abspath_target.tmp") == 0);
        free(sl);
        CHECK(mkdir("ch_abspath_dir.tmp", 0777) == 0);
        tf = fopen("ch_abspath_dir.tmp/inner.tmp", "w");
        CHECK(tf != NULL);
        if (tf) {
            fputc('x', tf);
            fclose(tf);
        }
        CHECK(symlink("ch_abspath_dir.tmp", "ch_abspath_dirlink.tmp") == 0);
        char *sl2 = ch_abspath("ch_abspath_dirlink.tmp/inner.tmp");
        CHECK(strstr(sl2, "ch_abspath_dir.tmp") != NULL);
        CHECK(strcmp(ch_basename(sl2), "inner.tmp") == 0);
        free(sl2);
        remove("ch_abspath_target.tmp");
        remove("ch_abspath_link.tmp");
        remove("ch_abspath_dir.tmp/inner.tmp");
        rmdir("ch_abspath_dir.tmp");
        remove("ch_abspath_dirlink.tmp");
    }
#endif
    free(d), free(d2), free(d3), free(d4), free(j), free(a), free(r);
}

int main(void)
{
    test_hash();
    test_buf();
    test_rsrc();
    test_pidata();
    test_json();
    test_paths();
    if (failures) {
        fprintf(stderr, "test_coplandhost: %d failure(s)\n", failures);
        return 1;
    }
    puts("test_coplandhost: all checks passed");
    return 0;
}
