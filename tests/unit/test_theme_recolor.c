/* Host test of theme_recolor.h: the color mapping, the colors a screen of 256 shows (against a floating
 * point reference), the three parts of a scheme, the text slots, the highlight color and the name, the
 * refusals (a refused fork is untouched), truncation and random corruption on synthetic forks in exactly
 * sized heap buffers, and, when a Copland image is given and present, the two themes on it (read only;
 * otherwise that part is skipped). Asset-free (rule 17). */
#include "coplandhost/hfs.h"

#include "../../source/copland/system/theme_recolor.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long g_checks, g_failures;

#define CHECK(x) \
    do { \
        g_checks++; \
        if (!(x)) { \
            g_failures++; \
            if (g_failures < 30) \
                fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); \
        } \
    } while (0)

/* ---- a synthetic theme ---- */
typedef struct {
    char type[5];
    int id, attributes;
    uint8_t data[160];
    uint32_t len;
} Res;

static void be16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)((v >> 8) & 0xFFu);
    p[1] = (uint8_t)(v & 0xFFu);
}

static void be32(uint8_t *p, uint32_t v)
{
    be16(p, v >> 16);
    be16(p + 2, v);
}

/* The clut of Apple's default theme, and who uses it. */
enum { kEntries = 11 };
static const uint32_t kClut7000[kEntries] = {0xFFFFFF, 0x000000, 0xDDDDDD, 0x888888, 0xFF0000, 0x333399,
                                             0x666666, 0xCCCCCC, 0xEEEEEE, 0x22FFFF, 0xEE1111};
static const uint8_t kSlots[37] = {1, 3, 1, 3, 1, 3, 1, 3, 1, 0, 3, 1, 0, 3, 1, 0, 3, 1, 1,
                                   1, 0, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 0, 1, 4, 1, 1, 3};
static const uint8_t kPalettes[10] = {1, 2, 5, 6, 7, 3, 8, 0, 1, 1};
static const char kOldName[] = "Apple Default Theme \xA9 Apple Computer, 1995-96"; /* 45 bytes */

static uint32_t put_table(uint8_t *p, int n)
{
    memset(p, 0, 8);
    be16(p + 6, (uint32_t)(n - 1));
    for (int i = 0; i < n; i++) {
        uint32_t c = kClut7000[i == 3 && n == 4 ? 5 : i];
        be16(p + 8 + 8 * i, (uint32_t)i);
        be16(p + 10 + 8 * i, (c >> 16) * 257u);
        be16(p + 12 + 8 * i, ((c >> 8) & 0xFFu) * 257u);
        be16(p + 14 + 8 * i, (c & 0xFFu) * 257u);
    }
    return 8u + 8u * (uint32_t)n;
}

static uint32_t put_name(uint8_t *p, const char *name, uint32_t n)
{
    uint32_t len = (12 + n + 3) & ~3u;
    memset(p, 0, len);
    be32(p, len);
    be32(p + 4, 0x01000000u);
    be16(p + 8, 2);
    be16(p + 10, n);
    memcpy(p + 12, name, n);
    return len;
}

enum { kResources = 10, kPlut = 2, kClr = 3, kClut = 4, kPpat = 5, kPpatOther = 6, kPxm = 7, kCltn = 8, kTxto = 9 };

static void make_resources(Res *r)
{
    static const char *const types[kResources] = {"tdat", "idoi", "plut", "clr#", "clut",
                                                  "ppat", "ppat", "pxm#", "cltn", "txto"};
    static const int ids[kResources] = {1, 0, 386, 384, 7000, 7001, 7002, 128, 0, 1024};
    /* 'hco*' FFFF9999FFFF, an item of odd size with its pad byte, one more */
    static const uint8_t cltn[] = {0,    0,    0,    3,    'h',  'c',  'o',  '*',  0,    0,    0,    0,
                                   0x40, 0,    0,    0,    0,    6,    0xFF, 0xFF, 0x99, 0x99, 0xFF, 0xFF,
                                   'f',  'l',  't',  '*',  0,    0,    0,    0,    0x40, 0,    0,    0,
                                   0,    3,    1,    2,    3,    0,    'c',  'a',  't',  '*',  0,    0,
                                   0,    0,    0x40, 0,    0,    0,    0,    4,    0,    0,    0,    3};
    memset(r, 0, sizeof *r * kResources);
    for (int i = 0; i < kResources; i++) {
        memcpy(r[i].type, types[i], 4);
        r[i].id = ids[i];
        r[i].len = 6;
        memset(r[i].data, 0x11 * i, 6);
    }
    r[kPlut].len = 8 + 8 * sizeof kPalettes;
    memset(r[kPlut].data, 0, r[kPlut].len);
    be16(r[kPlut].data + 6, sizeof kPalettes);
    for (size_t i = 0; i < sizeof kPalettes; i++) {
        memcpy(r[kPlut].data + 8 + 8 * i, "clut", 4);
        be16(r[kPlut].data + 12 + 8 * i, 7000);
        be16(r[kPlut].data + 14 + 8 * i, kPalettes[i]);
    }
    r[kClr].len = 4 + 4 * sizeof kSlots;
    memset(r[kClr].data, 0, r[kClr].len);
    be16(r[kClr].data + 2, sizeof kSlots);
    for (size_t i = 0; i < sizeof kSlots; i++) {
        be16(r[kClr].data + 4 + 4 * i, 7000);
        be16(r[kClr].data + 6 + 4 * i, kSlots[i]);
    }
    r[kClut].len = put_table(r[kClut].data, kEntries);
    /* PixPat: header 28, PixMap 50 at 28, 8 x 4 pixels of 2 bytes a row at 78, the table at 86 */
    uint8_t *p = r[kPpat].data;
    memset(p, 0, sizeof r[kPpat].data);
    be16(p, 1);
    be32(p + 2, 28);
    be32(p + 6, 78);
    be16(p + 28 + 4, 0x8002); /* rowBytes */
    be16(p + 28 + 10, 4);     /* bounds.bottom */
    be16(p + 28 + 12, 8);
    be16(p + 28 + 32, 2); /* pixelSize */
    be32(p + 28 + 42, 86);
    r[kPpat].len = 86 + put_table(p + 86, 4);
    be16(r[kPpatOther].data, 2); /* an RGB pattern: left alone */
    r[kPpatOther].len = 40;
    memset(r[kPxm].data, 0, 24);
    r[kPxm].len = 24;
    be16(r[kPxm].data + 20, 9999); /* another clut */
    memcpy(r[kCltn].data, cltn, sizeof cltn);
    r[kCltn].len = sizeof cltn;
    r[kTxto].len = put_name(r[kTxto].data, kOldName, sizeof kOldName - 1);
}

/* Where resource i's bytes are in a fork built from r. */
static uint32_t place(const Res *r, int i)
{
    uint32_t at = 256;
    for (int k = 0; k < i; k++)
        at += 4 + r[k].len;
    return at + 4;
}

/* The fork in a buffer of exactly its length, so that a sanitizer sees any step outside. */
static uint8_t *build(const Res *r, int n, uint32_t *len)
{
    uint8_t data[2048], map[1024];
    uint32_t data_len = 0, at[32];
    for (int i = 0; i < n; i++) {
        at[i] = data_len;
        be32(data + data_len, r[i].len);
        memcpy(data + data_len + 4, r[i].data, r[i].len);
        data_len += 4 + r[i].len;
    }
    /* each resource has a type entry of its own unless the one before has the same type */
    int ntypes = 0;
    for (int i = 0; i < n; i++)
        if (!i || memcmp(r[i].type, r[i - 1].type, 4) != 0)
            ntypes++;
    memset(map, 0, sizeof map);
    uint32_t types = 28, refs = types + 2u + 8u * (uint32_t)ntypes;
    be16(map + 24, types);
    be16(map + types, (uint32_t)(ntypes - 1));
    int t = -1, count = 0;
    for (int i = 0; i < n; i++) {
        if (!i || memcmp(r[i].type, r[i - 1].type, 4) != 0) {
            t++;
            count = 0;
            memcpy(map + types + 2 + 8 * t, r[i].type, 4);
            be16(map + types + 2 + 8 * t + 6, refs - types);
        }
        be16(map + types + 2 + 8 * t + 4, (uint32_t)count++);
        be16(map + refs, (uint32_t)r[i].id);
        be16(map + refs + 2, 0xFFFF);
        be32(map + refs + 4, at[i]);
        map[refs + 4] = (uint8_t)r[i].attributes;
        refs += 12;
    }
    be16(map + 26, refs);
    *len = 256 + data_len + refs;
    uint8_t *fork = malloc(*len);
    memset(fork, 0, 256);
    be32(fork, 256);
    be32(fork + 4, 256 + data_len);
    be32(fork + 8, data_len);
    be32(fork + 12, refs);
    memcpy(fork + 256, data, data_len);
    memcpy(fork + 256 + data_len, map, refs);
    return fork;
}

static TrColor rgb(uint32_t v)
{
    TrColor c;
    c.r = (uint16_t)(((v >> 16) & 0xFFu) * 257u);
    c.g = (uint16_t)(((v >> 8) & 0xFFu) * 257u);
    c.b = (uint16_t)((v & 0xFFu) * 257u);
    return c;
}

static const uint32_t kTargets[] = {0xCC7733, 0xCC1144, 0xDDAA11, 0x9988DD, 0xCC22AA, 0x2255CC, 0xB0B0B0,
                                    0x11AAAA, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0x000000, 0xFFFFFF,
                                    0x102030, 0xF0E0D0};

/* Windows and highlights of one color, as "--color". */
static TrScheme one(uint32_t color, int strength)
{
    TrScheme s;
    s.parts = kTrWindows | kTrHighlights;
    s.strength = strength;
    s.windows = s.highlights = rgb(color);
    s.text = rgb(0);
    return s;
}

static TrScheme three(uint32_t windows, uint32_t highlights, uint32_t text, int parts)
{
    TrScheme s = one(windows, 55);
    s.parts = parts;
    s.highlights = rgb(highlights);
    s.text = rgb(text);
    return s;
}

static int recolor(uint8_t *fork, uint32_t len, TrScheme s, TrResult *r)
{
    return tr_recolor(fork, len, &s, 0, 0, r);
}

static int same(TrColor a, TrColor b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

static long absl(long v)
{
    return v < 0 ? -v : v;
}

/* One color: the luminance kept, one hue, black and white and strength 0 unchanged. */
static void check_color(TrColor in, TrColor target, int strength)
{
    TrColor out = tr_map(in, target, strength), again = tr_map(in, target, strength);
    CHECK(same(out, again));
    if (!strength || (!in.r && !in.g && !in.b) || (in.r == 65535 && in.g == 65535 && in.b == 65535)) {
        CHECK(same(out, in));
        return;
    }
    long y = (long)tr_luma(in.r, in.g, in.b);
    CHECK(absl((long)tr_luma(out.r, out.g, out.b) - y) <= 2);
    if (tr_spread(target) < kTrNeutral) {
        CHECK(out.r == out.g && out.g == out.b);
        return;
    }
    /* out - y is a multiple of target - y(target), not a negative one */
    long ty = (long)tr_luma(target.r, target.g, target.b);
    long d[3], e[3];
    d[0] = target.r - ty, d[1] = target.g - ty, d[2] = target.b - ty;
    e[0] = out.r - y, e[1] = out.g - y, e[2] = out.b - y;
    int m = 0;
    for (int i = 1; i < 3; i++)
        if (absl(d[i]) > absl(d[m]))
            m = i;
    CHECK((double)e[m] * (double)d[m] >= 0);
    for (int i = 0; i < 3; i++)
        CHECK(absl(e[i] - (long)((double)e[m] * (double)d[i] / (double)d[m])) <= 2);
}

static void test_mapping(void)
{
    for (size_t t = 0; t < sizeof kTargets / sizeof *kTargets; t++) {
        TrColor target = rgb(kTargets[t]);
        for (int s = 0; s <= 100; s += 5) {
            long before = -1;
            for (uint32_t g = 0; g <= 0xFF; g++) { /* the gray ramp stays a ramp */
                TrColor in = rgb(g * 0x010101u);
                check_color(in, target, s);
                TrColor out = tr_map(in, target, s);
                long y = (long)tr_luma(out.r, out.g, out.b);
                CHECK(y > before);
                before = y;
            }
        }
        for (uint32_t r = 0; r <= 0xFF; r += 0x33)
            for (uint32_t g = 0; g <= 0xFF; g += 0x33)
                for (uint32_t b = 0; b <= 0xFF; b += 0x11) {
                    TrColor in = rgb((r << 16) | (g << 8) | b);
                    check_color(in, target, 0);
                    check_color(in, target, 30);
                    check_color(in, target, 100);
                    /* a colored entry does not depend on the strength */
                    if (tr_spread(in) >= kTrNeutral)
                        CHECK(same(tr_map(in, target, 1), tr_map(in, target, 100)));
                }
    }
    /* grays: more strength, more color */
    TrColor copper = rgb(0xCC7733), gray = rgb(0xDDDDDD);
    CHECK(tr_spread(tr_map(gray, copper, 30)) < tr_spread(tr_map(gray, copper, 55)));
    CHECK(tr_spread(tr_map(gray, copper, 55)) < tr_spread(tr_map(gray, copper, 80)));
    /* a pale target tints less than a full one */
    CHECK(tr_spread(tr_map(gray, rgb(0xB0A8A0), 55)) < tr_spread(tr_map(gray, copper, 55)));
    /* lavender keeps its full saturation in the new hue */
    TrColor lavender = tr_map(rgb(0xCCCCFF), copper, 1);
    CHECK(lavender.r == 65535 && lavender.r > lavender.g && lavender.g > lavender.b);
    /* extremes in every corner stay inside their range and keep the luminance */
    for (uint32_t i = 0; i < 8; i++)
        for (size_t t = 0; t < sizeof kTargets / sizeof *kTargets; t++) {
            TrColor in = rgb(((i & 4) ? 0xFF0000u : 0) | ((i & 2) ? 0xFF00u : 0) | ((i & 1) ? 0xFFu : 0));
            check_color(in, rgb(kTargets[t]), 100);
        }
}

/* The fork must be refused with `want` (< 0: with anything) and keep every byte. */
static void refused_scheme(uint8_t *fork, uint32_t len, int want, TrScheme s)
{
    uint8_t *copy = malloc(len ? len : 1);
    TrResult r;
    memcpy(copy, fork, len);
    for (int twice = 0; twice < 2; twice++) {
        int err = tr_recolor(fork, len, &s, (const uint8_t *)"New name", 8, &r);
        CHECK(want < 0 ? err != kTrOk : err == want);
        CHECK(memcmp(copy, fork, len) == 0);
        CHECK(!r.seen && !r.changed && !r.text_slots && !r.named && !r.highlight);
    }
    free(copy);
}

static void refused(uint8_t *fork, uint32_t len, int want)
{
    refused_scheme(fork, len, want, three(0xCC7733, 0x11AAAA, 0x2255CC, kTrWindows | kTrHighlights | kTrText));
}

static TrColor color_at(const uint8_t *p)
{
    TrColor c;
    c.r = (uint16_t)tr_get16(p), c.g = (uint16_t)tr_get16(p + 2), c.b = (uint16_t)tr_get16(p + 4);
    return c;
}

/* Every combination of the three parts: exactly the bytes of the named parts change, and as the core's
 * color functions say. */
static void test_parts(void)
{
    Res r[kResources];
    uint32_t len;
    make_resources(r);
    uint8_t *old = build(r, kResources, &len);
    uint32_t clut = place(r, kClut), ppat = place(r, kPpat) + 86, clr = place(r, kClr);
    uint32_t hco = place(r, kCltn) + 18;
    for (int parts = 0; parts < 8; parts++) {
        TrScheme s = three(0xCC7733, 0x11AAAA, 0x2255CC, parts);
        uint8_t *fork = build(r, kResources, &len);
        uint8_t *may = calloc(len, 1);
        TrResult res;
        CHECK(recolor(fork, len, s, &res) == kTrOk);
        CHECK(res.seen == 15 && res.cluts == 1 && res.ppats == 1 && res.skipped == 1 && !res.named);
        for (int table = 0; table < 2; table++)
            for (int k = 0; k < (table ? 4 : kEntries); k++) {
                uint32_t at = (table ? ppat : clut) + 10 + 8 * (uint32_t)k;
                TrColor in = color_at(old + at), want = tr_scheme_color(&s, in);
                int neutral = tr_spread(in) < kTrNeutral;
                int kept = neutral ? !(parts & kTrWindows) : !(parts & kTrHighlights);
                if (kept)
                    CHECK(same(want, in));
                if (!table && k == 9 && (parts & kTrText))
                    want = tr_scheme_text(&s);
                CHECK(same(color_at(fork + at), want));
                memset(may + at, 1, 6);
            }
        CHECK(res.text_slots == (parts & kTrText ? 16u : 0u));
        for (uint32_t slot = 1; slot <= sizeof kSlots; slot++) {
            uint32_t at = clr + 4 * slot;
            uint32_t want = (parts & kTrText) && tr_text_slot(slot) ? 9u : kSlots[slot - 1];
            CHECK(tr_get16(fork + at) == 7000 && tr_get16(fork + at + 2) == want);
            if (parts & kTrText)
                memset(may + at, 1, 4);
        }
        CHECK(res.highlight == (parts & kTrHighlights ? 1u : 0u));
        CHECK(same(color_at(fork + hco), parts & kTrHighlights ? tr_scheme_color(&s, color_at(old + hco))
                                                                : color_at(old + hco)));
        if (parts & kTrHighlights)
            memset(may + hco, 1, 6);
        for (uint32_t i = 0; i < len; i++)
            if (!may[i])
                CHECK(fork[i] == old[i]);
        if (!parts)
            CHECK(memcmp(fork, old, len) == 0 && !res.changed);
        /* a second time: the same text entry, no other slot */
        if (parts == kTrText) {
            uint8_t *again = malloc(len);
            memcpy(again, fork, len);
            CHECK(recolor(again, len, s, &res) == kTrOk && res.text_slots == 16 && res.changed == 0);
            CHECK(memcmp(again, fork, len) == 0);
            /* another text color lands in the same entry; keeping the text keeps it */
            CHECK(recolor(again, len, three(0, 0, 0xCC1144, kTrText), &res) == kTrOk && res.text_slots == 16);
            CHECK(same(color_at(again + clut + 10 + 8 * 9), tr_scheme_text(&(TrScheme){kTrText, 0, {0, 0, 0},
                                                                                       {0, 0, 0}, rgb(0xCC1144)})));
            CHECK(memcmp(again + clr, fork + clr, 152) == 0);
            memcpy(again, fork, len);
            CHECK(recolor(again, len, one(0xDDAA11, 80), &res) == kTrOk);
            CHECK(memcmp(again + clut + 10 + 8 * 9, fork + clut + 10 + 8 * 9, 6) == 0);
            CHECK(memcmp(again + clr, fork + clr, 152) == 0);
            free(again);
        }
        free(may);
        free(fork);
    }
    free(old);
    /* strength 0 leaves the windows */
    TrScheme zero = one(0xCC7733, 0);
    CHECK(same(tr_scheme_color(&zero, rgb(0xDDDDDD)), rgb(0xDDDDDD)));
    CHECK(!same(tr_scheme_color(&zero, rgb(0x333399)), rgb(0x333399)));
}

/* Text is dark enough and keeps black. */
static void test_text_color(void)
{
    for (size_t t = 0; t < sizeof kTargets / sizeof *kTargets; t++) {
        TrScheme s = three(0, 0, kTargets[t], kTrText);
        TrColor c = tr_scheme_text(&s), seen = tr_screen256(c);
        CHECK(tr_luma(c.r >> 8, c.g >> 8, c.b >> 8) <= kTrTextLuma);
        CHECK(tr_luma(seen.r >> 8, seen.g >> 8, seen.b >> 8) <= kTrTextLuma + 8);
    }
    TrScheme none = three(0, 0, 0xCC1144, 0);
    CHECK(same(tr_scheme_text(&none), rgb(0)));
    TrScheme black = three(0, 0, 0, kTrText);
    CHECK(same(tr_scheme_text(&black), rgb(0)));
}

static void test_fork(void)
{
    Res r[kResources];
    uint32_t len;
    uint8_t *fork;
    TrResult res;
    TrScheme text = three(0, 0, 0x2255CC, kTrText), copper = one(0xCC7733, 55);

    CHECK(recolor(0, 0, copper, 0) == kTrBadArgument);
    make_resources(r);
    fork = build(r, kResources, &len);
    CHECK(tr_recolor(fork, len, 0, 0, 0, 0) == kTrBadArgument);
    CHECK(recolor(fork, len, one(0xCC7733, 101), 0) == kTrBadArgument);
    CHECK(recolor(fork, len, one(0xCC7733, -1), 0) == kTrBadArgument);
    CHECK(tr_recolor(fork, len, &copper, (const uint8_t *)"x", -1, 0) == kTrBadArgument);
    free(fork);

    /* each of the four resources the loader needs */
    for (int i = 0; i < 4; i++) {
        make_resources(r);
        r[i].id += 1;
        fork = build(r, kResources, &len);
        refused(fork, len, kTrNotATheme);
        free(fork);
    }
    for (int i = kClut; i <= kPpatOther; i++) {
        make_resources(r);
        r[i].attributes = 1;
        fork = build(r, kResources, &len);
        refused(fork, len, kTrCompressed);
        free(fork);
    }
    /* what only the text color reads: refused with it, not read for the rest */
    static const struct {
        int resource;
        uint32_t offset, value, bytes, length; /* length 0: kept */
        int want;
    } wrong[] = {
        {kPlut, 6, 11, 2, 0, kTrMalformed},      /* one entry more than there is */
        {kPlut, 6, 9, 2, 0, kTrMalformed},       /* one fewer */
        {kPlut, 0, 0, 2, 7, kTrMalformed},       /* cut */
        {kClr, 2, 38, 2, 0, kTrMalformed},
        {kClr, 2, 0, 2, 4, kTrMalformed},        /* no slot */
        {kClr, 6, 11, 2, 0, kTrMalformed},       /* an entry the clut has not */
        {kClr, 6 + 4 * 36, 0xFFFF, 2, 0, kTrMalformed},
        {kClr, 4, 7005, 2, 0, kTrMalformed},     /* no such clut */
    };
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        make_resources(r);
        be16(r[wrong[i].resource].data + wrong[i].offset, wrong[i].value);
        if (wrong[i].length)
            r[wrong[i].resource].len = wrong[i].length;
        fork = build(r, kResources, &len);
        refused_scheme(fork, len, wrong[i].want, text);
        CHECK(recolor(fork, len, copper, &res) == kTrOk && res.changed > 0 && !res.text_slots);
        free(fork);
    }
    for (int i = kPlut; i <= kClr; i++) {
        make_resources(r);
        r[i].attributes = 1;
        fork = build(r, kResources, &len);
        refused_scheme(fork, len, kTrCompressed, text);
        CHECK(recolor(fork, len, copper, 0) == kTrOk);
        free(fork);
    }
    /* no free entry: the palettes use 9 and 10; a pixel map names the clut */
    for (int way = 0; way < 2; way++) {
        make_resources(r);
        if (way == 0) {
            be16(r[kPlut].data + 14 + 8 * 8, 9);
            be16(r[kPlut].data + 14 + 8 * 9, 10);
        } else {
            be16(r[kPxm].data + 20, 7000);
        }
        fork = build(r, kResources, &len);
        refused_scheme(fork, len, kTrNoTextEntry, text);
        CHECK(tr_text_room(fork, len) == kTrNoTextEntry);
        CHECK(recolor(fork, len, copper, &res) == kTrOk && res.changed > 0);
        free(fork);
    }
    /* one of the two taken: the other */
    make_resources(r);
    be16(r[kPlut].data + 14 + 8 * 8, 9);
    fork = build(r, kResources, &len);
    CHECK(tr_text_room(fork, len) == kTrOk && tr_text_room(fork, len - 1) != kTrOk && tr_text_room(0, 0) != kTrOk);
    CHECK(recolor(fork, len, text, &res) == kTrOk && res.text_slots == 16);
    CHECK(tr_get16(fork + place(r, kClr) + 6) == 10);
    free(fork);

    /* a highlight list that does not parse exactly is left alone */
    static const struct {
        uint32_t offset, value, length;
    } lists[] = {{2, 4, 0}, {2, 2, 0}, {0, 0xFFFF, 0}, {16, 5, 0}, {16, 0x7FFF, 0}, {2, 3, 59}, {2, 3, 61}, {2, 3, 3}};
    for (size_t i = 0; i < sizeof lists / sizeof *lists; i++) {
        make_resources(r);
        be16(r[kCltn].data + lists[i].offset, lists[i].value);
        if (lists[i].length)
            r[kCltn].len = lists[i].length;
        fork = build(r, kResources, &len);
        uint8_t *old = build(r, kResources, &len);
        CHECK(recolor(fork, len, copper, &res) == kTrOk && !res.highlight && res.changed > 0);
        CHECK(memcmp(fork + place(r, kCltn), old + place(r, kCltn), r[kCltn].len) == 0);
        free(fork);
        free(old);
    }

    /* the name: shorter and equal are written and padded, longer is not */
    static const char long_name[] = "0123456789012345678901234567890";
    for (int n = 0; n <= 31; n++) {
        make_resources(r);
        r[kTxto].len = put_name(r[kTxto].data, "Old name of 12", 12);
        fork = build(r, kResources, &len);
        uint8_t *old = build(r, kResources, &len);
        uint32_t at = place(r, kTxto);
        CHECK(tr_recolor(fork, len, &copper, (const uint8_t *)long_name, n, &res) == kTrOk);
        CHECK(res.named == (n <= 12 ? 1u : 0u));
        for (int i = 0; i < 12; i++)
            CHECK(fork[at + 12 + i] == (n <= 12 ? (i < n ? long_name[i] : ' ') : old[at + 12 + i]));
        CHECK(memcmp(fork + at, old + at, 12) == 0);
        free(fork);
        free(old);
    }
    static const struct {
        uint32_t offset, value, bytes;
    } names[] = {{0, 56, 4}, {4, 0x02000000, 4}, {8, 3, 2}, {10, 49, 2}, {10, 0xFFFF, 2}, {10, 44, 2}, {57, 1, 2}};
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        make_resources(r);
        if (names[i].bytes == 2)
            be16(r[kTxto].data + names[i].offset, names[i].value);
        else
            be32(r[kTxto].data + names[i].offset, names[i].value);
        fork = build(r, kResources, &len);
        uint8_t *old = build(r, kResources, &len);
        CHECK(tr_recolor(fork, len, &copper, (const uint8_t *)"x", 1, &res) == kTrOk && !res.named);
        CHECK(memcmp(fork + place(r, kTxto), old + place(r, kTxto), r[kTxto].len) == 0);
        free(fork);
        free(old);
    }
    /* compressed: left alone */
    make_resources(r);
    r[kCltn].attributes = r[kTxto].attributes = r[kPxm].attributes = 1;
    fork = build(r, kResources, &len);
    CHECK(tr_recolor(fork, len, &copper, (const uint8_t *)"x", 1, &res) == kTrOk && !res.named && !res.highlight);
    free(fork);

    /* wrong tables and patterns */
    static const struct {
        int resource;
        uint32_t offset, value, bytes;
    } bad[] = {
        {kClut, 6, 11, 2},         /* one entry more than there is */
        {kClut, 6, 0x7FFF, 2},     /* many more */
        {kPpat, 2, 10, 4},         /* PixMap inside the header */
        {kPpat, 2, 0x10000, 4},    /* PixMap outside */
        {kPpat, 2, 0xFFFFFFF0u, 4},
        {kPpat, 6, 0x10000, 4},    /* pixels outside */
        {kPpat, 6, 90, 4},         /* pixels over the table */
        {kPpat, 28 + 42, 0, 4},    /* table over the header */
        {kPpat, 28 + 42, 40, 4},   /* table over the PixMap */
        {kPpat, 28 + 42, 80, 4},   /* table over the pixels */
        {kPpat, 28 + 42, 120, 4},  /* table cut off */
        {kPpat, 28 + 42, 0xFFFFFFF8u, 4},
        {kPpat, 86 + 6, 4, 2},     /* one entry more than there is */
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        make_resources(r);
        uint8_t *p = r[bad[i].resource].data + bad[i].offset;
        if (bad[i].bytes == 2)
            be16(p, bad[i].value);
        else
            be32(p, bad[i].value);
        fork = build(r, kResources, &len);
        refused(fork, len, kTrMalformed);
        free(fork);
    }
    make_resources(r);
    r[kPpat].len = 27;
    fork = build(r, kResources, &len);
    refused(fork, len, kTrMalformed);
    free(fork);

    /* two resources on the same bytes; a resource inside another */
    make_resources(r);
    fork = build(r, kResources, &len);
    uint32_t map = tr_get32(fork + 4), types = map + 28, refs = types + 2 + 8 * 9;
    uint32_t clut_off = tr_get32(fork + refs + 12 * kClut + 4);
    be32(fork + refs + 12 * kPxm + 4, clut_off);
    refused(fork, len, kTrOverlap);
    be32(fork + refs + 12 * kPxm + 4, clut_off + 4 + 6); /* the second entry's words read as a length */
    refused(fork, len, -1);
    free(fork);
    /* the map over the data */
    make_resources(r);
    fork = build(r, kResources, &len);
    be32(fork + 8, len - 256);
    refused(fork, len, kTrOverlap);
    free(fork);

    /* cut at every length */
    make_resources(r);
    fork = build(r, kResources, &len);
    for (uint32_t n = 0; n < len; n++) {
        uint8_t *cut = malloc(n ? n : 1);
        memcpy(cut, fork, n);
        refused(cut, n, -1);
        free(cut);
    }
    /* random damage, fixed seed: whatever is accepted or not, nothing outside the buffer is touched */
    uint32_t seed = 0x54686D65u;
    long accepted = 0;
    TrScheme all = three(0x2255CC, 0x11AAAA, 0xCC1144, kTrWindows | kTrHighlights | kTrText);
    for (int round = 0; round < 20000; round++) {
        uint8_t *copy = malloc(len), *before = malloc(len);
        memcpy(copy, fork, len);
        seed = seed * 1103515245u + 12345u;
        int hits = 1 + (int)((seed >> 16) % 6u);
        for (int h = 0; h < hits; h++) {
            seed = seed * 1103515245u + 12345u;
            uint32_t where = (seed >> 8) % len;
            if (round & 1) /* half of the rounds aim at the header and the map */
                where = h & 1 ? (seed >> 8) % 16u : tr_get32(fork + 4) + (seed >> 8) % tr_get32(fork + 12);
            seed = seed * 1103515245u + 12345u;
            copy[where] = (uint8_t)((seed >> 16) & 0xFFu);
        }
        memcpy(before, copy, len);
        int err = tr_recolor(copy, len, &all, (const uint8_t *)"Damaged", 7, 0);
        if (err == kTrOk)
            accepted++;
        else
            CHECK(memcmp(before, copy, len) == 0);
        free(copy);
        free(before);
    }
    CHECK(accepted > 0 && accepted < 20000);
    free(fork);
}

/* ---- 256 colors ---- */
static int cell_nearest(int r, int g, int b)
{
    int q[3], best = 1 << 30, color = 0;
    q[0] = (r >> 4) * 17, q[1] = (g >> 4) * 17, q[2] = (b >> 4) * 17;
    for (int i = 0; i < 256; i++) {
        uint32_t p = tr_palette(i);
        int dr = (int)(p >> 16) - q[0], dg = (int)((p >> 8) & 0xFF) - q[1], db = (int)(p & 0xFF) - q[2];
        if (dr * dr + dg * dg + db * db < best) {
            best = dr * dr + dg * dg + db * db;
            color = (int)p;
        }
    }
    return color;
}

/* The reference, in floating point, with the weights 2, 1, 5, 4: the study the core's integer choice was
 * made from. */
static int ref_luma(const int c[3])
{
    return (299 * c[0] + 587 * c[1] + 114 * c[2] + 500) / 1000;
}

static int ref_sat(const int c[3])
{
    int y = ref_luma(c), s = 0;
    for (int i = 0; i < 3; i++)
        if (c[i] != y) {
            int q = abs(c[i] - y) * 1000 / (c[i] > y ? 255 - y : y);
            s = q > s ? q : s;
        }
    return s;
}

static void ref_map(const int c[3], const int t[3], int strength, int out[3])
{
    int y = ref_luma(c), ty = ref_luma(t), lo = c[0], hi = c[0];
    for (int i = 0; i < 3; i++) {
        lo = c[i] < lo ? c[i] : lo;
        hi = c[i] > hi ? c[i] : hi;
        out[i] = c[i];
    }
    if ((hi == 0) || (lo == 255))
        return;
    double s = hi - lo < 8 ? fmin(1000, ref_sat(t) * 3 / 2) * strength / 100 / 1000.0 : ref_sat(c) / 1000.0;
    double m = 1e9;
    for (int i = 0; i < 3; i++) {
        int e = t[i] - ty;
        if (e)
            m = fmin(m, (e > 0 ? 255 - y : y) / (double)abs(e));
    }
    for (int i = 0; i < 3; i++)
        out[i] = (int)floor(y + (t[i] - ty) * m * s + 0.5);
}

static double ref_cost(const int c[3], const int t[3], uint32_t p)
{
    int y = ref_luma(c), ty = ref_luma(t), v[3];
    v[0] = (int)(p >> 16), v[1] = (int)((p >> 8) & 0xFF), v[2] = (int)(p & 0xFF);
    int py = ref_luma(v);
    double along = 0, dd = 0, ee = 0;
    for (int i = 0; i < 3; i++) {
        double e = (v[i] - py) - (c[i] - y), d = t[i] - ty;
        along += e * d;
        dd += d * d;
        ee += e * e;
    }
    along /= sqrt(dd);
    double across = fmax(0, ee - along * along);
    return 2.0 * (py - y) * (py - y) + (along > 0 ? 1 : 4) * along * along + 5 * across;
}

static uint32_t ref_choose(const int c[3], const int t[3])
{
    double best = 1e18;
    uint32_t color = 0;
    for (int i = 0; i < 256; i++) {
        double cost = ref_cost(c, t, tr_palette(i));
        if (cost < best) {
            best = cost;
            color = tr_palette(i);
        }
    }
    return color;
}

static void ref_snap(const int c[3], const int t[3], int out[3])
{
    uint32_t p = ref_choose(c, t);
    int w[3];
    w[0] = (int)(p >> 16), w[1] = (int)((p >> 8) & 0xFF), w[2] = (int)(p & 0xFF);
    for (int k = 0; k <= 32; k++) {
        for (int i = 0; i < 3; i++)
            out[i] = c[i] + (int)floor((w[i] - c[i]) * k / 32.0);
        if ((uint32_t)cell_nearest(out[0], out[1], out[2]) == p)
            return;
    }
    memcpy(out, w, sizeof w);
}

static void test_256(void)
{
    /* the quick nearest color against the search of all 256, in every cell */
    for (int i = 0; i < 4096; i++) {
        int r = (i >> 8) * 16 + 7, g = ((i >> 4) & 15) * 16 + 7, b = (i & 15) * 16 + 7;
        CHECK((int)tr_near(r, g, b) == cell_nearest(r, g, b));
    }
    /* a table color shows as itself */
    for (int i = 0; i < 256; i++) {
        uint32_t p = tr_palette(i);
        CHECK(tr_near((int)(p >> 16), (int)((p >> 8) & 0xFF), (int)(p & 0xFF)) == p);
    }
    /* what is written shows as the chosen color */
    for (size_t t = 0; t < sizeof kTargets / sizeof *kTargets; t++)
        for (uint32_t i = 0; i < 17 * 17 * 17; i += 7) {
            TrColor c = rgb((i / 289 * 15) << 16 | (i / 17 % 17 * 15) << 8 | (i % 17 * 15)), hue = rgb(kTargets[t]);
            TrColor q = tr_snap(c, hue, 255);
            int v[3], h[3];
            v[0] = c.r >> 8, v[1] = c.g >> 8, v[2] = c.b >> 8;
            h[0] = hue.r >> 8, h[1] = hue.g >> 8, h[2] = hue.b >> 8;
            CHECK(tr_near(q.r >> 8, q.g >> 8, q.b >> 8) == tr_choose(v, h, 255));
        }
    /* against the reference: the 7 chromatic swatches, the 3 strengths, the default theme's grays and
     * lavenders */
    static const uint32_t colors[7] = {0xCC7733, 0xCC1144, 0xDDAA11, 0x9988DD, 0xCC22AA, 0x2255CC, 0x11AAAA};
    static const uint32_t sources[17] = {0xEEEEEE, 0xDDDDDD, 0xCCCCCC, 0xBBBBBB, 0xAAAAAA, 0x999999,
                                         0x888888, 0x777777, 0x666666, 0x555555, 0x444444, 0x222222,
                                         0xCCCCFF, 0x9999FF, 0x6666CC, 0x333399, 0x000088};
    static const int strengths[3] = {30, 55, 80};
    int choices = 0, ties = 0, different = 0, most = 0, most_same = 0, inputs = 0, snapping = 0;
    for (int t = 0; t < 7; t++)
        for (int k = 0; k < 3; k++)
            for (int i = 0; i < 17; i++) {
                TrScheme s = one(colors[t], strengths[k]);
                TrColor in = rgb(sources[i]), hue = rgb(colors[t]), ours = tr_scheme_color(&s, in);
                TrColor mapped = tr_map(in, hue, tr_spread(in) < kTrNeutral ? strengths[k] : 100);
                int c[3], h[3], src[3], m[3], ref[3];
                c[0] = mapped.r >> 8, c[1] = mapped.g >> 8, c[2] = mapped.b >> 8;
                h[0] = hue.r >> 8, h[1] = hue.g >> 8, h[2] = hue.b >> 8;
                src[0] = in.r >> 8, src[1] = in.g >> 8, src[2] = in.b >> 8;
                /* the choice alone, from the same color */
                uint32_t a = tr_choose(c, h, 255), b = ref_choose(c, h);
                choices++;
                if (a != b) {
                    if (ref_cost(c, h, a) <= ref_cost(c, h, b) * 1.01 + 1)
                        ties++;
                    else {
                        different++;
                        printf("choice: %02X%02X%02X for %06X: %06X, reference %06X (cost %.0f, %.0f)\n", (unsigned)c[0],
                               (unsigned)c[1], (unsigned)c[2], (unsigned)colors[t], (unsigned)a, (unsigned)b,
                               ref_cost(c, h, a), ref_cost(c, h, b));
                    }
                }
                /* the written color against the reference's way from the same mapped color */
                ref_snap(c, h, ref);
                int same_way = abs((ours.r >> 8) - ref[0]);
                same_way = abs((ours.g >> 8) - ref[1]) > same_way ? abs((ours.g >> 8) - ref[1]) : same_way;
                same_way = abs((ours.b >> 8) - ref[2]) > same_way ? abs((ours.b >> 8) - ref[2]) : same_way;
                if (tr_spread(in) < kTrNeutral || tr_spread(mapped) >= kTrNeutral)
                    snapping = same_way > snapping ? same_way : snapping;
                /* the whole way, with the reference's own mapping */
                ref_map(src, h, strengths[k], m);
                ref_snap(m, h, ref);
                for (int n = 0; n < 3; n++)
                    inputs = abs(m[n] - c[n]) > inputs ? abs(m[n] - c[n]) : inputs;
                int d = abs((ours.r >> 8) - ref[0]);
                d = abs((ours.g >> 8) - ref[1]) > d ? abs((ours.g >> 8) - ref[1]) : d;
                d = abs((ours.b >> 8) - ref[2]) > d ? abs((ours.b >> 8) - ref[2]) : d;
                most = d > most ? d : most;
                if (tr_near(ours.r >> 8, ours.g >> 8, ours.b >> 8) == tr_near(ref[0], ref[1], ref[2]))
                    most_same = d > most_same ? d : most_same;
                else
                    printf("shows otherwise: %06X %06X %d: ours %02X%02X%02X, reference %02X%02X%02X\n",
                           (unsigned)sources[i], (unsigned)colors[t], strengths[k], (unsigned)(ours.r >> 8),
                           (unsigned)(ours.g >> 8), (unsigned)(ours.b >> 8), (unsigned)ref[0], (unsigned)ref[1],
                           (unsigned)ref[2]);
            }
    printf("256 colors: %d choices against the reference from the same color, %d ties, %d otherwise; a written "
           "color differs by at most %d from the reference's way from the same mapped color\n",
           choices, ties, different, snapping);
    printf("256 colors, against the reference's own floating point mapping (inputs up to %d apart): at most %d "
           "(%d where both show the same table color)\n",
           inputs, most, most_same);
    CHECK(different == 0);
}

/* The two themes of a Copland image, if the image is there. */
static void test_real(const char *image)
{
    FILE *f = fopen(image, "rb");
    if (!f) {
        printf("real themes: SKIP (%s is absent)\n", image);
        return;
    }
    fclose(f);
    ch_hfs v;
    ch_hfs_file *files;
    ch_hfs_open(image, &v);
    size_t n = ch_hfs_catalog(&v, &files);
    static const char *const suffix[2] = {":Themes:Default Theme", ":Themes:Z Theme"};
    for (int k = 0; k < 2; k++) {
        const ch_hfs_file *theme = ch_hfs_find(files, n, suffix[k]);
        ch_buf fork;
        ch_hfs_read_fork(&v, theme->r_exts, theme->r_lg_len, &fork);
        uint8_t *copy = malloc(fork.len), *second = malloc(fork.len);
        TrResult res;
        for (size_t t = 0; t < 8; t++) {
            memcpy(copy, fork.p, fork.len);
            CHECK(recolor(copy, (uint32_t)fork.len, one(kTargets[t], 55), &res) == kTrOk);
            CHECK(res.cluts >= 60 && res.ppats >= 60 && res.skipped == 0 && res.highlight);
            /* a gray target only takes the color from the accents */
            CHECK(tr_spread(rgb(kTargets[t])) < kTrNeutral ? res.changed > 0 : res.changed > res.seen / 2);
            if (!t)
                printf("real %s: %u cluts, %u ppats, %u entries, %u changed\n", suffix[k] + 1, (unsigned)res.cluts,
                       (unsigned)res.ppats, (unsigned)res.seen, (unsigned)res.changed);
        }
        TrScheme s = three(0xCC7733, 0x11AAAA, 0x2255CC, kTrWindows | kTrHighlights | kTrText);
        CHECK(tr_text_room(fork.p, (uint32_t)fork.len) == (k ? kTrNoTextEntry : kTrOk));
        memcpy(copy, fork.p, fork.len);
        int err = tr_recolor(copy, (uint32_t)fork.len, &s, (const uint8_t *)"Mine", 4, &res);
        if (k == 0) { /* the default theme has a free entry and a name */
            CHECK(err == kTrOk && res.text_slots == 16 && res.named);
            memcpy(second, copy, fork.len);
            s.parts = kTrText;
            CHECK(tr_recolor(second, (uint32_t)fork.len, &s, 0, 0, &res) == kTrOk && res.text_slots == 16);
            CHECK(memcmp(second, copy, fork.len) == 0);
        } else { /* "Z Theme": its palettes use every entry */
            CHECK(err == kTrNoTextEntry && memcmp(copy, fork.p, fork.len) == 0);
        }
        printf("real %s with a text color: %s\n", suffix[k] + 1, tr_error_text(err));
        /* the colors a theme of one color has: what the cache of the recoloring has to work on */
        {
            static uint16_t seen[4096][3];
            int distinct = 0;
            TrFork tf = {0, 0, 0, 0, 0, 0, 0};
            TrAt at = {0, 0};
            TrItem item;
            CHECK(tr_open(&tf, fork.p, (uint32_t)fork.len) == kTrOk);
            while (tr_next(&tf, &at, &item) == 1) {
                uint32_t off;
                if ((item.type != TR_TYPE('c', 'l', 'u', 't') && item.type != TR_TYPE('p', 'p', 'a', 't')) ||
                    tr_find_table(item.type, fork.p + item.at, item.len, &off) != 1)
                    continue;
                long count = tr_table(fork.p + item.at, item.len, off);
                for (long e = 0; e < count; e++) {
                    TrColor c = color_at(fork.p + item.at + off + 10 + 8 * e);
                    int i = 0;
                    while (i < distinct && (seen[i][0] != c.r || seen[i][1] != c.g || seen[i][2] != c.b))
                        i++;
                    if (i == distinct && distinct < 4096) {
                        seen[i][0] = c.r, seen[i][1] = c.g, seen[i][2] = c.b;
                        distinct++;
                    }
                }
            }
            /* misses of the cache, in the order the core reads */
            static TrColor cache[kTrCache];
            static uint8_t used[kTrCache];
            long misses = 0;
            memset(used, 0, sizeof used);
            at.type = at.ref = 0;
            while (tr_next(&tf, &at, &item) == 1) {
                uint32_t off;
                if ((item.type != TR_TYPE('c', 'l', 'u', 't') && item.type != TR_TYPE('p', 'p', 'a', 't')) ||
                    tr_find_table(item.type, fork.p + item.at, item.len, &off) != 1)
                    continue;
                long count = tr_table(fork.p + item.at, item.len, off);
                for (long e = 0; e < count; e++) {
                    TrColor c = color_at(fork.p + item.at + off + 10 + 8 * e);
                    uint32_t h = ((c.r >> 8) * 7u ^ (c.g >> 8) * 13u ^ (c.b >> 8) * 29u) % kTrCache;
                    if (!used[h] || !same(cache[h], c)) {
                        misses++;
                        used[h] = 1;
                        cache[h] = c;
                    }
                }
            }
            printf("real %s: %d distinct colors, %ld computed with the cache\n", suffix[k] + 1, distinct, misses);
            memset(seen, 0, sizeof seen);
        }
        free(copy);
        free(second);
        ch_buf_free(&fork);
    }
    ch_hfs_free_catalog(files, n);
    ch_hfs_close(&v);
}

/* A fork of the four resources a theme needs and `extra` more, each with 4 bytes of its own. */
static int check_many(int extra)
{
    static const uint32_t types[4] = {TR_TYPE('t', 'd', 'a', 't'), TR_TYPE('i', 'd', 'o', 'i'), TR_TYPE('p', 'l', 'u', 't'),
                                      TR_TYPE('c', 'l', 'r', '#')};
    static const int ids[4] = {1, 0, 386, 384};
    static uint8_t fork[16 + 8 * 2100 + 30 + 8 * 5 + 12 * 2100];
    int n = 4 + extra, types_n = extra ? 5 : 4;
    uint32_t data = 8u * (uint32_t)n, map = 16 + data, list = 28, refs = 2u + 8u * (uint32_t)types_n;
    uint32_t len = map + list + refs + 12u * (uint32_t)n;
    memset(fork, 0, sizeof fork);
    be32(fork, 16), be32(fork + 4, map), be32(fork + 8, data), be32(fork + 12, len - map);
    for (int i = 0; i < n; i++)
        be32(fork + 16 + 8 * i, 4);
    be16(fork + map + 24, list);
    be16(fork + map + 26, len - map);
    be16(fork + map + list, (uint32_t)types_n - 1);
    for (int t = 0, ref = 0; t < types_n; t++) {
        uint8_t *e = fork + map + list + 2 + 8 * t;
        int count = t < 4 ? 1 : extra;
        be32(e, t < 4 ? types[t] : TR_TYPE('x', 'x', 'x', 'x'));
        be16(e + 4, (uint32_t)count - 1);
        be16(e + 6, refs + 12u * (uint32_t)ref);
        for (int i = 0; i < count; i++, ref++) {
            uint8_t *r = fork + map + list + refs + 12 * ref;
            be16(r, (uint32_t)(t < 4 ? ids[t] : i));
            be16(r + 2, 0xFFFF);
            be32(r + 4, 8u * (uint32_t)ref); /* attributes 0, the data's offset */
        }
    }
    TrFork f;
    int err = tr_open(&f, fork, len);
    return err == kTrOk ? tr_check(&f) : err;
}

static void test_many_resources(void)
{
    CHECK(check_many(376) == kTrOk); /* as many as the themes of the system, and more */
    CHECK(check_many(kTrMaxResources - 4) == kTrOk);
    CHECK(check_many(kTrMaxResources - 3) == kTrMalformed);
}

int main(int argc, char **argv)
{
    test_mapping();
    test_256();
    test_many_resources();
    test_text_color();
    test_parts();
    test_fork();
    if (argc > 1)
        test_real(argv[1]);
    printf("theme_recolor: %ld checks, %ld failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
