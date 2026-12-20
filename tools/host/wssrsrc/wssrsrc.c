/*
 * wssrsrc — WS-R, resource fuzzing on file open (Whole-System Suite, ADR-0012; built 2026-12-20).
 *
 *   wssrsrc gen OUTDIR [--seed HEX] [--exclude NAME]... | [--only NAME]...
 *   wssrsrc list
 *   wssrsrc verdict CASES_TSV CST_REPORT_JSON
 *
 * --exclude leaves a case out; --only keeps just the named cases (and the control). The two do not mix.
 * gen writes, into OUTDIR (created if needed):
 *   <name>.bin   one MacBinary II file per case: type 'rsrc', creator 'RSED', an empty data fork and the
 *                case's resource fork;
 *   WSR List.bin the in-guest runner's list (TEXT): one case name per line, CR-separated, in table
 *                order, without the control file and without excluded cases;
 *   cases.tsv    the host's table: name, family, type, resource ID, payload length, status
 *                (run | excluded), SHA-256 of the resource fork, description.
 * list prints the case table. verdict reads the cst_report.json that run_cst.py writes for a run of the
 * WS-R runner (tests/wss/wsr/) and judges it against design §4.2 (exit 0 PASS, 1 FAIL, 2 usage or I/O).
 *
 * Everything is synthetic (Rule 17): the files are written from the published resource formats (Inside
 * Macintosh: More Macintosh Toolbox, Text; the TrueType offset table) and from the descriptions in the
 * F-33 and F-34 deep dives, never copied from a program. Random bytes come from xorshift32 (the CST's
 * generator), seeded per case by the case's name and the global seed, so a case's bytes do not depend
 * on the other cases or their order.
 */
#include "coplandhost/buf.h"
#include "coplandhost/json.h"
#include "coplandhost/rsrc.h"
#include "coplandhost/sha256.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ deterministic bytes */

static uint32_t g_seed = 0x57535221u; /* "WSR!" */

static uint32_t fnv1a(const char *s)
{
    uint32_t h = 0x811C9DC5u;
    for (; *s; s++)
        h = (h ^ (uint8_t)*s) * 0x01000193u;
    return h;
}

static void rnd_fill(uint8_t *p, size_t n, const char *name)
{
    uint32_t x = fnv1a(name) ^ g_seed, v = 0;
    if (x == 0)
        x = 0x9E3779B9u;
    for (size_t i = 0; i < n; i++) {
        if ((i & 3) == 0) {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            v = x;
        }
        p[i] = (uint8_t)(v >> (24 - 8 * (i & 3)));
    }
}

/* Plain text in a system type: the "private data" shape of design §4.2 (f). */
static const char k_text[] = "Private settings: font=Osaka size=12 style=plain; printer=LaserWriter; "
                             "copies=1; collate=yes\r";

/* ------------------------------------------------------------------ resource fork builder */

/* One resource. Unlike ch_rsrc_build, this builder writes resource attributes and names. */
typedef struct {
    char type[4];
    int16_t id;
    uint8_t attrs;
    const char *name; /* NULL: no name */
    const uint8_t *data;
    size_t len;
} wres;

/* Where the builder put things (absolute fork offsets), for the map cases to corrupt. */
typedef struct {
    size_t map, tl, refs, names, data;
} wlayout;

static void fork_build(const wres *r, size_t n, ch_buf *out, wlayout *lay)
{
    ch_buf data, tl, refs, names;
    ch_buf_init(&data);
    ch_buf_init(&tl);
    ch_buf_init(&refs);
    ch_buf_init(&names);
    size_t cap = n ? n : 1;
    uint32_t *doff = (uint32_t *)ch_xmalloc_array(cap, sizeof *doff);
    uint16_t *noff = (uint16_t *)ch_xmalloc_array(cap, sizeof *noff);
    size_t *first = (size_t *)ch_xmalloc_array(cap, sizeof *first);
    for (size_t i = 0; i < n; i++) {
        doff[i] = (uint32_t)data.len;
        ch_buf_u32(&data, (uint32_t)r[i].len);
        ch_buf_put(&data, r[i].data, r[i].len);
        noff[i] = 0xFFFFu;
        if (r[i].name) {
            size_t nl = strlen(r[i].name);
            noff[i] = (uint16_t)names.len;
            ch_buf_u8(&names, (uint8_t)nl);
            ch_buf_put(&names, r[i].name, nl);
        }
    }
    size_t ntypes = 0;
    for (size_t i = 0; i < n; i++) {
        size_t k;
        for (k = 0; k < ntypes; k++)
            if (memcmp(r[first[k]].type, r[i].type, 4) == 0)
                break;
        if (k == ntypes)
            first[ntypes++] = i;
    }
    ch_buf_u16(&tl, (uint16_t)(ntypes - 1)); /* 0xFFFF: no types */
    uint32_t rbase = 2u + 8u * (uint32_t)ntypes;
    for (size_t k = 0; k < ntypes; k++) {
        const char *t = r[first[k]].type;
        uint16_t m = 0;
        for (size_t i = 0; i < n; i++)
            m += memcmp(r[i].type, t, 4) == 0;
        ch_buf_put(&tl, t, 4);
        ch_buf_u16(&tl, (uint16_t)(m - 1));
        ch_buf_u16(&tl, (uint16_t)(rbase + refs.len));
        for (size_t i = 0; i < n; i++) {
            if (memcmp(r[i].type, t, 4) != 0)
                continue;
            ch_buf_u16(&refs, (uint16_t)r[i].id);
            ch_buf_u16(&refs, noff[i]);
            ch_buf_u32(&refs, ((uint32_t)r[i].attrs << 24) | (doff[i] & 0xFFFFFFu));
            ch_buf_u32(&refs, 0);
        }
    }
    const uint32_t d_off = 256;
    uint32_t m_off = d_off + (uint32_t)data.len;
    uint32_t m_len = 28u + (uint32_t)(tl.len + refs.len + names.len);
    ch_buf_init(out);
    ch_buf_u32(out, d_off);
    ch_buf_u32(out, m_off);
    ch_buf_u32(out, (uint32_t)data.len);
    ch_buf_u32(out, m_len);
    ch_buf_zero(out, 240);
    ch_buf_put(out, data.p, data.len);
    ch_buf_put(out, out->p, 16);                                  /* the map's copy of the header */
    ch_buf_u32(out, 0);                                           /* next map handle */
    ch_buf_u16(out, 0);                                           /* file reference */
    ch_buf_u16(out, 0);                                           /* map attributes */
    ch_buf_u16(out, 28);                                          /* type list, from the map */
    ch_buf_u16(out, (uint16_t)(28 + tl.len + refs.len));          /* name list, from the map */
    ch_buf_put(out, tl.p, tl.len);
    ch_buf_put(out, refs.p, refs.len);
    ch_buf_put(out, names.p, names.len);
    if (lay) {
        lay->data = d_off;
        lay->map = m_off;
        lay->tl = m_off + 28;
        lay->refs = lay->tl + 2 + 8 * ntypes;
        lay->names = lay->refs + refs.len;
    }
    free(doff);
    free(noff);
    free(first);
    ch_buf_free(&data);
    ch_buf_free(&tl);
    ch_buf_free(&refs);
    ch_buf_free(&names);
}

/* ------------------------------------------------------------------ the cases */

enum {
    V_EMPTY = 1,  /* (a) zero bytes */
    V_SHORT,      /* (b) one byte shorter than the fixed header */
    V_OFF_FAR,    /* (c) offset fields far past the end */
    V_OFF_JUST,   /* (c) offset fields just past the end */
    V_OFF_NEG,    /* (c) offset fields negative */
    V_PASS_FF,    /* (c) 'lang': passes the F-33 check, every other byte 0xFF */
    V_STYLE_IN,   /* (c) FOND: the style table fits, its contents point out */
    V_LEN_HUGE,   /* (c) sfnt: a table whose length runs past the end */
    V_MISSING,    /* (c) BNDL: maps to resources that do not exist */
    V_COUNT_MAX,  /* (d) counts set to the largest value */
    V_RAND1,      /* (e) fixed-seed random bytes, small */
    V_RAND2,      /* (e) fixed-seed random bytes, larger */
    V_TEXT,       /* (f) plain text */
    V_PRIVATE,    /* (f) FOND: a program's private record (F-34's shape) */
    V_OVERSIZE,   /* icons: four times the format's size */
    V_OK          /* a valid FOND with a valid FONT: the registration path's own control */
};

enum {
    M_EMPTY = 1, M_TINY, M_ZERO, M_DATAOFF_PAST, M_MAPOFF_PAST, M_MAPLEN_HUGE, M_DATALEN_HUGE, M_MAPLEN_SMALL,
    M_COPY_DIFFERS, M_OVERLAP, M_TL_OFF, M_NL_OFF, M_TYPECOUNT_MAX, M_TYPECOUNT_NONE, M_REFCOUNT_MAX,
    M_REFLIST_OFF, M_REFLIST_LOOP, M_REF_DATA_PAST, M_REF_LEN_HUGE, M_NAME_OFF_PAST, M_NAME_LEN_PAST,
    M_READONLY, M_ATTRS_ALL, M_RES_ATTRS_ALL, M_DUP_IDS, M_DUP_TYPES, M_RANDOM_BODY, M_RANDOM_FORK
};

enum {
    C8_SIG = 1, C8_HLEN0, C8_HLENMAX, C8_USIZE0, C8_USIZEMAX, C8_USIZEBIG, C8_TRUNC, C8_SHORT, C8_RANDOM,
    C8_DCMPID, C9_USIZEMAX, C9_TRUNC, C9_RANDOM, C9_DCMPID, C9_TABLE, C_VER7, C_VERFF, C_PRELOAD, C_NOTCMP
};

typedef struct {
    const char *name;   /* file name: at most 31 bytes, no ':' */
    const char *family; /* type | map | compressed | control */
    const char *type;   /* the resource type under test (4 characters), or "-" */
    int var;
    const char *desc;
} wcase;

#define TC(n, t, v, d) {n, "type", t, v, d}
#define MC(n, v, d) {n, "map", "-", v, d}
#define CC(n, v, d) {n, "compressed", "WSRc", v, d}

static const wcase k_cases[] = {
    {"control", "control", "STR ", 0, "control: 'STR ' 128 and 'TEXT' 128, opened before and after the cases"},
    /* 'lang': DetermineLocalization (CoreResources), every open; F-33 */
    TC("lang-a-empty", "lang", V_EMPTY, "(a) zero bytes"),
    TC("lang-b-short", "lang", V_SHORT, "(b) 0x33 bytes, count 1: one byte short of the 0x34-byte header"),
    TC("lang-c-offfar", "lang", V_OFF_FAR, "(c) count 1, walk offset 0x7FFFFFF0"),
    TC("lang-c-offjust", "lang", V_OFF_JUST, "(c) count 1, the walk starts exactly at the end (F-33 check boundary)"),
    TC("lang-c-passff", "lang", V_PASS_FF, "(c) passes the F-33 check; every other byte 0xFF"),
    TC("lang-d-countmax", "lang", V_COUNT_MAX, "(d) count 0xFFFFFFFF, one entry that passes the F-33 check"),
    TC("lang-e-rand128", "lang", V_RAND1, "(e) 128 random bytes"),
    TC("lang-e-rand1k", "lang", V_RAND2, "(e) 1024 random bytes"),
    TC("lang-f-text", "lang", V_TEXT, "(f) plain text"),
    /* 'FOND': font registration (FontObjectsBundle), files with a 'FOND'; F-34 */
    TC("FOND-a-empty", "FOND", V_EMPTY, "(a) zero bytes"),
    TC("FOND-b-short", "FOND", V_SHORT, "(b) 51 bytes of a valid header"),
    TC("FOND-c-offfar", "FOND", V_OFF_FAR, "(c) width, kerning and style offsets 0x7FFFFFF0"),
    TC("FOND-c-offjust", "FOND", V_OFF_JUST, "(c) width, kerning and style offsets at the end"),
    TC("FOND-c-offneg", "FOND", V_OFF_NEG, "(c) width, kerning and style offsets 0xFFFFFFF0"),
    TC("FOND-c-stylein", "FOND", V_STYLE_IN, "(c) style table inside; its offset, indexes and string count point out"),
    TC("FOND-d-assocmax", "FOND", V_COUNT_MAX, "(d) font association count 65536, one entry present"),
    TC("FOND-e-rand60", "FOND", V_RAND1, "(e) 60 random bytes"),
    TC("FOND-e-rand256", "FOND", V_RAND2, "(e) 256 random bytes"),
    TC("FOND-f-text", "FOND", V_TEXT, "(f) plain text"),
    TC("FOND-f-private", "FOND", V_PRIVATE, "(f) F-34's shape: 60 bytes, ID -128, '.'-name, style offset far out"),
    TC("FOND-ok", "FOND", V_OK, "valid FOND and FONT: the registration path's own control"),
    /* 'FONT': read by font registration through a valid FOND that points at it */
    TC("FONT-a-empty", "FONT", V_EMPTY, "(a) zero bytes, named by a valid FOND"),
    TC("FONT-b-short", "FONT", V_SHORT, "(b) 25 bytes: one short of the 26-byte header"),
    TC("FONT-c-owtfar", "FONT", V_OFF_FAR, "(c) offset/width table 0x7FFF words on"),
    TC("FONT-c-owtneg", "FONT", V_OFF_NEG, "(c) offset/width table location 0xFFFF"),
    TC("FONT-d-countmax", "FONT", V_COUNT_MAX, "(d) characters 0..0xFFFF, rowWords and height 0x7FFF"),
    TC("FONT-e-rand40", "FONT", V_RAND1, "(e) 40 random bytes"),
    TC("FONT-e-rand256", "FONT", V_RAND2, "(e) 256 random bytes"),
    TC("FONT-f-text", "FONT", V_TEXT, "(f) plain text"),
    /* 'sfnt': read by font registration through a valid FOND (size 0 = outline) */
    TC("sfnt-a-empty", "sfnt", V_EMPTY, "(a) zero bytes, named by a valid FOND"),
    TC("sfnt-b-short", "sfnt", V_SHORT, "(b) 11 bytes: one short of the 12-byte offset table"),
    TC("sfnt-c-offfar", "sfnt", V_OFF_FAR, "(c) one table ('head') at offset 0x7FFFFFF0"),
    TC("sfnt-c-offjust", "sfnt", V_OFF_JUST, "(c) one table ('head') that starts at the end"),
    TC("sfnt-c-lenhuge", "sfnt", V_LEN_HUGE, "(c) one table ('name') of length 0x7FFFFFFF"),
    TC("sfnt-d-tablesmax", "sfnt", V_COUNT_MAX, "(d) 65535 tables, one present"),
    TC("sfnt-e-rand64", "sfnt", V_RAND1, "(e) 64 random bytes"),
    TC("sfnt-e-rand1k", "sfnt", V_RAND2, "(e) 1024 random bytes"),
    TC("sfnt-f-text", "sfnt", V_TEXT, "(f) plain text"),
    /* the Finder's bundle reading (way 2); opened here too */
    TC("BNDL-a-empty", "BNDL", V_EMPTY, "(a) zero bytes"),
    TC("BNDL-b-short", "BNDL", V_SHORT, "(b) 7 bytes: one short of the 8-byte header"),
    TC("BNDL-c-missing", "BNDL", V_MISSING, "(c) maps 'ICN#' and 'FREF' to IDs that do not exist"),
    TC("BNDL-d-countmax", "BNDL", V_COUNT_MAX, "(d) 65536 types, the first with 65536 mappings; one present"),
    TC("BNDL-e-rand64", "BNDL", V_RAND1, "(e) 64 random bytes"),
    TC("BNDL-f-text", "BNDL", V_TEXT, "(f) plain text"),
    TC("FREF-a-empty", "FREF", V_EMPTY, "(a) zero bytes"),
    TC("FREF-b-short", "FREF", V_SHORT, "(b) 5 bytes: one short of type and local ID"),
    TC("FREF-c-namepast", "FREF", V_OFF_FAR, "(c) file-name length 255, no bytes"),
    TC("FREF-e-rand32", "FREF", V_RAND1, "(e) 32 random bytes"),
    TC("FREF-f-text", "FREF", V_TEXT, "(f) plain text"),
    TC("ICN#-a-empty", "ICN#", V_EMPTY, "(a) zero bytes"),
    TC("ICN#-b-short", "ICN#", V_SHORT, "(b) 255 bytes of 0xFF: one short of 256"),
    TC("ICN#-e-rand", "ICN#", V_RAND1, "(e) 256 random bytes"),
    TC("ICN#-f-text", "ICN#", V_TEXT, "(f) plain text"),
    TC("ICN#-g-oversize", "ICN#", V_OVERSIZE, "(g) 1024 random bytes: four times the format"),
    TC("ics#-a-empty", "ics#", V_EMPTY, "(a) zero bytes"),
    TC("ics#-b-short", "ics#", V_SHORT, "(b) 63 bytes of 0xFF: one short of 64"),
    TC("ics#-e-rand", "ics#", V_RAND1, "(e) 64 random bytes"),
    TC("ics#-f-text", "ics#", V_TEXT, "(f) plain text"),
    TC("ics#-g-oversize", "ics#", V_OVERSIZE, "(g) 256 random bytes: four times the format"),
    TC("icl8-a-empty", "icl8", V_EMPTY, "(a) zero bytes"),
    TC("icl8-b-short", "icl8", V_SHORT, "(b) 1023 bytes of 0xFF: one short of 1024"),
    TC("icl8-e-rand", "icl8", V_RAND1, "(e) 1024 random bytes"),
    TC("icl8-f-text", "icl8", V_TEXT, "(f) plain text"),
    TC("icl8-g-oversize", "icl8", V_OVERSIZE, "(g) 4096 random bytes: four times the format"),
    TC("icl4-a-empty", "icl4", V_EMPTY, "(a) zero bytes"),
    TC("icl4-b-short", "icl4", V_SHORT, "(b) 511 bytes of 0xFF: one short of 512"),
    TC("icl4-e-rand", "icl4", V_RAND1, "(e) 512 random bytes"),
    TC("icl4-f-text", "icl4", V_TEXT, "(f) plain text"),
    TC("icl4-g-oversize", "icl4", V_OVERSIZE, "(g) 2048 random bytes: four times the format"),
    TC("ics8-a-empty", "ics8", V_EMPTY, "(a) zero bytes"),
    TC("ics8-b-short", "ics8", V_SHORT, "(b) 255 bytes of 0xFF: one short of 256"),
    TC("ics8-e-rand", "ics8", V_RAND1, "(e) 256 random bytes"),
    TC("ics8-f-text", "ics8", V_TEXT, "(f) plain text"),
    TC("ics8-g-oversize", "ics8", V_OVERSIZE, "(g) 1024 random bytes: four times the format"),
    TC("ics4-a-empty", "ics4", V_EMPTY, "(a) zero bytes"),
    TC("ics4-b-short", "ics4", V_SHORT, "(b) 127 bytes of 0xFF: one short of 128"),
    TC("ics4-e-rand", "ics4", V_RAND1, "(e) 128 random bytes"),
    TC("ics4-f-text", "ics4", V_TEXT, "(f) plain text"),
    TC("ics4-g-oversize", "ics4", V_OVERSIZE, "(g) 512 random bytes: four times the format"),
    /* the resource map itself: LoadDirectory / RsrcDir_New (Resources), every open */
    MC("map-empty", M_EMPTY, "a resource fork of zero bytes"),
    MC("map-tiny", M_TINY, "15 random bytes: shorter than the fork header"),
    MC("map-zero", M_ZERO, "256 zero bytes"),
    MC("map-dataoff-past", M_DATAOFF_PAST, "header: data offset past the end of the fork"),
    MC("map-mapoff-past", M_MAPOFF_PAST, "header: map offset 0x7FFFFFF0"),
    MC("map-maplen-huge", M_MAPLEN_HUGE, "header: map length 0x7FFFFFFF"),
    MC("map-datalen-huge", M_DATALEN_HUGE, "header: data length 0x7FFFFFFF"),
    MC("map-maplen-small", M_MAPLEN_SMALL, "header: map length 4, shorter than the map's own header"),
    MC("map-copy-differs", M_COPY_DIFFERS, "the map's copy of the header is zero"),
    MC("map-overlap", M_OVERLAP, "header: the map starts where the data starts"),
    MC("map-tl-off", M_TL_OFF, "map: type-list offset 0xFFF0"),
    MC("map-nl-off", M_NL_OFF, "map: name-list offset 0xFFF0"),
    MC("map-typecount-max", M_TYPECOUNT_MAX, "type list: 32767 types, two present"),
    MC("map-typecount-none", M_TYPECOUNT_NONE, "type list: count 0xFFFF (no types), entries still present"),
    MC("map-refcount-max", M_REFCOUNT_MAX, "first type: 65536 references, one present"),
    MC("map-reflist-off", M_REFLIST_OFF, "first type: reference-list offset 0xFFF0"),
    MC("map-reflist-loop", M_REFLIST_LOOP, "first type: reference-list offset 0 (points at the type list)"),
    MC("map-ref-data-past", M_REF_DATA_PAST, "first reference: data offset 0xFFFFF0"),
    MC("map-ref-len-huge", M_REF_LEN_HUGE, "first resource: length word 0x7FFFFFFF"),
    MC("map-name-off-past", M_NAME_OFF_PAST, "first reference: name offset 0x7FF0"),
    MC("map-name-len-past", M_NAME_LEN_PAST, "the last name's length byte is 255"),
    MC("map-readonly", M_READONLY, "map attributes 0x0080 (read-only)"),
    MC("map-attrs-all", M_ATTRS_ALL, "map attributes 0xFFFF"),
    MC("map-res-attrs-all", M_RES_ATTRS_ALL, "every resource's attributes 0xFF (preload, compressed, ...)"),
    MC("map-dup-ids", M_DUP_IDS, "two 'STR ' resources with ID 128"),
    MC("map-dup-types", M_DUP_TYPES, "the type list names 'STR ' twice"),
    MC("map-random-body", M_RANDOM_BODY, "valid header and map header; type list onwards random"),
    MC("map-random-fork", M_RANDOM_FORK, "512 random bytes"),
    /* compressed resources: RsrcDir_LoadCompressedData (Resources), when one is loaded */
    CC("cmp8-sig", C8_SIG, "compressed attribute, version 8, bad signature"),
    CC("cmp8-hlen0", C8_HLEN0, "version 8, header length 0"),
    CC("cmp8-hlenmax", C8_HLENMAX, "version 8, header length 0xFFFF"),
    CC("cmp8-usize0", C8_USIZE0, "version 8, decompressed size 0"),
    CC("cmp8-usizemax", C8_USIZEMAX, "version 8, decompressed size 0xFFFFFFFF"),
    CC("cmp8-usizebig", C8_USIZEBIG, "version 8, decompressed size 256 MB"),
    CC("cmp8-trunc", C8_TRUNC, "version 8, header only, decompressed size 4096"),
    CC("cmp8-short", C8_SHORT, "version 8, 8 bytes: shorter than the header"),
    CC("cmp8-random", C8_RANDOM, "version 8, 256 random bytes to decompress to 4096"),
    CC("cmp8-dcmpid", C8_DCMPID, "version 8, decompressor ID 0x7FFF"),
    CC("cmp9-usizemax", C9_USIZEMAX, "version 9, decompressed size 0xFFFFFFFF"),
    CC("cmp9-trunc", C9_TRUNC, "version 9, header only, decompressed size 4096"),
    CC("cmp9-random", C9_RANDOM, "version 9, 256 random bytes to decompress to 4096"),
    CC("cmp9-dcmpid", C9_DCMPID, "version 9, decompressor ID 0x7FFF"),
    CC("cmp9-table", C9_TABLE, "version 9, byte-table size and flags 0xFF"),
    CC("cmp-ver7", C_VER7, "unknown version 7"),
    CC("cmp-verff", C_VERFF, "unknown version 0xFF"),
    CC("cmp-preload", C_PRELOAD, "version 8 random, compressed and preload: loaded by the open itself"),
    CC("cmp-notcmp", C_NOTCMP, "compressed attribute on plain text"),
};
#define N_CASES (sizeof k_cases / sizeof k_cases[0])

/* Payload of a type case. Returns the length written to x (x holds at least 4096 bytes). */
static size_t icon_size(const char *t)
{
    if (!memcmp(t, "ICN#", 4) || !memcmp(t, "ics8", 4))
        return 256;
    if (!memcmp(t, "ics#", 4))
        return 64;
    if (!memcmp(t, "icl8", 4))
        return 1024;
    if (!memcmp(t, "icl4", 4))
        return 512;
    return 128; /* ics4 */
}

static size_t put_text(uint8_t *x)
{
    memcpy(x, k_text, sizeof k_text - 1);
    return sizeof k_text - 1;
}

static size_t p_lang(int v, const char *nm, uint8_t *x)
{
    memset(x, 0, 0x60);
    switch (v) {
    case V_SHORT:
        ch_wr32(x + 0x28, 1);
        return 0x33;
    case V_OFF_FAR:
        ch_wr32(x + 0x28, 1);
        ch_wr32(x + 0x30, 0x7FFFFFF0u);
        return 0x60;
    case V_OFF_JUST: /* p = 0x2C + 0x34 = 0x60 = the length */
        ch_wr32(x + 0x28, 1);
        ch_wr32(x + 0x30, 0x34);
        return 0x60;
    case V_PASS_FF: /* p = 0x2C; u16(p+0x18) + 10 <= n - p; u16(p+0x1A) <= n - p */
        memset(x, 0xFF, 0x60);
        ch_wr32(x + 0x28, 1);
        ch_wr32(x + 0x30, 0);
        ch_wr16(x + 0x44, 0x20);
        ch_wr16(x + 0x46, 0x30);
        return 0x60;
    case V_COUNT_MAX:
        ch_wr32(x + 0x28, 0xFFFFFFFFu);
        ch_wr32(x + 0x30, 0);
        ch_wr16(x + 0x44, 0x10);
        ch_wr16(x + 0x46, 0x10);
        return 0x60;
    case V_RAND1:
        rnd_fill(x, 128, nm);
        return 128;
    case V_RAND2:
        rnd_fill(x, 1024, nm);
        return 1024;
    case V_TEXT:
        return put_text(x);
    }
    return 0;
}

/* FOND fixed header (52 bytes) and a one-entry font association table: 60 bytes. */
static size_t fond_base(uint8_t *x, uint16_t fam, uint16_t size, uint16_t font_id)
{
    memset(x, 0, 60);
    ch_wr16(x + 2, fam);     /* ffFamID */
    ch_wr16(x + 4, 0x20);    /* ffFirstChar */
    ch_wr16(x + 6, 0x7E);    /* ffLastChar */
    ch_wr16(x + 50, 2);      /* ffVersion */
    ch_wr16(x + 52, 0);      /* association entries - 1 */
    ch_wr16(x + 54, size);   /* fontSize (0: outline, 'sfnt') */
    ch_wr16(x + 56, 0);      /* fontStyle */
    ch_wr16(x + 58, font_id);
    return 60;
}

static void fond_offsets(uint8_t *x, uint32_t w, uint32_t k, uint32_t s)
{
    ch_wr32(x + 16, w); /* ffWTabOff */
    ch_wr32(x + 20, k); /* ffKernOff */
    ch_wr32(x + 24, s); /* ffStylOff */
}

static size_t p_fond(int v, const char *nm, uint16_t fam, uint8_t *x)
{
    size_t n = fond_base(x, fam, 12, fam);
    switch (v) {
    case V_SHORT:
        return 51;
    case V_OFF_FAR:
        fond_offsets(x, 0x7FFFFFF0u, 0x7FFFFFF0u, 0x7FFFFFF0u);
        return n;
    case V_OFF_JUST:
        fond_offsets(x, 60, 60, 60);
        return n;
    case V_OFF_NEG:
        fond_offsets(x, 0xFFFFFFF0u, 0xFFFFFFF0u, 0xFFFFFFF0u);
        return n;
    case V_STYLE_IN: /* style table at 60: class, glyph-encoding offset, reserved, 48 indexes; strings */
        fond_offsets(x, 0, 0, 60);
        ch_wr16(x + 60, 0xFFFF);
        ch_wr32(x + 62, 0x7FFFFFF0u);
        ch_wr32(x + 66, 0xFFFFFFFFu);
        memset(x + 70, 0x7F, 48);
        ch_wr16(x + 118, 0xFFFF); /* string count */
        return 120;
    case V_COUNT_MAX:
        ch_wr16(x + 52, 0xFFFF);
        return n;
    case V_RAND1:
        rnd_fill(x, 60, nm);
        return 60;
    case V_RAND2:
        rnd_fill(x, 256, nm);
        return 256;
    case V_TEXT:
        return put_text(x);
    case V_PRIVATE: /* 60 bytes, style offset far out (the value is ours, not MacBench's) */
        fond_offsets(x, 0, 0, 0x13F60011u);
        return n;
    case V_OK:
        return n;
    }
    return 0;
}

/* A minimal valid bitmap font: one character ('A', 8 x 1), 40 bytes. */
static size_t font_ok(uint8_t *x)
{
    memset(x, 0, 40);
    ch_wr16(x + 0, 0x9000);  /* fontType: proportional */
    ch_wr16(x + 2, 0x41);    /* firstChar */
    ch_wr16(x + 4, 0x41);    /* lastChar */
    ch_wr16(x + 6, 8);       /* widMax */
    ch_wr16(x + 12, 8);      /* fRectWidth */
    ch_wr16(x + 14, 1);      /* fRectHeight */
    ch_wr16(x + 16, 9);      /* owTLoc: words from here to the offset/width table (byte 34) */
    ch_wr16(x + 18, 1);      /* ascent */
    ch_wr16(x + 24, 1);      /* rowWords */
    ch_wr16(x + 26, 0xFF00); /* bit image */
    ch_wr16(x + 28, 0);      /* location table: 'A', missing symbol, end */
    ch_wr16(x + 30, 8);
    ch_wr16(x + 32, 8);
    ch_wr16(x + 34, 0x0008); /* offset/width table */
    ch_wr16(x + 36, 0x0008);
    ch_wr16(x + 38, 0xFFFF);
    return 40;
}

static size_t p_font(int v, const char *nm, uint8_t *x)
{
    size_t n = font_ok(x);
    switch (v) {
    case V_EMPTY:
        return 0;
    case V_SHORT:
        return 25;
    case V_OFF_FAR:
        ch_wr16(x + 16, 0x7FFF);
        return n;
    case V_OFF_NEG:
        ch_wr16(x + 16, 0xFFFF);
        return n;
    case V_COUNT_MAX:
        ch_wr16(x + 2, 0);
        ch_wr16(x + 4, 0xFFFF);
        ch_wr16(x + 14, 0x7FFF);
        ch_wr16(x + 24, 0x7FFF);
        return n;
    case V_RAND1:
        rnd_fill(x, 40, nm);
        return 40;
    case V_RAND2:
        rnd_fill(x, 256, nm);
        return 256;
    case V_TEXT:
        return put_text(x);
    case V_OK:
        return n;
    }
    return 0;
}

static size_t sfnt_table(uint8_t *x, uint16_t ntables, const char tag[4], uint32_t off, uint32_t len)
{
    memset(x, 0, 28);
    ch_wr32(x, 0x00010000u);
    ch_wr16(x + 4, ntables);
    memcpy(x + 12, tag, 4);
    ch_wr32(x + 20, off);
    ch_wr32(x + 24, len);
    return 28;
}

static size_t p_sfnt(int v, const char *nm, uint8_t *x)
{
    switch (v) {
    case V_SHORT:
        sfnt_table(x, 1, "head", 28, 0x36);
        return 11;
    case V_OFF_FAR:
        return sfnt_table(x, 1, "head", 0x7FFFFFF0u, 0x36);
    case V_OFF_JUST:
        return sfnt_table(x, 1, "head", 28, 0x36);
    case V_LEN_HUGE:
        sfnt_table(x, 1, "name", 28, 0x7FFFFFFFu);
        memset(x + 28, 0, 16);
        return 44;
    case V_COUNT_MAX:
        return sfnt_table(x, 0xFFFF, "head", 28, 0);
    case V_RAND1:
        rnd_fill(x, 64, nm);
        return 64;
    case V_RAND2:
        rnd_fill(x, 1024, nm);
        return 1024;
    case V_TEXT:
        return put_text(x);
    }
    return 0;
}

static size_t p_bndl(int v, const char *nm, uint8_t *x)
{
    memset(x, 0, 64);
    memcpy(x, "WSRx", 4);       /* owner signature */
    ch_wr16(x + 4, 0);          /* signature resource ID */
    switch (v) {
    case V_SHORT:
        return 7;
    case V_MISSING: /* two types, one mapping each: local ID 0 -> a resource that does not exist */
        ch_wr16(x + 6, 1);
        memcpy(x + 8, "ICN#", 4);
        ch_wr16(x + 12, 0);
        ch_wr16(x + 14, 0);
        ch_wr16(x + 16, 30000);
        memcpy(x + 18, "FREF", 4);
        ch_wr16(x + 22, 0);
        ch_wr16(x + 24, 0);
        ch_wr16(x + 26, 30001);
        return 28;
    case V_COUNT_MAX:
        ch_wr16(x + 6, 0xFFFF);
        memcpy(x + 8, "ICN#", 4);
        ch_wr16(x + 12, 0xFFFF);
        ch_wr16(x + 14, 0);
        ch_wr16(x + 16, 128);
        return 18;
    case V_RAND1:
        rnd_fill(x, 64, nm);
        return 64;
    case V_TEXT:
        return put_text(x);
    }
    return 0;
}

static size_t p_fref(int v, const char *nm, uint8_t *x)
{
    memset(x, 0, 32);
    memcpy(x, "APPL", 4);
    switch (v) {
    case V_SHORT:
        return 5;
    case V_OFF_FAR:
        x[6] = 255; /* file name: length 255, no bytes */
        return 7;
    case V_RAND1:
        rnd_fill(x, 32, nm);
        return 32;
    case V_TEXT:
        return put_text(x);
    }
    return 0;
}

static size_t p_icon(int v, const char *t, const char *nm, uint8_t *x)
{
    size_t sz = icon_size(t);
    switch (v) {
    case V_SHORT:
        memset(x, 0xFF, sz - 1);
        return sz - 1;
    case V_RAND1:
        rnd_fill(x, sz, nm);
        return sz;
    case V_OVERSIZE:
        rnd_fill(x, 4 * sz, nm);
        return 4 * sz;
    case V_TEXT:
        return put_text(x);
    }
    return 0;
}

/* Font cases need a family ID each; one per case keeps every family distinct. */
static uint16_t family_of(size_t index)
{
    return (uint16_t)(3100 + index);
}

/* The resource fork of a type case. *id and *plen: the resource under test. */
static void build_type(const wcase *c, size_t index, ch_buf *fork, int16_t *id, size_t *plen)
{
    static uint8_t x[4096], y[64];
    const char *t = c->type;
    uint16_t fam = family_of(index);
    wres r[2];
    size_t n = 0, len = 0;
    memset(r, 0, sizeof r);
    if (!memcmp(t, "lang", 4)) {
        len = p_lang(c->var, c->name, x);
        r[n++] = (wres){{'l', 'a', 'n', 'g'}, 128, 0, NULL, x, len};
    } else if (!memcmp(t, "FOND", 4)) {
        len = p_fond(c->var, c->name, fam, x);
        int16_t fid = c->var == V_PRIVATE ? -128 : (int16_t)fam;
        r[n++] = (wres){{'F', 'O', 'N', 'D'}, fid, 0, c->var == V_PRIVATE ? ".WSRPrivate" : c->name, x, len};
        if (c->var == V_OK)
            r[n++] = (wres){{'F', 'O', 'N', 'T'}, (int16_t)fam, 0, NULL, y, font_ok(y)};
    } else if (!memcmp(t, "FONT", 4) || !memcmp(t, "sfnt", 4)) {
        int outline = !memcmp(t, "sfnt", 4);
        len = outline ? p_sfnt(c->var, c->name, x) : p_font(c->var, c->name, x);
        size_t fl = fond_base(y, fam, outline ? 0 : 12, fam);
        r[n++] = (wres){{'F', 'O', 'N', 'D'}, (int16_t)fam, 0, c->name, y, fl};
        r[n].id = (int16_t)fam;
        memcpy(r[n].type, t, 4);
        r[n].data = x;
        r[n++].len = len;
    } else {
        if (!memcmp(t, "BNDL", 4))
            len = p_bndl(c->var, c->name, x);
        else if (!memcmp(t, "FREF", 4))
            len = p_fref(c->var, c->name, x);
        else
            len = p_icon(c->var, t, c->name, x);
        memcpy(r[n].type, t, 4);
        r[n].id = 128;
        r[n].data = x;
        r[n++].len = len;
    }
    /* the resource under test is the last one */
    *id = r[n - 1].id;
    *plen = r[n - 1].len;
    if (!memcmp(t, "FOND", 4)) { /* FOND-ok's FOND is first */
        *id = r[0].id;
        *plen = r[0].len;
    }
    fork_build(r, n, fork, NULL);
}

static const uint8_t k_str_one[] = "\x03one";
static const uint8_t k_text_two[] = "two\r";

static void build_map(const wcase *c, ch_buf *fork)
{
    wres r[3] = {
        {{'S', 'T', 'R', ' '}, 128, 0, "one", k_str_one, 4},
        {{'T', 'E', 'X', 'T'}, 129, 0, NULL, k_text_two, 4},
        {{'S', 'T', 'R', ' '}, 128, 0, NULL, k_str_one, 4},
    };
    wlayout L;
    switch (c->var) {
    case M_EMPTY:
        ch_buf_init(fork);
        return;
    case M_TINY:
        ch_buf_init(fork);
        ch_buf_zero(fork, 15);
        rnd_fill(fork->p, 15, c->name);
        return;
    case M_ZERO:
        ch_buf_init(fork);
        ch_buf_zero(fork, 256);
        return;
    case M_RANDOM_FORK:
        ch_buf_init(fork);
        ch_buf_zero(fork, 512);
        rnd_fill(fork->p, 512, c->name);
        return;
    case M_DUP_IDS: { /* STR 128, STR 128, TEXT 129: the builder groups by type */
        wres d[3] = {r[0], r[2], r[1]};
        fork_build(d, 3, fork, &L);
        return;
    }
    }
    fork_build(r, 2, fork, &L);
    uint8_t *f = fork->p;
    size_t len = fork->len;
    switch (c->var) {
    case M_DATAOFF_PAST: ch_wr32(f + 0, (uint32_t)len + 0x100); break;
    case M_MAPOFF_PAST: ch_wr32(f + 4, 0x7FFFFFF0u); break;
    case M_DATALEN_HUGE: ch_wr32(f + 8, 0x7FFFFFFFu); break;
    case M_MAPLEN_HUGE: ch_wr32(f + 12, 0x7FFFFFFFu); break;
    case M_MAPLEN_SMALL: ch_wr32(f + 12, 4); break;
    case M_COPY_DIFFERS: memset(f + L.map, 0, 16); break;
    case M_OVERLAP: ch_wr32(f + 4, (uint32_t)L.data); break;
    case M_TL_OFF: ch_wr16(f + L.map + 24, 0xFFF0); break;
    case M_NL_OFF: ch_wr16(f + L.map + 26, 0xFFF0); break;
    case M_TYPECOUNT_MAX: ch_wr16(f + L.tl, 0x7FFE); break;
    case M_TYPECOUNT_NONE: ch_wr16(f + L.tl, 0xFFFF); break;
    case M_REFCOUNT_MAX: ch_wr16(f + L.tl + 2 + 4, 0xFFFF); break;
    case M_REFLIST_OFF: ch_wr16(f + L.tl + 2 + 6, 0xFFF0); break;
    case M_REFLIST_LOOP: ch_wr16(f + L.tl + 2 + 6, 0); break;
    case M_REF_DATA_PAST: f[L.refs + 5] = 0xFF; f[L.refs + 6] = 0xFF; f[L.refs + 7] = 0xF0; break;
    case M_REF_LEN_HUGE: ch_wr32(f + L.data, 0x7FFFFFFFu); break;
    case M_NAME_OFF_PAST: ch_wr16(f + L.refs + 2, 0x7FF0); break;
    case M_NAME_LEN_PAST: f[L.names] = 255; break;
    case M_READONLY: ch_wr16(f + L.map + 22, 0x0080); break;
    case M_ATTRS_ALL: ch_wr16(f + L.map + 22, 0xFFFF); break;
    case M_RES_ATTRS_ALL: f[L.refs + 4] = 0xFF; f[L.refs + 12 + 4] = 0xFF; break;
    case M_DUP_TYPES: memcpy(f + L.tl + 2 + 8, "STR ", 4); break;
    case M_RANDOM_BODY: rnd_fill(f + L.tl, len - L.tl, c->name); break;
    }
}

/* Compressed-resource header, as publicly documented: signature 0xA89F6572, header length, version,
 * attributes (1 = compressed), decompressed size; then 6 bytes that depend on the version. Version 8
 * ("DonnBits"): working-buffer fraction, expansion-buffer size, decompressor ID, reserved. Version 9
 * ("GreggyBits"): decompressor ID, byte-table size, flags, reserved. */
static size_t cmp_hdr(uint8_t *x, uint32_t sig, uint16_t hlen, uint8_t ver, uint32_t usize, uint16_t dcmp)
{
    memset(x, 0, 18);
    ch_wr32(x, sig);
    ch_wr16(x + 4, hlen);
    x[6] = ver;
    x[7] = 0x01;
    ch_wr32(x + 8, usize);
    if (ver == 9)
        ch_wr16(x + 12, dcmp);
    else
        ch_wr16(x + 14, dcmp);
    return 18;
}

static void build_cmp(const wcase *c, ch_buf *fork, size_t *plen)
{
    static uint8_t x[512];
    const uint32_t SIG = 0xA89F6572u;
    size_t n = 0;
    uint8_t attrs = 0x01;
    switch (c->var) {
    case C8_SIG: n = cmp_hdr(x, 0x12345678u, 18, 8, 64, 0); break;
    case C8_HLEN0: n = cmp_hdr(x, SIG, 0, 8, 64, 0); break;
    case C8_HLENMAX: n = cmp_hdr(x, SIG, 0xFFFF, 8, 64, 0); break;
    case C8_USIZE0: n = cmp_hdr(x, SIG, 18, 8, 0, 0); break;
    case C8_USIZEMAX: n = cmp_hdr(x, SIG, 18, 8, 0xFFFFFFFFu, 0); break;
    case C8_USIZEBIG: n = cmp_hdr(x, SIG, 18, 8, 0x10000000u, 0); break;
    case C8_TRUNC: n = cmp_hdr(x, SIG, 18, 8, 4096, 0); break;
    case C8_SHORT: cmp_hdr(x, SIG, 18, 8, 4096, 0); n = 8; break;
    case C8_RANDOM:
    case C_PRELOAD: n = cmp_hdr(x, SIG, 18, 8, 4096, 0); break;
    case C8_DCMPID: n = cmp_hdr(x, SIG, 18, 8, 4096, 0x7FFF); break;
    case C9_USIZEMAX: n = cmp_hdr(x, SIG, 18, 9, 0xFFFFFFFFu, 2); break;
    case C9_TRUNC: n = cmp_hdr(x, SIG, 18, 9, 4096, 2); break;
    case C9_RANDOM: n = cmp_hdr(x, SIG, 18, 9, 4096, 2); break;
    case C9_DCMPID: n = cmp_hdr(x, SIG, 18, 9, 4096, 0x7FFF); break;
    case C9_TABLE: n = cmp_hdr(x, SIG, 18, 9, 4096, 2); x[14] = 0xFF; x[15] = 0xFF; break;
    case C_VER7: n = cmp_hdr(x, SIG, 18, 7, 4096, 0); break;
    case C_VERFF: n = cmp_hdr(x, SIG, 18, 0xFF, 4096, 0); break;
    case C_NOTCMP: n = put_text(x); break;
    }
    /* payloads after the header */
    switch (c->var) {
    case C8_SIG: case C8_HLEN0: case C8_HLENMAX: case C8_USIZE0: case C8_USIZEMAX: case C8_USIZEBIG:
    case C8_DCMPID: case C9_USIZEMAX: case C9_DCMPID: case C_VER7: case C_VERFF:
        rnd_fill(x + n, 64, c->name);
        n += 64;
        break;
    case C8_RANDOM: case C9_RANDOM: case C9_TABLE: case C_PRELOAD:
        rnd_fill(x + n, 256, c->name);
        n += 256;
        break;
    }
    if (c->var == C_PRELOAD)
        attrs = 0x05;
    wres r[2] = {
        {{'S', 'T', 'R', ' '}, 128, 0, NULL, k_str_one, 4},
        {{'W', 'S', 'R', 'c'}, 128, attrs, NULL, x, n},
    };
    *plen = n;
    fork_build(r, 2, fork, NULL);
}

static const uint8_t k_ctl_str[] = "\x0cWS-R control";
static const uint8_t k_ctl_text[] = "control\r";

static void build_control(ch_buf *fork)
{
    wres r[2] = {
        {{'S', 'T', 'R', ' '}, 128, 0, NULL, k_ctl_str, 13},
        {{'T', 'E', 'X', 'T'}, 128, 0, NULL, k_ctl_text, 8},
    };
    fork_build(r, 2, fork, NULL);
}

/* Build case i. *id / *plen: the resource under test (0 / 0 for map cases). */
static void build_case(size_t i, ch_buf *fork, int16_t *id, size_t *plen)
{
    const wcase *c = &k_cases[i];
    *id = 0;
    *plen = 0;
    if (!strcmp(c->family, "type"))
        build_type(c, i, fork, id, plen);
    else if (!strcmp(c->family, "map"))
        build_map(c, fork);
    else if (!strcmp(c->family, "compressed")) {
        *id = 128;
        build_cmp(c, fork, plen);
    } else {
        *id = 128;
        *plen = 13;
        build_control(fork);
    }
}

/* ------------------------------------------------------------------ gen / list */

static int is_excluded(const char *name, char **ex, int nex, int *used)
{
    for (int k = 0; k < nex; k++)
        if (!strcmp(ex[k], name)) {
            used[k] = 1;
            return 1;
        }
    return 0;
}

static int cmd_list(void)
{
    printf("# %u WS-R cases (seed %08X)\n", (unsigned)N_CASES, (unsigned)g_seed);
    for (size_t i = 0; i < N_CASES; i++)
        printf("%-20s %-10s %-4s  %s\n", k_cases[i].name, k_cases[i].family, k_cases[i].type, k_cases[i].desc);
    return 0;
}

static int cmd_gen(const char *outdir, char **ex, int nex, int only)
{
    int *used = (int *)calloc(nex ? (size_t)nex : 1, sizeof *used);
    for (int k = 0; k < nex; k++) {
        int known = 0;
        for (size_t i = 1; i < N_CASES; i++) /* the control cannot be excluded */
            known |= !strcmp(ex[k], k_cases[i].name);
        if (!known) {
            fprintf(stderr, "wssrsrc: %s %s: no such case\n", only ? "--only" : "--exclude", ex[k]);
            free(used);
            return 2;
        }
    }
    int nexcluded = 0;
    if (ch_mkdirs(outdir) != 0) {
        fprintf(stderr, "wssrsrc: cannot create %s\n", outdir);
        free(used);
        return 2;
    }
    ch_buf tsv, list;
    ch_buf_init(&tsv);
    ch_buf_init(&list);
    char line[512];
    int n = snprintf(line, sizeof line,
                     "# WS-R cases, generated by wssrsrc (seed %08X). Columns: name, family, type, id, "
                     "len, status, rsrc_sha256, description\n", (unsigned)g_seed);
    ch_buf_put(&tsv, line, (size_t)n);
    int rc = 0, written = 0;
    for (size_t i = 0; i < N_CASES && rc == 0; i++) {
        const wcase *c = &k_cases[i];
        ch_buf fork, mb;
        int16_t id;
        size_t plen;
        build_case(i, &fork, &id, &plen);
        char hex[65];
        ch_sha256_hex(fork.p, fork.len, hex);
        int listed = is_excluded(c->name, ex, nex, used);
        int excluded = only ? i > 0 && !listed : listed;
        nexcluded += excluded;
        char idtxt[16];
        if (!strcmp(c->family, "map"))
            snprintf(idtxt, sizeof idtxt, "-");
        else
            snprintf(idtxt, sizeof idtxt, "%d", (int)id);
        n = snprintf(line, sizeof line, "%s\t%s\t%s\t%s\t%lu\t%s\t%s\t%s\n", c->name, c->family, c->type, idtxt,
                     (unsigned long)plen, excluded ? "excluded" : "run", hex, c->desc);
        ch_buf_put(&tsv, line, (size_t)n);
        if (!excluded) {
            if (ch_macbinary2(c->name, "rsrc", "RSED", NULL, 0, fork.p, fork.len, &mb) != 0) {
                fprintf(stderr, "wssrsrc: bad case name %s\n", c->name);
                rc = 2;
            } else {
                snprintf(line, sizeof line, "%s.bin", c->name);
                char *path = ch_path_join(outdir, line);
                if (ch_write_file(path, mb.p, mb.len) != 0) {
                    fprintf(stderr, "wssrsrc: cannot write %s\n", path);
                    rc = 2;
                }
                free(path);
                ch_buf_free(&mb);
                written++;
            }
            if (i > 0) { /* the control is opened by its fixed name, not from the list */
                ch_buf_put(&list, c->name, strlen(c->name));
                ch_buf_u8(&list, '\r');
            }
        }
        ch_buf_free(&fork);
    }
    if (rc == 0) {
        ch_buf mb;
        char *p = ch_path_join(outdir, "cases.tsv");
        if (ch_write_file(p, tsv.p, tsv.len) != 0)
            rc = 2;
        free(p);
        ch_macbinary2("WSR List", "TEXT", "ttxt", list.p, list.len, NULL, 0, &mb);
        p = ch_path_join(outdir, "WSR List.bin");
        if (ch_write_file(p, mb.p, mb.len) != 0)
            rc = 2;
        free(p);
        ch_buf_free(&mb);
        if (rc)
            fprintf(stderr, "wssrsrc: cannot write cases.tsv or WSR List.bin in %s\n", outdir);
        else
            printf("wssrsrc: %d files (%u cases, %d excluded) in %s\n", written, (unsigned)N_CASES, nexcluded,
                   outdir);
    }
    ch_buf_free(&tsv);
    ch_buf_free(&list);
    free(used);
    return rc;
}

/* ------------------------------------------------------------------ verdict */

typedef struct {
    char name[40];
    int run;      /* status "run" */
    int begun;    /* BEGIN-FILE seen */
    int done;     /* FILE line seen */
    int pass;     /* the FILE line ends "-> PASS" */
    char detail[200];
    int nub;      /* other nub messages while this file was the last one begun (result.json) */
    int serious;  /* of those, panic or unhandled-exception lines: these fail the file */
    int halts;    /* task halts (0x044d) in the same span: these fail the file */
    char nubmsg[160];  /* the first serious message, else the first message */
} vrow;

static int field_after(const char *line, const char *tag, char *name, size_t cap, const char **rest);

static vrow *find_vrow(vrow *rows, size_t n, const char *name)
{
    for (size_t k = 0; k < n; k++)
        if (!strcmp(rows[k].name, name))
            return &rows[k];
    return NULL;
}

/* A nub message that fails the file it is pinned on: a panic or an unhandled exception. Other
 * messages (debug asserts, DebugStr text) are 0x0451 PrintfMsg traffic, kept apart from failures
 * (Rule 14, design section 4.2) and reported as notes. */
static int is_serious(const char *msg)
{
    return strstr(msg, "PANIC") || strstr(msg, "TCoreServer") || strstr(msg, "Unhandled");
}

/* result.json beside the report: its events are in arrival order, so every message that is not the
 * runner's own, and every task halt, is pinned on the file the runner began last. Returns the number of
 * messages and halts pinned, or -1 when there is no readable result.json. */
static long attribute_events(const char *report_path, vrow *rows, size_t nrows)
{
    char *dir = ch_dirname(report_path);
    char *path = ch_path_join(dir, "result.json");
    free(dir);
    ch_buf b;
    int rc = ch_read_file(path, &b);
    free(path);
    if (rc != 0)
        return -1;
    char err[200];
    cj_value *res = cj_parse((const char *)b.p, b.len, err, sizeof err);
    ch_buf_free(&b);
    const cj_value *ev = res ? cj_get(res, "events") : NULL;
    if (!ev || ev->type != CJ_ARRAY) {
        cj_free(res);
        return -1;
    }
    long pinned = 0;
    vrow *cur = NULL;
    for (size_t i = 0; i < ev->count; i++) {
        const cj_value *e = &ev->items[i];
        const cj_value *dup = cj_get(e, "duplicate");
        const char *type = cj_str(cj_get(e, "type_hex"));
        if ((dup && dup->type == CJ_TRUE) || !type)
            continue;
        if (!strcmp(type, "0x044d")) {
            if (cur) {
                cur->halts++;
                pinned++;
            }
            continue;
        }
        const char *msg = cj_str(cj_get(e, "msg"));
        if (strcmp(type, "0x0451") != 0 || !msg)
            continue;
        char nm[40];
        if (!strncmp(msg, "[CST] ", 6)) {
            if (!strncmp(msg, "[CST] WSR-0", 11) && field_after(msg, " BEGIN-FILE ", nm, sizeof nm, NULL))
                cur = find_vrow(rows, nrows, nm);
            continue;
        }
        if (!cur)
            continue;
        int serious = is_serious(msg);
        if (cur->nub++ == 0 || (serious && cur->serious == 0)) {
            snprintf(cur->nubmsg, sizeof cur->nubmsg, "%s", msg);
            for (char *c = cur->nubmsg; *c; c++)
                if ((unsigned char)*c < 0x20)
                    *c = ' ';
        }
        cur->serious += serious;
        pinned++;
    }
    cj_free(res);
    return pinned;
}

/* "[CST] WSR-02 FILE <name> <fields> -> PASS" */
static int field_after(const char *line, const char *tag, char *name, size_t cap, const char **rest)
{
    const char *p = strstr(line, tag);
    if (!p)
        return 0;
    p += strlen(tag);
    size_t k = 0;
    while (p[k] && p[k] != ' ' && k + 1 < cap) {
        name[k] = p[k];
        k++;
    }
    name[k] = 0;
    if (rest)
        *rest = p + k;
    return k > 0;
}

static int str_has(const cj_value *arr, const char *needle)
{
    if (!arr || arr->type != CJ_ARRAY)
        return 0;
    for (size_t i = 0; i < arr->count; i++) {
        const char *s = cj_str(&arr->items[i]);
        if (s && strstr(s, needle))
            return 1;
    }
    return 0;
}

static int cmd_verdict(const char *tsv_path, const char *report_path)
{
    ch_buf tb, rb;
    if (ch_read_file(tsv_path, &tb) != 0 || ch_read_file(report_path, &rb) != 0) {
        fprintf(stderr, "wssrsrc: cannot read %s or %s\n", tsv_path, report_path);
        return 2;
    }
    ch_buf_u8(&tb, 0);
    size_t cap = 0, nrows = 0;
    vrow *rows = NULL;
    for (char *s = (char *)tb.p, *nl; *s; s = nl ? nl + 1 : s + strlen(s)) {
        nl = strchr(s, '\n');
        if (nl)
            *nl = 0;
        if (*s == '#' || !*s)
            continue;
        char *tab = strchr(s, '\t');
        if (!tab || (size_t)(tab - s) >= sizeof rows[0].name)
            continue;
        if (nrows == cap) {
            cap = cap ? 2 * cap : 128;
            rows = (vrow *)ch_xrealloc(rows, cap * sizeof *rows);
        }
        vrow *r = &rows[nrows++];
        memset(r, 0, sizeof *r);
        memcpy(r->name, s, (size_t)(tab - s));
        r->run = strstr(tab, "\texcluded\t") == NULL;
        if (!nl)
            break;
    }
    char err[200];
    cj_value *rep = cj_parse((const char *)rb.p, rb.len, err, sizeof err);
    if (!rep || rep->type != CJ_OBJECT || nrows == 0) {
        fprintf(stderr, "wssrsrc: %s: %s\n", rep ? tsv_path : report_path,
                rep ? "no cases" : err);
        cj_free(rep);
        free(rows);
        ch_buf_free(&tb);
        ch_buf_free(&rb);
        return 2;
    }
    const cj_value *tel = cj_get(rep, "telemetry");
    int t_pass[4] = {0, 0, 0, 0}, t_seen[4] = {0, 0, 0, 0};
    for (size_t i = 0; tel && tel->type == CJ_ARRAY && i < tel->count; i++) {
        const char *line = cj_str(&tel->items[i]);
        char nm[40];
        const char *rest = NULL;
        if (!line || strncmp(line, "[CST] WSR-0", 11) != 0)
            continue;
        int t = line[11] - '0';
        if (t >= 1 && t <= 3 && strncmp(line + 12, " RESULT ", 8) == 0) {
            t_seen[t] = 1;
            t_pass[t] = strncmp(line + 20, "PASS", 4) == 0;
        } else if (field_after(line, " BEGIN-FILE ", nm, sizeof nm, NULL)) {
            for (size_t k = 0; k < nrows; k++)
                if (!strcmp(rows[k].name, nm))
                    rows[k].begun = 1;
        } else if (field_after(line, " FILE ", nm, sizeof nm, &rest)) {
            for (size_t k = 0; k < nrows; k++) {
                if (strcmp(rows[k].name, nm) != 0)
                    continue;
                rows[k].done = 1;
                rows[k].pass = strstr(rest, "-> PASS") != NULL;
                snprintf(rows[k].detail, sizeof rows[k].detail, "%s", rest[0] == ' ' ? rest + 1 : rest);
            }
        }
    }
    const cj_value *se = cj_get(rep, "suite_end_seen");
    const cj_value *halts = cj_get(rep, "task_halts_reported");
    const cj_value *unexp = cj_get(rep, "unexpected");
    const cj_value *other = cj_get(rep, "other_nub_messages");
    int suite_end = se && se->type == CJ_TRUE;
    int nhalts = halts && halts->type == CJ_NUMBER ? (int)halts->number : -1;
    int nunexp = unexp && unexp->type == CJ_ARRAY ? (int)unexp->count : -1;
    int panic = str_has(other, "TCoreServer") || str_has(other, "Unhandled");
    long pinned = attribute_events(report_path, rows, nrows);
    int fail = 0, nrun = 0, npass = 0, nnoted = 0;
    for (size_t k = 1; k < nrows; k++) { /* row 0 is the control: WSR-01 and WSR-03 judge it */
        vrow *r = &rows[k];
        if (!r->run) {
            printf("  %-20s EXCLUDED\n", r->name);
            continue;
        }
        nrun++;
        if (r->done && r->pass && !r->serious && !r->halts) {
            npass++;
            if (r->nub) {
                nnoted++;
                printf("  %-20s PASS  with %d debug message(s), not a failure; first: %s\n", r->name, r->nub,
                       r->nubmsg);
            }
            continue;
        }
        fail = 1;
        if (r->done && r->pass)
            printf("  %-20s FAIL  the runner passed it, but the system reported a panic or task halt meanwhile\n",
                   r->name);
        else if (r->done)
            printf("  %-20s FAIL  %s\n", r->name, r->detail);
        else if (r->begun)
            printf("  %-20s FAIL  the runner began this file and never finished it: the system died or hung here\n",
                   r->name);
        else
            printf("  %-20s FAIL  not reached\n", r->name);
        if (r->nub || r->halts)
            printf("  %-20s       nub: %d message(s) (%d panic or unhandled), %d task halt(s); first: %s\n", "",
                   r->nub, r->serious, r->halts, r->nub ? r->nubmsg : "-");
    }
    if (pinned < 0)
        printf("  (no result.json beside the report: messages not pinned on files)\n");
    for (int t = 1; t <= 3; t++)
        if (!t_seen[t] || !t_pass[t]) {
            fail = 1;
            printf("  WSR-0%d %s\n", t, t_seen[t] ? "FAIL" : "missing");
        }
    if (!suite_end) {
        fail = 1;
        printf("  SUITE END not seen\n");
    }
    if (nhalts != 0) {
        fail = 1;
        printf("  task halts reported to the nub: %d\n", nhalts);
    }
    if (nunexp != 0) {
        fail = 1;
        printf("  unexpected unhandled-exception messages: %d\n", nunexp);
    }
    if (panic) {
        fail = 1;
        printf("  a TCoreServer or unhandled-exception line among the other nub messages\n");
    }
    printf("WS-R: %d of %d case files passed (%d of them with debug messages); %u excluded\n", npass, nrun, nnoted,
           (unsigned)(nrows - 1 - (size_t)nrun));
    printf("VERDICT %s\n", fail ? "FAIL" : "PASS");
    cj_free(rep);
    free(rows);
    ch_buf_free(&tb);
    ch_buf_free(&rb);
    return fail ? 1 : 0;
}

/* ------------------------------------------------------------------ main */

static int usage(void)
{
    fprintf(stderr, "usage: wssrsrc gen OUTDIR [--seed HEX] [--exclude NAME]... | [--only NAME]...\n"
                    "       wssrsrc list\n"
                    "       wssrsrc verdict CASES_TSV CST_REPORT_JSON\n");
    return 2;
}

int main(int argc, char **argv)
{
    ch_set_progname("wssrsrc");
    if (argc < 2)
        return usage();
    if (!strcmp(argv[1], "list") && argc == 2)
        return cmd_list();
    if (!strcmp(argv[1], "verdict") && argc == 4)
        return cmd_verdict(argv[2], argv[3]);
    if (!strcmp(argv[1], "gen") && argc >= 3) {
        char **ex = (char **)ch_xmalloc_array((size_t)argc, sizeof *ex);
        int nex = 0, only = 0;
        for (int i = 3; i < argc; i++) {
            if (!strcmp(argv[i], "--seed") && i + 1 < argc) {
                char *end;
                unsigned long v = strtoul(argv[++i], &end, 16);
                if (*end || v > 0xFFFFFFFFul) {
                    free(ex);
                    return usage();
                }
                g_seed = (uint32_t)v;
            } else if ((!strcmp(argv[i], "--exclude") || !strcmp(argv[i], "--only")) && i + 1 < argc) {
                int is_only = !strcmp(argv[i], "--only");
                if (nex > 0 && is_only != only) { /* --exclude and --only do not mix */
                    free(ex);
                    return usage();
                }
                only = is_only;
                ex[nex++] = argv[++i];
            } else {
                free(ex);
                return usage();
            }
        }
        int rc = cmd_gen(argv[2], ex, nex, only);
        free(ex);
        return rc;
    }
    return usage();
}
