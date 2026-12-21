/*
 * lo_pef_fixture.h — test-only builder of a synthetic LOADER-ONLY PEF (one section: the loader; no
 * relocations), the shape of D11E4's InterfaceLib and DragLib "public name" fragments: import
 * libraries, imported symbols, and exports that are all section -3 re-exports of an import.
 * Written independently of libcoplandhost's rebuild: slot grouping is done here with a plain stable
 * insertion sort on the slot number. Asset-free (Rule 17). Header-only; include once per test.
 */
#ifndef LO_PEF_FIXTURE_H
#define LO_PEF_FIXTURE_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "coplandhost/pef.h"

typedef struct {
    const char *name;
    unsigned count;     /* imported symbols of this library entry */
    uint32_t v0, v1;    /* oldImpVersion, currentVersion words */
} fx_lib;

static inline void fx_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static inline uint32_t fx_get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static inline unsigned fx_get16(const uint8_t *p) { return ((unsigned)p[0] << 8) | p[1]; }

/* Imported symbols are named imp0..impN-1 (class tvect); exports exp0..expE-1 re-export import
 * (i*5+1) % ni; extra_export (NULL = none) is one more export of import 0 named as given. `relocs`
 * non-zero makes the header claim one relocation block (the helper must refuse it). `pad` is unused
 * (the container is always zero-padded to a multiple of 16). */
static void fx_build(ch_buf *b, const fx_lib *libs, unsigned nl, unsigned ne, unsigned pow,
                     const char *extra_export, int relocs, unsigned pad)
{
    unsigned ni = 0, i, j, n_exp = ne + (extra_export ? 1u : 0u), nslots = 1u << pow;
    size_t stroff, hashoff, loader_len, total;
    uint8_t *p, *ld, *tab;
    char name[32];
    ch_buf strs;
    uint32_t *key, *slot, *nameoff, *impi, *ord;
    uint32_t *cnt;
    size_t lib_noff[16];

    for (i = 0; i < nl; i++)
        ni += libs[i].count;
    key = (uint32_t *)calloc(n_exp, 4);
    slot = (uint32_t *)calloc(n_exp, 4);
    nameoff = (uint32_t *)calloc(n_exp, 4);
    impi = (uint32_t *)calloc(n_exp, 4);
    ord = (uint32_t *)calloc(n_exp, 4);
    cnt = (uint32_t *)calloc(nslots, 4);
    uint32_t *impoff = (uint32_t *)calloc(ni, 4);

    ch_buf_init(&strs);
    for (i = 0; i < nl; i++) {
        lib_noff[i] = strs.len;
        ch_buf_put(&strs, libs[i].name, strlen(libs[i].name) + 1);
    }
    for (i = 0; i < ni; i++) {
        impoff[i] = (uint32_t)strs.len;
        snprintf(name, sizeof name, "imp%u", i);
        ch_buf_put(&strs, name, strlen(name) + 1);
    }
    for (i = 0; i < n_exp; i++) {
        if (i < ne)
            snprintf(name, sizeof name, "exp%u", i);
        else
            snprintf(name, sizeof name, "%s", extra_export);
        nameoff[i] = (uint32_t)strs.len;
        ch_buf_put(&strs, name, strlen(name) + 1);
        key[i] = ch_pef_hash_word((const uint8_t *)name, strlen(name));
        slot[i] = ch_pef_hash_index(key[i], pow);
        impi[i] = i < ne ? (i * 5u + 1u) % ni : 0u;
    }
    ch_buf_zero(&strs, (4 - (strs.len & 3)) & 3);
    for (i = 0; i < n_exp; i++)
        ord[i] = i;
    for (i = 1; i < n_exp; i++) /* stable insertion sort by slot */
        for (j = i; j > 0 && slot[ord[j - 1]] > slot[ord[j]]; j--) {
            uint32_t t = ord[j];
            ord[j] = ord[j - 1];
            ord[j - 1] = t;
        }
    for (i = 0; i < n_exp; i++)
        cnt[slot[i]]++;

    stroff = 56 + 24 * (size_t)nl + 4 * (size_t)ni;
    hashoff = stroff + strs.len;
    loader_len = hashoff + 4 * (size_t)nslots + 14 * (size_t)n_exp;
    (void)pad; /* the container is zero-padded to a multiple of 16, as D11E4's are */
    total = 40 + 28 + loader_len;
    total += (16 - (total & 15)) & 15;
    ch_buf_init(b);
    ch_buf_zero(b, total);
    p = b->p;
    memcpy(p, "Joy!peffpwpc", 12);
    fx_put32(p + 12, 1);
    p[32] = 0; p[33] = 1; p[34] = 0; p[35] = 1; /* sectionCount 1, instSectionCount 1 */
    fx_put32(p + 40, 0xFFFFFFFFu);
    fx_put32(p + 40 + 8, (uint32_t)loader_len);
    fx_put32(p + 40 + 12, (uint32_t)loader_len);
    fx_put32(p + 40 + 16, (uint32_t)loader_len);
    fx_put32(p + 40 + 20, 68);
    p[40 + 24] = 4;
    ld = p + 68;
    fx_put32(ld + 0, 0xFFFFFFFFu);
    fx_put32(ld + 8, 0xFFFFFFFFu);
    fx_put32(ld + 16, 0xFFFFFFFFu);
    fx_put32(ld + 24, nl);
    fx_put32(ld + 28, ni);
    fx_put32(ld + 32, relocs ? 1u : 0u);
    fx_put32(ld + 36, (uint32_t)stroff);
    fx_put32(ld + 40, (uint32_t)stroff);
    fx_put32(ld + 44, (uint32_t)hashoff);
    fx_put32(ld + 48, pow);
    fx_put32(ld + 52, n_exp);
    for (i = 0, j = 0; i < nl; i++) {
        uint8_t *e = ld + 56 + 24 * (size_t)i;
        fx_put32(e, (uint32_t)lib_noff[i]);
        fx_put32(e + 4, libs[i].v0);
        fx_put32(e + 8, libs[i].v1);
        fx_put32(e + 12, libs[i].count);
        fx_put32(e + 16, j);
        j += libs[i].count;
    }
    for (i = 0; i < ni; i++)
        fx_put32(ld + 56 + 24 * (size_t)nl + 4 * (size_t)i, (2u << 24) | impoff[i]);
    memcpy(ld + stroff, strs.p, strs.len);
    tab = ld + hashoff;
    {
        uint32_t first = 0, s;
        for (s = 0; s < nslots; s++) {
            fx_put32(tab + 4 * (size_t)s, (cnt[s] << 18) | first);
            first += cnt[s];
        }
    }
    for (i = 0; i < n_exp; i++) {
        uint8_t *sy = tab + 4 * (size_t)nslots + 4 * (size_t)n_exp + 10 * (size_t)i;
        fx_put32(tab + 4 * (size_t)nslots + 4 * (size_t)i, key[ord[i]]);
        fx_put32(sy, (2u << 24) | nameoff[ord[i]]);
        fx_put32(sy + 4, impi[ord[i]]);
        sy[8] = 0xFF; sy[9] = 0xFD;
    }
    ch_buf_free(&strs);
    free(key); free(slot); free(nameoff); free(impi); free(ord); free(cnt); free(impoff);
}

#endif /* LO_PEF_FIXTURE_H */
