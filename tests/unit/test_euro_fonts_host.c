/* GPL-3.0-or-later. Host test of goldenpatch/euro_fonts.c on fonts made here (no Apple file). */
#include <stdio.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "coplandhost/rsrc.h"
#include "../../tools/host/goldenpatch/euro_fonts.h"

static int g_checks, g_fails;
#define CHECK(c)                                                                                                  \
    do {                                                                                                          \
        g_checks++;                                                                                               \
        if (!(c)) {                                                                                               \
            g_fails++;                                                                                            \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                           \
        }                                                                                                         \
    } while (0)

static void u16(ch_buf *b, int v) { ch_buf_u16(b, (uint16_t)v); }

static uint32_t sum_of(const uint8_t *p, size_t n)
{
    uint32_t s = 0;
    for (size_t i = 0; i < n; i++)
        s += (uint32_t)p[i] << (24 - 8 * (i & 3));
    return s;
}

/* ---- a TrueType font: glyph 0 empty, 1 the digit '0' (two boxes, stroke 100 x 80), 2 the currency sign, 3 a
 * composite of glyph 1 or 2 */
static void rect(ch_buf *g, int *px, int *py, int x0, int y0, int x1, int y1, int hole, int axis)
{
    int xs[4] = {x0, x0, x1, x1}, ys[4] = {y0, y1, y1, y0};
    for (int i = 0; i < 4; i++) {
        int k = hole ? 3 - i : i;
        u16(g, axis ? ys[k] - *py : xs[k] - *px);
        if (axis)
            *py = ys[k];
        else
            *px = xs[k];
    }
}

static int gOldRoom = 390; /* bytes of the old currency sign after its header */
static int gDigitLeft = 100, gDigitRight = 900; /* the outline of '0'; its advance is 1024 */

static void make_font(ch_buf *f, int composite_of, int uni_gid, int italic)
{
    static const char *tags[9] = {"cmap", "glyf", "hdmx", "head", "hhea", "hmtx", "loca", "maxp", "post"};
    ch_buf t[9], g0, g2, g3;
    int px = 0, py = 0;
    for (int i = 0; i < 9; i++)
        ch_buf_init(&t[i]);
    ch_buf_init(&g0), ch_buf_init(&g2), ch_buf_init(&g3);
    u16(&g0, 2), u16(&g0, gDigitLeft), u16(&g0, 0), u16(&g0, gDigitRight), u16(&g0, 1400), u16(&g0, 3), u16(&g0, 7), u16(&g0, 0);
    for (int i = 0; i < 8; i++)
        ch_buf_u8(&g0, 1);
    for (int axis = 0; axis < 2; axis++) {
        rect(&g0, &px, &py, gDigitLeft, 0, gDigitRight, 1400, 0, axis);
        rect(&g0, &px, &py, gDigitLeft + 100, 80, gDigitRight - 100, 1320, 1, axis);
    }
    u16(&g2, 1), u16(&g2, 0), u16(&g2, 0), u16(&g2, 10), u16(&g2, 10);
    ch_buf_zero(&g2, (size_t)gOldRoom); /* the old glyph's room */
    u16(&g3, -1), u16(&g3, 0), u16(&g3, 0), u16(&g3, 10), u16(&g3, 10);
    u16(&g3, 2), u16(&g3, composite_of), ch_buf_u8(&g3, 0), ch_buf_u8(&g3, 0);
    /* cmap: Mac Roman format 0, Windows Unicode format 4 */
    u16(&t[0], 0), u16(&t[0], 2);
    u16(&t[0], 1), u16(&t[0], 0), ch_buf_u32(&t[0], 20);
    u16(&t[0], 3), u16(&t[0], 1), ch_buf_u32(&t[0], 282);
    u16(&t[0], 0), u16(&t[0], 262), u16(&t[0], 0);
    for (int i = 0; i < 256; i++)
        ch_buf_u8(&t[0], (uint8_t)(i == '0' ? 1 : i == 0xDB ? 2 : 0));
    u16(&t[0], 4), u16(&t[0], 40), u16(&t[0], 0), u16(&t[0], 6), u16(&t[0], 4), u16(&t[0], 1), u16(&t[0], 2);
    u16(&t[0], '0'), u16(&t[0], 0xA4), u16(&t[0], 0xFFFF), u16(&t[0], 0);
    u16(&t[0], '0'), u16(&t[0], 0xA4), u16(&t[0], 0xFFFF);
    u16(&t[0], 1 - '0'), u16(&t[0], uni_gid - 0xA4), u16(&t[0], 1);
    u16(&t[0], 0), u16(&t[0], 0), u16(&t[0], 0);
    ch_buf_put(&t[1], g0.p, g0.len);
    ch_buf_put(&t[1], g2.p, g2.len);
    ch_buf_put(&t[1], g3.p, g3.len);
    u16(&t[2], 0), u16(&t[2], 1), ch_buf_u32(&t[2], 8); /* one record, 9 px */
    ch_buf_u8(&t[2], 9), ch_buf_u8(&t[2], 9), ch_buf_u8(&t[2], 0), ch_buf_u8(&t[2], 5), ch_buf_u8(&t[2], 9),
        ch_buf_u8(&t[2], 6), ch_buf_zero(&t[2], 2);
    ch_buf_zero(&t[3], 54);
    ch_wr16(t[3].p + 18, 2048);
    ch_buf_zero(&t[4], 34);
    u16(&t[4], 4);
    u16(&t[5], 1000), u16(&t[5], 0), u16(&t[5], 1024), u16(&t[5], 100), u16(&t[5], 1500), u16(&t[5], 7), u16(&t[5], 10),
        u16(&t[5], 0);
    u16(&t[6], 0), u16(&t[6], 0), u16(&t[6], (int)g0.len / 2), u16(&t[6], (int)(g0.len + g2.len) / 2),
        u16(&t[6], (int)(g0.len + g2.len + g3.len) / 2);
    ch_buf_u32(&t[7], 0x00010000u), u16(&t[7], 4);
    ch_buf_u32(&t[8], 0x00010000u), ch_buf_u32(&t[8], italic ? 0xFFF10000u : 0);
    ch_buf_u32(f, 0x00010000u), u16(f, 9), u16(f, 0), u16(f, 0), u16(f, 0);
    uint32_t off = 12 + 16 * 9;
    for (int i = 0; i < 9; i++) {
        ch_buf_put(f, tags[i], 4);
        ch_buf_u32(f, 0), ch_buf_u32(f, off), ch_buf_u32(f, (uint32_t)t[i].len);
        off += (uint32_t)((t[i].len + 3) & ~(size_t)3);
    }
    for (int i = 0; i < 9; i++) {
        ch_buf_put(f, t[i].p, t[i].len);
        ch_buf_align(f, 4);
        ch_buf_free(&t[i]);
    }
    ch_buf_free(&g0), ch_buf_free(&g2), ch_buf_free(&g3);
}

static const uint8_t *table(const ch_buf *f, const char *tag, size_t *len)
{
    for (int i = 0; i < 9; i++)
        if (memcmp(f->p + 12 + 16 * i, tag, 4) == 0) {
            *len = ch_rd32(f->p + 12 + 16 * i + 12);
            return f->p + ch_rd32(f->p + 12 + 16 * i + 8);
        }
    return NULL;
}

static void test_outline(void)
{
    ch_buf f;
    size_t n = 0, ng = 0;
    ch_buf_init(&f);
    make_font(&f, 1, 2, 0);
    ch_buf before;
    ch_buf_init(&before);
    ch_buf_put(&before, f.p, f.len);
    CHECK(ef_sfnt_euro(f.p, f.len, 0) == NULL);
    const uint8_t *loca = table(&f, "loca", &n), *glyf = table(&f, "glyf", &ng);
    const uint8_t *g = glyf + 2 * ch_rd16(loca + 4);
    CHECK(memcmp(loca, table(&before, "loca", &n), n) == 0); /* the same room */
    CHECK(ch_rd16(g) == 3);                                  /* the C and two bars */
    int points = ch_rd16(g + 14) + 1;
    CHECK(points == 34 && ch_rd16(g + 16) == 0); /* no instructions */
    int x_min = (int16_t)ch_rd16(g + 2), y_min = (int16_t)ch_rd16(g + 4), x_max = (int16_t)ch_rd16(g + 6),
        y_max = (int16_t)ch_rd16(g + 8);
    CHECK(x_min > 0 && x_max <= 1024 && y_min >= -20 && y_min <= 20 && y_max >= 1380 && y_max <= 1420);
    const uint8_t *hm = table(&f, "hmtx", &n);
    CHECK(ch_rd16(hm + 8) == 1024 && (int16_t)ch_rd16(hm + 10) == x_min); /* the digit's width */
    const uint8_t *hd = table(&f, "hdmx", &n);
    CHECK(hd[8 + 2 + 2] == 5 && hd[8 + 2 + 1] == 5);
    CHECK(sum_of(f.p, f.len) == 0xB1B0AFBAu);
    for (int i = 0; i < 9; i++) {
        const uint8_t *e = f.p + 12 + 16 * i;
        if (!memcmp(e, "glyf", 4) || !memcmp(e, "hmtx", 4) || !memcmp(e, "hdmx", 4))
            CHECK(ch_rd32(e + 4) == sum_of(f.p + ch_rd32(e + 8), ch_rd32(e + 12)));
    }
    /* a Mac Roman map marked as English, as the system font "Truth" has it */
    ch_buf en;
    ch_buf_init(&en);
    make_font(&en, 1, 2, 0);
    size_t nc;
    uint8_t *map = en.p + (table(&en, "cmap", &nc) - en.p);
    ch_wr16(map + 20 + 4, 1);
    CHECK(ef_sfnt_euro(en.p, en.len, 0) == NULL);
    ch_buf_free(&en);
    /* a small old glyph, as the system font has one: the same points in the short form */
    ch_buf tight;
    ch_buf_init(&tight);
    gOldRoom = 174;
    make_font(&tight, 1, 2, 0);
    gOldRoom = 390;
    CHECK(ef_sfnt_euro(tight.p, tight.len, 0) == NULL);
    const uint8_t *tl = table(&tight, "loca", &n), *tg = table(&tight, "glyf", &ng) + 2 * ch_rd16(tl + 4);
    CHECK(ch_rd16(tg) == 3 && ch_rd16(tg + 14) + 1 == 34 && memcmp(tg + 2, g + 2, 8) == 0);
    CHECK(sum_of(tight.p, tight.len) == 0xB1B0AFBAu);
    { /* the points come out as in the long form */
        const uint8_t *flags = tg + 18, *step = flags + 34, *full = g + 18 + 34;
        for (int axis = 0; axis < 2; axis++) {
            int shorter = axis ? 4 : 2, same = axis ? 32 : 16, v = 0, w = 0;
            for (int i = 0; i < 34; i++, full += 2) {
                if (flags[i] & shorter)
                    v += (flags[i] & same) ? *step : -*step, step++;
                else if (!(flags[i] & same))
                    v += (int16_t)ch_rd16(step), step += 2;
                w += (int16_t)ch_rd16(full);
                CHECK(v == w);
            }
        }
    }
    ch_buf_free(&tight);
    /* italic leans right: the upper bar begins further right than the lower */
    ch_buf it;
    ch_buf_init(&it);
    make_font(&it, 1, 2, 1);
    CHECK(ef_sfnt_euro(it.p, it.len, 0) == NULL);
    const uint8_t *gi = table(&it, "glyf", &ng) + 2 * ch_rd16(table(&it, "loca", &n) + 4);
    CHECK((int16_t)ch_rd16(gi + 6) - (int16_t)ch_rd16(gi + 2) > x_max - x_min);
    /* refused, and nothing written */
    ch_buf bad;
    ch_buf_init(&bad);
    make_font(&bad, 2, 2, 0);
    ch_buf copy;
    ch_buf_init(&copy);
    ch_buf_put(&copy, bad.p, bad.len);
    CHECK(ef_sfnt_euro(bad.p, bad.len, 0) != NULL && memcmp(bad.p, copy.p, bad.len) == 0);
    ch_buf two;
    ch_buf_init(&two);
    make_font(&two, 1, 1, 0);
    CHECK(ef_sfnt_euro(two.p, two.len, 0) != NULL);
    CHECK(ef_sfnt_euro(f.p, 40, 0) != NULL);
    ch_buf_free(&f), ch_buf_free(&before), ch_buf_free(&it), ch_buf_free(&bad), ch_buf_free(&copy),
        ch_buf_free(&two);
}

/* ---- strikes: 9 rows, '0'..'9' a box of 4 x 7 (advance 6), optionally 0xDB, the missing character last */
static void make_strike(ch_buf *b, int last, int has_db, int tall, int short_ow, int foot)
{
    int first = '0', n = last - first + 3, height = 9, row_words;
    static uint8_t img[9][128];
    int loc[256], ow[256], at = 0;
    memset(img, 0, sizeof img);
    for (int i = 0; i + 1 < n; i++) {
        int c = first + i, w = 0;
        loc[i] = at;
        if (c <= '9' || (c == 0xDB && has_db) || i == n - 2)
            w = 4;
        for (int y = 1; y <= foot; y++)
            for (int x = 0; x < w; x++)
                if (y == 1 || y == foot || x == 0 || x == 3 || c != '0')
                    img[y][(at + x) / 8] |= (uint8_t)(0x80 >> ((at + x) % 8));
        ow[i] = w ? (1 << 8) | 6 : 0xFFFF;
        at += w;
    }
    loc[n - 1] = at;
    ow[n - 1] = 0xFFFF;
    row_words = (at + 15) / 16;
    int n_ow = n - short_ow;
    int ow_at = 26 + 2 * row_words * height + 2 * n;
    int h[13] = {tall ? 0x9001 : 0x9000, first, last, 6, 0, -2, 6, height, (ow_at - 16) / 2, 7, 2, 0, row_words};
    for (int i = 0; i < 13; i++)
        u16(b, h[i]);
    for (int y = 0; y < height; y++)
        ch_buf_put(b, img[y], (size_t)row_words * 2);
    for (int i = 0; i < n; i++)
        u16(b, loc[i]);
    for (int i = 0; i < n_ow; i++)
        u16(b, ow[i]);
    if (tall)
        for (int i = 0; i < n_ow; i++)
            u16(b, ow[i] == 0xFFFF ? 0 : (1 << 8) | 7);
}

typedef struct {
    int width, ow, height_word, ink_rows, bar_rows; /* bar_rows: rows with ink in the leftmost column */
} strike_glyph;

static strike_glyph look(const ch_buf *b, int c, uint32_t *picture)
{
    const uint8_t *p = b->p;
    int first = ch_rd16(p + 2), last = ch_rd16(p + 4), rows = ch_rd16(p + 14), rb = 2 * ch_rd16(p + 24);
    int n = last - first + 3, i = c - first;
    const uint8_t *loc = p + 26 + rb * rows, *ow = p + 16 + 2 * ch_rd16(p + 16);
    int n_ow = (int)((b->len - (size_t)(ow - p)) / 2 >= (size_t)n ? n : n - 1);
    strike_glyph g = {ch_rd16(loc + 2 * i + 2) - ch_rd16(loc + 2 * i), ch_rd16(ow + 2 * i), 0, 0, 0};
    if (ch_rd16(p) & 1) {
        n_ow = (int)((b->len - (size_t)(ow - p)) / 4);
        g.height_word = ch_rd16(ow + 2 * n_ow + 2 * i);
    }
    uint32_t sum = 0;
    for (int y = 0; y < rows; y++) {
        int any = 0;
        for (int x = 0; x < g.width; x++) {
            int bit = ch_rd16(loc + 2 * i) + x;
            if (p[26 + y * rb + bit / 8] & (0x80 >> bit % 8))
                any = 1, sum = sum * 31 + (uint32_t)(y * 64 + x + 1);
        }
        g.ink_rows += any;
        int left = ch_rd16(loc + 2 * i);
        g.bar_rows += g.width && (p[26 + y * rb + left / 8] & (0x80 >> left % 8)) != 0;
    }
    if (picture)
        *picture = sum;
    return g;
}

static void test_strikes(void)
{
    static const struct {
        int last, has_db, tall, short_ow;
    } cases[] = {{0xD9, 0, 0, 1}, {0xD9, 0, 0, 0}, {0xF0, 0, 0, 0}, {0xFF, 1, 1, 0}};
    for (int k = 0; k < 4; k++) {
        ch_buf in, out;
        ch_buf_init(&in), ch_buf_init(&out);
        make_strike(&in, cases[k].last, cases[k].has_db, cases[k].tall, cases[k].short_ow, 7);
        CHECK(ef_nfnt_euro(in.p, in.len, &out) == NULL);
        int last = cases[k].last < 0xDB ? 0xDB : cases[k].last;
        CHECK(ch_rd16(out.p + 4) == last);
        strike_glyph e = look(&out, 0xDB, NULL), zero = look(&out, '0', NULL);
        CHECK(e.width >= 4 && e.width <= 6 && (e.ow & 0xFF) == (zero.ow & 0xFF) && e.ink_rows == 7);
        CHECK(e.bar_rows == 2); /* the two bars, left of the C */
        CHECK((e.ow >> 8) + e.width <= 6 + 1);
        if (cases[k].tall)
            CHECK(e.height_word == ((1 << 8) | 7));
        if (last > cases[k].last)
            CHECK(look(&out, 0xDA, NULL).width == 0 && look(&out, 0xDA, NULL).ow == 0xFFFF);
        /* every other character, the missing one among them, is as it was */
        for (int c = '0'; c <= cases[k].last + 1; c++) {
            if (c == 0xDB)
                continue;
            uint32_t a, b;
            int to = c == cases[k].last + 1 ? last + 1 : c;
            strike_glyph x = look(&in, c, &a), y = look(&out, to, &b);
            CHECK(x.width == y.width && x.ow == y.ow && a == b && x.height_word == y.height_word);
        }
        ch_buf_free(&in), ch_buf_free(&out);
    }
    ch_buf in, out;
    ch_buf_init(&in), ch_buf_init(&out);
    make_strike(&in, 0xD9, 0, 0, 0, 7);
    ch_wr16(in.p, 0x9004); /* 2 bits deep */
    CHECK(ef_nfnt_euro(in.p, in.len, &out) != NULL && out.len == 0);
    ch_wr16(in.p, 0x9000);
    CHECK(ef_nfnt_euro(in.p, in.len - 40, &out) != NULL && out.len == 0);
    ch_buf_free(&in), ch_buf_free(&out);
}

/* a digit 6 pixels high leaves no row for the ends of the C: the top and bottom rows reach the right edge */
static void test_small_strike(void)
{
    ch_buf in, out;
    ch_buf_init(&in), ch_buf_init(&out);
    make_strike(&in, 0xD9, 0, 0, 0, 6);
    CHECK(ef_nfnt_euro(in.p, in.len, &out) == NULL);
    const uint8_t *p = out.p;
    int rb = 2 * ch_rd16(p + 24), rows = ch_rd16(p + 14), i = 0xDB - ch_rd16(p + 2);
    const uint8_t *loc = p + 26 + rb * rows + 2 * i;
    for (int y = 1; y <= 6; y += 5) {
        int bit = ch_rd16(loc + 2) - 1;
        CHECK((p[26 + y * rb + bit / 8] & (0x80 >> bit % 8)) != 0);
    }
    ch_buf_free(&in), ch_buf_free(&out);
}

/* ---- a free column beside the neighbours ---- */
/* the pixel columns a span of font units covers at `px` (a pixel is black when its centre is inside) */
static void columns(int x_min, int x_max, int px, int *first, int *last)
{
    *first = (2 * x_min * px - 2048 + 4095) / 4096;
    *last = (2 * x_max * px - 2048 - 1) / 4096; /* a centre on the right edge is out */
}

static void test_outline_gaps(void)
{
    static const struct {
        int left, right;
    } digit[] = {{100, 900}, {0, 1000}, {0, 1024}, {60, 1060}};
    static const int sizes[] = {9, 10, 12};
    printf("outline  digit ink     size  gap before  gap after\n");
    for (int k = 0; k < 4; k++) {
        ch_buf f;
        size_t n, ng;
        ch_buf_init(&f);
        gDigitLeft = digit[k].left, gDigitRight = digit[k].right;
        make_font(&f, 1, 2, 0);
        gDigitLeft = 100, gDigitRight = 900;
        CHECK(ef_sfnt_euro(f.p, f.len, (1u << 9) | (1u << 10) | (1u << 12)) == NULL);
        const uint8_t *g = table(&f, "glyf", &ng) + 2 * ch_rd16(table(&f, "loca", &n) + 4);
        for (int s = 0; s < 3; s++) {
            int px = sizes[s], adv = (1024 * px + 1024) / 2048, d0, d1, e0, e1;
            columns(digit[k].left, digit[k].right, px, &d0, &d1);
            columns((int16_t)ch_rd16(g + 2), (int16_t)ch_rd16(g + 6), px, &e0, &e1);
            int before = e0 + adv - d1 - 1, after = adv + d0 - e1 - 1;
            printf("outline  %4d..%-4d  %4d  %10d  %9d\n", digit[k].left, digit[k].right, px, before, after);
            CHECK(before >= 1 && after >= 1 && e1 - e0 >= 1);
        }
        ch_buf_free(&f);
    }
}

/* '$' and '0'..'9' as solid boxes of 7 rows, columns `left` .. `left + wide - 1` from the origin */
static void make_tight_strike(ch_buf *b, int advance, int left, int wide, int dollar_wide)
{
    int first = '$', last = '9', n = last - first + 3, height = 9, at = 0;
    static uint8_t img[9][64];
    int loc[64], ow[64], total = 0, row_words;
    memset(img, 0, sizeof img);
    for (int i = 0; i + 1 < n; i++) {
        int c = first + i, w = c == '$' ? dollar_wide : (c >= '0' || i == n - 2) ? wide : 0;
        loc[i] = at;
        for (int y = 1; y <= 7; y++)
            for (int x = 0; x < w; x++)
                img[y][(at + x) / 8] |= (uint8_t)(0x80 >> ((at + x) % 8));
        ow[i] = w ? (left << 8) | advance : 0xFFFF;
        at += w;
    }
    loc[n - 1] = total = at;
    ow[n - 1] = 0xFFFF;
    row_words = (total + 15) / 16;
    int ow_at = 26 + 2 * row_words * height + 2 * n;
    int h[13] = {0x9000, first, last, advance, 0, -2, advance, height, (ow_at - 16) / 2, 7, 2, 0, row_words};
    for (int i = 0; i < 13; i++)
        u16(b, h[i]);
    for (int y = 0; y < height; y++)
        ch_buf_put(b, img[y], (size_t)row_words * 2);
    for (int i = 0; i < n; i++)
        u16(b, loc[i]);
    for (int i = 0; i < n; i++)
        u16(b, ow[i]);
}

/* the columns, from the origin, of character c's ink; returns its advance */
static int ink(const ch_buf *b, int c, int *first, int *last)
{
    const uint8_t *p = b->p;
    int rows = ch_rd16(p + 14), rb = 2 * ch_rd16(p + 24), i = c - ch_rd16(p + 2);
    const uint8_t *loc = p + 26 + rb * rows + 2 * i;
    int ow = ch_rd16(p + 16 + 2 * ch_rd16(p + 16) + 2 * i);
    *first = 99, *last = -99;
    for (int bit = ch_rd16(loc); bit < ch_rd16(loc + 2); bit++)
        for (int y = 0; y < rows; y++)
            if (p[26 + y * rb + bit / 8] & (0x80 >> bit % 8)) {
                int col = bit - ch_rd16(loc) + (ow >> 8);
                if (col < *first)
                    *first = col;
                if (col > *last)
                    *last = col;
            }
    return ow & 0xFF;
}

static void test_strike_gaps(void)
{
    static const struct {
        int size, advance, left, wide, dollar;
    } cases[] = {{9, 5, 1, 4, 4},  /* digits against the right edge */
                 {9, 5, 0, 4, 5},  /* against the left edge, '$' fills the width */
                 {9, 5, 0, 5, 5},  /* both: the narrowest sign */
                 {10, 6, 0, 5, 6}, /* '$' fills the width */
                 {12, 7, 0, 7, 7}, /* no bearings at all */
                 {12, 7, 1, 5, 5}};
    printf("strike  size  advance  gap before  gap after  sign columns\n");
    for (int k = 0; k < 6; k++) {
        ch_buf in, out;
        ch_buf_init(&in), ch_buf_init(&out);
        make_tight_strike(&in, cases[k].advance, cases[k].left, cases[k].wide, cases[k].dollar);
        CHECK(ef_nfnt_euro(in.p, in.len, &out) == NULL);
        int e0, e1, before = 99, after = 99, adv = ink(&out, 0xDB, &e0, &e1);
        CHECK(adv == cases[k].advance);
        static const char around[] = "0123456789$";
        for (int c = 0; around[c]; c++) {
            int d0, d1, dadv = ink(&out, around[c], &d0, &d1);
            if (e0 + dadv - d1 - 1 < before)
                before = e0 + dadv - d1 - 1;
            if (around[c] != '$' && adv + d0 - e1 - 1 < after)
                after = adv + d0 - e1 - 1;
        }
        printf("strike  %4d  %7d  %10d  %9d  %d..%d\n", cases[k].size, adv, before, after, e0, e1);
        CHECK(before >= 1 && after >= 1 && e1 - e0 >= 2);
        ch_buf_free(&in), ch_buf_free(&out);
    }
}

static void test_fond(void)
{
    ch_buf f;
    ch_buf_init(&f);
    int first = 0x20, last = 0xFF, per = 2 + 2 * (last - first + 3);
    ch_buf_zero(&f, 52);
    ch_wr16(f.p + 4, (uint16_t)first);
    ch_wr16(f.p + 6, (uint16_t)last);
    ch_wr32(f.p + 16, 52);
    ch_wr32(f.p + 20, (uint32_t)(52 + 2 + 2 * per));
    u16(&f, 1);
    for (int s = 0; s < 2; s++) {
        u16(&f, s);
        for (int c = first; c <= last + 2; c++)
            u16(&f, s * 1000 + c);
    }
    u16(&f, 0), u16(&f, 0), u16(&f, 2);
    ch_buf_u8(&f, 0xDB), ch_buf_u8(&f, 'A'), u16(&f, -50);
    ch_buf_u8(&f, 'T'), ch_buf_u8(&f, 'o'), u16(&f, -70);
    CHECK(ef_fond_euro(f.p, f.len) == NULL);
    for (int s = 0; s < 2; s++) {
        const uint8_t *w = f.p + 54 + s * per + 2;
        CHECK(ch_rd16(w + 2 * (0xDB - first)) == s * 1000 + '0' && ch_rd16(w + 2 * (0xDA - first)) == s * 1000 + 0xDA);
    }
    const uint8_t *k = f.p + 52 + 2 + 2 * per + 6;
    CHECK(ch_rd16(k + 2) == 0 && (int16_t)ch_rd16(k + 6) == -70);
    CHECK(ef_fond_euro(f.p, 100) != NULL);
    ch_buf_free(&f);
}

/* Refused without a write: an old glyph too small even for the euro's header, and a device width table
 * whose records do not fit. */
static void test_outline_refused(void)
{
    static const int room[] = {0, 6, 20};
    for (int k = 0; k < 4; k++) {
        ch_buf f, copy;
        size_t n = 0;
        ch_buf_init(&f), ch_buf_init(&copy);
        gOldRoom = k < 3 ? room[k] : 390;
        make_font(&f, 1, 2, 0);
        gOldRoom = 390;
        if (k == 3)
            ch_wr32(f.p + (table(&f, "hdmx", &n) - f.p) + 4, 0xFFFFFFF0u); /* the size of a record */
        ch_buf_put(&copy, f.p, f.len);
        CHECK(ef_sfnt_euro(f.p, f.len, 0) != NULL);
        CHECK(memcmp(f.p, copy.p, f.len) == 0);
        ch_buf_free(&f), ch_buf_free(&copy);
    }
}

/* Offsets of the width and kerning tables near 2^32: refused, not read. */
static void test_fond_offsets(void)
{
    static const uint32_t far[] = {0xFFFFFFFEu, 0xFFFFFFFFu, 63, 64, 65};
    for (int at = 16; at <= 20; at += 4)
        for (int k = 0; k < 5; k++) {
            uint8_t f[64];
            memset(f, 0, sizeof f);
            ch_wr16(f + 4, 0x20);
            ch_wr16(f + 6, 0xFF);
            ch_wr32(f + at, far[k]);
            CHECK(ef_fond_euro(f, sizeof f) != NULL);
        }
}

static void test_fork(void)
{
    static const uint8_t a[] = "aaaaa", b[] = "bbb", c[] = "ccccccc", bigger[] = "BBBBBBBBB";
    ch_resource res[3] = {{{'N', 'F', 'N', 'T'}, 1, a, 5}, {{'N', 'F', 'N', 'T'}, 2, b, 3}, {{'s', 'f', 'n', 't'}, 1, c, 7}};
    ch_buf in, out;
    ch_buf_init(&in), ch_buf_init(&out);
    ch_rsrc_build(res, 3, &in);
    ef_change ch = {{'N', 'F', 'N', 'T'}, 2, bigger, 9};
    CHECK(ef_fork_replace(in.p, in.len, &ch, 1, &out) == NULL && out.len >= in.len);
    const uint8_t *d;
    size_t n;
    CHECK(ch_rsrc_get(out.p, out.len, "NFNT", 2, &d, &n) == 1 && n == 9 && !memcmp(d, bigger, 9));
    CHECK(ch_rsrc_get(out.p, out.len, "NFNT", 1, &d, &n) == 1 && n == 5 && !memcmp(d, a, 5));
    CHECK(ch_rsrc_get(out.p, out.len, "sfnt", 1, &d, &n) == 1 && n == 7 && !memcmp(d, c, 7));
    ch.id = 9;
    size_t before = out.len;
    CHECK(ef_fork_replace(in.p, in.len, &ch, 1, &out) != NULL && out.len == before);
    ch_buf_free(&in), ch_buf_free(&out);
}

int main(void)
{
    test_outline();
    test_strikes();
    test_small_strike();
    test_outline_gaps();
    test_strike_gaps();
    test_fond();
    test_outline_refused();
    test_fond_offsets();
    test_fork();
    printf("%d checks, %d failures\n", g_checks, g_fails);
    return g_fails ? 1 : 0;
}
