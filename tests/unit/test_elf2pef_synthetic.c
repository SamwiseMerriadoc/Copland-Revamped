/*
 * test_elf2pef_synthetic.c — C99 CTest port of tests/unit/test_elf2pef_cfm_abi.py (ADR-0009 Phase 2):
 * the same 11 asset-free cases, run against the C99 elf2pef binary. Each case builds a tiny synthetic
 * big-endian PPC32 ELF relocatable (no cross-compiler, ROM or disk image), writes a manifest, runs
 * elf2pef and checks the PEF words, the [PEF PASS] report fields or the error text.
 * Three more cases (2026-12-18) cover the C99-only "reexports" key: re-exported imports (section -3,
 * value = imported-symbol index, no call glue), the two conflicts it refuses, and import runs split
 * at the 512-symbol limit of RelocImportRun.
 * Three more (2026-12-22, v3.6) load the data section by interpreting the loader's relocation
 * instructions with made-up section addresses and compare every word: internal TVects that do not
 * follow the exported ones, and the two inputs the final self-check must refuse.
 * Two more (2026-12-23) cover the C99-only "import_names" key: a renamed function import and a renamed
 * data import, and the refusal of a name that "imports" does not have.
 * One more (2026-12-23) covers the C99-only "code_addresses" key.
 *
 * usage: test_elf2pef_synthetic <path to elf2pef> <scratch directory>
 */
#include "coplandhost/buf.h"
#include "coplandhost/pef.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define R_PPC_ADDR32 1
#define R_PPC_ADDR16_LO 4
#define R_PPC_ADDR16_HA 6
#define R_PPC_REL24 10

static const char *g_tool, *g_dir;
static int failures;

#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d (%s): %s\n", __FILE__, __LINE__, g_case, #cond);             \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)
static const char *g_case = "";

static const uint32_t SYSV_NONLEAF[8] = {0x9421FFF0u, 0x7C0802A6u, 0x90010014u, 0x48000001u,
                                         0x80010014u, 0x7C0803A6u, 0x38210010u, 0x4E800020u};
static const uint32_t THUNK_HEAD[3] = {0x7C0802A6u, 0x90010008u, 0x9421FFC0u};
static const uint32_t THUNK_TAIL[4] = {0x38210040u, 0x80010008u, 0x7C0803A6u, 0x4E800020u};

/* ------------------------------------------------------------------ synthetic ELF (build_elf) */
typedef struct {
    const char *name;
    uint32_t value, size;
    uint16_t shndx;
    int type; /* -1: STT_FUNC in .text, else STT_NOTYPE */
} syn_sym;

typedef struct {
    uint32_t off, sym, type;
    int32_t addend;
} syn_rel;

typedef struct {
    const char *name;
    const uint8_t *data;
    size_t len;
} syn_sec;

/* Section the data relocations (drel) apply to: ".data" (default) or ".rodata" (one of the extra sections). */
static const char *g_rela_target = ".data";

static void put_aligned(ch_buf *body, const void *blob, size_t n, uint32_t *off, uint32_t *size)
{
    ch_buf_align(body, 4);
    *off = (uint32_t)body->len;
    *size = (uint32_t)n;
    ch_buf_put(body, blob, n);
}

static void build_elf(const uint32_t *words, size_t nwords, const syn_sym *syms, size_t nsyms, const syn_rel *rel,
                      size_t nrel, const syn_sec *extra, size_t nextra, const syn_rel *drel, size_t ndrel, ch_buf *out)
{
    ch_buf text, strtab, symtab, rela, rela_data, shstr, body, sh;
    ch_buf_init(&text);
    for (size_t i = 0; i < nwords; i++)
        ch_buf_u32(&text, words[i]);
    ch_buf_init(&strtab);
    ch_buf_u8(&strtab, 0);
    ch_buf_init(&symtab);
    ch_buf_zero(&symtab, 16);
    for (size_t i = 0; i < nsyms; i++) {
        int stype = syms[i].type >= 0 ? syms[i].type : (syms[i].shndx == 1 ? 2 : 0);
        uint32_t noff = (uint32_t)strtab.len;
        ch_buf_put(&strtab, syms[i].name, strlen(syms[i].name) + 1);
        ch_buf_u32(&symtab, noff);
        ch_buf_u32(&symtab, syms[i].value);
        ch_buf_u32(&symtab, syms[i].size);
        ch_buf_u8(&symtab, (uint8_t)(((stype == 3 ? 0 : 1) << 4) | stype));
        ch_buf_u8(&symtab, 0);
        ch_buf_u16(&symtab, syms[i].shndx);
    }
    ch_buf_init(&rela);
    for (size_t i = 0; i < nrel; i++) {
        ch_buf_u32(&rela, rel[i].off);
        ch_buf_u32(&rela, (rel[i].sym << 8) | rel[i].type);
        ch_buf_u32(&rela, (uint32_t)rel[i].addend);
    }
    ch_buf_init(&rela_data);
    for (size_t i = 0; i < ndrel; i++) {
        ch_buf_u32(&rela_data, drel[i].off);
        ch_buf_u32(&rela_data, (drel[i].sym << 8) | drel[i].type);
        ch_buf_u32(&rela_data, (uint32_t)drel[i].addend);
    }
    const char *names[16];
    size_t nn = 0;
    names[nn++] = ".text";
    names[nn++] = ".rela.text";
    names[nn++] = ".symtab";
    names[nn++] = ".strtab";
    names[nn++] = ".shstrtab";
    for (size_t i = 0; i < nextra; i++)
        names[nn++] = extra[i].name;
    if (ndrel)
        {
        static char rname[32];
        snprintf(rname, sizeof rname, ".rela%s", g_rela_target);
        names[nn++] = rname;
    }
    uint32_t name_off[16];
    ch_buf_init(&shstr);
    ch_buf_u8(&shstr, 0);
    for (size_t i = 0; i < nn; i++) {
        name_off[i] = (uint32_t)shstr.len;
        ch_buf_put(&shstr, names[i], strlen(names[i]) + 1);
    }
    uint32_t off[16], size[16];
    ch_buf_init(&body);
    ch_buf_zero(&body, 52);
    put_aligned(&body, text.p, text.len, &off[0], &size[0]);
    put_aligned(&body, rela.p, rela.len, &off[1], &size[1]);
    put_aligned(&body, symtab.p, symtab.len, &off[2], &size[2]);
    put_aligned(&body, strtab.p, strtab.len, &off[3], &size[3]);
    put_aligned(&body, shstr.p, shstr.len, &off[4], &size[4]);
    for (size_t i = 0; i < nextra; i++)
        put_aligned(&body, extra[i].data, extra[i].len, &off[5 + i], &size[5 + i]);
    if (ndrel)
        put_aligned(&body, rela_data.p, rela_data.len, &off[5 + nextra], &size[5 + nextra]);
    ch_buf_align(&body, 4);
    uint32_t shoff = (uint32_t)body.len;
    ch_buf_init(&sh);
    ch_buf_zero(&sh, 40);
#define SH(i, typ, flags, link, info, entsize)                                                       \
    do {                                                                                             \
        const uint32_t f_[10] = {name_off[i], (typ), (flags), 0, off[i], size[i], (link), (info), 4, (entsize)}; \
        for (int k_ = 0; k_ < 10; k_++)                                                              \
            ch_buf_u32(&sh, f_[k_]);                                                                 \
    } while (0)
    SH(0, 1u, 0x6u, 0u, 0u, 0u);
    SH(1, 4u, 0x40u, 3u, 1u, 12u);
    SH(2, 2u, 0u, 4u, 1u, 16u);
    SH(3, 3u, 0u, 0u, 0u, 0u);
    SH(4, 3u, 0u, 0u, 0u, 0u);
    uint32_t data_idx = 0;
    for (size_t i = 0; i < nextra; i++) {
        int is_rel = strcmp(extra[i].name, g_rela_target) == 0, is_data = strcmp(extra[i].name, ".data") == 0;
        if (is_rel && !data_idx)
            data_idx = (uint32_t)(6 + i);
        SH(5 + i, 1u, is_data ? 0x3u : 0x2u, 0u, 0u, 0u);
    }
    if (ndrel)
        SH(5 + nextra, 4u, 0x40u, 3u, data_idx, 12u);
#undef SH
    ch_buf_put(&body, sh.p, sh.len);
    uint32_t nsec = (uint32_t)(6 + nextra + (ndrel ? 1 : 0));
    uint8_t *h = body.p;
    memcpy(h, "\x7f" "ELF\x01\x02\x01", 7);
    ch_wr16(h + 16, 1);
    ch_wr16(h + 18, 20);
    ch_wr32(h + 20, 1);
    ch_wr32(h + 32, shoff);
    ch_wr16(h + 40, 52);
    ch_wr16(h + 46, 40);
    ch_wr16(h + 48, (uint16_t)nsec);
    ch_wr16(h + 50, 5);
    *out = body;
    ch_buf_free(&text);
    ch_buf_free(&strtab);
    ch_buf_free(&symtab);
    ch_buf_free(&rela);
    ch_buf_free(&rela_data);
    ch_buf_free(&shstr);
    ch_buf_free(&sh);
}

/* ------------------------------------------------------------------ running elf2pef */
typedef struct {
    int ok;
    char err[2048];
    long f[11]; /* pef_size code data loader imp_libs imp_syms data_ptr toc_ha toc_lo exports_verified cfm_thunks */
    ch_buf pef;
} run_result;
enum { R_IMP_SYMS = 5, R_TOC_HA = 7, R_EXPORTS = 9, R_THUNKS = 10 };

static char *path(const char *leaf) { return ch_path_join(g_dir, leaf); }

static void slurp(const char *p, char *out, size_t cap)
{
    ch_buf b;
    out[0] = '\0';
    if (ch_read_file(p, &b) != 0)
        return;
    size_t n = b.len < cap - 1 ? b.len : cap - 1;
    if (n)
        memcpy(out, b.p, n);
    out[n] = '\0';
    ch_buf_free(&b);
}

static void json_path(FILE *f, const char *s)
{
    fputc('"', f);
    for (; *s; s++) {
        if (*s == '"' || *s == '\\')
            fputc('\\', f);
        fputc(*s, f);
    }
    fputc('"', f);
}

/* extra_json: further manifest members, e.g. "\"main\": \"Main\"", or NULL */
static void run_elf2pef(const ch_buf *elf, const char *imports_json, const char *exports_json, const char *extra_json,
                        run_result *r)
{
    memset(r, 0, sizeof *r);
    char *elf_p = path("t.o"), *pef_p = path("t.pef"), *man = path("t.json"), *so = path("t.out"), *se = path("t.err");
    remove(pef_p);
    if (ch_write_file(elf_p, elf->p, elf->len) != 0)
        ch_die("cannot write %s", elf_p);
    FILE *f = fopen(man, "w");
    if (!f)
        ch_die("cannot write %s", man);
    fputs("{\"elf\": ", f);
    json_path(f, elf_p);
    fputs(", \"out_pef\": ", f);
    json_path(f, pef_p);
    fprintf(f, ", \"imports\": %s, \"exports\": %s%s%s}\n", imports_json, exports_json, extra_json ? ", " : "",
            extra_json ? extra_json : "");
    fclose(f);
    char cmd[4096];
#ifdef _WIN32
    /* cmd.exe /c drops the first and last quote of a line that starts with one, so wrap it in one more pair */
    snprintf(cmd, sizeof cmd, "\"\"%s\" \"%s\" > \"%s\" 2> \"%s\"\"", g_tool, man, so, se);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" \"%s\" > \"%s\" 2> \"%s\"", g_tool, man, so, se);
#endif
    int rc = system(cmd);
    char outtxt[2048];
    slurp(so, outtxt, sizeof outtxt);
    slurp(se, r->err, sizeof r->err);
    r->ok = rc == 0;
    if (r->ok) {
        const char *s = strstr(outtxt, ": ");
        long v[11];
        char size_txt[32];
        int n = s ? sscanf(s, ": %31[0-9,] B (code=%ld B, data=%ld B, loader=%ld B) | %ld imp libs (%ld syms) | %ld "
                              "data-ptr, %ldHA/%ldLO TOC relocs | %ld/%*d hash-verified exports | %ld CFM entry thunks",
                           size_txt, &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10])
                     : 0;
        if (n != 11)
            ch_die("unexpected elf2pef report: %s", outtxt);
        v[0] = 0;
        for (const char *c = size_txt; *c; c++)
            if (*c != ',')
                v[0] = v[0] * 10 + (*c - '0');
        memcpy(r->f, v, sizeof v);
        if (ch_read_file(pef_p, &r->pef) != 0)
            ch_die("elf2pef succeeded but wrote no %s", pef_p);
    }
    free(elf_p), free(pef_p), free(man), free(so), free(se);
}

static uint32_t code_word(const ch_buf *pef, size_t i)
{
    uint32_t off = ch_rd32(pef->p + 40 + 20), size = ch_rd32(pef->p + 40 + 16);
    if (4 * i + 4 > size)
        return 0xDEADBEEFu;
    return ch_rd32(pef->p + off + 4 * i);
}

static int export_value(const ch_buf *pef, const char *name, uint32_t *value)
{
    ch_pef p;
    ch_pef_open(pef->p, pef->len, 0, &p);
    size_t key_base = p.lo + p.hash_off + ((size_t)1 << p.hash_pow) * 4, sym_base = key_base + (size_t)p.n_exp * 4;
    int found = 0;
    for (uint32_t i = 0; i < p.n_exp && !found; i++) {
        uint32_t key = ch_pef_u32(&p, key_base + 4 * (size_t)i), ca = ch_pef_u32(&p, sym_base + 10 * (size_t)i);
        const uint8_t *nm = pef->p + p.lo + p.str_off + (ca & 0xFFFFFFu);
        if ((key >> 16) == strlen(name) && memcmp(nm, name, strlen(name)) == 0) {
            *value = ch_pef_u32(&p, sym_base + 10 * (size_t)i + 4);
            found = 1;
        }
    }
    ch_pef_close(&p);
    return found;
}

/* ------------------------------------------------------------------ cases */
static const syn_sym NONLEAF_SYMS[2] = {{"Exported_Fn", 0, 32, 1, -1}, {"ImportedFn", 0, 0, 0, -1}};
static const syn_rel NONLEAF_REL[1] = {{12, 2, R_PPC_REL24, 0}};

static void nonleaf_elf(const syn_sec *extra, size_t nextra, ch_buf *out)
{
    build_elf(SYSV_NONLEAF, 8, NONLEAF_SYMS, 2, NONLEAF_REL, 1, extra, nextra, NULL, 0, out);
}

static void test_body_unmodified_and_tvect_uses_thunk(void)
{
    g_case = "body_unmodified_and_tvect_uses_thunk";
    ch_buf elf;
    run_result r;
    nonleaf_elf(NULL, 0, &elf);
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]", NULL, &r);
    CHECK(r.ok);
    if (!r.ok) {
        ch_buf_free(&elf);
        ch_buf_free(&r.pef);
        return;
    }
    CHECK(r.f[R_EXPORTS] == 1 && r.f[R_THUNKS] == 1);
    CHECK(code_word(&r.pef, 2) == 0x90010014u && code_word(&r.pef, 4) == 0x80010014u);
    CHECK(code_word(&r.pef, 8 + 1) == 0x9421FFC0u && code_word(&r.pef, 8 + 2) == 0x90010038u);
    CHECK(code_word(&r.pef, 8 + 10) == 0x80010038u && code_word(&r.pef, 8 + 11) == 0x38210040u);
    CHECK(code_word(&r.pef, 3) == (0x48000001u | ((32u - 12u) & 0x03FFFFFCu)));
    size_t t = (32 + 56 + 8) / 4;
    for (int k = 0; k < 3; k++)
        CHECK(code_word(&r.pef, t + (size_t)k) == THUNK_HEAD[k]);
    for (int k = 0; k < 4; k++)
        CHECK(code_word(&r.pef, t + 4 + (size_t)k) == THUNK_TAIL[k]);
    CHECK(code_word(&r.pef, t + 3) == (0x48000001u | ((0u - (uint32_t)(4 * t + 12)) & 0x03FFFFFCu)));
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

static void test_stack_argument_forwarding_stub(void)
{
    g_case = "stack_argument_forwarding_stub";
    ch_buf elf;
    run_result r;
    nonleaf_elf(NULL, 0, &elf);
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]", "\"import_stack_words\": {\"ImportedFn\": 2}",
                &r);
    CHECK(r.ok);
    if (!r.ok) {
        ch_buf_free(&elf);
        ch_buf_free(&r.pef);
        return;
    }
    static const uint32_t head[7] = {0x7C0802A6u, 0x9421FFA0u, 0x90010058u, 0x81610068u,
                                     0x91610038u, 0x8161006Cu, 0x9161003Cu};
    static const uint32_t tail[5] = {0x80410014u, 0x80010058u, 0x38210060u, 0x7C0803A6u, 0x4E800020u};
    for (int k = 0; k < 7; k++)
        CHECK(code_word(&r.pef, 8 + (size_t)k) == head[k]);
    for (int k = 0; k < 5; k++)
        CHECK(code_word(&r.pef, 8 + 18 - 5 + (size_t)k) == tail[k]);
    ch_buf_free(&r.pef); /* the next run overwrites r, so release the first PEF first */
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]", "\"import_stack_words\": {\"ImportedFn\": 9}",
                &r);
    CHECK(!r.ok && strstr(r.err, "import_stack_words"));
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

static void test_toc_relative_data_beyond_32k(void)
{
    g_case = "toc_relative_data_beyond_32k";
    static const uint32_t words[4] = {0x3D200000u, 0x80690000u, 0x4E800020u, 0x60000000u};
    static const syn_sym syms[2] = {{"Fn", 0, 16, 1, -1}, {"big", 0, 4, 6, -1}};
    static const syn_rel rel[2] = {{2, 2, R_PPC_ADDR16_HA, 0}, {6, 2, R_PPC_ADDR16_LO, 0}};
    static uint8_t big[40000];
    syn_sec extra = {".data", big, sizeof big};
    ch_buf elf;
    run_result r;
    build_elf(words, 4, syms, 2, rel, 2, &extra, 1, NULL, 0, &elf);
    run_elf2pef(&elf, "{}", "[\"Fn\"]", NULL, &r);
    CHECK(r.ok);
    if (!r.ok) {
        ch_buf_free(&elf);
        ch_buf_free(&r.pef);
        return;
    }
    uint32_t c0 = code_word(&r.pef, 0), c1 = code_word(&r.pef, 1);
    CHECK((c0 >> 16) == ((15u << 10) | (9u << 5) | 2u));
    int32_t ha = (int32_t)(int16_t)(c0 & 0xFFFFu), lo = (int32_t)(int16_t)(c1 & 0xFFFFu);
    int64_t delta = (int64_t)ha * 65536 + lo;
    ch_pef p;
    ch_pef_open(r.pef.p, r.pef.len, 0, &p);
    ch_buf data;
    ch_pef_section_image(&p, 1, &data);
    ch_pef_close(&p);
    uint32_t tv = 0;
    CHECK(export_value(&r.pef, "Fn", &tv));
    int64_t toc_base = ch_rd32(data.p + tv + 4);
    CHECK(-toc_base < -32768);
    CHECK(toc_base + delta == 0);
    CHECK(r.f[R_TOC_HA] == 1);
    ch_buf_free(&data);
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

static void test_data_import(void)
{
    g_case = "data_import";
    static const uint32_t words[4] = {0x3D200000u, 0x80690000u, 0x4E800020u, 0x60000000u};
    static const syn_sym syms[2] = {{"Fn", 0, 16, 1, -1}, {"var", 0, 0, 0, -1}};
    static const syn_rel rel[2] = {{2, 2, R_PPC_ADDR16_HA, 0}, {6, 2, R_PPC_ADDR16_LO, 4}};
    ch_buf elf;
    run_result r;
    build_elf(words, 4, syms, 2, rel, 2, NULL, 0, NULL, 0, &elf);
    run_elf2pef(&elf, "{\"var\": \"MemAllocators\"}", "[\"Fn\"]", "\"data_imports\": [\"var\"]", &r);
    CHECK(r.ok);
    if (!r.ok) {
        ch_buf_free(&elf);
        ch_buf_free(&r.pef);
        return;
    }
    CHECK(code_word(&r.pef, 0) == 0x81220000u);
    CHECK(code_word(&r.pef, 1) == 0x80690004u);
    CHECK(r.f[R_IMP_SYMS] == 1);
    uint32_t csize = ch_rd32(r.pef.p + 40 + 16);
    for (size_t i = 4; 4 * i < csize; i++)
        CHECK(code_word(&r.pef, i) != 0x4E800421u);
    ch_pef p;
    ch_pef_open(r.pef.p, r.pef.len, 0, &p);
    uint32_t word = ch_pef_u32(&p, p.lo + 56 + 24 * (size_t)p.n_libs);
    CHECK(p.n_imps == 1 && (word >> 24) == 2);
    ch_pef_close(&p);
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

/* The only imported symbol of a PEF has this name and symbol class (the top byte of its table word). */
static void check_only_import(const ch_buf *pef, const char *name, unsigned symbol_class)
{
    ch_pef p;
    ch_pef_open(pef->p, pef->len, 0, &p);
    CHECK(p.n_imps == 1);
    uint32_t word = ch_pef_u32(&p, p.lo + 56 + 24 * (size_t)p.n_libs);
    CHECK((word >> 24) == symbol_class);
    CHECK(strcmp((const char *)p.data + p.lo + p.str_off + (word & 0xFFFFFFu), name) == 0);
    ch_pef_close(&p);
}

/* "import_names": the PEF imports the other name. A renamed data import gets the data symbol class;
 * a renamed function import stays a TVect. */
static void test_import_names(void)
{
    g_case = "import_names";
    ch_buf elf;
    run_result r;
    nonleaf_elf(NULL, 0, &elf);
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]",
                "\"import_names\": {\"ImportedFn\": \"MovedFn\"}", &r);
    CHECK(r.ok);
    if (r.ok)
        check_only_import(&r.pef, "MovedFn", CH_PEF_TVECT_SYMBOL);
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);

    static const uint32_t words[4] = {0x3D200000u, 0x80690000u, 0x4E800020u, 0x60000000u};
    static const syn_sym syms[2] = {{"Fn", 0, 16, 1, -1}, {"var", 0, 0, 0, -1}};
    static const syn_rel rel[2] = {{2, 2, R_PPC_ADDR16_HA, 0}, {6, 2, R_PPC_ADDR16_LO, 0}};
    ch_buf data_elf;
    run_result d;
    build_elf(words, 4, syms, 2, rel, 2, NULL, 0, NULL, 0, &data_elf);
    run_elf2pef(&data_elf, "{\"var\": \"OtherLib\"}", "[\"Fn\"]",
                "\"data_imports\": [\"var\"], \"import_names\": {\"var\": \"Fn\"}", &d);
    CHECK(d.ok);
    if (d.ok)
        check_only_import(&d.pef, "Fn", CH_PEF_DATA_SYMBOL);   /* the name of one of its own exports */
    ch_buf_free(&data_elf);
    ch_buf_free(&d.pef);
}

static void test_import_names_unknown_symbol_rejected(void)
{
    g_case = "import_names_unknown_symbol_rejected";
    ch_buf elf;
    run_result r;
    nonleaf_elf(NULL, 0, &elf);
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]",
                "\"import_names\": {\"NoSuchSymbol\": \"Other\"}", &r);
    CHECK(!r.ok && strstr(r.err, "import_names names symbols not in imports"));
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

static void check_internal_tvect(const run_result *r)
{
    ch_pef p;
    ch_pef_open(r->pef.p, r->pef.len, 0, &p);
    int dsec = -1;
    for (unsigned i = 0; i < p.nsec && dsec < 0; i++)
        if (p.sec[i].kind == 1 || p.sec[i].kind == 2)
            dsec = (int)i;
    CHECK(dsec >= 0 && p.sec[dsec].kind == 1);
    if (dsec < 0 || p.sec[dsec].kind != 1) {
        ch_pef_close(&p);
        return;
    }
    const uint8_t *data = r->pef.p + p.sec[dsec].container_off;
    uint32_t ptr = ch_rd32(data), thunk_off = ch_rd32(data + ptr);
    CHECK(thunk_off >= 40);
    int bl = -1;
    for (int k = 0; k < 8 && bl < 0; k++) {
        uint32_t w = code_word(&r->pef, thunk_off / 4 + (size_t)k);
        if ((w >> 26) == 18 && (w & 3) == 1)
            bl = k;
    }
    CHECK(bl >= 0);
    if (bl >= 0) {
        int32_t disp = (int32_t)(code_word(&r->pef, thunk_off / 4 + (size_t)bl) & 0x03FFFFFCu);
        if (disp & 0x02000000)
            disp -= 0x04000000;
        CHECK((int64_t)thunk_off + 4 * bl + disp == 32);
    }
    CHECK(ptr != 0);
    CHECK(r->f[R_EXPORTS] == 1);
    ch_pef_close(&p);
}

static void internal_tvect_case(const syn_sym *syms, size_t nsyms, uint32_t data_sym, int32_t addend)
{
    uint32_t words[10];
    memcpy(words, SYSV_NONLEAF, sizeof SYSV_NONLEAF);
    words[8] = 0x38600000u;
    words[9] = 0x4E800020u;
    static const uint8_t four[4] = {0, 0, 0, 0};
    syn_sec extra = {".data", four, 4};
    syn_rel drel = {0, data_sym, R_PPC_ADDR32, addend};
    ch_buf elf;
    run_result r;
    build_elf(words, 10, syms, nsyms, NONLEAF_REL, 1, &extra, 1, &drel, 1, &elf);
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]", NULL, &r);
    CHECK(r.ok);
    if (r.ok)
        check_internal_tvect(&r);
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

static void test_function_pointer_in_data_gets_internal_tvect(void)
{
    g_case = "function_pointer_in_data_gets_internal_tvect";
    static const syn_sym syms[3] = {{"Exported_Fn", 0, 32, 1, -1}, {"ImportedFn", 0, 0, 0, -1}, {"Task", 32, 8, 1, -1}};
    internal_tvect_case(syms, 3, 3, 0);
}

static void test_static_function_pointer_via_section_symbol(void)
{
    g_case = "static_function_pointer_via_section_symbol";
    static const syn_sym syms[4] = {{"Exported_Fn", 0, 32, 1, -1}, {"ImportedFn", 0, 0, 0, -1}, {"Task", 32, 8, 1, -1},
                                    {"", 0, 0, 1, 3}};
    internal_tvect_case(syms, 4, 4, 32);
}

static void test_unmapped_import_rejected(void)
{
    g_case = "unmapped_import_rejected";
    ch_buf elf;
    run_result r;
    nonleaf_elf(NULL, 0, &elf);
    run_elf2pef(&elf, "{}", "[\"Exported_Fn\"]", NULL, &r);
    CHECK(!r.ok && strstr(r.err, "Unmapped undefined symbol"));
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

static void test_function_address_in_code_rejected(void)
{
    g_case = "function_address_in_code_rejected";
    static const uint32_t words[4] = {0x3C600000u, 0x38630000u, 0x4E800020u, 0x60000000u};
    static const syn_sym syms[1] = {{"Fn", 0, 16, 1, -1}};
    static const syn_rel rel[2] = {{2, 1, R_PPC_ADDR16_HA, 0}, {6, 1, R_PPC_ADDR16_LO, 0}};
    ch_buf elf;
    run_result r;
    build_elf(words, 4, syms, 1, rel, 2, NULL, 0, NULL, 0, &elf);
    run_elf2pef(&elf, "{}", "[\"Fn\"]", NULL, &r);
    CHECK(!r.ok && strstr(r.err, "Unsupported .text relocation"));
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

static void test_unknown_alloc_section_rejected(void)
{
    g_case = "unknown_alloc_section_rejected";
    static const uint8_t eight[8] = {0};
    syn_sec extra = {".rodata.cst8", eight, 8};
    ch_buf elf;
    run_result r;
    nonleaf_elf(&extra, 1, &elf);
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]", NULL, &r);
    CHECK(!r.ok && strstr(r.err, "Unsupported allocated ELF section"));
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

static void test_stack_passed_arguments_rejected_for_cfm_entry(void)
{
    g_case = "stack_passed_arguments_rejected_for_cfm_entry";
    static const uint32_t words[2] = {0x80610008u, 0x4E800020u};
    static const syn_sym syms[1] = {{"NineArgs", 0, 8, 1, -1}};
    ch_buf elf;
    run_result r;
    build_elf(words, 2, syms, 1, NULL, 0, NULL, 0, NULL, 0, &elf);
    run_elf2pef(&elf, "{}", "[\"NineArgs\"]", NULL, &r);
    CHECK(!r.ok && strstr(r.err, "stack-passed"));
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

static void test_entry_point_gets_thunk(void)
{
    g_case = "entry_point_gets_thunk";
    static const uint32_t words[2] = {0x38600000u, 0x4E800020u};
    static const syn_sym syms[1] = {{"Main", 0, 8, 1, -1}};
    ch_buf elf;
    run_result r;
    build_elf(words, 2, syms, 1, NULL, 0, NULL, 0, NULL, 0, &elf);
    run_elf2pef(&elf, "{}", "[]", "\"main\": \"Main\"", &r);
    CHECK(r.ok && r.f[R_THUNKS] == 1);
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

/* Export lookup returning the symbol value and its section index (-3 = re-exported import). */
static int export_sym(const ch_buf *pef, const char *name, uint32_t *value, int *sec)
{
    ch_pef p;
    ch_pef_open(pef->p, pef->len, 0, &p);
    size_t key_base = p.lo + p.hash_off + ((size_t)1 << p.hash_pow) * 4, sym_base = key_base + (size_t)p.n_exp * 4;
    int found = 0;
    for (uint32_t i = 0; i < p.n_exp && !found; i++) {
        uint32_t key = ch_pef_u32(&p, key_base + 4 * (size_t)i), ca = ch_pef_u32(&p, sym_base + 10 * (size_t)i);
        const uint8_t *nm = pef->p + p.lo + p.str_off + (ca & 0xFFFFFFu);
        if ((key >> 16) == strlen(name) && memcmp(nm, name, strlen(name)) == 0) {
            *value = ch_pef_u32(&p, sym_base + 10 * (size_t)i + 4);
            *sec = (int16_t)ch_rd16(pef->p + sym_base + 10 * (size_t)i + 8);
            found = (ca >> 24) == 2 ? 1 : 2;
        }
    }
    ch_pef_close(&p);
    return found;
}

static void test_reexports(void)
{
    g_case = "reexports";
    ch_buf elf;
    run_result base, r;
    nonleaf_elf(NULL, 0, &elf);
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]", NULL, &base);
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]",
                "\"reexports\": {\"ReA\": \"LibA\", \"ImportedFn\": \"Kernel\", \"ReB\": \"LibA\"}", &r);
    CHECK(base.ok && r.ok);
    if (!base.ok || !r.ok) {
        ch_buf_free(&elf), ch_buf_free(&base.pef), ch_buf_free(&r.pef);
        return;
    }
    ch_pef p;
    ch_pef_open(r.pef.p, r.pef.len, 0, &p);
    CHECK(p.n_libs == 2 && p.n_imps == 3 && p.n_exp == 4);   /* Kernel: ImportedFn; LibA: ReA, ReB */
    ch_pef_close(&p);
    uint32_t v = 99;
    int sec = 0;
    CHECK(export_sym(&r.pef, "ImportedFn", &v, &sec) == 1 && sec == -3 && v == 0);
    CHECK(export_sym(&r.pef, "ReA", &v, &sec) == 1 && sec == -3 && v == 1);
    CHECK(export_sym(&r.pef, "ReB", &v, &sec) == 1 && sec == -3 && v == 2);
    CHECK(export_sym(&r.pef, "Exported_Fn", &v, &sec) == 1 && sec == 1);
    /* re-exported-only imports get a TOC slot but no call glue: the code section does not grow */
    CHECK(ch_rd32(r.pef.p + 40 + 16) == ch_rd32(base.pef.p + 40 + 16));
    CHECK(r.f[R_THUNKS] == 1);
    ch_buf_free(&elf), ch_buf_free(&base.pef), ch_buf_free(&r.pef);
}

static void test_reexport_conflicts_rejected(void)
{
    g_case = "reexport_conflicts_rejected";
    ch_buf elf;
    run_result r;
    nonleaf_elf(NULL, 0, &elf);
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]",
                "\"reexports\": {\"Exported_Fn\": \"LibA\"}", &r);
    CHECK(!r.ok && strstr(r.err, "both exported and re-exported"));
    ch_buf_free(&r.pef);
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]",
                "\"reexports\": {\"ImportedFn\": \"LibA\"}", &r);
    CHECK(!r.ok && strstr(r.err, "re-exported from LibA"));
    ch_buf_free(&elf), ch_buf_free(&r.pef);
}

static void test_import_runs_split_at_512(void)
{
    g_case = "import_runs_split_at_512";
    enum { N = 600 };
    char *extra = (char *)malloc(32 + 24 * N);
    size_t at = (size_t)sprintf(extra, "\"reexports\": {");
    for (int i = 0; i < N; i++)
        at += (size_t)sprintf(extra + at, "%s\"R%d\": \"LibA\"", i ? ", " : "", i);
    sprintf(extra + at, "}");
    ch_buf elf;
    run_result r;
    nonleaf_elf(NULL, 0, &elf);
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]", extra, &r);
    free(extra);
    CHECK(r.ok);
    if (r.ok) {
        uint32_t lo = ch_rd32(r.pef.p + 40 + 28 * 2 + 20);
        uint32_t inst = lo + ch_rd32(r.pef.p + lo + 36), end = lo + ch_rd32(r.pef.p + lo + 40);
        unsigned runs = 0, covered = 0;
        for (uint32_t o = inst; o + 2 <= end; o += 2) {
            uint16_t w = ch_rd16(r.pef.p + o);
            if ((w & 0xFE00u) == 0x4A00u) {
                runs++;
                covered += (w & 0x1FFu) + 1u;
            }
        }
        CHECK(runs == 2 && covered == N + 1);
        CHECK(r.f[R_IMP_SYMS] == N + 1);
    }
    ch_buf_free(&elf), ch_buf_free(&r.pef);
}

/* ------------------------------------------------------------------ loading the data section */
#define LOAD_CODE 0x10000000u
#define LOAD_DATA 0x20000000u
#define LOAD_IMPORT 0x30000000u /* import i resolves to LOAD_IMPORT + 16 * i */

/* Run the loader section's relocation instructions on a copy of the data section, as CFM would.
 * Knows the run and position opcodes; any other one is a failure. Returns 0 on success. */
static int apply_relocs(const ch_pef *p, uint8_t *data, size_t len)
{
    uint32_t n_sec = ch_pef_u32(p, p->lo + 32), instr = ch_pef_u32(p, p->lo + 36);
    size_t hdr = p->lo + CH_PEF_LOADER_HEADER_SIZE + 24 * (size_t)p->n_libs + 4 * (size_t)p->n_imps;
    uint32_t imp = 0;
    for (uint32_t h = 0; h < n_sec; h++) {
        uint32_t count = ch_pef_u32(p, hdr + 12 * (size_t)h + 4), first = ch_pef_u32(p, hdr + 12 * (size_t)h + 8);
        const uint8_t *w = p->data + p->lo + instr + first;
        size_t pos = 0;
        for (uint32_t i = 0; i < count; i++) {
            uint16_t op = ch_rd16(w + 2 * (size_t)i);
            unsigned run = (op & 0x1FFu) + 1u;
            if ((op & 0xFC00u) == 0xA000u && i + 1 < count) {                 /* RelocSetPosition */
                pos = ((size_t)(op & 0x3FFu) << 16) | ch_rd16(w + 2 * (size_t)++i);
                continue;
            }
            uint16_t kind = op & 0xFE00u;
            if (kind != 0x4000u && kind != 0x4200u && kind != 0x4A00u)
                return -1;
            for (unsigned k = 0; k < run; k++, pos += 4) {
                if (pos + 4 > len)
                    return -1;
                uint32_t add = kind == 0x4000u ? LOAD_CODE : kind == 0x4200u ? LOAD_DATA : LOAD_IMPORT + 16 * imp++;
                ch_wr32(data + pos, ch_rd32(data + pos) + add);
            }
        }
    }
    return 0;
}

/* One expected .data pointer: at .data+off, to the function at .text+target (is_func) or to .data+target. */
typedef struct {
    uint32_t off, target;
    int is_func; /* 1: TVect of the function at .text+target; 0: .data+target; 2: plain code address .text+target (code_pointers) */
} want_ptr;

/* Is the loaded TVect at data address v [entry thunk of .text+func, TOC]? Marks its two words expected. */
static void expect_tvect(const run_result *r, const uint8_t *raw, const uint8_t *img, uint8_t *want, size_t len,
                         uint32_t v, uint32_t func, uint32_t toc)
{
    uint32_t tv = v - LOAD_DATA;
    CHECK(v >= LOAD_DATA && (size_t)tv + 8 <= len && tv % 4 == 0);
    if (v < LOAD_DATA || (size_t)tv + 8 > len || tv % 4)
        return;
    uint32_t thunk = ch_rd32(raw + tv), csize = ch_rd32(r->pef.p + 40 + 16);
    CHECK(ch_rd32(img + tv) == LOAD_CODE + thunk);
    CHECK(ch_rd32(img + tv + 4) == LOAD_DATA + toc);
    CHECK((size_t)thunk + 32 <= csize);
    if ((size_t)thunk + 32 <= csize) {
        uint32_t bl = code_word(&r->pef, thunk / 4 + 3);
        int32_t disp = (int32_t)(bl & 0x03FFFFFCu);
        if (disp & 0x02000000)
            disp -= 0x04000000;
        CHECK((int64_t)thunk + 12 + disp == (int64_t)func);
    }
    if (ch_rd32(want + tv) == ch_rd32(raw + tv)) { /* a TVect shared by two pointers is relocated once */
        ch_wr32(want + tv, ch_rd32(raw + tv) + LOAD_CODE);
        ch_wr32(want + tv + 4, ch_rd32(raw + tv + 4) + LOAD_DATA);
    }
}

/* Load the data section and compare every word with what it has to be: .data pointers, the exported
 * TVects, every internal TVect, the import slots, and nothing else changed. */
static void check_loaded_data(const run_result *r, const uint8_t *in, size_t in_len, const want_ptr *ptr, size_t nptr,
                              const char *const *exports, const uint32_t *export_func, size_t nexp)
{
    ch_pef p;
    ch_pef_open(r->pef.p, r->pef.len, 0, &p);
    size_t len = p.sec[1].total_len;
    const uint8_t *raw = r->pef.p + p.sec[1].container_off;
    uint8_t *img = (uint8_t *)ch_xmalloc(len), *want = (uint8_t *)ch_xmalloc(len);
    memcpy(img, raw, len);
    memcpy(want, raw, len);
    int applied = apply_relocs(&p, img, len);
    CHECK(applied == 0);
    uint32_t toc = (uint32_t)((in_len + 15) & ~(size_t)15);
    for (size_t i = 0; i < nptr; i++) {
        uint32_t v = ch_rd32(img + ptr[i].off);
        ch_wr32(want + ptr[i].off, ch_rd32(raw + ptr[i].off) + (ptr[i].is_func == 2 ? LOAD_CODE : LOAD_DATA));
        if (ptr[i].is_func == 2) {
            CHECK(ch_rd32(raw + ptr[i].off) == ptr[i].target);   /* unrelocated word = code offset */
            CHECK(v == LOAD_CODE + ptr[i].target);
        } else if (ptr[i].is_func)
            expect_tvect(r, raw, img, want, len, v, ptr[i].target, toc);
        else
            CHECK(v == LOAD_DATA + ptr[i].target);
    }
    for (size_t e = 0; e < nexp; e++) {
        uint32_t v = 0;
        CHECK(export_value(&r->pef, exports[e], &v));
        expect_tvect(r, raw, img, want, len, LOAD_DATA + v, export_func[e], toc);
    }
    for (uint32_t i = 0; i < p.n_imps; i++)
        ch_wr32(want + toc + 4 * i, LOAD_IMPORT + 16 * i);
    for (size_t o = 0; o + 4 <= len; o += 4)
        if (ch_rd32(img + o) != ch_rd32(want + o)) {
            fprintf(stderr, "FAIL %s: data+%#lx loads as %#010x, expected %#010x\n", g_case, (unsigned long)o,
                    (unsigned)ch_rd32(img + o), (unsigned)ch_rd32(want + o));
            failures++;
        }
    for (size_t o = 0; o + 4 <= in_len; o += 4) {      /* plain data is carried over unchanged */
        int is_ptr = 0;
        for (size_t i = 0; i < nptr; i++)
            is_ptr |= ptr[i].off == o;
        if (!is_ptr)
            CHECK(ch_rd32(raw + o) == ch_rd32(in + o));
    }
    free(img), free(want);
    ch_pef_close(&p);
}

/* Internal TVects that do not directly follow the exported ones. The import slot and the number of
 * exports set the distance to the 16-byte boundary where the internal ones start (8, 4, 12, 0 bytes). */
static void test_internal_tvects_apart_from_exported(void)
{
    /* Internal functions lie before, between and after the exported ones; each function is 8 bytes. */
    static const uint32_t words[10] = {0x38600000u, 0x4E800020u, 0x38600001u, 0x4E800020u, 0x38600002u,
                                       0x4E800020u, 0x38600003u, 0x4E800020u, 0x48000001u, 0x4E800020u};
    static const syn_sym syms[7] = {{"Early", 0, 8, 1, -1},  {"ExpA", 8, 8, 1, -1},       {"ExpB", 16, 8, 1, -1},
                                    {"Late", 24, 8, 1, -1},  {"ImportedFn", 0, 0, 0, -1}, {"", 0, 0, 1, 3},
                                    {"", 0, 0, 6, 3}};
    /* .data: two plain words, then a table: -> Late, -> plain, -> Early (by section symbol, as for a
     * static function), plain, -> ExpA, -> Late again, -> a word of .data */
    static uint8_t data[40];
    for (size_t i = 0; i < sizeof data; i += 4)
        ch_wr32(data + i, 0xCAFE0000u + (uint32_t)i);
    for (int o = 8; o < 40; o += 4)
        if (o != 20)
            ch_wr32(data + o, 0);
    ch_wr32(data + 12, 0x12345678u);
    static const syn_rel drel[5] = {{8, 4, R_PPC_ADDR32, 0},
                                    {16, 6, R_PPC_ADDR32, 0},
                                    {24, 2, R_PPC_ADDR32, 0},
                                    {28, 4, R_PPC_ADDR32, 0},
                                    {32, 7, R_PPC_ADDR32, 4}};
    static const want_ptr ptr[5] = {{8, 24, 1}, {16, 0, 1}, {24, 8, 1}, {28, 24, 1}, {32, 4, 0}};
    static const uint32_t export_func[2] = {8, 16};
    static const syn_rel trel[1] = {{32, 5, R_PPC_REL24, 0}};
    static const char *const exports[2] = {"ExpA", "ExpB"};
    static const struct { const char *name, *exports_json; int n_imp; size_t n_exp; } v[4] = {
        {"internal_tvects_gap_8", "[\"ExpA\"]", 0, 1}, {"internal_tvects_gap_4", "[\"ExpA\"]", 1, 1},
        {"internal_tvects_gap_12", "[\"ExpA\", \"ExpB\"]", 1, 2}, {"internal_tvects_gap_0", "[\"ExpA\", \"ExpB\"]", 0, 2}};
    syn_sec extra = {".data", data, sizeof data};
    for (int c = 0; c < 4; c++) {
        g_case = v[c].name;
        ch_buf elf;
        run_result r;
        build_elf(words, 10, syms, 7, trel, v[c].n_imp ? 1 : 0, &extra, 1, drel, 5, &elf);
        run_elf2pef(&elf, v[c].n_imp ? "{\"ImportedFn\": \"Kernel\"}" : "{}", v[c].exports_json, NULL, &r);
        CHECK(r.ok);
        if (r.ok)
            check_loaded_data(&r, data, sizeof data, ptr, 5, exports, export_func, v[c].n_exp);
        else
            fprintf(stderr, "%s", r.err);
        ch_buf_free(&elf);
        ch_buf_free(&r.pef);
    }
}

/* Two static functions of one name (ld -r of two objects): TVects are looked up by name, so the second
 * pointer would get the first function's TVect. The self-check must refuse that. */
static void test_same_named_static_functions_rejected(void)
{
    g_case = "same_named_static_functions_rejected";
    static const uint32_t words[6] = {0x38600000u, 0x4E800020u, 0x38600001u, 0x4E800020u, 0x38600002u, 0x4E800020u};
    static const syn_sym syms[4] = {{"Fn", 0, 8, 1, -1}, {"cb", 8, 8, 1, -1}, {"cb", 16, 8, 1, -1}, {"", 0, 0, 1, 3}};
    static const uint8_t data[8] = {0};
    static const syn_rel drel[2] = {{0, 4, R_PPC_ADDR32, 8}, {4, 4, R_PPC_ADDR32, 16}};
    syn_sec extra = {".data", data, sizeof data};
    ch_buf elf;
    run_result r;
    build_elf(words, 6, syms, 4, NULL, 0, &extra, 1, drel, 2, &elf);
    run_elf2pef(&elf, "{}", "[\"Fn\"]", NULL, &r);
    CHECK(!r.ok && strstr(r.err, "relocation self-check"));
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

/* Relocations against a section that is not the one laid out (two .data sections: the last one wins)
 * must not be applied to the wrong bytes in silence. */
static void test_relocation_of_dropped_section_rejected(void)
{
    g_case = "relocation_of_dropped_section_rejected";
    static const uint8_t data[8] = {0};
    static const syn_rel drel[1] = {{0, 1, R_PPC_ADDR32, 0}};
    const syn_sec extra[2] = {{".data", data, sizeof data}, {".data", data, sizeof data}};
    ch_buf elf;
    run_result r;
    build_elf(SYSV_NONLEAF, 8, NONLEAF_SYMS, 2, NONLEAF_REL, 1, extra, 2, drel, 1, &elf);
    run_elf2pef(&elf, "{\"ImportedFn\": \"Kernel\"}", "[\"Exported_Fn\"]", NULL, &r);
    CHECK(!r.ok && strstr(r.err, "relocation self-check"));
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}

/* "code_addresses": each function whose address code takes gets one TOC word with its code address. */
static void test_code_addresses(void)
{
    g_case = "code_addresses";
    static const uint32_t words[12] = {
        0x3D200000u, 0x39290000u,                  /* lis r9,G@ha   addi r9,r9,G@l */
        0x3D400000u, 0x386A0000u,                  /* lis r10,H@ha  addi r3,r10,H@l */
        0x3D600000u, 0x396B0000u,                  /* lis r11,G@ha  addi r11,r11,G@l */
        0x4E800020u, 0x60000000u,
        0x38600001u, 0x4E800020u,                  /* G at 32 */
        0x38600002u, 0x4E800020u};                 /* H at 40 */
    static const syn_sym syms[3] = {{"Fn", 0, 28, 1, -1}, {"G", 32, 8, 1, -1}, {"H", 40, 8, 1, -1}};
    static const syn_rel rel[6] = {{2, 2, R_PPC_ADDR16_HA, 0},  {6, 2, R_PPC_ADDR16_LO, 0},
                                   {10, 3, R_PPC_ADDR16_HA, 0}, {14, 3, R_PPC_ADDR16_LO, 0},
                                   {18, 2, R_PPC_ADDR16_HA, 0}, {22, 2, R_PPC_ADDR16_LO, 0}};
    ch_buf elf;
    run_result r;
    build_elf(words, 12, syms, 3, rel, 6, NULL, 0, NULL, 0, &elf);
    run_elf2pef(&elf, "{}", "[\"Fn\"]", "\"code_addresses\": true", &r);
    CHECK(r.ok);
    if (r.ok) {
        CHECK(code_word(&r.pef, 0) == 0x81220000u && code_word(&r.pef, 1) == 0x39290000u);
        CHECK(code_word(&r.pef, 2) == 0x81420004u && code_word(&r.pef, 3) == 0x386A0000u);
        CHECK(code_word(&r.pef, 4) == 0x81620000u && code_word(&r.pef, 5) == 0x396B0000u);
        ch_pef p;
        ch_pef_open(r.pef.p, r.pef.len, 0, &p);
        size_t len = p.sec[1].total_len;
        uint8_t *img = (uint8_t *)ch_xmalloc(len);
        memcpy(img, r.pef.p + p.sec[1].container_off, len);
        CHECK(apply_relocs(&p, img, len) == 0);
        CHECK(len >= 8 && ch_rd32(img) == LOAD_CODE + 32u && ch_rd32(img + 4) == LOAD_CODE + 40u);
        free(img);
        ch_pef_close(&p);
    }
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
    /* the lo of one function after the lis of another: refused */
    static const syn_rel crossed[4] = {{2, 2, R_PPC_ADDR16_HA, 0}, {6, 3, R_PPC_ADDR16_LO, 0},
                                       {10, 3, R_PPC_ADDR16_HA, 0}, {14, 2, R_PPC_ADDR16_LO, 0}};
    build_elf(words, 12, syms, 3, crossed, 4, NULL, 0, NULL, 0, &elf);
    run_elf2pef(&elf, "{}", "[\"Fn\"]", "\"code_addresses\": true", &r);
    CHECK(!r.ok && strstr(r.err, "has no 'lis' of the same function address"));
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
}


/* ------------------------------------------------------------------ "code_pointers" mode (2026-12-24)
 * Default: a function pointer in data is a transition vector (RelocBySectD TVect), the address of a
 * function in code is refused. "code_pointers": true: the pointer in data is the plain code address
 * (RelocBySectC word), the address in code (lis/addi) becomes addis/lwz of a one-word RelocBySectC
 * slot; "tvect_pointers" names the functions that keep TVects. */
#define CP_MAXF 8300
static char cp_names[CP_MAXF][12];

/* nf leaf functions "F0".."F<nf-1>" of 8 bytes (li r3,i ; blr), symbol index i+1 */
static void cp_functions(unsigned nf, uint32_t *words, syn_sym *syms)
{
    for (unsigned i = 0; i < nf; i++) {
        words[2 * i] = 0x38600000u | (i & 0x7FFFu);
        words[2 * i + 1] = 0x4E800020u;
        snprintf(cp_names[i], sizeof cp_names[i], "F%u", i);
        syms[i].name = cp_names[i];
        syms[i].value = 8 * i;
        syms[i].size = 8;
        syms[i].shndx = 1;
        syms[i].type = -1;
    }
}

/* How many words the loader relocates by code (0x4000) and by data (0x4200) section base. */
static void count_relocated(const run_result *r, unsigned long *by_code, unsigned long *by_data)
{
    ch_pef p;
    ch_pef_open(r->pef.p, r->pef.len, 0, &p);
    *by_code = *by_data = 0;
    uint32_t n_sec = ch_pef_u32(&p, p.lo + 32), instr = ch_pef_u32(&p, p.lo + 36);
    size_t hdr = p.lo + CH_PEF_LOADER_HEADER_SIZE + 24 * (size_t)p.n_libs + 4 * (size_t)p.n_imps;
    for (uint32_t h = 0; h < n_sec; h++) {
        uint32_t count = ch_pef_u32(&p, hdr + 12 * (size_t)h + 4), first = ch_pef_u32(&p, hdr + 12 * (size_t)h + 8);
        const uint8_t *w = p.data + p.lo + instr + first;
        for (uint32_t i = 0; i < count; i++) {
            uint16_t op = ch_rd16(w + 2 * (size_t)i);
            if ((op & 0xFC00u) == 0xA000u) {
                i++;
                continue;
            }
            if ((op & 0xFE00u) == 0x4000u)
                *by_code += (op & 0x1FFu) + 1u;
            else if ((op & 0xFE00u) == 0x4200u)
                *by_data += (op & 0x1FFu) + 1u;
        }
    }
    ch_pef_close(&p);
}

/* nptr pointers in <target> (".data" or ".rodata") to F(i % nf) (symbol index 1 + i % nf), or to the
 * .text section symbol with the function offset as addend when via_section. F0 is exported. Returns
 * the run result; ptr[] gets the expectation (plain_mask: pointers to functions other than F0 are
 * plain code addresses unless listed in tv_list). */
typedef struct {
    unsigned nptr, nf;
    const char *target;    /* where the pointers are */
    int via_section;       /* relocation against the .text section symbol + addend */
    int code_mode;         /* "code_pointers": true */
    const char *tv_json;   /* "tvect_pointers" value or NULL */
    unsigned tv_mask;      /* bit i: function Fi is in tvect_pointers */
} cp_case;

static void cp_run(const cp_case *c)
{
    enum { PLAIN_WORDS = 2 };
    uint32_t *words = (uint32_t *)ch_xmalloc(8 * c->nf);
    syn_sym *syms = (syn_sym *)ch_xmalloc(sizeof(syn_sym) * (c->nf + 1));
    cp_functions(c->nf, words, syms);
    syms[c->nf] = (syn_sym){"", 0, 0, 1, 3}; /* .text section symbol */
    size_t dlen = 4 * (c->nptr + PLAIN_WORDS);
    uint8_t *data = (uint8_t *)ch_xmalloc(dlen);
    syn_rel *drel = (syn_rel *)ch_xmalloc(sizeof(syn_rel) * (c->nptr + 1));
    want_ptr *ptr = (want_ptr *)ch_xmalloc(sizeof(want_ptr) * (c->nptr + 1));
    ch_wr32(data, 0xCAFE0000u);
    ch_wr32(data + 4, 0xCAFE0001u);
    unsigned nplain = 0, ntv_ptr = 0;
    for (unsigned i = 0; i < c->nptr; i++) {
        unsigned f = i % c->nf;
        uint32_t off = 4 * (i + PLAIN_WORDS);
        ch_wr32(data + off, 0);
        drel[i].off = off;
        drel[i].sym = c->via_section ? c->nf + 1 : 1 + f;
        drel[i].type = R_PPC_ADDR32;
        drel[i].addend = c->via_section ? (int32_t)(8 * f) : 0;
        int plain = c->code_mode && f != 0 && !(c->tv_mask >> f & 1u);
        ptr[i].off = off;
        ptr[i].target = 8 * f;
        ptr[i].is_func = plain ? 2 : 1;
        nplain += plain;
        ntv_ptr += !plain;
    }
    /* the section the relocations apply to: the other one is plain data in front of or behind it */
    static const uint8_t other[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    int rodata = strcmp(c->target, ".rodata") == 0;
    syn_sec extra[2] = {{c->target, data, dlen}, {rodata ? ".data" : ".rodata", other, sizeof other}};
    g_rela_target = c->target;
    ch_buf elf;
    run_result r;
    build_elf(words, 2 * c->nf, syms, c->nf + 1, NULL, 0, extra, rodata ? 2 : 1, drel, c->nptr, &elf);
    g_rela_target = ".data";
    char json[512] = "";
    if (c->code_mode)
        strcpy(json, "\"code_pointers\": true");
    if (c->tv_json)
        snprintf(json + strlen(json), sizeof json - strlen(json), "%s\"tvect_pointers\": %s", json[0] ? ", " : "", c->tv_json);
    run_elf2pef(&elf, "{}", "[\"F0\"]", json[0] ? json : NULL, &r);
    CHECK(r.ok);
    if (r.ok) {
        unsigned long by_code, by_data;
        count_relocated(&r, &by_code, &by_data);
        /* distinct functions with a TVect: F0 (exported) and every pointed-to non-plain function */
        unsigned long ntv = 0;
        for (unsigned f = 0; f < c->nf && f < c->nptr; f++)
            ntv += !(c->code_mode && f != 0 && !(c->tv_mask >> f & 1u)) ;
        CHECK(by_code == nplain + ntv);
        CHECK(by_data == ntv_ptr + ntv);
        if (!rodata) {
            static const char *const exports[1] = {"F0"};
            static const uint32_t export_func[1] = {0};
            /* check_loaded_data expects the pointers where .data starts at offset 0: here .data is first */
            check_loaded_data(&r, data, dlen, ptr, c->nptr, exports, export_func, 1);
        } else {
            /* .rodata first, then the 8 bytes of .data: every pointer word of .rodata, nothing else */
            ch_pef p;
            ch_pef_open(r.pef.p, r.pef.len, 0, &p);
            size_t len = p.sec[1].total_len;
            uint8_t *img = (uint8_t *)ch_xmalloc(len);
            memcpy(img, r.pef.p + p.sec[1].container_off, len);
            CHECK(apply_relocs(&p, img, len) == 0);
            CHECK(memcmp(img + dlen, other, sizeof other) == 0);   /* .data behind .rodata: untouched */
            for (unsigned i = 0; i < c->nptr; i++) {
                uint32_t v = ch_rd32(img + ptr[i].off);
                if (ptr[i].is_func == 2)
                    CHECK(v == LOAD_CODE + ptr[i].target);
                else
                    CHECK(v >= LOAD_DATA && v < LOAD_DATA + len);
            }
            free(img);
            ch_pef_close(&p);
        }
    } else
        fprintf(stderr, "%s", r.err);
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
    free(words), free(syms), free(data), free(drel), free(ptr);
}

static void test_codeptr_default_gives_tvects(void)
{
    g_case = "codeptr_default_gives_tvects";
    cp_case c = {5, 4, ".data", 0, 0, NULL, 0};
    cp_run(&c);
    c.via_section = 1;
    cp_run(&c);
}

static void test_codeptr_data_pointers_plain(void)
{
    static const unsigned counts[] = {1, 2, 3, 127, 128, 129, 256, 4096};
    static char names[8][40];
    for (size_t k = 0; k < sizeof counts / sizeof counts[0]; k++) {
        snprintf(names[k], sizeof names[k], "codeptr_data_pointers_plain_%u", counts[k]);
        g_case = names[k];
        cp_case c = {counts[k], 5, ".data", 0, 1, NULL, 0};
        cp_run(&c);
        g_case = names[k];
        c.via_section = 1;                  /* section symbol + addend reaches the same functions */
        c.nf = 3;
        cp_run(&c);
    }
}

static void test_codeptr_tvect_pointers_keep_tvects(void)
{
    g_case = "codeptr_tvect_pointers_keep_tvects";
    cp_case c = {9, 5, ".data", 0, 1, "[\"F1\", \"F3\"]", (1u << 1) | (1u << 3)};
    cp_run(&c);
    g_case = "codeptr_tvect_pointers_empty_list";
    cp_case e = {9, 5, ".data", 0, 1, "[]", 0};
    cp_run(&e);
    g_case = "codeptr_tvect_pointers_all_listed";
    cp_case a = {9, 5, ".data", 0, 1, "[\"F1\", \"F2\", \"F3\", \"F4\"]", 0x1Eu};
    cp_run(&a);
    g_case = "codeptr_tvect_pointers_exported_name_listed";   /* F0 is exported: always a TVect, listing it is harmless */
    cp_case x = {9, 5, ".data", 0, 1, "[\"F0\"]", 1u};
    cp_run(&x);
}

static void test_codeptr_rodata_and_data(void)
{
    g_case = "codeptr_rodata_pointers";
    cp_case c = {70, 4, ".rodata", 0, 1, NULL, 0};
    cp_run(&c);
    g_case = "codeptr_rodata_pointers_default";
    c.code_mode = 0;
    cp_run(&c);
    g_case = "codeptr_rodata_pointers_tvect_listed";
    cp_case t = {70, 4, ".rodata", 1, 1, "[\"F2\"]", 1u << 2};
    cp_run(&t);
}

/* Errors and the refused inputs */
static void test_codeptr_errors(void)
{
    uint32_t words[12];
    syn_sym syms[3];
    cp_functions(3, words, syms);
    static const uint8_t data[8] = {0};
    syn_sec extra = {".data", data, sizeof data};
    ch_buf elf;
    run_result r;
    /* a pointer to the middle of a function */
    g_case = "codeptr_pointer_into_function_rejected";
    static const syn_rel mid[1] = {{0, 2, R_PPC_ADDR32, 4}};
    build_elf(words, 6, syms, 3, NULL, 0, &extra, 1, mid, 1, &elf);
    run_elf2pef(&elf, "{}", "[\"F0\"]", "\"code_pointers\": true", &r);
    CHECK(!r.ok && strstr(r.err, "not the start of a function"));
    ch_buf_free(&elf), ch_buf_free(&r.pef);
    /* the same input in the default mode: the same refusal as before the mode existed */
    g_case = "codeptr_pointer_into_function_default_rejected";
    build_elf(words, 6, syms, 3, NULL, 0, &extra, 1, mid, 1, &elf);
    run_elf2pef(&elf, "{}", "[\"F0\"]", NULL, &r);
    CHECK(!r.ok && strstr(r.err, "not the start of a function"));
    ch_buf_free(&elf), ch_buf_free(&r.pef);
    /* a function address in code: refused without the key (old message), also with "code_pointers": false */
    static const uint32_t cw[4] = {0x3C600000u, 0x38630000u, 0x4E800020u, 0x60000000u};
    static const syn_sym csyms[2] = {{"Fn", 0, 16, 1, -1}, {"Tgt", 16, 0, 1, -1}};
    static const syn_rel crel[2] = {{2, 1, R_PPC_ADDR16_HA, 0}, {6, 1, R_PPC_ADDR16_LO, 0}};
    for (int v = 0; v < 2; v++) {
        g_case = v ? "codeptr_false_keeps_old_error" : "codeptr_absent_keeps_old_error";
        build_elf(cw, 4, csyms, 1, crel, 2, NULL, 0, NULL, 0, &elf);
        run_elf2pef(&elf, "{}", "[\"Fn\"]", v ? "\"code_pointers\": false" : NULL, &r);
        CHECK(!r.ok && strstr(r.err, "Unsupported .text relocation type 6 against Fn"));
        ch_buf_free(&elf), ch_buf_free(&r.pef);
    }
    /* "code_pointers": the low half is not an addi */
    g_case = "codeptr_low_half_not_addi_rejected";
    static const uint32_t lw[4] = {0x3C600000u, 0x80630000u, 0x4E800020u, 0x60000000u};
    build_elf(lw, 4, csyms, 1, crel, 2, NULL, 0, NULL, 0, &elf);
    run_elf2pef(&elf, "{}", "[\"Fn\"]", "\"code_pointers\": true", &r);
    CHECK(!r.ok && strstr(r.err, "only lis/addi pairs"));
    ch_buf_free(&elf), ch_buf_free(&r.pef);
    /* the high half is not a lis */
    g_case = "codeptr_high_half_not_lis_rejected";
    static const uint32_t hw[4] = {0x3C640000u, 0x38630000u, 0x4E800020u, 0x60000000u};
    build_elf(hw, 4, csyms, 1, crel, 2, NULL, 0, NULL, 0, &elf);
    run_elf2pef(&elf, "{}", "[\"Fn\"]", "\"code_pointers\": true", &r);
    CHECK(!r.ok && strstr(r.err, "is not 'lis'"));
    ch_buf_free(&elf), ch_buf_free(&r.pef);
    /* the address is not that of a function (offset 8 of Fn, no symbol there) */
    g_case = "codeptr_code_address_not_function_rejected";
    static const syn_rel badrel[2] = {{2, 1, R_PPC_ADDR16_HA, 8}, {6, 1, R_PPC_ADDR16_LO, 8}};
    build_elf(cw, 4, csyms, 1, badrel, 2, NULL, 0, NULL, 0, &elf);
    run_elf2pef(&elf, "{}", "[\"Fn\"]", "\"code_pointers\": true", &r);
    CHECK(!r.ok && strstr(r.err, "is not the start of a function"));
    ch_buf_free(&elf), ch_buf_free(&r.pef);
}

static void test_codeptr_bad_keys(void)
{
    uint32_t words[6];
    syn_sym syms[3];
    cp_functions(3, words, syms);
    static const uint8_t data[8] = {0};
    syn_sec extra = {".data", data, sizeof data};
    static const syn_rel drel[1] = {{0, 2, R_PPC_ADDR32, 0}};
    static const struct { const char *name, *json; const char *err; } bad[] = {
        {"codeptr_key_not_bool", "\"code_pointers\": \"yes\"", "must be true or false"},
        {"codeptr_key_number", "\"code_pointers\": 1", "must be true or false"},
        {"codeptr_tvect_not_list", "\"code_pointers\": true, \"tvect_pointers\": \"F1\"", "must be a list"},
        {"codeptr_tvect_item_not_string", "\"code_pointers\": true, \"tvect_pointers\": [\"F1\", 7]", "must be a list"},
        {"codeptr_tvect_without_mode", "\"tvect_pointers\": [\"F1\"]", "has no effect without"},
        {"codeptr_tvect_without_mode_false", "\"code_pointers\": false, \"tvect_pointers\": [\"F1\"]", "has no effect without"},
        {"codeptr_tvect_unknown_name", "\"code_pointers\": true, \"tvect_pointers\": [\"F1\", \"Nope\"]",
         "'Nope' is not a function defined"},
        {"codeptr_tvect_data_symbol_name", "\"code_pointers\": true, \"tvect_pointers\": [\"\"]", "'' is not a function defined"}};
    for (size_t k = 0; k < sizeof bad / sizeof bad[0]; k++) {
        g_case = bad[k].name;
        ch_buf elf;
        run_result r;
        build_elf(words, 6, syms, 3, NULL, 0, &extra, 1, drel, 1, &elf);
        run_elf2pef(&elf, "{}", "[\"F0\"]", bad[k].json, &r);
        CHECK(!r.ok && strstr(r.err, bad[k].err));
        ch_buf_free(&elf), ch_buf_free(&r.pef);
    }
    /* harmless spellings: false, an empty list without the mode, an empty list with it */
    static const char *const good[] = {"\"code_pointers\": false", "\"tvect_pointers\": []",
                                       "\"code_pointers\": true, \"tvect_pointers\": []", "\"code_pointers\": false, \"tvect_pointers\": []"};
    for (size_t k = 0; k < sizeof good / sizeof good[0]; k++) {
        g_case = "codeptr_harmless_keys";
        ch_buf elf;
        run_result r;
        build_elf(words, 6, syms, 3, NULL, 0, &extra, 1, drel, 1, &elf);
        run_elf2pef(&elf, "{}", "[\"F0\"]", good[k], &r);
        CHECK(r.ok);
        if (!r.ok)
            fprintf(stderr, "%s", r.err);
        ch_buf_free(&elf), ch_buf_free(&r.pef);
    }
}

/* Addresses taken in code: function Fi loads the address of F(i+1 mod nf) (lis/addi against symbol
 * F(i+1), 4 words per function). Decodes every rewritten pair, finds the slot it loads from, and
 * checks the slot word loads as the plain code address. nf = 8300 pushes the slots beyond 32 KiB from
 * the TOC base, so both the ori (high half 0) and the addis form occur. */
static void cp_in_code(unsigned nf, int shared_target)
{
    uint32_t *words = (uint32_t *)ch_xmalloc(16 * (size_t)nf);
    syn_sym *syms = (syn_sym *)ch_xmalloc(sizeof(syn_sym) * nf);
    syn_rel *rel = (syn_rel *)ch_xmalloc(sizeof(syn_rel) * 2 * nf);
    for (unsigned i = 0; i < nf; i++) {
        snprintf(cp_names[i], sizeof cp_names[i], "F%u", i);
        syms[i] = (syn_sym){cp_names[i], 16 * i, 16, 1, -1};
        unsigned t = shared_target ? 0 : (i + 1) % nf;       /* shared: everybody takes F0's address */
        uint32_t rd = 3 + (i % 5);                            /* destination register varies */
        words[4 * i] = (15u << 26) | (rd << 21);                         /* lis rd,0 */
        words[4 * i + 1] = (14u << 26) | (rd << 21) | (rd << 16);        /* addi rd,rd,0 */
        words[4 * i + 2] = 0x4E800020u;
        words[4 * i + 3] = 0x60000000u;
        rel[2 * i] = (syn_rel){16 * i + 2, t + 1, R_PPC_ADDR16_HA, 0};
        rel[2 * i + 1] = (syn_rel){16 * i + 6, t + 1, R_PPC_ADDR16_LO, 0};
    }
    uint8_t data[16];
    memset(data, 0x5A, sizeof data);
    syn_sec extra = {".data", data, sizeof data};
    ch_buf elf;
    run_result r;
    build_elf(words, 4 * nf, syms, nf, rel, 2 * nf, &extra, 1, NULL, 0, &elf);
    run_elf2pef(&elf, "{}", "[\"F0\"]", "\"code_pointers\": true", &r);
    CHECK(r.ok);
    if (!r.ok) {
        fprintf(stderr, "%s", r.err);
    } else {
        ch_pef p;
        ch_pef_open(r.pef.p, r.pef.len, 0, &p);
        size_t len = p.sec[1].total_len;
        ch_pef_close(&p);
        uint32_t toc = (uint32_t)((sizeof data + 15) & ~(size_t)15);
        want_ptr *ptr = (want_ptr *)ch_xmalloc(sizeof(want_ptr) * nf);
        size_t nslot = 0, nhi = 0, nori = 0;
        for (unsigned i = 0; i < nf; i++) {
            uint32_t hi = code_word(&r.pef, 4 * (size_t)i), lo = code_word(&r.pef, 4 * (size_t)i + 1);
            uint32_t rd = 3 + (i % 5), t = shared_target ? 0 : (i + 1) % nf;
            CHECK((lo >> 26) == 32 && ((lo >> 21) & 31u) == rd && ((lo >> 16) & 31u) == rd);   /* lwz rd,lo(rd) */
            int32_t lo16 = (int16_t)(lo & 0xFFFFu), hi16;
            if ((hi >> 26) == 15) {                                    /* addis rd,r2,ha */
                CHECK(((hi >> 21) & 31u) == rd && ((hi >> 16) & 31u) == 2u);
                hi16 = (int16_t)(hi & 0xFFFFu);
                CHECK(hi16 != 0);
                nhi++;
            } else {                                                   /* ori rd,r2,0 : high half 0 */
                CHECK(hi == (0x60400000u | (rd << 16)));
                hi16 = 0;
                nori++;
            }
            int64_t slot = (int64_t)toc + ((int64_t)hi16 * 65536 + lo16);
            CHECK(slot >= 0 && (size_t)slot + 4 <= len && slot % 4 == 0);   /* inside the data section, word aligned */
            if (slot < 0 || (size_t)slot + 4 > len)
                continue;
            ptr[nslot].off = (uint32_t)slot;
            ptr[nslot].target = 16 * t;
            ptr[nslot].is_func = 2;
            /* functions that take the same address share one slot */
            int dup = 0;
            for (size_t k = 0; k < nslot && !dup; k++)
                dup = ptr[k].off == (uint32_t)slot;
            if (dup)
                CHECK(ptr[nslot].target == 16 * t);
            else
                nslot++;
        }
        CHECK(nslot == (shared_target ? 1u : nf));
        if (!shared_target && nf > 8192)
            CHECK(nhi > 0 && nori > 0);
        static const char *const exports[1] = {"F0"};
        static const uint32_t export_func[1] = {0};
        check_loaded_data(&r, data, sizeof data, ptr, nslot, exports, export_func, 1);
        unsigned long by_code, by_data;
        count_relocated(&r, &by_code, &by_data);
        CHECK(by_code == nslot + 1 && by_data == 1);               /* the slots + F0's TVect: code word and TOC word */
        free(ptr);
    }
    ch_buf_free(&elf);
    ch_buf_free(&r.pef);
    free(words), free(syms), free(rel);
}

static void test_codeptr_address_in_code(void)
{
    g_case = "codeptr_address_in_code_few";
    cp_in_code(6, 0);
    g_case = "codeptr_address_in_code_shared_slot";
    cp_in_code(6, 1);
    g_case = "codeptr_address_in_code_beyond_32k";
    cp_in_code(8300, 0);
}


int main(int argc, char **argv)
{
    ch_set_progname("test_elf2pef_synthetic");
    if (argc != 3) {
        fprintf(stderr, "usage: test_elf2pef_synthetic <elf2pef> <scratch dir>\n");
        return 2;
    }
    g_tool = argv[1];
    g_dir = argv[2];
    if (ch_mkdirs(g_dir) != 0)
        ch_die("cannot create %s", g_dir);
    void (*const cases[])(void) = {
        test_body_unmodified_and_tvect_uses_thunk, test_stack_argument_forwarding_stub,
        test_toc_relative_data_beyond_32k,         test_data_import,
        test_function_pointer_in_data_gets_internal_tvect, test_static_function_pointer_via_section_symbol,
        test_unmapped_import_rejected,             test_function_address_in_code_rejected,
        test_unknown_alloc_section_rejected,       test_stack_passed_arguments_rejected_for_cfm_entry,
        test_entry_point_gets_thunk,               test_reexports,
        test_reexport_conflicts_rejected,          test_import_runs_split_at_512,
        test_internal_tvects_apart_from_exported,  test_same_named_static_functions_rejected,
        test_relocation_of_dropped_section_rejected, test_import_names,
        test_import_names_unknown_symbol_rejected,
        test_code_addresses,
        test_codeptr_default_gives_tvects,         test_codeptr_data_pointers_plain,
        test_codeptr_tvect_pointers_keep_tvects,   test_codeptr_rodata_and_data,
        test_codeptr_errors,                       test_codeptr_bad_keys,
        test_codeptr_address_in_code};
    size_t n = sizeof cases / sizeof cases[0];
    for (size_t i = 0; i < n; i++)
        cases[i]();
    if (failures) {
        fprintf(stderr, "test_elf2pef_synthetic: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_elf2pef_synthetic: %lu cases passed\n", (unsigned long)n);
    return 0;
}
