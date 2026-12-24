/*
 * test_sdkindex.c -- CTest for sdkindex, the export index of the developer kit.
 *
 * Asset-free (Rule 17): made-up names in synthetic PEF fragments, as MacBinary II files and inside a
 * synthetic HFS image in a build-tree folder.
 *   A. files: exports with their type, imports with weak marks, names outside printable ASCII
 *   B. image: the same lines for a fragment in a file of the image, with its path
 *   C. kit: listed calls that the index holds, the others counted and written; type from the index
 *   D. mark: every index line with the names of the lists that hold it, lists of one name together
 *   E. a missing file and wrong arguments are refused
 *
 * usage: test_sdkindex <sdkindex binary> <scratch dir>
 */
#include "coplandhost/buf.h"
#include "coplandhost/cfmapp.h"
#include "coplandhost/pef.h"
#include "coplandhost/rsrc.h"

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

/* ---------- a synthetic fragment ---------- */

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

/* A PEF container with one loader section: the imports of libs[] and the exports exps[] (NULL-ended;
 * "=" marks a data export). */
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
        put_str(&strs, exps[i][0] == '=' ? exps[i] + 1 : exps[i], &exp_off[i]);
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
    {
        const char *e = exps[i][0] == '=' ? exps[i] + 1 : exps[i];
        ch_buf_u32(&body, ch_pef_hash_word((const uint8_t *)e, strlen(e)));
    }
    for (size_t i = 0; i < nexp; i++) {
        ch_buf_u32(&body, ((exps[i][0] == '=' ? 1u : 2u) << 24) | exp_off[i]); /* data or transition vector */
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

/* ---------- a synthetic HFS image with one file (as test_hfs_reader.c) ---------- */

enum { AL_BLK = 2048, HFS_LBA = 4, AL_BL_ST = 4, IMG = 65536 };

static size_t put_key(uint8_t *node, size_t rec, uint32_t par, const char *name)
{
    size_t nlen = strlen(name), klen = 6 + nlen;
    node[rec] = (uint8_t)klen;
    ch_wr32(node + rec + 2, par);
    node[rec + 6] = (uint8_t)nlen;
    memcpy(node + rec + 7, name, nlen);
    return rec + 1 + klen + ((1 + klen) % 2); /* data offset */
}

static void build_image(uint8_t *img, const uint8_t *pef, size_t pef_len, const uint8_t *rsrc, size_t rsrc_len)
{
    memset(img, 0, IMG);
    ch_wr16(img, 0x4552); /* "ER" */
    ch_wr16(img + 2, 512);
    ch_wr32(img + 4, IMG / 512);
    ch_wr16(img + 512, 0x504D); /* "PM" */
    ch_wr32(img + 512 + 4, 1);
    ch_wr32(img + 512 + 8, HFS_LBA);
    ch_wr32(img + 512 + 12, IMG / 512 - HFS_LBA);
    memcpy(img + 512 + 48, "Apple_HFS", 9);
    size_t hfs_base = HFS_LBA * 512, mdb = hfs_base + 1024;
    img[mdb] = 'B';
    img[mdb + 1] = 'D';
    ch_wr32(img + mdb + 20, AL_BLK);
    ch_wr16(img + mdb + 28, AL_BL_ST);
    ch_wr32(img + mdb + 146, AL_BLK); /* drCTFlSize: one allocation block (the Python fixture leaves it 0) */
    ch_wr16(img + mdb + 150, 0);
    ch_wr16(img + mdb + 152, 1);
    size_t ab = hfs_base + AL_BL_ST * 512;
    uint8_t *n0 = img + ab, *n1 = img + ab + 512;
    n0[8] = 0x01;
    ch_wr16(n0 + 10, 3);
    ch_wr32(n0 + 24, 1);
    ch_wr16(n0 + 32, 512);
    n1[8] = 0xFF;
    ch_wr16(n1 + 10, 3);
    /* record 0: file "PageAllocator" in folder 29 (as the Python fixture) */
    size_t rec = 14, d = put_key(n1, rec, 29, "PageAllocator");
    ch_wr16(n1 + 512 - 2, (uint16_t)rec);
    n1[d] = 2;
    ch_wr32(n1 + d + 20, 77); /* CNID */
    ch_wr32(n1 + d + 26, (uint32_t)pef_len);
    ch_wr32(n1 + d + 30, AL_BLK);
    ch_wr32(n1 + d + 36, (uint32_t)rsrc_len);
    ch_wr16(n1 + d + 74, 2);
    ch_wr16(n1 + d + 76, 2);
    ch_wr16(n1 + d + 86, 4);
    ch_wr16(n1 + d + 88, 1);
    /* record 1: folder "System Libraries" (CNID 29) in the root; record 2: root "Vol" (CNID 2, parent 1) */
    rec = d + 102;
    d = put_key(n1, rec, 2, "System Libraries");
    ch_wr16(n1 + 512 - 4, (uint16_t)rec);
    n1[d] = 1;
    ch_wr32(n1 + d + 6, 29);
    rec = d + 70;
    d = put_key(n1, rec, 1, "Vol");
    ch_wr16(n1 + 512 - 6, (uint16_t)rec);
    n1[d] = 1;
    ch_wr32(n1 + d + 6, 2);
    memcpy(img + ab + 2 * AL_BLK, pef, pef_len);
    memcpy(img + ab + 4 * AL_BLK, rsrc, rsrc_len);
}

/* 1 when the file's whole content is text. */
static int file_is(const char *rel, const char *text)
{
    char p[1024];
    path_in(p, sizeof p, rel);
    ch_buf b;
    if (ch_read_file(p, &b) != 0)
        return 0;
    int same = b.len == strlen(text) && (b.len == 0 || memcmp(b.p, text, b.len) == 0);
    if (!same)
        fprintf(stderr, "%s holds:\n%.*s", rel, (int)b.len, (const char *)b.p);
    ch_buf_free(&b);
    return same;
}

static void write_text(const char *rel, const char *text)
{
    char p[1024];
    path_in(p, sizeof p, rel);
    if (ch_write_file(p, text, strlen(text)) != 0)
        ch_die("cannot write %s", p);
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_sdkindex <sdkindex binary> <scratch dir>\n");
        return 2;
    }
    g_tool = argv[1];
    g_dir = argv[2];
    ch_set_progname("test_sdkindex");
    if (ch_mkdirs(g_dir) != 0)
        ch_die("cannot create %s", g_dir);
    path_in(g_log, sizeof g_log, "sdkindex.log");

    lib_spec libs[2] = {{"PaintLib", 0, {"Stroke", NULL}}, {"SoundLib", 1, {"?Chime", NULL}}};
    const char *exps[] = {"Fill", "=Palette", "Odd\xCA" "Name", NULL};
    ch_buf pef, rsrc, mb;
    build_pef(libs, 2, exps, &pef);
    ch_cfmapp_rsrc("ShapeLib", 1, 0, 0, &rsrc);
    CHECK(ch_macbinary2("Shapes", "shlb", "TEST", pef.p, pef.len, rsrc.p, rsrc.len, &mb) == 0);
    char bin[1024], args[8192], a[1024], b[1024], c[1024], d[1024], e[1024];
    path_in(bin, sizeof bin, "Shapes.bin");
    CHECK(ch_write_file(bin, mb.p, mb.len) == 0);

    g_case = "A files";
    path_in(a, sizeof a, "exports.tsv");
    path_in(b, sizeof b, "imports.tsv");
    snprintf(args, sizeof args, "files \"%s\" --out \"%s\" --imports \"%s\"", bin, a, b);
    CHECK(run(args) == 0);
    CHECK(file_is("exports.tsv", "ShapeLib\tFill\tfunction\t0\tShapes.bin\n"
                                 "ShapeLib\tOdd\\xCAName\tfunction\t0\tShapes.bin\n"
                                 "ShapeLib\tPalette\tdata\t0\tShapes.bin\n"));
    CHECK(file_is("imports.tsv", "Shapes.bin\tShapeLib\tPaintLib\tStroke\tfunction\tstrong\n"
                                 "Shapes.bin\tShapeLib\tSoundLib\tChime\tfunction\tweak\n"));

    g_case = "B image";
    static uint8_t img[IMG];
    CHECK(pef.len <= 2 * AL_BLK && rsrc.len <= AL_BLK);
    build_image(img, pef.p, pef.len, rsrc.p, rsrc.len);
    path_in(c, sizeof c, "synthetic.img");
    CHECK(ch_write_file(c, img, sizeof img) == 0);
    path_in(d, sizeof d, "image.tsv");
    snprintf(args, sizeof args, "image \"%s\" --out \"%s\"", c, d);
    CHECK(run(args) == 0);
    CHECK(file_is("image.tsv", "ShapeLib\tFill\tfunction\t0\tVol:System Libraries:PageAllocator\n"
                               "ShapeLib\tOdd\\xCAName\tfunction\t0\tVol:System Libraries:PageAllocator\n"
                               "ShapeLib\tPalette\tdata\t0\tVol:System Libraries:PageAllocator\n"));

    g_case = "C kit";
    write_text("list1.tsv", "ShapeLib\tFill\tfunction\t3\tStub\nShapeLib\tErase\tfunction\t3\tStub\n");
    write_text("list2.tsv", "ShapeLib\tPalette\tfunction\t3\tStub\nShapeLib\tFill\tfunction\t3\tStub\n");
    path_in(b, sizeof b, "list1.tsv");
    path_in(c, sizeof c, "list2.tsv");
    path_in(d, sizeof d, "shape.kit");
    path_in(e, sizeof e, "shape.missing");
    snprintf(args, sizeof args, "kit --index \"%s\" --list \"%s\" --list \"%s\" --out \"%s\" --missing \"%s\"", a,
             b, c, d, e);
    CHECK(run(args) == 0);
    CHECK(log_has("3 calls listed, 2 in the index, 1 not"));
    CHECK(file_is("shape.kit", "ShapeLib\tFill\tfunction\nShapeLib\tPalette\tdata\n"));
    CHECK(file_is("shape.missing", "ShapeLib\tErase\n"));

    g_case = "D mark";
    path_in(d, sizeof d, "kinds.tsv");
    snprintf(args, sizeof args, "mark --index \"%s\" --list \"one=%s\" --list \"two=%s\" --list \"one=%s\" --out \"%s\"",
             a, b, c, c, d);
    CHECK(run(args) == 0);
    CHECK(file_is("kinds.tsv", "ShapeLib\tFill\tfunction\t0\tShapes.bin\tone,two\n"
                               "ShapeLib\tOdd\\xCAName\tfunction\t0\tShapes.bin\t-\n"
                               "ShapeLib\tPalette\tdata\t0\tShapes.bin\tone,two\n"));

    /* A replaced library: its calls are listed under the other one where that exports them. */
    g_case = "C2 kit additions and replace";
    char f[1024];
    write_text("two.tsv", "Other\tFill\tfunction\t0\tStub\nShapeLib\tFill\tfunction\t0\tStub\n"
                          "Plain\tStroke\tfunction\t0\tStub\n");
    write_text("list3.tsv", "Other\tFill\tfunction\nOther\tErase\tfunction\nShapeLib\tFill\tfunction\n");
    write_text("add.list", "# ours\nPlain\tStroke\tfunction\n");
    path_in(f, sizeof f, "two.tsv");
    path_in(b, sizeof b, "list3.tsv");
    path_in(c, sizeof c, "add.list");
    path_in(d, sizeof d, "replace.kit");
    path_in(e, sizeof e, "replace.missing");
    snprintf(args, sizeof args,
             "kit --index \"%s\" --list \"%s\" --require \"%s\" --replace Other=ShapeLib --out \"%s\" --missing \"%s\"",
             f, b, c, d, e);
    CHECK(run(args) == 0);
    CHECK(file_is("replace.kit", "Plain\tStroke\tfunction\nShapeLib\tFill\tfunction\n"));
    CHECK(file_is("replace.missing", "ShapeLib\tErase\n"));
    write_text("add.list", "Plain\tAbsent\tfunction\n");
    CHECK(run(args) == 1);
    CHECK(log_has("does not hold"));

    g_case = "D2 needs";
    /* CRLF lines: Mid needs Base directly, Top through Mid, Soft by a weak import only. Near imports a
     * library whose name only starts like Base. */
    write_text("needs.tsv", "f\tTop\tMid\ta\tfunction\tstrong\r\nf\tMid\tBase\tb\tfunction\tstrong\r\n"
                            "f\tMid\tOther\tc\tfunction\tstrong\r\nf\tSoft\tBase\td\tfunction\tweak\r\n"
                            "f\tNear\tBaseTwo\te\tfunction\tstrong\r\nf\tBase\tTop\tg\tfunction\tstrong\r\n");
    path_in(b, sizeof b, "needs.tsv");
    path_in(d, sizeof d, "needs.out");
    snprintf(args, sizeof args, "needs --imports \"%s\" --library Base --out \"%s\"", b, d);
    CHECK(run(args) == 0);
    CHECK(file_is("needs.out", "Base\tBase\nMid\tMid > Base\nSoft\tSoft > Base\nTop\tTop > Mid > Base\n"));
    write_text("needs.tsv", "");
    CHECK(run(args) == 1 && log_has("no import lines"));
    CHECK(run("needs --imports x --library y") == 2);

    g_case = "E refusals";

    path_in(b, sizeof b, "absent.bin");
    snprintf(args, sizeof args, "files \"%s\"", b);
    CHECK(run(args) == 1);
    CHECK(run("files") == 2);
    CHECK(run("kit --index x") == 2);
    CHECK(run("mark --index x --list noequals --out y") == 2);

    ch_buf_free(&pef);
    ch_buf_free(&rsrc);
    ch_buf_free(&mb);
    static const char *const files[] = {"Shapes.bin", "exports.tsv", "imports.tsv", "synthetic.img", "image.tsv",
                                        "list1.tsv", "list2.tsv", "shape.kit", "shape.missing", "kinds.tsv",
                                        "two.tsv", "list3.tsv", "add.list", "replace.kit", "replace.missing",
                                        "sdkindex.log"};
    for (size_t i = 0; i < sizeof files / sizeof files[0]; i++) {
        path_in(a, sizeof a, files[i]);
        remove(a);
    }
    if (failures) {
        fprintf(stderr, "test_sdkindex: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_sdkindex: all checks passed\n");
    return 0;
}
