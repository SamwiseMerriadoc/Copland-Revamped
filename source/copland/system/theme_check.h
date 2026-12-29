/* ---------------------------------------------------------------------------------------------------
 * theme_check.h: is a theme's resource fork safe to load? Everything checked here must lie inside its
 * resource and refer to things that exist. Used by "Theming Studio", "Appearance" and the host tool.
 *
 * Plain C99, no Toolbox and no allocation, on the fork reader of theme_recolor.h. It only reads.
 *
 * Checked:
 *   the fork      header, map, type and reference lists, resource names; no shared bytes, nothing compressed
 *   must be there 'tdat' 1, 'idoi' 0, 'plut' 386, 'clr#' 384 ('tdat' 0 is AppearanceBundle's own)
 *   'tdat' 1      16-byte records; both resources each one names exist
 *   'idoi'        80-byte records
 *   'plut'        length; every entry's resource exists; a color table index is inside the table
 *   'clr#' 384    length; every index inside the color table of the first entry
 *   'clut'        length
 *   'pxm#'        length from size, depth and picture count; its 'clut' exists
 *   'ppat'        indexed pixel pattern; pixels and color table inside it; sides a power of two
 *   'layo'        length from its counts; every element's resource exists ('NULL': none)
 *   'cltn'        its items fill it exactly
 *   'txto'        length and string length
 *   'frme'        only a smallest length
 *
 * Not checked, because what they mean is not known: the rings of 'frme'; the fields of the points and
 * elements of 'layo' other than type and ID; the data of 'cltn' items (the lists in 'rmp#' too); 'pxm#'
 * flags other than "one mask", its threshold, and pixel values against the color table (Apple's Z Theme
 * uses values with no entry); the index of a 'plut' entry that is not a color table; 'trns', 'trak',
 * 'cicn', 'tcs#', 'tthm', 'zthm', the icon and bundle resources, 'vers', 'DITL' and any other type.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_THEME_CHECK_H
#define COPLAND_THEME_CHECK_H

#include <stdint.h>

#include "theme_recolor.h"

enum {
    kTcOk = 0,
    kTcBadFork,    /* the header, the map or a resource's bytes */
    kTcOverlap,    /* two resources share bytes */
    kTcCompressed, /* a compressed resource */
    kTcNotATheme,  /* a resource the loader needs is not there */
    kTcBadLength,  /* a length or a count does not fit */
    kTcMissing,    /* a resource that is named is not there */
    kTcBadIndex,   /* an index outside its color table */
    kTcBadValue,   /* a field with a value that cannot be */
    kTcReasons
};

/* The resource the reason was found in; type 0: the fork as a whole. */
typedef struct {
    uint32_t type, id;
} TcWhere;

static inline const char *tc_reason_text(int reason)
{
    static const char *const text[kTcReasons] = {
        "sound",
        "the resource fork is damaged",
        "two resources share bytes",
        "a resource is compressed",
        "a resource the theme needs is not there",
        "a length or a count does not fit",
        "a resource that is named is not there",
        "an index is outside its color table",
        "a field has a value that cannot be",
    };
    return reason >= 0 && reason < kTcReasons ? text[reason] : "";
}

/* 1 if the resource of that type and ID is there. */
static inline int tc_there(const TrFork *f, uint32_t type, uint32_t id)
{
    TrItem item;
    return tr_get(f, type, id, &item);
}

/* The number of entries of 'clut' `id`, or -1. */
static inline long tc_colors(const TrFork *f, uint32_t id)
{
    TrItem item;
    if (!tr_get(f, TR_TYPE('c', 'l', 'u', 't'), id, &item))
        return -1;
    return tr_table(f->fork + item.at, item.len, 0);
}

/* The names the map gives its resources lie inside the map. */
static inline int tc_names(const TrFork *f)
{
    const uint8_t *map = f->fork + f->map;
    uint32_t names = tr_get16(map + 26);
    for (uint32_t t = 0; t < f->ntypes; t++) {
        const uint8_t *entry = map + f->types + 2u + 8u * t;
        uint32_t count = (tr_get16(entry + 4) + 1u) & 0xFFFFu;
        uint32_t list = f->types + tr_get16(entry + 6);
        if (list > f->map_len || count > (f->map_len - list) / 12u)
            return kTcBadFork;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t off = tr_get16(map + list + 12u * i + 2u);
            if (off == 0xFFFFu)
                continue;
            uint32_t at = names + off;
            if (at >= f->map_len || map[at] >= f->map_len - at)
                return kTcBadFork;
        }
    }
    return kTcOk;
}

static inline int tc_tdat(const TrFork *f, const uint8_t *p, uint32_t n)
{
    if (n < 16 || n % 16u)
        return kTcBadLength;
    for (uint32_t at = 0; at < n; at += 16) {
        uint32_t type = tr_get32(p + at);
        if (!tc_there(f, type, tr_get16(p + at + 4)) || !tc_there(f, type, tr_get16(p + at + 6)))
            return kTcMissing;
    }
    return kTcOk;
}

static inline int tc_plut(const TrFork *f, const uint8_t *p, uint32_t n)
{
    if (n < 8)
        return kTcBadLength;
    uint32_t count = tr_get32(p + 4);
    if (count > (n - 8u) / 8u || n != 8u + 8u * count)
        return kTcBadLength;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *e = p + 8u + 8u * i;
        uint32_t type = tr_get32(e), id = tr_get16(e + 4);
        if (!tc_there(f, type, id))
            return kTcMissing;
        if (type == TR_TYPE('c', 'l', 'u', 't')) {
            long colors = tc_colors(f, id);
            if (colors < 0 || (long)tr_get16(e + 6) >= colors)
                return kTcBadIndex;
        }
    }
    return kTcOk;
}

static inline int tc_clr(const TrFork *f, const uint8_t *p, uint32_t n)
{
    if (n < 8)
        return kTcBadLength;
    uint32_t count = tr_get16(p + 2);
    if (n != 4u + 4u * count)
        return kTcBadLength;
    long colors = tc_colors(f, tr_get16(p + 4));
    if (colors < 0)
        return kTcMissing;
    for (uint32_t i = 0; i < count; i++)
        if ((long)tr_get16(p + 6u + 4u * i) >= colors)
            return kTcBadIndex;
    return kTcOk;
}

/* 24 bytes of header, then masks, 1-bit pictures and color pictures, rows padded to words. */
static inline int tc_pxm(const TrFork *f, const uint8_t *p, uint32_t n)
{
    if (n < 24)
        return kTcBadLength;
    uint32_t h = (tr_get16(p + 8) - tr_get16(p + 4)) & 0xFFFFu;
    uint32_t w = (tr_get16(p + 10) - tr_get16(p + 6)) & 0xFFFFu;
    uint32_t depth = tr_get16(p + 12), count = tr_get16(p + 22);
    if (!h || h > 0x7FFFu || !w || w > 0x1000u || !count ||
        (depth != 1 && depth != 2 && depth != 4 && depth != 8))
        return kTcBadValue;
    uint32_t masks = (p[3] & 1u) ? 1u : count;
    uint64_t row = (w + 15u) / 16u * 2u, color_row = (w * depth + 15u) / 16u * 2u;
    uint64_t need = 24u + row * h * (masks + count) + color_row * h * count;
    if (need != n)
        return kTcBadLength;
    return tc_there(f, TR_TYPE('c', 'l', 'u', 't'), tr_get16(p + 20)) ? kTcOk : kTcMissing;
}

static inline int tc_ppat(const uint8_t *p, uint32_t n)
{
    uint32_t off;
    /* tr_find_table: the offsets, the PixMap, the pixels and the table apart and inside */
    if (tr_find_table(TR_TYPE('p', 'p', 'a', 't'), p, n, &off) != 1)
        return kTcBadValue;
    uint32_t pm = tr_get32(p + 2), pixels = tr_get32(p + 6);
    uint32_t row = tr_get16(p + pm + 4);
    uint32_t h = (tr_get16(p + pm + 10) - tr_get16(p + pm + 6)) & 0xFFFFu;
    uint32_t w = (tr_get16(p + pm + 12) - tr_get16(p + pm + 8)) & 0xFFFFu;
    uint32_t depth = tr_get16(p + pm + 32);
    if (!(row & 0x8000u) || pixels < 28)
        return kTcBadValue;
    row &= 0x3FFFu;
    if (!h || h > 0x1000u || (h & (h - 1u)) || !w || w > 0x1000u || (w & (w - 1u)) ||
        (depth != 1 && depth != 2 && depth != 4 && depth != 8) || row * 8u < w * depth)
        return kTcBadValue;
    /* the pixels end where the table begins, or before */
    if (off < pixels || row * h > off - pixels)
        return kTcBadLength;
    return kTcOk;
}

/* A count of 16-byte points at 4, then a count of 40-byte elements. */
static inline int tc_layo(const TrFork *f, const uint8_t *p, uint32_t n)
{
    if (n < 10)
        return kTcBadLength;
    uint32_t points = tr_get32(p + 4);
    if (points > (n - 10u) / 16u)
        return kTcBadLength;
    uint32_t at = 8u + 16u * points;
    uint32_t count = tr_get16(p + at);
    at += 2u;
    if (count > (n - at) / 40u || n - at != 40u * count)
        return kTcBadLength;
    for (uint32_t i = 0; i < count; i++, at += 40u) {
        uint32_t type = tr_get32(p + at + 24);
        if (type != TR_TYPE('N', 'U', 'L', 'L') && !tc_there(f, type, tr_get16(p + at + 28)))
            return kTcMissing;
    }
    return kTcOk;
}

/* A count, then items of 14 bytes and data of the length at 12, padded to a word. */
static inline int tc_cltn(const uint8_t *p, uint32_t n)
{
    if (n < 4)
        return kTcBadLength;
    uint32_t count = tr_get32(p), at = 4;
    for (uint32_t i = 0; i < count; i++) {
        if (n - at < 14)
            return kTcBadLength;
        uint32_t len = tr_get16(p + at + 12);
        at += 14u;
        len += len & 1u;
        if (len > n - at)
            return kTcBadLength;
        at += len;
    }
    return at == n ? kTcOk : kTcBadLength;
}

static inline int tc_item(const TrFork *f, const TrItem *item)
{
    const uint8_t *p = f->fork + item->at;
    uint32_t n = item->len;
    switch (item->type) {
    case TR_TYPE('t', 'd', 'a', 't'):
        return item->id == 1 ? tc_tdat(f, p, n) : kTcOk;
    case TR_TYPE('i', 'd', 'o', 'i'):
        return n % 80u ? kTcBadLength : kTcOk;
    case TR_TYPE('p', 'l', 'u', 't'):
        return tc_plut(f, p, n);
    case TR_TYPE('c', 'l', 'r', '#'):
        return item->id == 384 ? tc_clr(f, p, n) : kTcOk;
    case TR_TYPE('c', 'l', 'u', 't'): {
        long colors = tr_table(p, n, 0);
        return colors < 0 || n != 8u + 8u * (uint32_t)colors ? kTcBadLength : kTcOk;
    }
    case TR_TYPE('p', 'x', 'm', '#'):
        return tc_pxm(f, p, n);
    case TR_TYPE('p', 'p', 'a', 't'):
        return tc_ppat(p, n);
    case TR_TYPE('l', 'a', 'y', 'o'):
        return tc_layo(f, p, n);
    case TR_TYPE('c', 'l', 't', 'n'):
        return tc_cltn(p, n);
    case TR_TYPE('t', 'x', 't', 'o'):
        return n < 12 || tr_get32(p) != n || tr_get16(p + 10) > n - 12u ? kTcBadLength : kTcOk;
    case TR_TYPE('f', 'r', 'm', 'e'):
        return n < 8 ? kTcBadLength : kTcOk;
    default:
        return kTcOk;
    }
}

/* The whole fork. kTcOk, or the reason with *where (may be NULL) set to the resource. */
static inline int tc_check(const uint8_t *fork, uint32_t len, TcWhere *where)
{
    TrFork f = {0, 0, 0, 0, 0, 0, 0};
    TrItem item;
    TrAt at = {0, 0};
    int more;
    if (where)
        where->type = where->id = 0;
    int err = tr_open(&f, fork, len);
    if (err == kTrOk)
        err = tr_check(&f);
    if (err != kTrOk)
        return err == kTrOverlap ? kTcOverlap
               : err == kTrCompressed ? kTcCompressed
               : err == kTrNotATheme ? kTcNotATheme
                                     : kTcBadFork;
    if (tc_names(&f) != kTcOk)
        return kTcBadFork;
    while ((more = tr_next(&f, &at, &item)) == 1) {
        int reason = (item.attributes & 1u) ? kTcCompressed : tc_item(&f, &item);
        if (reason != kTcOk) {
            if (where) {
                where->type = item.type;
                where->id = item.id;
            }
            return reason;
        }
    }
    return more < 0 ? kTcBadFork : kTcOk;
}

#endif /* COPLAND_THEME_CHECK_H */
