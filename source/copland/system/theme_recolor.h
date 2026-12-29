/* ---------------------------------------------------------------------------------------------------
 * theme_recolor.h: recolors the resource fork of a theme file ('thme') held in memory, in place. Shared
 * by the program "Theming Studio", the host tool "themingstudio" and their tests.
 *
 * Plain C99, no Toolbox, no allocation, no floating point, no 64-bit arithmetic; the same result on the
 * host and on PowerPC. Sizes, the map, IDs and the color tables' value words stay. All of the fork is
 * checked before the first byte is written: a refused fork is left as it was.
 *
 * A scheme (TrScheme) has three parts, each left as it is or given a color:
 *   windows     the neutral entries (channels within kTrNeutral of each other) of the 'clut' resources and
 *               of the color tables inside type-1 'ppat' resources, by the strength
 *   highlights  the colored entries, and the highlight color 'hco*' of 'cltn' 0
 *   text        the text slots of 'clr#' 384 that show black (or an earlier text color) are pointed at one
 *               free entry of the clut all slots are read from, and that entry gets the color, darkened to
 *               be readable
 * A part left as it is leaves its bytes untouched; black and white stay. A new name replaces the text of
 * 'txto' 1024, padded with spaces to the old length.
 *
 * The mapping of one color to a target hue keeps the Rec.601 luminance y. The chroma is s * m * d, where
 * d = target - y(target) is the target's hue direction and m the largest factor for which y + m * d stays in
 * range: s is a saturation from 0 to 1. A neutral color gets s = strength percent, less for a pale target;
 * a colored one keeps its own saturation. A neutral target makes everything neutral.
 *
 * 256 colors: a screen of 8 bits shows, for a color, the entry of the Mac's standard table nearest to the
 * color's 4-bit cell, which can have another hue. Every color written is therefore moved toward a chosen
 * table color just far enough that the screen shows that one.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_THEME_RECOLOR_H
#define COPLAND_THEME_RECOLOR_H

#include <stdint.h>

#ifndef TR_FN
#define TR_FN static inline
#endif

typedef struct {
    uint16_t r, g, b;
} TrColor;

typedef struct {
    uint32_t seen, changed; /* color table entries */
    uint32_t cluts, ppats;  /* resources whose tables were mapped */
    uint32_t skipped;       /* 'ppat' of a kind that has no table we know */
    uint32_t text_slots;    /* 'clr#' slots that now show the text color */
    uint32_t highlight;     /* 1: 'cltn' 0 'hco*' was changed */
    uint32_t named;         /* 1: the name in 'txto' 1024 was replaced */
} TrResult;

enum { kTrWindows = 1, kTrHighlights = 2, kTrText = 4 };

typedef struct {
    int parts;    /* which of the colors below are applied */
    int strength; /* 0..100, for the windows */
    TrColor windows, highlights, text;
} TrScheme;

enum {
    kTrOk = 0,
    kTrBadArgument,
    kTrMalformed,  /* the fork, a color table or a pattern */
    kTrOverlap,    /* two resources share bytes */
    kTrCompressed, /* a compressed 'clut' or 'ppat' */
    kTrNotATheme,  /* a resource the loader needs is missing */
    kTrNoTextEntry /* a text color was asked for and the theme has no color table entry free for it */
};

enum {
    kTrNeutral = 0x0800,
    kTrOne = 0x8000,     /* saturation 1 */
    kTrTextLuma = 0x50,  /* the lightest text, of 0xFF */
    kTrCache = 256       /* colors remembered while a fork is recolored */
};

#define TR_TYPE(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

/* ---- the mapping ---- */
TR_FN uint32_t tr_luma(uint32_t r, uint32_t g, uint32_t b)
{
    return (299u * r + 587u * g + 114u * b + 500u) / 1000u;
}

TR_FN uint32_t tr_spread(TrColor c)
{
    uint32_t lo = c.r, hi = c.r;
    lo = c.g < lo ? c.g : lo;
    lo = c.b < lo ? c.b : lo;
    hi = c.g > hi ? c.g : hi;
    hi = c.b > hi ? c.b : hi;
    return hi - lo;
}

/* The saturation of c at its own luminance y: its largest share of the room a channel has. */
TR_FN uint32_t tr_saturation(TrColor c, uint32_t y)
{
    uint32_t v[3], s = 0;
    v[0] = c.r, v[1] = c.g, v[2] = c.b;
    for (int i = 0; i < 3; i++) {
        uint32_t off = v[i] > y ? v[i] - y : y - v[i];
        uint32_t room = v[i] > y ? 65535u - y : y;
        uint32_t q;
        if (!off || !room)
            continue;
        q = off >= room ? (uint32_t)kTrOne : (off << 15) / room;
        s = q > s ? q : s;
    }
    return s;
}

/* strength: 0..100. */
TR_FN TrColor tr_map(TrColor in, TrColor target, int strength)
{
    TrColor out;
    uint32_t y, ty, s, mag[3], room[3], t[3], v[3], lim = 0, amp;
    int up[3], found = 0;
    out.r = in.r, out.g = in.g, out.b = in.b;
    if (strength <= 0 || (!in.r && !in.g && !in.b) || (in.r == 65535u && in.g == 65535u && in.b == 65535u))
        return out;
    y = tr_luma(in.r, in.g, in.b);
    if (tr_spread(target) < kTrNeutral) {
        out.r = out.g = out.b = (uint16_t)y;
        return out;
    }
    ty = tr_luma(target.r, target.g, target.b);
    if (tr_spread(in) < kTrNeutral) {
        /* a pale target tints less: its saturation times 1.5, at most 1 */
        uint32_t pale = tr_saturation(target, ty) * 3u / 2u;
        if (pale > kTrOne)
            pale = kTrOne;
        s = pale * (uint32_t)(strength > 100 ? 100 : strength) / 100u;
    } else {
        s = tr_saturation(in, y);
    }
    t[0] = target.r, t[1] = target.g, t[2] = target.b;
    for (int i = 0; i < 3; i++) {
        up[i] = t[i] > ty;
        mag[i] = up[i] ? t[i] - ty : ty - t[i];
        room[i] = up[i] ? 65535u - y : y;
        /* the channel that reaches its end first: room[i] / mag[i] smallest (both products fit 32 bits) */
        if (mag[i] && (!found || room[i] * mag[lim] < room[lim] * mag[i])) {
            lim = (uint32_t)i;
            found = 1;
        }
    }
    amp = found ? (s * room[lim]) >> 15 : 0;
    for (int i = 0; i < 3; i++) {
        uint32_t off = found ? (amp * mag[i] + mag[lim] / 2u) / mag[lim] : 0;
        if (off > room[i])
            off = room[i];
        v[i] = up[i] ? y + off : y - off;
    }
    out.r = (uint16_t)v[0], out.g = (uint16_t)v[1], out.b = (uint16_t)v[2];
    return out;
}

/* ---- 256 colors ---- */
/* The level of gray or of a one-channel ramp, lightest first. */
TR_FN int tr_ramp(int i)
{
    static const uint8_t level[10] = {0xEE, 0xDD, 0xBB, 0xAA, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11};
    return level[i];
}

/* Color i of the standard table as 0xRRGGBB: the 6 x 6 x 6 cube, then ramps of red, green, blue and gray,
 * then black (the cube's last color). */
TR_FN uint32_t tr_palette(int i)
{
    if (i < 216)
        return ((uint32_t)(255 - 51 * (i / 36)) << 16) | ((uint32_t)(255 - 51 * (i / 6 % 6)) << 8) |
               (uint32_t)(255 - 51 * (i % 6));
    uint32_t v = (uint32_t)tr_ramp((i - 216) % 10);
    int ramp = (i - 216) / 10;
    return ramp == 0 ? v << 16 : ramp == 1 ? v << 8 : ramp == 2 ? v : (v << 16) | (v << 8) | v;
}

/* The table color a screen of 8 bits shows for c (0..255 each): the nearest to the middle of c's 4-bit
 * cell, the earlier one of two equally near. */
TR_FN uint32_t tr_near(int r, int g, int b)
{
    int q[3], cube[3], best = 0, gray;
    uint32_t color;
    q[0] = (r >> 4) * 17, q[1] = (g >> 4) * 17, q[2] = (b >> 4) * 17;
    for (int i = 0; i < 3; i++) { /* the cube: each channel by itself */
        cube[i] = (q[i] + 25) / 51 * 51;
        best += (q[i] - cube[i]) * (q[i] - cube[i]);
    }
    color = ((uint32_t)cube[0] << 16) | ((uint32_t)cube[1] << 8) | (uint32_t)cube[2];
    int all = q[0] * q[0] + q[1] * q[1] + q[2] * q[2];
    for (int ramp = 0; ramp < 3; ramp++)
        for (int i = 0; i < 10; i++) {
            int v = tr_ramp(i), d = all + v * v - 2 * v * q[ramp];
            if (d < best) {
                best = d;
                color = (uint32_t)v << (16 - 8 * ramp);
            }
        }
    gray = q[0] + q[1] + q[2];
    for (int i = 0; i < 10; i++) {
        int v = tr_ramp(i), d = all + 3 * v * v - 2 * v * gray;
        if (d < best) {
            best = d;
            color = ((uint32_t)v << 16) | ((uint32_t)v << 8) | (uint32_t)v;
        }
    }
    return color;
}

TR_FN uint32_t tr_root(uint32_t v)
{
    uint32_t r = 0, bit = 1u << 30;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* The table color to show for c, of the hue of `hue` (both 0..255): the cheapest, where a difference of
 * luminance costs 2, chroma above the wanted one along the hue 1, chroma across the hue 5 and chroma below
 * the wanted one 4, each squared. None lighter than max_luma. */
TR_FN uint32_t tr_choose(const int c[3], const int hue[3], int max_luma)
{
    int y = (int)tr_luma((uint32_t)c[0], (uint32_t)c[1], (uint32_t)c[2]);
    int ty = (int)tr_luma((uint32_t)hue[0], (uint32_t)hue[1], (uint32_t)hue[2]);
    int lo = hue[0], hi = hue[0], u[3] = {0, 0, 0};
    uint32_t best = 0xFFFFFFFFu, color = 0;
    for (int i = 1; i < 3; i++) {
        lo = hue[i] < lo ? hue[i] : lo;
        hi = hue[i] > hi ? hue[i] : hi;
    }
    if (hi - lo >= 8) { /* the hue's direction, length 1024 */
        int d[3];
        d[0] = hue[0] - ty, d[1] = hue[1] - ty, d[2] = hue[2] - ty;
        /* sixteen times its length */
        int length = (int)tr_root((uint32_t)(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) * 256u);
        for (int i = 0; i < 3 && length; i++)
            u[i] = d[i] * 16384 / length;
    }
    for (int k = 0; k < 256; k++) {
        uint32_t p = tr_palette(k);
        int v[3], e[3], dot = 0, ee = 0;
        v[0] = (int)(p >> 16), v[1] = (int)((p >> 8) & 0xFFu), v[2] = (int)(p & 0xFFu);
        int py = (int)tr_luma((uint32_t)v[0], (uint32_t)v[1], (uint32_t)v[2]);
        if (py > max_luma)
            continue;
        for (int i = 0; i < 3; i++) {
            e[i] = (v[i] - py) - (c[i] - y);
            dot += e[i] * u[i];
            ee += e[i] * e[i];
        }
        int along = dot / 64; /* sixteenths */
        uint32_t a2 = (uint32_t)(along * along), e2 = (uint32_t)ee * 256u;
        uint32_t across = e2 > a2 ? e2 - a2 : 0;
        uint32_t cost = 512u * (uint32_t)((py - y) * (py - y)) + (along > 0 ? 1u : 4u) * a2 + 5u * across;
        if (cost < best) {
            best = cost;
            color = p;
        }
    }
    return color;
}

/* c as it is written for a theme of hue `hue`: unchanged if a screen of 256 colors already shows the chosen
 * table color for it, else moved toward that color in 32nds until it does. */
TR_FN TrColor tr_snap(TrColor c, TrColor hue, int max_luma)
{
    int v[3], t[3], w[3];
    v[0] = c.r >> 8, v[1] = c.g >> 8, v[2] = c.b >> 8;
    t[0] = hue.r >> 8, t[1] = hue.g >> 8, t[2] = hue.b >> 8;
    uint32_t p = tr_choose(v, t, max_luma);
    if (tr_near(v[0], v[1], v[2]) == p)
        return c;
    w[0] = (int)(p >> 16), w[1] = (int)((p >> 8) & 0xFFu), w[2] = (int)(p & 0xFFu);
    int q[3] = {v[0], v[1], v[2]};
    for (int k = 1; k <= 32; k++) { /* the table color itself at 32: it shows as itself */
        for (int i = 0; i < 3; i++) {
            int step = (w[i] - v[i]) * k;
            q[i] = v[i] + (step >= 0 ? step / 32 : -((31 - step) / 32));
        }
        if (tr_near(q[0], q[1], q[2]) == p)
            break;
    }
    c.r = (uint16_t)(q[0] * 257), c.g = (uint16_t)(q[1] * 257), c.b = (uint16_t)(q[2] * 257);
    return c;
}

/* What a screen of 256 colors shows for c. */
TR_FN TrColor tr_screen256(TrColor c)
{
    uint32_t p = tr_near(c.r >> 8, c.g >> 8, c.b >> 8);
    c.r = (uint16_t)(((p >> 16) & 0xFFu) * 257u);
    c.g = (uint16_t)(((p >> 8) & 0xFFu) * 257u);
    c.b = (uint16_t)((p & 0xFFu) * 257u);
    return c;
}

/* ---- a scheme's colors ---- */
/* The color a color table entry of color `in` gets. */
TR_FN TrColor tr_scheme_color(const TrScheme *s, TrColor in)
{
    int neutral = tr_spread(in) < kTrNeutral;
    TrColor hue;
    if ((!in.r && !in.g && !in.b) || (in.r == 65535u && in.g == 65535u && in.b == 65535u))
        return in;
    if (neutral) {
        if (!(s->parts & kTrWindows) || s->strength <= 0)
            return in;
        hue = s->windows;
    } else {
        if (!(s->parts & kTrHighlights))
            return in;
        hue = s->highlights;
    }
    return tr_snap(tr_map(in, hue, neutral ? s->strength : 100), hue, 255);
}

/* The color text gets: black if the scheme leaves the text. */
TR_FN TrColor tr_scheme_text(const TrScheme *s)
{
    TrColor c;
    c.r = c.g = c.b = 0;
    if (!(s->parts & kTrText))
        return c;
    c = s->text;
    uint32_t y = tr_luma(c.r, c.g, c.b), most = (uint32_t)kTrTextLuma * 257u;
    if (y > most) { /* darker, of the same hue */
        c.r = (uint16_t)((uint32_t)c.r * most / y);
        c.g = (uint16_t)((uint32_t)c.g * most / y);
        c.b = (uint16_t)((uint32_t)c.b * most / y);
    }
    return tr_snap(c, s->text, kTrTextLuma);
}

/* ---- the resource fork ---- */
TR_FN uint32_t tr_get16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

TR_FN uint32_t tr_get32(const uint8_t *p)
{
    return (tr_get16(p) << 16) | tr_get16(p + 2);
}

TR_FN void tr_put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)((v >> 8) & 0xFFu);
    p[1] = (uint8_t)(v & 0xFFu);
}

typedef struct {
    const uint8_t *fork;
    uint32_t data, data_len; /* the data area */
    uint32_t map, map_len;
    uint32_t types, ntypes; /* the type list, from the map's start */
} TrFork;

/* A position in the map: resource `ref` of type `type`. */
typedef struct {
    uint32_t type, ref;
} TrAt;

typedef struct {
    uint32_t type;
    uint32_t id; /* as stored, 16 bits */
    uint32_t attributes;
    uint32_t at, len; /* the resource's bytes in the fork (after the length word) */
} TrItem;

TR_FN int tr_open(TrFork *f, const uint8_t *fork, uint32_t len)
{
    if (len < 16)
        return kTrMalformed;
    f->fork = fork;
    f->data = tr_get32(fork);
    f->map = tr_get32(fork + 4);
    f->data_len = tr_get32(fork + 8);
    f->map_len = tr_get32(fork + 12);
    if (f->data < 16 || f->data > len || f->data_len > len - f->data)
        return kTrMalformed;
    if (f->map < 16 || f->map > len || f->map_len > len - f->map || f->map_len < 30)
        return kTrMalformed;
    if (f->data < f->map + f->map_len && f->map < f->data + f->data_len)
        return kTrOverlap;
    f->types = tr_get16(fork + f->map + 24);
    if (f->types < 28 || f->types > f->map_len - 2)
        return kTrMalformed;
    f->ntypes = (tr_get16(fork + f->map + f->types) + 1u) & 0xFFFFu;
    if (f->ntypes > (f->map_len - f->types - 2u) / 8u)
        return kTrMalformed;
    return kTrOk;
}

/* The resource at `at`, then advances: 1, 0 past the last, -1 if the map or the data is wrong. */
TR_FN int tr_next(const TrFork *f, TrAt *at, TrItem *item)
{
    const uint8_t *map = f->fork + f->map;
    while (at->type < f->ntypes) {
        const uint8_t *entry = map + f->types + 2u + 8u * at->type;
        uint32_t count = (tr_get16(entry + 4) + 1u) & 0xFFFFu;
        uint32_t list = f->types + tr_get16(entry + 6);
        if (at->ref >= count) {
            at->type++;
            at->ref = 0;
            continue;
        }
        if (list > f->map_len || count > (f->map_len - list) / 12u)
            return -1;
        const uint8_t *ref = map + list + 12u * at->ref;
        uint32_t off = tr_get32(ref + 4) & 0xFFFFFFu;
        if (f->data_len < 4 || off > f->data_len - 4)
            return -1;
        uint32_t n = tr_get32(f->fork + f->data + off);
        if (n > f->data_len - 4 - off)
            return -1;
        item->type = tr_get32(entry);
        item->id = tr_get16(ref);
        item->attributes = ref[4];
        item->at = f->data + off + 4;
        item->len = n;
        at->ref++;
        return 1;
    }
    return 0;
}

/* The color table at `off` of the n bytes at p: its number of entries, or -1. */
TR_FN long tr_table(const uint8_t *p, uint32_t n, uint32_t off)
{
    if (n < 8 || off > n - 8)
        return -1;
    uint32_t count = (tr_get16(p + off + 6) + 1u) & 0xFFFFu;
    if (count > (n - off - 8u) / 8u)
        return -1;
    return (long)count;
}

/* Where the color table of a 'clut' or 'ppat' of n bytes is: 1 with *off set, 0 if it is a pattern of a
 * kind that is left alone, -1 if it is wrong. */
TR_FN int tr_find_table(uint32_t type, const uint8_t *p, uint32_t n, uint32_t *off)
{
    if (type == TR_TYPE('c', 'l', 'u', 't')) {
        *off = 0;
        return tr_table(p, n, 0) < 0 ? -1 : 1;
    }
    if (n < 2)
        return -1;
    if (tr_get16(p) != 1) /* patType: 1 is a PixPat with indexed pixels */
        return 0;
    if (n < 28)
        return -1;
    uint32_t pm = tr_get32(p + 2), pixels = tr_get32(p + 6);
    if (pm < 28 || pm > n || n - pm < 50) /* the PixMap: 50 bytes */
        return -1;
    if (tr_get16(p + pm + 30) != 0) /* pixelType: direct pixels have no table */
        return 0;
    uint32_t table = tr_get32(p + pm + 42);
    long count = tr_table(p, n, table);
    if (count < 0 || table < 28)
        return -1;
    uint32_t end = table + 8u + 8u * (uint32_t)count;
    if (table < pm + 50u && pm < end)
        return -1;
    /* nor may it share bytes with the pixels: rowBytes * height */
    uint32_t row = tr_get16(p + pm + 4) & 0x3FFFu;
    uint32_t height = (tr_get16(p + pm + 10) - tr_get16(p + pm + 6)) & 0xFFFFu;
    if (pixels > n || (row && height > (n - pixels) / row))
        return -1;
    if (table < pixels + row * height && pixels < end)
        return -1;
    *off = table;
    return 1;
}

/* The overlap test below compares every resource with every later one. The themes of the system have at
 * most 380 resources; a fork with more than this is refused, so that a hostile file cannot stall a panel. */
enum { kTrMaxResources = 2048 };

/* Everything that can refuse the fork. */
TR_FN int tr_check(const TrFork *f)
{
    TrAt at = {0, 0};
    TrItem item, other;
    int more, need = 0, count = 0;
    while ((more = tr_next(f, &at, &item)) == 1)
        if (++count > kTrMaxResources)
            return kTrMalformed;
    if (more < 0)
        return kTrMalformed;
    at.type = 0;
    at.ref = 0;
    while ((more = tr_next(f, &at, &item)) == 1) {
        if (item.type == TR_TYPE('t', 'd', 'a', 't') && item.id == 1)
            need |= 1;
        if (item.type == TR_TYPE('i', 'd', 'o', 'i') && item.id == 0)
            need |= 2;
        if (item.type == TR_TYPE('p', 'l', 'u', 't') && item.id == 386)
            need |= 4;
        if (item.type == TR_TYPE('c', 'l', 'r', '#') && item.id == 384)
            need |= 8;
        if (item.type == TR_TYPE('c', 'l', 'u', 't') || item.type == TR_TYPE('p', 'p', 'a', 't')) {
            uint32_t off;
            if (item.attributes & 1u)
                return kTrCompressed;
            if (tr_find_table(item.type, f->fork + item.at, item.len, &off) < 0)
                return kTrMalformed;
        }
        /* against every later resource: the length word and the bytes */
        TrAt later = at;
        int rest;
        while ((rest = tr_next(f, &later, &other)) == 1)
            if (item.at - 4 < other.at + other.len && other.at - 4 < item.at + item.len)
                return kTrOverlap;
        if (rest < 0)
            return kTrMalformed;
    }
    if (more < 0)
        return kTrMalformed;
    return need == 15 ? kTrOk : kTrNotATheme;
}

/* The resource of that type and ID: 1 found, 0 not. Call it on a checked fork. */
TR_FN int tr_get(const TrFork *f, uint32_t type, uint32_t id, TrItem *item)
{
    TrAt at = {0, 0};
    while (tr_next(f, &at, item) == 1)
        if (item->type == type && item->id == id)
            return 1;
    return 0;
}

/* ---- the text color ---- */
/* The 'clr#' slots that are text (the constants of Appearance.h, counted from 1). */
TR_FN int tr_text_slot(uint32_t slot)
{
    static const uint8_t slots[16] = {1, 3, 5, 7, 9, 12, 15, 18, 19, 23, 25, 27, 29, 31, 33, 36};
    for (int i = 0; i < 16; i++)
        if (slots[i] == slot)
            return 1;
    return 0;
}

typedef struct {
    uint32_t list, slots; /* 'clr#' 384 in the fork, its number of slots */
    uint32_t clut_id;     /* the clut of slot 1: every slot's index is read from it */
    uint32_t table, count;
    uint8_t text[32], other[32]; /* entries 0..255 used by a text slot, by anything else */
    int entry;            /* the entry for the text color, or -1 */
} TrTextPlan;

TR_FN void tr_mark(uint8_t *set, uint32_t i)
{
    if (i < 256)
        set[i >> 3] |= (uint8_t)(1u << (i & 7u));
}

TR_FN int tr_marked(const uint8_t *set, uint32_t i)
{
    return i < 256 && (set[i >> 3] >> (i & 7u)) & 1;
}

/* Reads who uses which entry of the slots' clut; writes nothing. An entry for the text color is the first
 * that only text slots use (an earlier text color is such a one), else the first that no palette ('plut'),
 * no slot and no pixel map ('pxm#') uses. */
TR_FN int tr_text_plan(const TrFork *f, TrTextPlan *t)
{
    TrAt at = {0, 0};
    TrItem item, list, clut;
    const uint8_t *p;
    for (int i = 0; i < 32; i++)
        t->text[i] = t->other[i] = 0;
    t->entry = -1;
    t->slots = t->count = 0;
    if (!tr_get(f, TR_TYPE('c', 'l', 'r', '#'), 384, &list))
        return kTrNotATheme;
    if (list.attributes & 1u)
        return kTrCompressed;
    p = f->fork + list.at;
    if (list.len < 8 || list.len != 4u + 4u * tr_get16(p + 2))
        return kTrMalformed;
    t->list = list.at;
    t->slots = tr_get16(p + 2);
    t->clut_id = tr_get16(p + 4);
    if (!tr_get(f, TR_TYPE('c', 'l', 'u', 't'), t->clut_id, &clut))
        return kTrMalformed;
    t->table = clut.at;
    t->count = (uint32_t)tr_table(f->fork + clut.at, clut.len, 0);
    for (uint32_t s = 1; s <= t->slots; s++) {
        uint32_t index = tr_get16(p + 4u * s + 2u);
        if (index >= t->count)
            return kTrMalformed;
        tr_mark(tr_text_slot(s) ? t->text : t->other, index);
    }
    while (tr_next(f, &at, &item) == 1) {
        const uint8_t *q = f->fork + item.at;
        if (item.type == TR_TYPE('p', 'l', 'u', 't')) {
            if (item.attributes & 1u)
                return kTrCompressed;
            if (item.len < 8 || item.len != 8u + 8u * tr_get16(q + 6))
                return kTrMalformed;
            for (uint32_t i = 0; i < tr_get16(q + 6); i++) {
                const uint8_t *e = q + 8u + 8u * i;
                if (tr_get32(e) == TR_TYPE('c', 'l', 'u', 't') && tr_get16(e + 4) == t->clut_id)
                    tr_mark(t->other, tr_get16(e + 6));
            }
        } else if (item.type == TR_TYPE('p', 'x', 'm', '#') && item.len >= 22 && tr_get16(q + 20) == t->clut_id) {
            for (int i = 0; i < 32; i++)
                t->other[i] = 0xFF; /* which entries its pixels use is not read: none is free */
        }
    }
    for (int pass = 0; pass < 2 && t->entry < 0; pass++)
        for (uint32_t i = 0; i < t->count && i < 256; i++)
            if (!tr_marked(t->other, i) && tr_marked(t->text, i) == !pass) {
                t->entry = (int)i;
                break;
            }
    return kTrOk;
}

/* kTrOk if tr_recolor would take a text color for this fork, else why not; writes nothing. */
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4701) /* plan is read only when tr_text_plan filled it */
#endif
TR_FN int tr_text_room(const uint8_t *fork, uint32_t len)
{
    TrFork f;
    TrTextPlan plan;
    int err = fork ? tr_open(&f, fork, len) : kTrBadArgument;
    if (err == kTrOk)
        err = tr_check(&f);
    if (err == kTrOk)
        err = tr_text_plan(&f, &plan);
    return err != kTrOk ? err : plan.entry < 0 ? kTrNoTextEntry : kTrOk;
}
#ifdef _MSC_VER
#pragma warning(pop)
#endif

/* Points the text slots that show black, or the text entry already, at the text entry: how many do now. */
TR_FN uint32_t tr_set_text(uint8_t *fork, const TrTextPlan *t, TrColor color)
{
    uint8_t *list = fork + t->list, *table = fork + t->table;
    uint32_t n = 0;
    for (uint32_t s = 1; s <= t->slots; s++) {
        if (!tr_text_slot(s))
            continue;
        uint32_t index = tr_get16(list + 4u * s + 2u);
        const uint8_t *e = table + 10u + 8u * index;
        if (index != (uint32_t)t->entry && (tr_get16(e) | tr_get16(e + 2) | tr_get16(e + 4)))
            continue;
        tr_put16(list + 4u * s, t->clut_id);
        tr_put16(list + 4u * s + 2u, (uint32_t)t->entry);
        n++;
    }
    if (n) {
        uint8_t *e = table + 10u + 8u * (uint32_t)t->entry;
        tr_put16(e, color.r);
        tr_put16(e + 2, color.g);
        tr_put16(e + 4, color.b);
    }
    return n;
}

/* ---- the highlight color and the name ---- */
/* Where the RGB words of 'cltn' 0's 'hco*' are: items of tag, id, attributes, size, data padded to even,
 * filling the resource exactly. 0 if it is not so. */
TR_FN uint32_t tr_highlight_at(const TrFork *f)
{
    TrItem item;
    uint32_t at = 4, found = 0;
    if (!tr_get(f, TR_TYPE('c', 'l', 't', 'n'), 0, &item) || (item.attributes & 1u) || item.len < 4)
        return 0;
    const uint8_t *p = f->fork + item.at;
    for (uint32_t left = tr_get32(p); left; left--) {
        if (item.len - at < 14)
            return 0;
        uint32_t size = tr_get16(p + at + 12), whole = 14u + size + (size & 1u);
        if (whole > item.len - at)
            return 0;
        if (tr_get32(p + at) == TR_TYPE('h', 'c', 'o', '*') && size == 6)
            found = item.at + at + 14u;
        at += whole;
    }
    return at == item.len ? found : 0;
}

/* Where the text of 'txto' 1024 is and, in *length, how long: a size word equal to the resource's, the words
 * 0100 0000 0002, the text's length, the text, zeros to a multiple of 4. 0 if it is not so. */
TR_FN uint32_t tr_name_at(const TrFork *f, uint32_t *length)
{
    TrItem item;
    if (!tr_get(f, TR_TYPE('t', 'x', 't', 'o'), 1024, &item) || (item.attributes & 1u) || item.len < 12)
        return 0;
    const uint8_t *p = f->fork + item.at;
    uint32_t n = tr_get16(p + 10);
    if (tr_get32(p) != item.len || tr_get32(p + 4) != 0x01000000u || tr_get16(p + 8) != 2 || n > item.len - 12 ||
        item.len - 12 - n > 3)
        return 0;
    for (uint32_t i = 12 + n; i < item.len; i++)
        if (p[i])
            return 0;
    *length = n;
    return item.at + 12;
}

typedef struct {
    uint16_t in[3], out[3];
    uint8_t used;
} TrSeen;

/* Recolors fork[0..len) in place; kTrOk, or a reason with the fork untouched. name (name_len bytes) replaces
 * the name in the theme if that one is at least as long; 0 keeps it. result may be 0. */
TR_FN int tr_recolor(uint8_t *fork, uint32_t len, const TrScheme *scheme, const uint8_t *name, int name_len,
                     TrResult *result)
{
    TrFork f;
    TrResult r = {0, 0, 0, 0, 0, 0, 0, 0};
    TrTextPlan text;
    TrSeen cache[kTrCache];
    TrAt at = {0, 0};
    TrItem item;
    int err;
    if (result)
        *result = r;
    if (!fork || !scheme || scheme->strength < 0 || scheme->strength > 100 || name_len < 0)
        return kTrBadArgument;
    err = tr_open(&f, fork, len);
    if (err == kTrOk)
        err = tr_check(&f);
    if (err != kTrOk)
        return err;
    int planned = tr_text_plan(&f, &text);
    if (scheme->parts & kTrText) {
        if (planned != kTrOk)
            return planned;
        if (text.entry < 0)
            return kTrNoTextEntry;
    }
    uint32_t highlight = tr_highlight_at(&f), name_length = 0, name_at = tr_name_at(&f, &name_length);
    for (int i = 0; i < kTrCache; i++)
        cache[i].used = 0;
    while (tr_next(&f, &at, &item) == 1) {
        int clut = item.type == TR_TYPE('c', 'l', 'u', 't');
        uint32_t off;
        if (!clut && item.type != TR_TYPE('p', 'p', 'a', 't'))
            continue;
        uint8_t *p = fork + item.at;
        if (tr_find_table(item.type, p, item.len, &off) != 1) {
            r.skipped++;
            continue;
        }
        if (clut)
            r.cluts++;
        else
            r.ppats++;
        /* entries only text slots use are text colors: the windows and highlights leave them */
        int slots = planned == kTrOk && clut && item.id == text.clut_id;
        long count = tr_table(p, item.len, off);
        for (long k = 0; k < count; k++) {
            uint8_t *e = p + off + 8u + 8u * (uint32_t)k + 2u; /* past the value word */
            TrColor in, out;
            r.seen++;
            if (slots && tr_marked(text.text, (uint32_t)k) && !tr_marked(text.other, (uint32_t)k))
                continue;
            in.r = (uint16_t)tr_get16(e);
            in.g = (uint16_t)tr_get16(e + 2);
            in.b = (uint16_t)tr_get16(e + 4);
            TrSeen *c = &cache[((in.r >> 8) * 7u ^ (in.g >> 8) * 13u ^ (in.b >> 8) * 29u) % kTrCache];
            if (c->used && c->in[0] == in.r && c->in[1] == in.g && c->in[2] == in.b) {
                out.r = c->out[0], out.g = c->out[1], out.b = c->out[2];
            } else {
                out = tr_scheme_color(scheme, in);
                c->used = 1;
                c->in[0] = in.r, c->in[1] = in.g, c->in[2] = in.b;
                c->out[0] = out.r, c->out[1] = out.g, c->out[2] = out.b;
            }
            if (out.r != in.r || out.g != in.g || out.b != in.b) {
                r.changed++;
                tr_put16(e, out.r);
                tr_put16(e + 2, out.g);
                tr_put16(e + 4, out.b);
            }
        }
    }
    if (scheme->parts & kTrText)
        r.text_slots = tr_set_text(fork, &text, tr_scheme_text(scheme));
    if (highlight && (scheme->parts & kTrHighlights)) {
        uint8_t *e = fork + highlight;
        TrColor in, out;
        in.r = (uint16_t)tr_get16(e);
        in.g = (uint16_t)tr_get16(e + 2);
        in.b = (uint16_t)tr_get16(e + 4);
        out = tr_spread(in) < kTrNeutral ? in : tr_scheme_color(scheme, in);
        if (out.r != in.r || out.g != in.g || out.b != in.b) {
            r.highlight = 1;
            tr_put16(e, out.r);
            tr_put16(e + 2, out.g);
            tr_put16(e + 4, out.b);
        }
    }
    if (name && name_at && (uint32_t)name_len <= name_length) {
        for (uint32_t i = 0; i < name_length; i++)
            fork[name_at + i] = i < (uint32_t)name_len ? name[i] : (uint8_t)' ';
        r.named = 1;
    }
    if (result)
        *result = r;
    return kTrOk;
}

TR_FN const char *tr_error_text(int err)
{
    return err == kTrOk ? "ok"
           : err == kTrBadArgument ? "bad argument"
           : err == kTrMalformed ? "malformed resource fork, color table or pattern"
           : err == kTrOverlap ? "resource data overlaps"
           : err == kTrCompressed ? "a resource that has to be read is compressed"
           : err == kTrNoTextEntry ? "no color table entry is free for a text color"
           : "not a theme: 'tdat' 1, 'idoi' 0, 'plut' 386 or 'clr#' 384 is missing";
}

#endif /* COPLAND_THEME_RECOLOR_H */
