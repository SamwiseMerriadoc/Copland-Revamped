/*
 * pef_linkage.c — libcoplandhost: the imports and exports of a PEF fragment someone else built, read
 * without trusting it (WSS step 0c, link closure; ADR-0012; 2026-12-20).
 *
 * ch_pef_open() dies on malformed input, which suits the patchers (they only read goldens); WS-L reads
 * hundreds of fragments and every corpus program, so one bad container must be reported and skipped,
 * not end the run. Layout (Inside Macintosh: Mac OS Runtime Architectures, ch. 8):
 *   container header 40 bytes ('Joy!' 'peff' 'pwpc', section count at 32), section headers of 28 bytes
 *   (container offset at 20, length at 16, kind at 24; kind 4 = loader);
 *   loader header 56 bytes: library count (24), import count (28), string offset (40), hash offset (44),
 *   hash power (48), export count (52); libraries of 24 bytes from 56 (name offset, oldImpVersion,
 *   currentVersion, count, first, options); imports of 4 bytes (class byte, 24-bit name offset); the
 *   export hash table (2^power words), the key table (n_exp words: name length in the top 16 bits)
 *   and the symbol table (n_exp x 10 bytes: class + 24-bit name offset, value, section).
 */
#include "coplandhost/pef.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail(char *err, size_t errlen, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, errlen, fmt, ap);
    va_end(ap);
    return -1;
}

static char *copy_name(const uint8_t *s, size_t n)
{
    char *c = (char *)ch_xmalloc(n + 1);
    memcpy(c, s, n);
    c[n] = '\0';
    return c;
}

void ch_pef_linkage_free(ch_pef_linkage *l)
{
    if (!l)
        return;
    for (uint32_t i = 0; l->libs && i < l->n_libs; i++)
        free(l->libs[i].name);
    for (uint32_t i = 0; l->imps && i < l->n_imps; i++)
        free(l->imps[i].name);
    for (uint32_t i = 0; l->exps && i < l->n_exps; i++)
        free(l->exps[i].name);
    free(l->libs);
    free(l->imps);
    free(l->exps);
    memset(l, 0, sizeof *l);
}

int ch_pef_linkage_read(const uint8_t *d, size_t len, ch_pef_linkage *out, char *err, size_t errlen)
{
    memset(out, 0, sizeof *out);
    if (len < 40 || memcmp(d, "Joy!peffpwpc", 12) != 0)
        return fail(err, errlen, "no PowerPC PEF container (Joy!peffpwpc)");
    unsigned nsec = ch_rd16(d + 32);
    if (40u + 28ull * nsec > len)
        return fail(err, errlen, "%u section headers run past the end (%lu bytes)", nsec, (unsigned long)len);
    uint64_t lo = 0, lo_len = 0;
    int found = 0;
    for (unsigned i = 0; i < nsec && !found; i++) {
        const uint8_t *h = d + 40 + 28u * i;
        if (h[24] == 4) {
            lo = ch_rd32(h + 20);
            lo_len = ch_rd32(h + 16);
            found = 1;
        }
    }
    if (!found)
        return fail(err, errlen, "no loader section");
    if (lo + lo_len > len || lo_len < 56)
        return fail(err, errlen, "loader section (offset %llu, %llu bytes) does not fit the container",
                    (unsigned long long)lo, (unsigned long long)lo_len);
    const uint8_t *L = d + (size_t)lo; /* every offset below is checked against lo_len */
    uint32_t n_libs = ch_rd32(L + 24), n_imps = ch_rd32(L + 28), str_off = ch_rd32(L + 40);
    uint32_t hash_off = ch_rd32(L + 44), hash_pow = ch_rd32(L + 48), n_exp = ch_rd32(L + 52);
    if (56 + 24ull * n_libs + 4ull * n_imps > lo_len)
        return fail(err, errlen, "%u libraries and %u imports run past the loader section", (unsigned)n_libs,
                    (unsigned)n_imps);
    if (str_off > lo_len)
        return fail(err, errlen, "string table offset %u is past the loader section", (unsigned)str_off);
    if (hash_pow > 30)
        return fail(err, errlen, "export hash table power %u is implausible", (unsigned)hash_pow);
    uint64_t key_base = (uint64_t)hash_off + 4ull * ((uint64_t)1 << hash_pow);
    uint64_t sym_base = key_base + 4ull * n_exp;
    if (sym_base + 10ull * n_exp > lo_len)
        return fail(err, errlen, "%u exports run past the loader section", (unsigned)n_exp);

    /* a loader string: NUL-terminated (imports, libraries) or of a given length (exports) */
    const uint8_t *strs = L + str_off;
    size_t strs_len = (size_t)(lo_len - str_off);

    out->libs = (ch_pef_implib *)ch_xmalloc_array(n_libs ? n_libs : 1, sizeof *out->libs);
    out->imps = (ch_pef_imp *)ch_xmalloc_array(n_imps ? n_imps : 1, sizeof *out->imps);
    out->exps = (ch_pef_exp *)ch_xmalloc_array(n_exp ? n_exp : 1, sizeof *out->exps);
    memset(out->libs, 0, (n_libs ? n_libs : 1) * sizeof *out->libs);
    memset(out->imps, 0, (n_imps ? n_imps : 1) * sizeof *out->imps);
    memset(out->exps, 0, (n_exp ? n_exp : 1) * sizeof *out->exps);

    const uint8_t *imp_tab = L + 56 + 24u * (size_t)n_libs;
    for (uint32_t i = 0; i < n_imps; i++) {
        uint32_t w = ch_rd32(imp_tab + 4u * i), off = w & 0xFFFFFFu;
        const uint8_t *nul = off < strs_len ? (const uint8_t *)memchr(strs + off, 0, strs_len - off) : NULL;
        if (!nul) {
            out->n_imps = i;
            ch_pef_linkage_free(out);
            return fail(err, errlen, "import %u's name (offset %u) is not a string in the loader section",
                        (unsigned)i, (unsigned)off);
        }
        out->imps[i].name = copy_name(strs + off, (size_t)(nul - (strs + off)));
        out->imps[i].cls = (uint8_t)((w >> 24) & 0x0Fu);
        out->imps[i].weak = (w >> 24) & 0x80u ? 1 : 0;
    }
    out->n_imps = n_imps;

    for (uint32_t i = 0; i < n_libs; i++) {
        const uint8_t *e = L + 56 + 24u * i;
        uint32_t off = ch_rd32(e), cnt = ch_rd32(e + 12), first = ch_rd32(e + 16);
        const uint8_t *nul = off < strs_len ? (const uint8_t *)memchr(strs + off, 0, strs_len - off) : NULL;
        if (!nul || (uint64_t)first + cnt > n_imps) {
            out->n_libs = i;
            ch_pef_linkage_free(out);
            return fail(err, errlen, "import library %u: %s", (unsigned)i,
                        nul ? "its symbols run past the import table" : "its name is not a string in the loader section");
        }
        ch_pef_implib *lb = &out->libs[i];
        lb->name = copy_name(strs + off, (size_t)(nul - (strs + off)));
        lb->old_imp_version = ch_rd32(e + 4);
        lb->current_version = ch_rd32(e + 8);
        lb->count = cnt;
        lb->first = first;
        lb->weak = (e[20] & 0x40u) ? 1 : 0;
    }
    out->n_libs = n_libs;

    for (uint32_t i = 0; i < n_exp; i++) {
        uint32_t key = ch_rd32(L + (size_t)key_base + 4u * (size_t)i);
        uint32_t ca = ch_rd32(L + (size_t)sym_base + 10u * (size_t)i), off = ca & 0xFFFFFFu, nlen = key >> 16;
        if ((uint64_t)off + nlen > strs_len) {
            out->n_exps = i;
            ch_pef_linkage_free(out);
            return fail(err, errlen, "export %u's name (offset %u, %u bytes) runs past the loader section",
                        (unsigned)i, (unsigned)off, (unsigned)nlen);
        }
        out->exps[i].name = copy_name(strs + off, nlen);
        out->exps[i].cls = (uint8_t)((ca >> 24) & 0x0Fu);
    }
    out->n_exps = n_exp;
    return 0;
}
