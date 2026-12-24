/*
 * qt_pef_fixture.h — test-only builder of a tiny PEF with code, pattern data and a loader section stored
 * first (the shape of D11E4's QuickTimeLib front fragment), its own hash-chain lookup and a little loader
 * relocation interpreter. Asset-free (Rule 17). Header-only; include once per test.
 *
 * The fragment imports the four Video Media calls and "Other" from QuickTimeComponentsLib, re-exports them
 * under the same names, and exports one function of its own, "LocalThing", through a transition vector at
 * data offset 0. The data section has 4 zero-filled bytes at its end, and the alignment gaps hold non-zero
 * bytes, as D11E4's containers do.
 */
#ifndef QT_PEF_FIXTURE_H
#define QT_PEF_FIXTURE_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "coplandhost/pef.h"

#define QF_IMPORTS 5
static const char *const qf_imports[QF_IMPORTS] = {
    "VideoMediaGetGraphicsMode", "VideoMediaSetGraphicsMode", "VideoMediaGetStatistics",
    "VideoMediaResetStatistics", "Other",
};

static void qf_gap(ch_buf *b)
{
    while (b->len % 16)
        ch_buf_u8(b, 0x5A);
}

static void qf_section(ch_buf *b, size_t at, uint32_t total, uint32_t unpacked, uint32_t packed, uint32_t off,
                       unsigned kind)
{
    uint8_t *h = b->p + at;
    ch_wr32(h, 0xFFFFFFFFu);
    ch_wr32(h + 4, 0);
    ch_wr32(h + 8, total);
    ch_wr32(h + 12, unpacked);
    ch_wr32(h + 16, packed);
    ch_wr32(h + 20, off);
    h[24] = (uint8_t)kind;
    h[25] = 1;
    h[26] = 4;
    h[27] = 0;
}

static void qf_build(ch_buf *out)
{
    static const char lib[] = "QuickTimeComponentsLib";
    static const uint8_t data_image[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0xAB, 0xCD, 0xEF, 0x01 };
    const unsigned pow = 2, nslots = 4, nexp = QF_IMPORTS + 1;
    ch_buf ld, strs;
    uint32_t noff[QF_IMPORTS + 1], key[QF_IMPORTS + 1], order[QF_IMPORTS + 1], count[4] = { 0, 0, 0, 0 };
    uint32_t w, i, j;
    size_t ld_off, code_off, data_off;

    ch_buf_init(&strs);
    ch_buf_put(&strs, lib, sizeof lib);
    for (i = 0; i < QF_IMPORTS; i++) {
        noff[i] = (uint32_t)strs.len;
        ch_buf_put(&strs, qf_imports[i], strlen(qf_imports[i]) + 1);
        key[i] = ch_pef_hash_word((const uint8_t *)qf_imports[i], strlen(qf_imports[i]));
    }
    noff[QF_IMPORTS] = (uint32_t)strs.len;
    ch_buf_put(&strs, "LocalThing", 10);
    key[QF_IMPORTS] = ch_pef_hash_word((const uint8_t *)"LocalThing", 10);
    ch_buf_align(&strs, 4);

    for (i = 0; i < nexp; i++) {     /* stable insertion sort by hash slot */
        uint32_t s = ch_pef_hash_index(key[i], pow);
        count[s]++;
        for (j = i; j > 0 && ch_pef_hash_index(key[order[j - 1]], pow) > s; j--)
            order[j] = order[j - 1];
        order[j] = i;
    }

    ch_buf_init(&ld);
    ch_buf_u32(&ld, 0xFFFFFFFFu); ch_buf_u32(&ld, 0);   /* main */
    ch_buf_u32(&ld, 0xFFFFFFFFu); ch_buf_u32(&ld, 0);   /* init */
    ch_buf_u32(&ld, 0xFFFFFFFFu); ch_buf_u32(&ld, 0);   /* term */
    ch_buf_u32(&ld, 1);                                  /* libraries */
    ch_buf_u32(&ld, QF_IMPORTS);
    ch_buf_u32(&ld, 1);                                  /* relocated sections */
    w = 56 + 24 + 4 * QF_IMPORTS + 12;
    ch_buf_u32(&ld, w);                                  /* relocations */
    ch_buf_u32(&ld, w + 6);                              /* strings */
    ch_buf_u32(&ld, w + 6 + (uint32_t)strs.len);         /* hash table */
    ch_buf_u32(&ld, pow);
    ch_buf_u32(&ld, nexp);
    ch_buf_u32(&ld, 0); ch_buf_u32(&ld, 0); ch_buf_u32(&ld, 0); ch_buf_u32(&ld, QF_IMPORTS);
    ch_buf_u32(&ld, 0); ch_buf_u32(&ld, 0);
    for (i = 0; i < QF_IMPORTS; i++)
        ch_buf_u32(&ld, 0x02000000u | noff[i]);
    ch_buf_u16(&ld, 1); ch_buf_u16(&ld, 0); ch_buf_u32(&ld, 3); ch_buf_u32(&ld, 0); /* data section */
    ch_buf_u16(&ld, 0xA000u); ch_buf_u16(&ld, 0);        /* RelocSetPosition 0 */
    ch_buf_u16(&ld, 0x4600u);                            /* one transition vector */
    ch_buf_put(&ld, strs.p, strs.len);
    for (i = 0, w = 0; i < nslots; i++) {
        ch_buf_u32(&ld, (count[i] << 18) | w);
        w += count[i];
    }
    for (i = 0; i < nexp; i++)
        ch_buf_u32(&ld, key[order[i]]);
    for (i = 0; i < nexp; i++) {
        uint32_t o = order[i];
        ch_buf_u32(&ld, 0x02000000u | noff[o]);
        ch_buf_u32(&ld, o < QF_IMPORTS ? o : 0);
        ch_buf_u16(&ld, (uint16_t)(o < QF_IMPORTS ? 0xFFFDu : 1u));
    }

    ch_buf_init(out);
    ch_buf_put(out, "Joy!peffpwpc", 12);
    ch_buf_u32(out, 1);
    ch_buf_zero(out, 16);
    ch_buf_u16(out, 3);
    ch_buf_u16(out, 2);
    ch_buf_u32(out, 0);
    ch_buf_zero(out, 3 * 28);
    qf_gap(out);
    ld_off = out->len;
    ch_buf_put(out, ld.p, ld.len);
    qf_gap(out);
    code_off = out->len;
    for (i = 0; i < 4; i++)
        ch_buf_u32(out, 0x4E800020u);
    qf_gap(out);
    data_off = out->len;
    ch_buf_u8(out, 0x2C);                                /* block copy of 12 bytes */
    ch_buf_put(out, data_image, 12);
    qf_section(out, 40, 16, 16, 16, (uint32_t)code_off, 0);
    qf_section(out, 68, 16, 12, 13, (uint32_t)data_off, 2);
    qf_section(out, 96, 0, 0, (uint32_t)ld.len, (uint32_t)ld_off, 4);
    ch_buf_free(&ld);
    ch_buf_free(&strs);
}

typedef struct {
    uint32_t cls, value;
    int section, found;
} qf_export;

/* The loader section of pef and hash-chain lookup of name in it, from the file bytes only. */
static const uint8_t *qf_loader(const uint8_t *pef)
{
    return pef + ch_rd32(pef + 96 + 20);
}

static qf_export qf_find(const uint8_t *pef, const char *name)
{
    qf_export r = { 0, 0, 0, 0 };
    const uint8_t *ld = qf_loader(pef);
    uint32_t stroff = ch_rd32(ld + 40), hashoff = ch_rd32(ld + 44), pow = ch_rd32(ld + 48), nexp = ch_rd32(ld + 52);
    uint32_t key = ch_pef_hash_word((const uint8_t *)name, strlen(name));
    uint32_t slot = ch_rd32(ld + hashoff + 4 * (size_t)ch_pef_hash_index(key, pow)), i;
    const uint8_t *keys = ld + hashoff + 4 * ((size_t)1 << pow);
    const uint8_t *syms = keys + 4 * (size_t)nexp;

    for (i = slot & 0x3FFFFu; i < (slot & 0x3FFFFu) + (slot >> 18); i++) {
        const uint8_t *s = syms + 10 * (size_t)i;
        if (ch_rd32(keys + 4 * (size_t)i) != key ||
            memcmp(ld + stroff + (ch_rd32(s) & 0xFFFFFFu), name, strlen(name)) != 0)
            continue;
        r.found = 1;
        r.cls = s[0];
        r.value = ch_rd32(s + 4);
        r.section = (int)(int16_t)ch_rd16(s + 8);
    }
    return r;
}

/* Apply the data section's relocations to image with the code section at code and the data section at data.
 * Knows the three opcodes the fixture and the helper use; returns 0 on any other. */
static int qf_relocate(const uint8_t *pef, uint8_t *image, size_t len, uint32_t code, uint32_t data)
{
    const uint8_t *ld = qf_loader(pef);
    const uint8_t *h = ld + 56 + 24 * (size_t)ch_rd32(ld + 24) + 4 * (size_t)ch_rd32(ld + 28);
    const uint8_t *op = ld + ch_rd32(ld + 36) + ch_rd32(h + 8);
    uint32_t n = ch_rd32(h + 4), i;
    size_t pos = 0;

    for (i = 0; i < n; i++) {
        uint16_t c = ch_rd16(op + 2 * (size_t)i);
        if ((c & 0xFC00u) == 0xA000u) {
            pos = ((size_t)(c & 0x3FFu) << 16) | ch_rd16(op + 2 * (size_t)++i);
        } else if (c == 0x4600u && pos + 8 <= len) {
            ch_wr32(image + pos, ch_rd32(image + pos) + code);
            ch_wr32(image + pos + 4, ch_rd32(image + pos + 4) + data);
            pos += 8;
        } else if ((c & 0xFE00u) == 0x6600u && pos + 4 <= len) {
            ch_wr32(image + pos, ch_rd32(image + pos) + ((c & 0x1FFu) == 0 ? code : data));
            pos += 4;
        } else {
            return 0;
        }
    }
    return 1;
}

#endif
