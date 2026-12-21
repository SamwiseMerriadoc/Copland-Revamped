/*
 * test_pef_reexport.c — ch_pef_add_reexport / ch_pef_loader_only_rebuild on synthetic loader-only
 * PEFs (Rule 17: no D11E4 asset). Default run: the positive checks. `--child <case>` runs one
 * refusal; CTest matches the ch_die message (PASS_REGULAR_EXPRESSION).
 *   - an unchanged rebuild is byte-identical to the input;
 *   - after the helper every old export is found through the REBUILT hash table (walked here with
 *     its own chain lookup) with the same class, section and value, the new name is found with
 *     section -3 and value = the old import count, counts are +1, the section header sizes follow,
 *     and the container stays 16-byte aligned;
 *   - an existing library entry's name string and version words are reused; a new name is appended;
 *   - refusals: duplicate export, relocations, exports not in slot-grouped order, non-ASCII name.
 */
#include "lo_pef_fixture.h"

typedef struct {
    uint32_t cls, value;
    int section;
    int found;
} lookup;

/* Hash-chain lookup of name in a loader-only container, using only the file bytes. */
static lookup find_export(const uint8_t *pef, const char *name)
{
    lookup r = { 0, 0, 0, 0 };
    const uint8_t *ld = pef + fx_get32(pef + 40 + 20);
    uint32_t nl = fx_get32(ld + 24), ni = fx_get32(ld + 28), stroff = fx_get32(ld + 40);
    uint32_t hashoff = fx_get32(ld + 44), pow = fx_get32(ld + 48), nexp = fx_get32(ld + 52);
    uint32_t key = ch_pef_hash_word((const uint8_t *)name, strlen(name));
    uint32_t sl = fx_get32(ld + hashoff + 4 * (size_t)ch_pef_hash_index(key, pow));
    uint32_t cnt = sl >> 18, first = sl & 0x3FFFFu, i;
    const uint8_t *keys = ld + hashoff + 4 * ((size_t)1 << pow);
    const uint8_t *syms = keys + 4 * (size_t)nexp;
    (void)nl; (void)ni;
    for (i = first; i < first + cnt; i++) {
        const uint8_t *sy = syms + 10 * (size_t)i;
        if (fx_get32(keys + 4 * (size_t)i) != key)
            continue;
        if (strcmp((const char *)(ld + stroff + (fx_get32(sy) & 0xFFFFFFu)), name) != 0)
            continue;
        r.found = 1;
        r.cls = sy[0];
        r.value = fx_get32(sy + 4);
        r.section = (int)(int16_t)fx_get16(sy + 8);
        return r;
    }
    return r;
}

static int g_fail;
#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL line %d: ", __LINE__); fprintf(stderr, __VA_ARGS__); \
                                       fputc('\n', stderr); g_fail = 1; } } while (0)

static const fx_lib libs3[3] = { { "Alpha", 20, 0, 0 }, { "Gestalt", 4, 0x11, 0x22 }, { "Zeta", 16, 0, 0 } };

static void check_added(const ch_buf *in, const ch_buf *out, unsigned ne, const char *lib, const char *sym,
                        int lib_reused, uint32_t v0, uint32_t v1)
{
    const uint8_t *li = in->p + fx_get32(in->p + 40 + 20), *lo = out->p + fx_get32(out->p + 40 + 20);
    unsigned i, nl = (unsigned)fx_get32(li + 24), ni = (unsigned)fx_get32(li + 28);
    const uint8_t *last;
    lookup r;
    char nm[32];

    CHECK(out->len % 16 == 0, "output not 16-aligned (%lu)", (unsigned long)out->len);
    CHECK(fx_get32(lo + 24) == nl + 1 && fx_get32(lo + 28) == ni + 1 && fx_get32(lo + 52) == ne + 1,
          "counts %u/%u/%u", (unsigned)fx_get32(lo + 24), (unsigned)fx_get32(lo + 28),
          (unsigned)fx_get32(lo + 52));
    CHECK(fx_get32(lo + 32) == 0 && fx_get32(lo + 48) == fx_get32(li + 48), "reloc count or hash power changed");
    CHECK(fx_get32(out->p + 40 + 8) == fx_get32(out->p + 40 + 16) &&
          fx_get32(out->p + 40 + 12) == fx_get32(out->p + 40 + 16), "section sizes differ");
    CHECK(fx_get32(out->p + 40 + 16) + 68 <= out->len && out->len - (fx_get32(out->p + 40 + 16) + 68) < 16,
          "loader length does not match the container");
    last = lo + 56 + 24 * (size_t)nl;
    CHECK(strcmp((const char *)(lo + fx_get32(lo + 40) + fx_get32(last)), lib) == 0, "new library name wrong");
    CHECK(fx_get32(last + 4) == v0 && fx_get32(last + 8) == v1, "versions %x/%x", (unsigned)fx_get32(last + 4),
          (unsigned)fx_get32(last + 8));
    CHECK(fx_get32(last + 12) == 1 && fx_get32(last + 16) == ni && last[20] == 0, "new library entry fields");
    if (lib_reused)
        CHECK(fx_get32(last) == fx_get32(li + 56 + 24 * 1), "existing name string not reused");
    CHECK(strcmp((const char *)(lo + fx_get32(lo + 40) + (fx_get32(lo + 56 + 24 * (size_t)(nl + 1) + 4 * (size_t)ni) & 0xFFFFFFu)), sym) == 0,
          "new imported symbol name wrong");
    CHECK((fx_get32(lo + 56 + 24 * (size_t)(nl + 1) + 4 * (size_t)ni) >> 24) == 2, "new import class");
    for (i = 0; i < ne; i++) {
        lookup a, b;
        snprintf(nm, sizeof nm, "exp%u", i);
        a = find_export(in->p, nm);
        b = find_export(out->p, nm);
        CHECK(a.found && b.found && a.cls == b.cls && a.value == b.value && a.section == b.section,
              "old export %s changed or lost", nm);
    }
    r = find_export(out->p, sym);
    CHECK(r.found && r.cls == 2 && r.section == -3 && r.value == ni, "new export: found %d cls %u sec %d val %u",
          r.found, (unsigned)r.cls, r.section, (unsigned)r.value);
}

static void run_positive(void)
{
    unsigned pows[3] = { 2, 3, 5 }, k;
    for (k = 0; k < 3; k++) {
        ch_buf in, ctl, out;
        fx_build(&in, libs3, 3, 60, pows[k], NULL, 0, 6);
        /* container padded to 16 as in D11E4: 68 + loader + 6 pad */
        while (in.len % 16)
            ch_buf_u8(&in, 0);
        ch_pef_loader_only_rebuild(in.p, in.len, &ctl);
        CHECK(ctl.len == in.len && memcmp(ctl.p, in.p, in.len) == 0, "unchanged rebuild differs (pow %u)", pows[k]);
        ch_pef_add_reexport(in.p, in.len, "Gestalt", "NewGestaltValue", CH_PEF_TVECT_SYMBOL, &out);
        check_added(&in, &out, 60, "Gestalt", "NewGestaltValue", 1, 0x11, 0x22);
        ch_buf_free(&out);
        ch_pef_add_reexport(in.p, in.len, "TextEdit", "TEGetHiliteRgn", CH_PEF_TVECT_SYMBOL, &out);
        check_added(&in, &out, 60, "TextEdit", "TEGetHiliteRgn", 0, 0, 0);
        { /* a second helper call on the result also works (the output is itself slot-grouped) */
            ch_buf out2;
            ch_pef_add_reexport(out.p, out.len, "Zeta", "Another", CH_PEF_TVECT_SYMBOL, &out2);
            CHECK(find_export(out2.p, "TEGetHiliteRgn").found && find_export(out2.p, "Another").found,
                  "chained add lost a name");
            ch_buf_free(&out2);
        }
        ch_buf_free(&out);
        ch_buf_free(&ctl);
        /* D11E4's InterfaceLib/DragLib loaders carry total/unpacked length 0 (only the packed length
         * is set): the unchanged rebuild keeps that and the add keeps it, updating only the packed one */
        memset(in.p + 40 + 8, 0, 8);
        ch_pef_loader_only_rebuild(in.p, in.len, &ctl);
        CHECK(ctl.len == in.len && memcmp(ctl.p, in.p, in.len) == 0, "zero-total rebuild differs (pow %u)", pows[k]);
        ch_pef_add_reexport(in.p, in.len, "Gestalt", "NewGestaltValue", CH_PEF_TVECT_SYMBOL, &out);
        CHECK(fx_get32(out.p + 48) == 0 && fx_get32(out.p + 52) == 0, "zero total/unpacked not kept");
        CHECK(fx_get32(out.p + 56) > fx_get32(in.p + 56), "packed length not grown");
        ch_buf_free(&out);
        ch_buf_free(&ctl);
        ch_buf_free(&in);
    }
}

static void child_dup(void)
{
    ch_buf in, out;
    fx_build(&in, libs3, 3, 10, 3, NULL, 0, 6);
    while (in.len % 16)
        ch_buf_u8(&in, 0);
    ch_pef_add_reexport(in.p, in.len, "Gestalt", "exp3", CH_PEF_TVECT_SYMBOL, &out);
}

static void child_relocs(void)
{
    ch_buf in, out;
    fx_build(&in, libs3, 3, 10, 3, NULL, 1, 6);
    while (in.len % 16)
        ch_buf_u8(&in, 0);
    ch_pef_add_reexport(in.p, in.len, "Gestalt", "New", CH_PEF_TVECT_SYMBOL, &out);
}

/* two exports of one chain swapped: the table is valid for a loader but not slot-grouped as the
 * rebuild lays it, so the helper must refuse instead of silently re-ordering. */
static void child_unordered(void)
{
    ch_buf in, out;
    uint8_t *ld, *keys, t[4];
    uint32_t hashoff, pow, nexp, i;
    fx_build(&in, libs3, 3, 12, 2, NULL, 0, 6);
    while (in.len % 16)
        ch_buf_u8(&in, 0);
    ld = in.p + 68;
    hashoff = fx_get32(ld + 44);
    pow = fx_get32(ld + 48);
    nexp = fx_get32(ld + 52);
    keys = ld + hashoff + 4 * ((size_t)1 << pow);
    for (i = 0; i + 1 < nexp; i++) {
        uint8_t *s1 = keys + 4 * (size_t)nexp + 10 * (size_t)i;
        if (ch_pef_hash_index(fx_get32(keys + 4 * (size_t)i), pow) !=
            ch_pef_hash_index(fx_get32(keys + 4 * (size_t)i + 4), pow)) {
            uint8_t tmp[10];
            memcpy(t, keys + 4 * (size_t)i, 4); /* swap keys i, i+1 and their symbols */
            memcpy(keys + 4 * (size_t)i, keys + 4 * (size_t)i + 4, 4);
            memcpy(keys + 4 * (size_t)i + 4, t, 4);
            memcpy(tmp, s1, 10);
            memcpy(s1, s1 + 10, 10);
            memcpy(s1 + 10, tmp, 10);
            break;
        }
    }
    ch_pef_add_reexport(in.p, in.len, "Gestalt", "New", CH_PEF_TVECT_SYMBOL, &out);
}

static void child_nonascii(void)
{
    ch_buf in, out;
    fx_build(&in, libs3, 3, 10, 3, NULL, 0, 6);
    while (in.len % 16)
        ch_buf_u8(&in, 0);
    ch_pef_add_reexport(in.p, in.len, "Gestalt", "N\xC3\xA9w", CH_PEF_TVECT_SYMBOL, &out);
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--child") == 0) {
        if (strcmp(argv[2], "dup") == 0) child_dup();
        else if (strcmp(argv[2], "relocs") == 0) child_relocs();
        else if (strcmp(argv[2], "unordered") == 0) child_unordered();
        else if (strcmp(argv[2], "nonascii") == 0) child_nonascii();
        else { fprintf(stderr, "unknown case\n"); return 2; }
        fprintf(stderr, "case returned without ch_die\n");
        return 0;
    }
    run_positive();
    if (g_fail)
        return 1;
    puts("test_pef_reexport: OK");
    return 0;
}
