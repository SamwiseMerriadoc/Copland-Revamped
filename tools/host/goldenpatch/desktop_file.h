/* SPDX-License-Identifier: GPL-3.0-only */
/* desktop_file.h: make a program known to D11E4's Finder before the Finder has ever seen it.
 *
 * D11E4's Finder asks a volume's Desktop database who a creator code belongs to. On the startup disk that
 * database is the resource file "Desktop" at the root (the Desktop Manager's "Desktop DB"/"Desktop DF" are
 * not made on any booted disk here; TDisk::OpenDesktopFile, Finder code+0x4D3E8, falls back to the file).
 * The Finder fills it only for items of folders it has loaded, so a program in a folder that was never
 * opened is unknown: its documents answer "the application program that created it could not be found".
 * dt_register() writes what the Finder itself would have written for one program:
 *   'APPL' 0        one entry per program: signature(4) folderID(4) name (Pascal string, padded to even).
 *                   TDisk::ApplicationResourceCommon (code+0x4CDB8) reads it, first match wins.
 *   <creator> 0     6 bytes: 0x77231199, then the ID of the bundle (TDisk::FindBundle, code+0x4ED90).
 *   'BNDL'          the program's bundle with the resource IDs of this file.
 *   'FREF', icons   under those IDs (TBundle::MapType and MapIconID, code+0x36920 and +0x36A54).
 * Everything already in the file stays, byte for byte, names and attributes included. An earlier entry of the
 * same program (creator, folder and name) and the creator's earlier bundle are replaced.
 *
 * Plain C99, host only; no allocation beyond ch_buf. The input is treated as untrusted. */
#ifndef GOLDENPATCH_DESKTOP_FILE_H
#define GOLDENPATCH_DESKTOP_FILE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "coplandhost/buf.h"

#define DT_MAX_RES 4096u       /* resources in a Desktop file that is still taken */
#define DT_MAX_ADD 64u         /* resources this adds */
#define DT_BUNDLE_MAGIC 0x77231199u
#define DT_ATTR_APPL 0x04u     /* as the Finder writes them */
#define DT_ATTR_OTHER 0x24u

typedef struct {
    uint8_t type[4];
    uint8_t local; /* 0 .. n_icons - 1: which of the program's icon families */
    const uint8_t *data;
    size_t len;
} dt_icon;

typedef struct {
    uint8_t creator[4];
    uint32_t folder_id;
    const char *name;             /* 1 .. 31 bytes, Mac Roman */
    const uint8_t (*types)[4];    /* the FREF file types, the program's own first */
    const uint8_t *type_icon;     /* per type: the icon family */
    unsigned n_types;             /* 1 .. 32 */
    const dt_icon *icons;
    unsigned n_icons;             /* entries in icons[] */
    unsigned n_families;          /* 1 .. 8 */
} dt_program;

enum { DT_OK = 0, DT_MALFORMED = -1, DT_TOO_BIG = -2 };

typedef struct {
    uint8_t type[4];
    int16_t id;
    uint8_t attr;
    const uint8_t *name; /* Pascal string, or NULL */
    const uint8_t *data;
    size_t len;
} dt_res;

static uint32_t dt_rd32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint32_t dt_rd16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | (uint32_t)p[1];
}

/* The resources of fork (length len; 0 = none) into r[0 .. max). Returns their number or DT_*. */
static long dt_parse(const uint8_t *fork, size_t len, dt_res *r, size_t max)
{
    uint32_t doff, moff, dlen, mlen, tl, nl, nt, i, j;
    const uint8_t *m;
    size_t n = 0;

    if (len == 0)
        return 0;
    if (len < 16)
        return DT_MALFORMED;
    doff = dt_rd32(fork);
    moff = dt_rd32(fork + 4);
    dlen = dt_rd32(fork + 8);
    mlen = dt_rd32(fork + 12);
    if (doff > len || dlen > len - doff || moff > len || mlen > len - moff || mlen < 30)
        return DT_MALFORMED;
    m = fork + moff;
    tl = dt_rd16(m + 24);
    nl = dt_rd16(m + 26);
    if (tl + 2u > mlen)
        return DT_MALFORMED;
    nt = (dt_rd16(m + tl) + 1u) & 0xFFFFu;
    if (tl + 2u + 8u * nt > mlen)
        return DT_MALFORMED;
    for (i = 0; i < nt; i++) {
        const uint8_t *t = m + tl + 2 + 8 * i;
        uint32_t cnt = dt_rd16(t + 4) + 1u, ro = tl + dt_rd16(t + 6);

        for (j = 0; j < cnt; j++, ro += 12) {
            uint32_t no, at, off, size;

            if (ro + 12u > mlen)
                return DT_MALFORMED;
            if (n >= max)
                return DT_TOO_BIG;
            no = dt_rd16(m + ro + 2);
            at = dt_rd32(m + ro + 4);
            off = at & 0xFFFFFFu;
            if (dlen < 4 || off > dlen - 4)
                return DT_MALFORMED;
            size = dt_rd32(fork + doff + off);
            if (size > dlen - off - 4)
                return DT_MALFORMED;
            memcpy(r[n].type, t, 4);
            r[n].id = (int16_t)dt_rd16(m + ro);
            r[n].attr = (uint8_t)(at >> 24);
            r[n].name = NULL;
            if (no != 0xFFFFu) {
                uint32_t p = nl + no;

                if (p >= mlen || p + 1u + m[p] > mlen)
                    return DT_MALFORMED;
                r[n].name = m + p;
            }
            r[n].data = fork + doff + off + 4;
            r[n].len = size;
            n++;
        }
    }
    return (long)n;
}

static int dt_is(const dt_res *r, const void *type, int id)
{
    return memcmp(r->type, type, 4) == 0 && r->id == (int16_t)id;
}

/* A fork holding r[0 .. n), types in first-seen order. old: the fork the resources came from, or NULL; its
 * reserved header bytes and map attributes are kept. */
static int dt_build(const uint8_t *old, size_t old_len, const dt_res *r, size_t n, ch_buf *out)
{
    size_t data_len = 0, names_len = 0, ntypes = 0, i, j, ref_at, list_len, map_len, off = 0, name_off = 0;
    uint8_t head[16];

    for (i = 0; i < n; i++) {
        for (j = 0; j < i && memcmp(r[j].type, r[i].type, 4) != 0; j++)
            ;
        ntypes += (size_t)(j == i);
        data_len += 4 + r[i].len;
        names_len += r[i].name ? 1u + r[i].name[0] : 0u;
    }
    list_len = 2 + 8 * ntypes + 12 * n;
    map_len = 28 + list_len + names_len;
    if (data_len > 0xFFFFFFu || 28 + list_len > 0xFFFFu || names_len >= 0xFFFFu)
        return DT_TOO_BIG;
    memset(head, 0, sizeof head);
    head[2] = 1; /* data at 0x100 */
    head[4] = (uint8_t)((0x100 + data_len) >> 24);
    head[5] = (uint8_t)((0x100 + data_len) >> 16);
    head[6] = (uint8_t)((0x100 + data_len) >> 8);
    head[7] = (uint8_t)(0x100 + data_len);
    head[8] = (uint8_t)(data_len >> 24);
    head[9] = (uint8_t)(data_len >> 16);
    head[10] = (uint8_t)(data_len >> 8);
    head[11] = (uint8_t)data_len;
    head[14] = (uint8_t)(map_len >> 8);
    head[15] = (uint8_t)map_len;
    head[13] = (uint8_t)(map_len >> 16);
    ch_buf_put(out, head, sizeof head);
    if (old != NULL && old_len >= 0x100)
        ch_buf_put(out, old + 16, 0x100 - 16);
    else
        ch_buf_zero(out, 0x100 - 16);
    for (i = 0; i < n; i++) {
        ch_buf_u32(out, (uint32_t)r[i].len);
        ch_buf_put(out, r[i].data, r[i].len);
    }
    ch_buf_put(out, head, sizeof head);
    ch_buf_zero(out, 6); /* next map handle, file number: the Resource Manager's */
    ch_buf_u16(out, (uint16_t)(old != NULL && old_len >= 16 && dt_rd32(old + 4) <= old_len - 30
                                   ? dt_rd16(old + dt_rd32(old + 4) + 22)
                                   : 0));
    ch_buf_u16(out, 28);
    ch_buf_u16(out, (uint16_t)(28 + list_len));
    ch_buf_u16(out, (uint16_t)(ntypes - 1));
    ref_at = 2 + 8 * ntypes;
    for (i = 0; i < n; i++) {
        size_t cnt = 0;

        for (j = 0; j < i && memcmp(r[j].type, r[i].type, 4) != 0; j++)
            ;
        if (j != i)
            continue;
        for (j = i; j < n; j++)
            cnt += (size_t)(memcmp(r[j].type, r[i].type, 4) == 0);
        ch_buf_put(out, r[i].type, 4);
        ch_buf_u16(out, (uint16_t)(cnt - 1));
        ch_buf_u16(out, (uint16_t)ref_at);
        ref_at += 12 * cnt;
    }
    /* reference lists in the same type order; data offsets and names by position in r[] */
    for (i = 0; i < n; i++) {
        for (j = 0; j < i && memcmp(r[j].type, r[i].type, 4) != 0; j++)
            ;
        if (j != i)
            continue;
        for (j = i; j < n; j++) {
            size_t k, at = 0, nat = 0;

            if (memcmp(r[j].type, r[i].type, 4) != 0)
                continue;
            for (k = 0; k < j; k++) {
                at += 4 + r[k].len;
                nat += r[k].name ? 1u + r[k].name[0] : 0u;
            }
            off = at;
            name_off = nat;
            ch_buf_u16(out, (uint16_t)r[j].id);
            ch_buf_u16(out, (uint16_t)(r[j].name ? name_off : 0xFFFFu));
            ch_buf_u32(out, ((uint32_t)r[j].attr << 24) | (uint32_t)off);
            ch_buf_u32(out, 0);
        }
    }
    for (i = 0; i < n; i++)
        if (r[i].name)
            ch_buf_put(out, r[i].name, 1u + r[i].name[0]);
    return DT_OK;
}

/* One program into the Desktop file's resource fork: out (initialised, empty) gets the new fork. */
static int dt_register(const uint8_t *fork, size_t len, const dt_program *p, ch_buf *out)
{
    static dt_res r[DT_MAX_RES + DT_MAX_ADD];
    static uint8_t bndl[512], fref[32][7], sig[6];
    ch_buf appl;
    long got;
    size_t n, i, keep, name_len = strlen(p->name), nb;
    int bundle = -1, id, k, base, rc;

    if (name_len == 0 || name_len > 31 || p->n_types == 0 || p->n_types > 32 || p->n_families == 0 ||
        p->n_families > 8 || p->n_icons + p->n_types + 3 > DT_MAX_ADD)
        return DT_MALFORMED;
    got = dt_parse(fork, len, r, DT_MAX_RES);
    if (got < 0)
        return (int)got;
    n = (size_t)got;

    /* 'APPL' 0: ours first, then every other entry as it was */
    ch_buf_init(&appl);
    ch_buf_put(&appl, p->creator, 4);
    ch_buf_u32(&appl, p->folder_id);
    ch_buf_u8(&appl, (uint8_t)name_len);
    ch_buf_put(&appl, p->name, name_len);
    ch_buf_zero(&appl, (name_len + 1) & 1);
    for (i = 0; i < n && !dt_is(&r[i], "APPL", 0); i++)
        ;
    if (i < n) {
        size_t o = 0;

        while (o < r[i].len) {
            const uint8_t *e = r[i].data + o;
            size_t left = r[i].len - o, size;

            if (left < 10 || (size = 8u + (((size_t)e[8] + 2u) & ~(size_t)1)) > left) {
                ch_buf_free(&appl);
                return DT_MALFORMED;
            }
            if (!(memcmp(e, p->creator, 4) == 0 && dt_rd32(e + 4) == p->folder_id && e[8] == name_len &&
                  memcmp(e + 9, p->name, name_len) == 0))
                ch_buf_put(&appl, e, size);
            o += size;
        }
    } else {
        memset(&r[n], 0, sizeof r[n]);
        memcpy(r[n].type, "APPL", 4);
        r[n].attr = DT_ATTR_APPL;
        n++;
    }
    r[i].data = appl.p;
    r[i].len = appl.len;

    /* the creator's earlier signature and bundle go; their icons stay (the Finder's rebuild clears them) */
    for (i = 0, keep = 0; i < n; i++) {
        if (dt_is(&r[i], p->creator, 0))
            continue;
        if (memcmp(r[i].type, "BNDL", 4) == 0 && r[i].len >= 4 && memcmp(r[i].data, p->creator, 4) == 0)
            continue;
        r[keep++] = r[i];
    }
    n = keep;

    /* IDs no resource of any type uses: one block for the bundle, the file types and the icon families */
    for (base = 20000; base < 32000; base += 64) {
        for (i = 0; i < n && !(r[i].id >= base && r[i].id < base + 64); i++)
            ;
        if (i == n)
            break;
    }
    if (base >= 32000) {
        ch_buf_free(&appl);
        return DT_TOO_BIG;
    }
    bundle = base;

    sig[0] = (uint8_t)(DT_BUNDLE_MAGIC >> 24);
    sig[1] = (uint8_t)((DT_BUNDLE_MAGIC >> 16) & 0xFFu);
    sig[2] = (uint8_t)((DT_BUNDLE_MAGIC >> 8) & 0xFFu);
    sig[3] = (uint8_t)(DT_BUNDLE_MAGIC & 0xFFu);
    sig[4] = (uint8_t)(bundle >> 8);
    sig[5] = (uint8_t)bundle;

    nb = 0;
#define DT_B16(v) (bndl[nb] = (uint8_t)((unsigned)(v) >> 8), bndl[nb + 1] = (uint8_t)(v), nb += 2)
    memcpy(bndl, p->creator, 4), nb = 4;
    DT_B16(0); /* version ID */
    DT_B16(1); /* two types */
    memcpy(bndl + nb, "ICN#", 4), nb += 4;
    DT_B16(p->n_families - 1);
    for (k = 0; k < (int)p->n_families; k++) {
        DT_B16(k);
        DT_B16(base + k);
    }
    memcpy(bndl + nb, "FREF", 4), nb += 4;
    DT_B16(p->n_types - 1);
    for (k = 0; k < (int)p->n_types; k++) {
        DT_B16(k);
        DT_B16(base + k);
    }
#undef DT_B16

#define DT_ADD(t, ident, bytes, count)                                                                             \
    (memcpy(r[n].type, (t), 4), r[n].id = (int16_t)(ident), r[n].attr = DT_ATTR_OTHER, r[n].name = NULL,           \
     r[n].data = (bytes), r[n].len = (count), n++)
    DT_ADD(p->creator, 0, sig, sizeof sig);
    DT_ADD("BNDL", bundle, bndl, nb);
    for (k = 0; k < (int)p->n_types; k++) {
        memcpy(fref[k], p->types[k], 4);
        fref[k][4] = 0;
        fref[k][5] = p->type_icon[k]; /* the local ID of its icon family */
        fref[k][6] = 0;
        DT_ADD("FREF", base + k, fref[k], sizeof fref[k]);
    }
    for (k = 0; k < (int)p->n_icons; k++) {
        id = base + p->icons[k].local;
        DT_ADD(p->icons[k].type, id, p->icons[k].data, p->icons[k].len);
    }
#undef DT_ADD

    rc = dt_build(fork, len, r, n, out);
    ch_buf_free(&appl);
    return rc;
}

#endif /* GOLDENPATCH_DESKTOP_FILE_H */
