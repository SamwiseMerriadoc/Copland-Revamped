/* GPL-3.0-or-later. euro_fonts.c -- see euro_fonts.h. Integer arithmetic only, so that every host builds the
 * same bytes. */
#include <stdlib.h>
#include <string.h>

#include "euro_fonts.h"

#define EF_TAG(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

static int sr16(const uint8_t *p)
{
    int v = ch_rd16(p);
    return v >= 0x8000 ? v - 0x10000 : v;
}

/* ---- TrueType ------------------------------------------------------------------------------------------ */

typedef struct {
    uint8_t *dir; /* the table's directory entry, NULL: not there */
    uint8_t *p;
    size_t len;
} ef_table;

typedef struct {
    uint8_t *font;
    size_t len;
    ef_table head, hhea, maxp, loca, glyf, hmtx, hdmx, cmap, post;
    unsigned glyphs, hmetrics;
    int long_loca, upem;
} ef_font;

static const char *font_open(ef_font *f, uint8_t *font, size_t len)
{
    static const struct {
        uint32_t tag;
        size_t at, least;
        int needed;
    } want[] = {
        {EF_TAG('h', 'e', 'a', 'd'), offsetof(ef_font, head), 54, 1},
        {EF_TAG('h', 'h', 'e', 'a'), offsetof(ef_font, hhea), 36, 1},
        {EF_TAG('m', 'a', 'x', 'p'), offsetof(ef_font, maxp), 6, 1},
        {EF_TAG('l', 'o', 'c', 'a'), offsetof(ef_font, loca), 4, 1},
        {EF_TAG('g', 'l', 'y', 'f'), offsetof(ef_font, glyf), 10, 1},
        {EF_TAG('h', 'm', 't', 'x'), offsetof(ef_font, hmtx), 4, 1},
        {EF_TAG('c', 'm', 'a', 'p'), offsetof(ef_font, cmap), 4, 1},
        {EF_TAG('h', 'd', 'm', 'x'), offsetof(ef_font, hdmx), 8, 0},
        {EF_TAG('p', 'o', 's', 't'), offsetof(ef_font, post), 8, 0},
    };
    unsigned n, i, k;
    memset(f, 0, sizeof *f);
    f->font = font;
    f->len = len;
    if (len < 12 || (n = ch_rd16(font + 4), 12u + 16u * n > len))
        return "not a TrueType font";
    for (i = 0; i < n; i++) {
        uint8_t *e = font + 12 + 16 * i;
        uint32_t off = ch_rd32(e + 8), size = ch_rd32(e + 12);
        if (off > len || size > len - off)
            return "a table runs past the end of the font";
        for (k = 0; k < sizeof want / sizeof want[0]; k++)
            if (ch_rd32(e) == want[k].tag) {
                ef_table *t = (ef_table *)(void *)((char *)f + want[k].at);
                t->dir = e;
                t->p = font + off;
                t->len = size;
            }
    }
    for (k = 0; k < sizeof want / sizeof want[0]; k++) {
        const ef_table *t = (const ef_table *)(const void *)((const char *)f + want[k].at);
        if ((want[k].needed && !t->dir) || (t->dir && t->len < want[k].least))
            return "a table the euro needs is missing or too short";
    }
    f->upem = ch_rd16(f->head.p + 18);
    f->long_loca = ch_rd16(f->head.p + 50) != 0;
    f->glyphs = ch_rd16(f->maxp.p + 4);
    f->hmetrics = ch_rd16(f->hhea.p + 34);
    if (f->upem < 16 || (size_t)(f->glyphs + 1) * (f->long_loca ? 4u : 2u) > f->loca.len ||
        f->hmetrics != f->glyphs || (size_t)f->glyphs * 4u > f->hmtx.len)
        return "unexpected glyph count or metrics";
    return NULL;
}

/* The glyph's bytes in 'glyf'; 0 bytes for an empty one, NULL for a bad 'loca'. */
static uint8_t *font_glyph(const ef_font *f, unsigned gid, size_t *size)
{
    size_t a, b;
    if (gid >= f->glyphs)
        return NULL;
    if (f->long_loca) {
        a = ch_rd32(f->loca.p + 4 * gid);
        b = ch_rd32(f->loca.p + 4 * gid + 4);
    } else {
        a = 2u * ch_rd16(f->loca.p + 2 * gid);
        b = 2u * ch_rd16(f->loca.p + 2 * gid + 2);
    }
    if (b < a || b > f->glyf.len)
        return NULL;
    *size = b - a;
    return f->glyf.p + a;
}

/* The glyph a character map subtable gives `code`, formats 0, 4 and 6; -1: another format. */
static int cmap_look(const uint8_t *s, size_t len, unsigned code)
{
    unsigned format = len >= 6 ? ch_rd16(s) : 0xFFFFu;
    if (format == 0)
        return len >= 262 && code < 256 ? s[6 + code] : 0;
    if (format == 6) {
        unsigned first = len >= 10 ? ch_rd16(s + 6) : 0, count = len >= 10 ? ch_rd16(s + 8) : 0;
        if (code < first || code >= first + count || 12u + 2u * (code - first) > len)
            return 0;
        return ch_rd16(s + 10 + 2 * (code - first));
    }
    if (format == 4) {
        unsigned segs = len >= 8 ? ch_rd16(s + 6) / 2u : 0, k;
        if (16u + 8u * segs > len)
            return 0;
        for (k = 0; k < segs; k++) {
            const uint8_t *end = s + 14 + 2 * k, *start = end + 2 * segs + 2, *delta = start + 2 * segs,
                          *range = delta + 2 * segs;
            unsigned a, off, g;
            if (code > ch_rd16(end))
                continue;
            a = ch_rd16(start);
            if (code < a)
                return 0;
            off = ch_rd16(range);
            if (!off)
                return (int)((code + ch_rd16(delta)) & 0xFFFFu);
            if ((size_t)(range - s) + off + 2u * (code - a) + 2u > len)
                return 0;
            g = ch_rd16(range + off + 2 * (code - a));
            return g ? (int)((g + ch_rd16(delta)) & 0xFFFFu) : 0;
        }
        return 0;
    }
    return -1;
}

/* The glyph of a Mac Roman code and of a Unicode one (-1: no such table). */
static const char *font_map(const ef_font *f, unsigned mac, unsigned uni, int *mac_gid, int *uni_gid)
{
    unsigned n = ch_rd16(f->cmap.p + 2), i;
    *mac_gid = -1;
    *uni_gid = -1;
    if (4u + 8u * n > f->cmap.len)
        return "unexpected character map";
    for (i = 0; i < n; i++) {
        const uint8_t *e = f->cmap.p + 4 + 8 * i;
        unsigned platform = ch_rd16(e);
        uint32_t off = ch_rd32(e + 4);
        if (off >= f->cmap.len)
            return "unexpected character map";
        /* language 0, or 1 (English, as the font "Truth" has it) */
        if (platform == 1 && ch_rd16(e + 2) == 0 && *mac_gid < 0 && f->cmap.len - off >= 6 &&
            ch_rd16(f->cmap.p + off + 4) <= 1)
            *mac_gid = cmap_look(f->cmap.p + off, f->cmap.len - off, mac);
        if ((platform == 0 || (platform == 3 && ch_rd16(e + 2) == 1)) && *uni_gid <= 0) {
            int g = cmap_look(f->cmap.p + off, f->cmap.len - off, uni);
            if (g >= 0)
                *uni_gid = g;
        }
    }
    return *mac_gid > 0 ? NULL : "the font has no Mac Roman glyph for the character";
}

/* The outline of a simple glyph as line segments (a curve in 8 steps), for measuring. */
typedef struct {
    int x0, y0, x1, y1;
} ef_line;

enum { kEfPoints = 512, kEfLines = 8 * kEfPoints };

static int glyph_lines(const uint8_t *g, size_t size, ef_line *lines, int *n_lines, int box[4])
{
    static int x[kEfPoints], y[kEfPoints];
    static uint8_t flag[kEfPoints];
    int contours, points, i, c, start = 0;
    size_t at;
    *n_lines = 0;
    if (size < 12 || (contours = sr16(g)) <= 0 || contours > 64)
        return 0;
    for (i = 0; i < 4; i++)
        box[i] = sr16(g + 2 + 2 * i);
    if (10u + 2u * (unsigned)contours + 2u > size)
        return 0;
    points = ch_rd16(g + 10 + 2 * (contours - 1)) + 1;
    if (points > kEfPoints)
        return 0;
    at = 12u + 2u * (unsigned)contours + ch_rd16(g + 10 + 2 * contours);
    for (i = 0; i < points;) {
        int repeat = 0;
        uint8_t v;
        if (at >= size)
            return 0;
        v = g[at++];
        if (v & 8) {
            if (at >= size)
                return 0;
            repeat = g[at++];
        }
        for (; repeat >= 0 && i < points; repeat--)
            flag[i++] = v;
    }
    for (c = 0; c < 2; c++) { /* x, then y */
        int value = 0, shorter = c ? 4 : 2, same = c ? 32 : 16;
        for (i = 0; i < points; i++) {
            if (flag[i] & shorter) {
                if (at >= size)
                    return 0;
                value += (flag[i] & same) ? g[at] : -g[at];
                at++;
            } else if (!(flag[i] & same)) {
                if (at + 2 > size)
                    return 0;
                value += sr16(g + at);
                at += 2;
            }
            (c ? y : x)[i] = value;
        }
    }
    for (c = 0; c < contours; c++) {
        int end = ch_rd16(g + 10 + 2 * c), n = end - start + 1, k, first = -1;
        int px, py, cx = 0, cy = 0, pending = 0, fx, fy;
        if (end >= points || n < 1)
            return 0;
        for (k = 0; k < n && first < 0; k++)
            if (flag[start + k] & 1)
                first = k;
        if (first >= 0) {
            fx = x[start + first];
            fy = y[start + first];
        } else { /* no point on the curve: begin half way between two control points */
            first = 0;
            fx = (x[start] + x[start + n - 1]) / 2;
            fy = (y[start] + y[start + n - 1]) / 2;
        }
        px = fx, py = fy;
        for (k = 1; k <= n; k++) {
            int i2 = start + (first + k) % n, on = (flag[i2] & 1) || k == n, qx = x[i2], qy = y[i2];
            int ex, ey, t;
            if (k == n && !(flag[i2] & 1))
                on = 0;
            if (!on && !pending) {
                cx = qx, cy = qy, pending = 1;
                if (k < n)
                    continue;
                ex = fx, ey = fy;
            } else if (!on) {
                ex = (cx + qx) / 2, ey = (cy + qy) / 2;
            } else {
                ex = qx, ey = qy;
            }
            if (*n_lines + 17 > kEfLines)
                return 0;
            if (pending) {
                int lx = px, ly = py;
                for (t = 1; t <= 8; t++) {
                    int mx = ((8 - t) * (8 - t) * px + 2 * (8 - t) * t * cx + t * t * ex) / 64;
                    int my = ((8 - t) * (8 - t) * py + 2 * (8 - t) * t * cy + t * t * ey) / 64;
                    lines[*n_lines] = (ef_line){lx, ly, mx, my};
                    ++*n_lines;
                    lx = mx, ly = my;
                }
            } else {
                lines[*n_lines] = (ef_line){px, py, ex, ey};
                ++*n_lines;
            }
            px = ex, py = ey;
            pending = 0;
            if (!on) {
                cx = qx, cy = qy, pending = 1;
                if (k == n) {
                    lines[*n_lines] = (ef_line){px, py, fx, fy};
                    ++*n_lines;
                }
            }
        }
        if ((px != fx || py != fy) && *n_lines < kEfLines) {
            lines[*n_lines] = (ef_line){px, py, fx, fy};
            ++*n_lines;
        }
        start = end + 1;
    }
    return 1;
}

static int int_cmp(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

/* The width of the first stroke a horizontal (vertical = 0) or vertical scan at `at` meets; 0: none. */
static int first_stroke(const ef_line *l, int n, int vertical, int at)
{
    static int hit[64];
    int k = 0, i;
    for (i = 0; i < n && k < 64; i++) {
        int a0 = vertical ? l[i].x0 : l[i].y0, a1 = vertical ? l[i].x1 : l[i].y1;
        int b0 = vertical ? l[i].y0 : l[i].x0, b1 = vertical ? l[i].y1 : l[i].x1;
        if ((a0 <= at && at < a1) || (a1 <= at && at < a0))
            hit[k++] = b0 + (int)((int64_t)(b1 - b0) * (at - a0) / (a1 - a0));
    }
    if (k < 2)
        return 0;
    qsort(hit, (size_t)k, sizeof hit[0], int_cmp);
    return vertical ? hit[k - 1] - hit[k - 2] : hit[1] - hit[0]; /* vertical: the top stroke */
}

/* ---- the euro's outline ---- */
typedef struct {
    int x[48], y[48];
    uint8_t on[48];
    int end[3], n, contours;
} ef_shape;

static void shape_point(ef_shape *s, int x, int y, int on)
{
    s->x[s->n] = x;
    s->y[s->n] = y;
    s->on[s->n] = (uint8_t)on;
    s->n++;
}

static void shape_close(ef_shape *s)
{
    s->end[s->contours++] = s->n - 1;
}

/* cos and sin of k * 22.5 degrees, times 10000 */
static const int kCos[16] = {10000, 9239, 7071, 3827, 0, -3827, -7071, -9239, -10000, -9239, -7071, -3827, 0, 3827,
                             7071, 9239};
#define EF_SIN(k) kCos[((k) + 12) & 15]

/* A point of the ellipse at k * 22.5 degrees; an odd k is a control point, further out. */
static void shape_arc(ef_shape *s, int cx, int cy, int rx, int ry, int k)
{
    int far = (k & 1) ? 10824 : 10000; /* 1 / cos 22.5 */
    shape_point(s, cx + (int)((int64_t)rx * kCos[k & 15] / 10000 * far / 10000),
                cy + (int)((int64_t)ry * EF_SIN(k & 15) / 10000 * far / 10000), !(k & 1));
}

/* The C, open from -45 to 45 degrees, and two bars; clockwise, as TrueType fills. */
static void euro_shape(ef_shape *s, int bar_left, int right, int advance, int bottom, int top, int stem, int cap)
{
    /* the C begins as far right of the bars' ends as in the full width, scaled to the width there is */
    int left = bar_left + (advance * 17 / 100 - advance * 4 / 100) * (right - bar_left) /
                              (advance - advance * 6 / 100 - advance * 4 / 100);
    int rx = (int)((int64_t)(right - left) * 10000 / 17071), ry = (top - bottom) / 2;
    int cx = left + rx, cy = bottom + ry, k, bar, half_gap, bar_right;
    s->n = s->contours = 0;
    if (stem > rx * 6 / 10)
        stem = rx * 6 / 10;
    if (cap > ry * 4 / 10)
        cap = ry * 4 / 10;
    for (k = 14; k >= 2; k--) /* the outer edge: 315 degrees down to 45 */
        shape_arc(s, cx, cy, rx, ry, k);
    for (k = 2; k <= 14; k++) /* the inner edge back */
        shape_arc(s, cx, cy, rx - stem, ry - cap, k);
    shape_close(s);
    bar = cap < ry * 22 / 100 ? cap : ry * 22 / 100;
    half_gap = ry * 24 / 100;
    bar_right = cx + rx * 30 / 100;
    for (k = 0; k < 2; k++) {
        int y0 = cy + (k ? -half_gap - bar / 2 : half_gap - bar / 2), y1 = y0 + bar;
        shape_point(s, bar_left, y0, 1);
        shape_point(s, bar_left, y1, 1);
        shape_point(s, bar_right, y1, 1);
        shape_point(s, bar_right, y0, 1);
        shape_close(s);
    }
}

/* The points in the short form: a flag byte each at `flags`, then all x and all y steps at `steps`; a step of
 * -255..255 is one byte, 0 is none. Returns the bytes needed; with NULLs, nothing is written. */
static size_t shape_coords(const ef_shape *s, uint8_t *flags, uint8_t *steps)
{
    size_t n = (size_t)s->n, at = 0;
    int axis, i;
    if (flags)
        for (i = 0; i < s->n; i++)
            flags[i] = s->on[i];
    for (axis = 0; axis < 2; axis++) {
        const int *v = axis ? s->y : s->x;
        uint8_t shorter = axis ? 4 : 2, same = axis ? 32 : 16; /* short: `same` is the sign, set = positive */
        int last = 0;
        for (i = 0; i < s->n; i++) {
            int d = v[i] - last;
            last = v[i];
            if (d == 0) {
                if (flags)
                    flags[i] |= same;
            } else if (d >= -255 && d <= 255) {
                if (flags) {
                    flags[i] |= (uint8_t)(shorter | (d > 0 ? same : 0));
                    steps[at] = (uint8_t)(d > 0 ? d : -d);
                }
                at += 1;
            } else {
                if (flags)
                    ch_wr16(steps + at, (uint16_t)d);
                at += 2;
            }
        }
    }
    return n + at;
}

/* tan of a 16.16 angle in degrees, times 10000 (to third order: italic angles are small). */
static int tan_10000(int32_t angle)
{
    int64_t a = angle < 0 ? -(int64_t)angle : angle;
    int64_t r = a * 17453 / 1000 / 65536; /* radians * 1000 */
    if (r > 600)
        r = 600;
    return (int)(r * 10 + r * r * r / 300000);
}

static uint32_t sfnt_sum(const uint8_t *p, size_t len)
{
    uint32_t sum = 0;
    size_t i;
    for (i = 0; i < len; i++)
        sum += (uint32_t)p[i] << (24 - 8 * (i & 3));
    return sum;
}

/* ---- the free column beside digits and '$' ---- */
enum { kEfSizes = 32, kEfTop = 40, kEfRowsUsed = 64 }; /* rows from kEfTop pixels above the baseline down */

typedef struct {
    int lo, hi, width; /* the first and last inked column from the origin, and the pixel advance */
} ef_ink;

static int floor_div(int64_t a, int64_t b) /* b > 0 */
{
    return (int)(a >= 0 ? a / b : -((-a + b - 1) / b));
}

/* The pixel width of glyph g at `ppem`: the 'hdmx' record's, else 'hmtx' scaled and rounded. */
static int glyph_width(const ef_font *f, unsigned g, int ppem)
{
    if (f->hdmx.dir) {
        unsigned records = ch_rd16(f->hdmx.p + 2), r;
        uint32_t size = ch_rd32(f->hdmx.p + 4);
        if (size >= 2u + f->glyphs && (!records || size <= (f->hdmx.len - 8u) / records))
            for (r = 0; r < records; r++)
                if (f->hdmx.p[8 + (size_t)r * size] == ppem)
                    return f->hdmx.p[8 + (size_t)r * size + 2 + g];
    }
    return floor_div(2 * (int64_t)ch_rd16(f->hmtx.p + 4 * (g < f->hmetrics ? g : f->hmetrics - 1)) * ppem + f->upem,
                     2 * f->upem);
}

/* The columns of the unhinted outline at `ppem`: a pixel is black when its centre is inside (non-zero winding). */
static void ink_of(const ef_line *l, int n, int upem, int ppem, ef_ink *ink)
{
    int row, i, j;
    ink->lo = 32767;
    ink->hi = -32768;
    for (row = 0; row < kEfRowsUsed; row++) {
        int64_t at[64], yc = (int64_t)(2 * (kEfTop - row) - 1) * upem, unit = 2 * (int64_t)upem;
        int dir[64], k = 0, wind = 0;
        for (i = 0; i < n && k < 64; i++) { /* the crossings, in 1/(2*ppem) font units, sorted */
            int64_t y0 = (int64_t)l[i].y0 * 2 * ppem, y1 = (int64_t)l[i].y1 * 2 * ppem, x;
            int up = y0 <= yc && yc < y1;
            if (!up && !(y1 <= yc && yc < y0))
                continue;
            x = (int64_t)l[i].x0 * 2 * ppem + (int64_t)(l[i].x1 - l[i].x0) * 2 * ppem * (yc - y0) / (y1 - y0);
            for (j = k++; j > 0 && at[j - 1] > x; j--)
                at[j] = at[j - 1], dir[j] = dir[j - 1];
            at[j] = x;
            dir[j] = up ? 1 : -1;
        }
        for (i = 0; i + 1 < k; i++) {
            int first, last;
            wind += dir[i];
            if (!wind)
                continue;
            first = floor_div(at[i] - upem + unit - 1, unit);
            last = floor_div(at[i + 1] - upem - 1, unit);
            if (first > last)
                continue;
            if (first < ink->lo)
                ink->lo = first;
            if (last > ink->hi)
                ink->hi = last;
        }
    }
}

/* Free pixel columns between `a` and `b` set after it. */
static int ink_gap(const ef_ink *a, const ef_ink *b)
{
    return a->width + b->lo - a->hi - 1;
}

/* The shape as the outline it will be, for measuring. */
static int shape_lines(const ef_shape *s, ef_line *lines, int *n_lines)
{
    uint8_t g[10 + 6 + 2 + 5 * 48];
    int box[4], i, axis;
    size_t at = 10;
    memset(g, 0, sizeof g);
    ch_wr16(g, (uint16_t)s->contours);
    for (i = 0; i < s->contours; i++, at += 2)
        ch_wr16(g + at, (uint16_t)s->end[i]);
    at += 2;
    for (i = 0; i < s->n; i++)
        g[at++] = s->on[i];
    for (axis = 0; axis < 2; axis++) {
        int last = 0;
        for (i = 0; i < s->n; i++, at += 2) {
            int v = axis ? s->y[i] : s->x[i];
            ch_wr16(g + at, (uint16_t)(v - last));
            last = v;
        }
    }
    return glyph_lines(g, at, lines, n_lines, box);
}

/* Is there a free column, at every size in `sizes`, between a digit or '$' and the sign (*before) and between
 * the sign and a digit after it (*after)? */
static int sign_room(const ef_font *f, const ef_shape *s, unsigned sizes, unsigned zero, int *before,
                     int *after)
{
    static ef_line lines[kEfLines];
    static ef_ink sign[kEfSizes], other;
    static const char around[] = "0123456789$";
    int c, ppem, n, box[4];
    *before = *after = 1;
    if (!shape_lines(s, lines, &n))
        return 0;
    for (ppem = 1; ppem < kEfSizes; ppem++)
        if (sizes & (1u << ppem)) {
            ink_of(lines, n, f->upem, ppem, &sign[ppem]);
            sign[ppem].width = glyph_width(f, zero, ppem);
            { /* the sign's whole extent, thin tips that miss every centre included */
                int i, xmin = 32767, xmax = -32768;
                int64_t unit = 2 * (int64_t)f->upem;
                for (i = 0; i < n; i++) {
                    xmin = lines[i].x0 < xmin ? lines[i].x0 : xmin;
                    xmax = lines[i].x0 > xmax ? lines[i].x0 : xmax;
                }
                sign[ppem].lo = floor_div(2 * (int64_t)xmin * ppem - f->upem + unit - 1, unit);
                sign[ppem].hi = floor_div(2 * (int64_t)xmax * ppem - f->upem - 1, unit);
            }
        }
    for (c = 0; around[c]; c++) {
        int gid, uni;
        size_t size;
        const uint8_t *g;
        if (font_map(f, (unsigned)around[c], (unsigned)around[c], &gid, &uni) != NULL)
            continue;
        g = font_glyph(f, (unsigned)gid, &size);
        if (!g || !glyph_lines(g, size, lines, &n, box))
            continue;
        for (ppem = 1; ppem < kEfSizes; ppem++) {
            if (!(sizes & (1u << ppem)))
                continue;
            ink_of(lines, n, f->upem, ppem, &other);
            other.width = glyph_width(f, (unsigned)gid, ppem);
            if (ink_gap(&other, &sign[ppem]) < 1)
                *before = 0;
            if (around[c] != '$' && ink_gap(&sign[ppem], &other) < 1)
                *after = 0;
        }
    }
    return 1;
}

const char *ef_sfnt_euro(uint8_t *font, size_t len, unsigned sizes)
{
    static ef_line lines[kEfLines];
    static ef_shape s;
    ef_font f;
    const char *why;
    int gid, uni, zero, zero_uni, box[4], n_lines, advance, stem, cap, lean, i, size_needed;
    int xmin, xmax, ymin, ymax, px, py, compact, left, right;
    uint8_t *glyph, *digit, *q;
    size_t room = 0, digit_size = 0;
    unsigned g;

    if ((why = font_open(&f, font, len)) != NULL || (why = font_map(&f, kEfEuro, 0x00A4, &gid, &uni)) != NULL)
        return why;
    if (uni >= 0 && uni != gid)
        return "0xDB and U+00A4 are two glyphs in this font";
    if ((why = font_map(&f, '0', '0', &zero, &zero_uni)) != NULL)
        return why;
    glyph = font_glyph(&f, (unsigned)gid, &room);
    digit = font_glyph(&f, (unsigned)zero, &digit_size);
    if (!glyph || !digit || zero == gid || !glyph_lines(digit, digit_size, lines, &n_lines, box))
        return "unexpected glyphs for '0' or 0xDB";
    for (g = 0; g < f.glyphs; g++) { /* no other glyph may be built from this one */
        size_t size, at = 10;
        const uint8_t *c = font_glyph(&f, g, &size);
        unsigned flags;
        if (!c)
            return "bad 'loca' table";
        if (size < 10 || sr16(c) >= 0)
            continue;
        do {
            if (at + 4 > size)
                return "bad composite glyph";
            flags = ch_rd16(c + at);
            if (ch_rd16(c + at + 2) == (unsigned)gid)
                return "another glyph is built from the currency sign";
            at += 4u + ((flags & 1) ? 4u : 2u) + ((flags & 8) ? 2u : (flags & 64) ? 4u : (flags & 128) ? 8u : 0u);
        } while (flags & 32);
    }
    advance = ch_rd16(f.hmtx.p + 4 * zero);
    stem = first_stroke(lines, n_lines, 0, (box[1] + box[3]) / 2 + 1);
    cap = first_stroke(lines, n_lines, 1, (box[0] + box[2]) / 2 + 1);
    if (advance <= 0 || box[3] <= box[1] || stem <= 0 || cap <= 0)
        return "cannot measure the digit '0'";
    lean = f.post.dir ? tan_10000((int32_t)ch_rd32(f.post.p + 4)) : 0;
    left = advance * 4 / 100;
    right = advance - advance * 6 / 100;
    for (;;) { /* the full width, narrowed a step at a time on the side that touches */
        int before, after, step = f.upem / 192 > 0 ? f.upem / 192 : 1;
        euro_shape(&s, left, right, advance, box[1], box[3], stem, cap);
        for (i = 0; i < s.n; i++)
            s.x[i] += (int)((int64_t)(s.y[i] - (box[1] + box[3]) / 2) * lean / 10000);
        if (!sizes)
            break;
        if (!sign_room(&f, &s, sizes, (unsigned)zero, &before, &after))
            return "cannot measure the sign";
        if (before && after)
            break;
        left += before ? 0 : step;
        right -= after ? 0 : step;
        if (right - left < advance / 4)
            return "no room for the euro between the digits";
    }
    xmin = ymin = 32767;
    xmax = ymax = -32768;
    for (i = 0; i < s.n; i++) {
        if (s.x[i] < xmin)
            xmin = s.x[i];
        if (s.x[i] > xmax)
            xmax = s.x[i];
        if (s.y[i] < ymin)
            ymin = s.y[i];
        if (s.y[i] > ymax)
            ymax = s.y[i];
    }
    size_needed = 10 + 2 * s.contours + 2 + 5 * s.n;
    compact = (size_t)size_needed > room;
    if (compact && room < 10u + 2u * (size_t)s.contours + 2u + shape_coords(&s, NULL, NULL))
        return "no room for the euro in the old glyph";
    if (f.hdmx.dir) { /* checked before the first write: a refused font stays as it was */
        unsigned records = ch_rd16(f.hdmx.p + 2);
        uint32_t size = ch_rd32(f.hdmx.p + 4);
        if (size < 2u + f.glyphs || (records && size > (f.hdmx.len - 8u) / records))
            return "unexpected 'hdmx' table";
    }

    /* the glyph: no instructions; the rest of the room is zeros. Every point as a full 16-bit step, or, where
     * the old glyph is too small for that (the system font "Truth"), steps of one byte or none where they can be */
    memset(glyph, 0, room);
    ch_wr16(glyph, (uint16_t)s.contours);
    ch_wr16(glyph + 2, (uint16_t)xmin);
    ch_wr16(glyph + 4, (uint16_t)ymin);
    ch_wr16(glyph + 6, (uint16_t)xmax);
    ch_wr16(glyph + 8, (uint16_t)ymax);
    q = glyph + 10;
    for (i = 0; i < s.contours; i++, q += 2)
        ch_wr16(q, (uint16_t)s.end[i]);
    q += 2; /* instructionLength 0 */
    if (compact) {
        shape_coords(&s, q, q + s.n);
    } else {
        for (i = 0; i < s.n; i++)
            *q++ = s.on[i];
        for (i = 0, px = 0; i < s.n; i++, q += 2) {
            ch_wr16(q, (uint16_t)(s.x[i] - px));
            px = s.x[i];
        }
        for (i = 0, py = 0; i < s.n; i++, q += 2) {
            ch_wr16(q, (uint16_t)(s.y[i] - py));
            py = s.y[i];
        }
    }

    ch_wr16(f.hmtx.p + 4 * gid, (uint16_t)advance);
    ch_wr16(f.hmtx.p + 4 * gid + 2, (uint16_t)xmin);
    if (f.hdmx.dir) { /* the device widths: the digit's own, so that columns line up at every size */
        unsigned records = ch_rd16(f.hdmx.p + 2), r;
        uint32_t size = ch_rd32(f.hdmx.p + 4);
        for (r = 0; r < records; r++) {
            uint8_t *w = f.hdmx.p + 8 + (size_t)r * size + 2;
            w[gid] = w[zero];
        }
    }

    /* the checksums of what changed, and the font's own */
    ch_wr32(f.glyf.dir + 4, sfnt_sum(f.glyf.p, f.glyf.len));
    ch_wr32(f.hmtx.dir + 4, sfnt_sum(f.hmtx.p, f.hmtx.len));
    if (f.hdmx.dir)
        ch_wr32(f.hdmx.dir + 4, sfnt_sum(f.hdmx.p, f.hdmx.len));
    ch_wr32(f.head.p + 8, 0);
    ch_wr32(f.head.p + 8, 0xB1B0AFBAu - sfnt_sum(font, len));
    return NULL;
}

/* ---- 'NFNT' -------------------------------------------------------------------------------------------- */

enum { kEfRows = 128, kEfCols = 64 };

typedef struct {
    int first, last, n; /* n: entries of the location table: the characters, the missing glyph, the end */
    int kern_max, height, row_bytes;
    const uint8_t *image, *loc, *ow, *tall;
    int n_ow; /* some strikes leave out the closing 0xFFFF */
} ef_strike;

static const char *strike_open(ef_strike *s, const uint8_t *in, size_t len)
{
    size_t image, loc, ow;
    int ft;
    if (len < 26)
        return "the strike is too short";
    ft = ch_rd16(in);
    if (ft & 0x0E) /* depth above 1, or a glyph width table */
        return "a strike of a kind the euro code does not know";
    s->first = sr16(in + 2);
    s->last = sr16(in + 4);
    s->kern_max = sr16(in + 8);
    s->height = sr16(in + 14);
    s->row_bytes = 2 * ch_rd16(in + 24);
    s->n = s->last - s->first + 3;
    if (s->first < 0 || s->first > '0' || s->last < '9' || s->last > 255 || s->height < 5 || s->height > kEfRows ||
        s->kern_max > 0 || s->row_bytes <= 0)
        return "unexpected strike header";
    image = (size_t)s->row_bytes * (size_t)s->height;
    loc = 26 + image;
    ow = 16 + 2 * (size_t)ch_rd16(in + 16);
    if (sr16(in + 10) > 0)
        ow += (size_t)ch_rd16(in + 10) << 17;
    if (ow != loc + 2 * (size_t)s->n || ow + 2 * (size_t)(s->n - 1) > len)
        return "the strike's tables are not where its header says";
    s->n_ow = (len - ow) / 2 >= (size_t)s->n ? s->n : s->n - 1;
    s->image = in + 26;
    s->loc = in + loc;
    s->ow = in + ow;
    s->tall = NULL;
    if (ft & 1) {
        if (ow + 2 * (size_t)s->n_ow + 2 * (size_t)s->n_ow > len)
            return "the strike's height table is cut";
        s->tall = s->ow + 2 * s->n_ow;
    }
    for (int i = 0; i + 1 < s->n; i++)
        if (ch_rd16(s->loc + 2 * i) > ch_rd16(s->loc + 2 * i + 2) || ch_rd16(s->loc + 2 * i + 2) > 8 * s->row_bytes)
            return "bad location table";
    return NULL;
}

static int bit_get(const uint8_t *image, int row_bytes, int y, int x)
{
    return (image[(size_t)y * (size_t)row_bytes + (size_t)x / 8] >> (7 - x % 8)) & 1;
}

static void bit_set(uint8_t *image, int row_bytes, int y, int x)
{
    image[(size_t)y * (size_t)row_bytes + (size_t)x / 8] |= (uint8_t)(0x80 >> (x % 8));
}

typedef struct {
    int advance, left, right, top, bottom, stem, cap; /* of '0', from the glyph origin and the top row */
} ef_digit;

static const char *strike_digit(const ef_strike *s, ef_digit *d)
{
    int i = '0' - s->first, x0 = ch_rd16(s->loc + 2 * i), x1 = ch_rd16(s->loc + 2 * i + 2);
    int ow = ch_rd16(s->ow + 2 * i), x, y, left = kEfCols, right = -1;
    if (ow == 0xFFFF || x1 <= x0 || x1 - x0 > kEfCols)
        return "the strike has no digit '0'";
    d->top = s->height;
    d->bottom = -1;
    for (y = 0; y < s->height; y++)
        for (x = 0; x < x1 - x0; x++)
            if (bit_get(s->image, s->row_bytes, y, x0 + x)) {
                if (x < left)
                    left = x;
                if (x > right)
                    right = x;
                if (y < d->top)
                    d->top = y;
                d->bottom = y;
            }
    if (d->bottom - d->top < 4 || right - left < 2)
        return "the digit '0' is too small to draw a euro beside";
    d->advance = ow & 0xFF;
    d->left = left + (ow >> 8) + s->kern_max;
    d->right = right + (ow >> 8) + s->kern_max;
    y = (d->top + d->bottom) / 2;
    d->stem = 0;
    for (x = left; x <= right && bit_get(s->image, s->row_bytes, y, x0 + x); x++)
        d->stem++;
    x = (left + right) / 2;
    d->cap = 0;
    for (y = d->top; y <= d->bottom && bit_get(s->image, s->row_bytes, y, x0 + x); y++)
        d->cap++;
    if (d->stem < 1)
        d->stem = 1;
    if (d->cap < 1)
        d->cap = 1;
    return NULL;
}

/* The euro in a cell of w x h pixels: a C with cut corners, two bars through its left side. */
static void strike_draw(uint8_t cell[kEfRows][kEfCols], int w, int h, int stem, int cap)
{
    /* 3 pixels wide: no column left of the C for the bars */
    int over = w >= 10 ? 2 : w >= 4 ? 1 : 0, cl = over, cw = w - over;
    int cut = (cw < h ? cw : h) / 4, t, k, x, y, mid = (h - 1) / 2, gap = h >= 12 ? h / 8 : 1;
    int bar = h >= 14 && cap >= 2 ? 2 : 1, bar_end;
    if (cut < 1)
        cut = 1;
    if (stem > cw / 3)
        stem = cw / 3 > 0 ? cw / 3 : 1;
    if (cap > h / 5)
        cap = h / 5 > 0 ? h / 5 : 1;
    memset(cell, 0, sizeof(uint8_t) * kEfRows * kEfCols);
    for (t = 0; t < cap; t++) /* top and bottom */
        for (x = cl + cut; x <= w - 1 - cut; x++)
            cell[t][x] = cell[h - 1 - t][x] = 1;
    for (t = 0; t < stem; t++) { /* the left side and its corners */
        for (y = cut; y <= h - 1 - cut; y++)
            cell[y][cl + t] = 1;
        for (k = 1; k < cut; k++)
            if (cl + cut - k + t < w)
                cell[k][cl + cut - k + t] = cell[h - 1 - k][cl + cut - k + t] = 1;
    }
    for (k = 1; w > 4 && k <= cut; k++) /* the ends of the C: the right corners, open below and above them */
        for (t = 0; t < cap; t++)
            if (k + t < mid - gap)
                cell[k + t][w - 1 - cut + k] = cell[h - 1 - k - t][w - 1 - cut + k] = 1;
    /* 6 pixels high, or 4 wide: no room for the ends, so the top and bottom reach the right edge */
    if (mid - gap <= 1 || w <= 4)
        for (x = w - cut; x < w; x++)
            cell[0][x] = cell[h - 1][x] = 1;
    bar_end = cl + cw * 3 / 5;
    for (k = 0; k < bar; k++)
        for (x = 0; x <= bar_end && x < w; x++) {
            cell[mid - gap - k][x] = 1;
            if (h - 1 - mid + gap + k < h)
                cell[h - 1 - mid + gap + k][x] = 1;
        }
}

/* Narrows [*left, *right] (columns from the sign's origin) so that one column stays free between a digit or '$'
 * and the sign, and between the sign and a digit after it. */
static void strike_room(const ef_strike *s, int advance, int *left, int *right)
{
    static const char around[] = "0123456789$";
    int c, x, y;
    for (c = 0; around[c]; c++) {
        int i = around[c] - s->first, x0, x1, ow, first = -1, last = -1;
        if (i < 0 || around[c] > s->last)
            continue;
        x0 = ch_rd16(s->loc + 2 * i);
        x1 = ch_rd16(s->loc + 2 * i + 2);
        ow = ch_rd16(s->ow + 2 * i);
        for (x = 0; x < x1 - x0; x++)
            for (y = 0; y < s->height; y++)
                if (bit_get(s->image, s->row_bytes, y, x0 + x)) {
                    if (first < 0)
                        first = x;
                    last = x;
                }
        if (ow == 0xFFFF || first < 0)
            continue;
        first += (ow >> 8) + s->kern_max;
        last += (ow >> 8) + s->kern_max;
        if (last - (ow & 0xFF) + 2 > *left)
            *left = last - (ow & 0xFF) + 2;
        if (around[c] != '$' && advance + first - 2 < *right)
            *right = advance + first - 2;
    }
}

const char *ef_nfnt_euro(const uint8_t *in, size_t len, ch_buf *out)
{
    static uint8_t cell[kEfRows][kEfCols];
    ef_strike s;
    ef_digit d;
    const char *why;
    int new_last, n2, i, x, y, w, h, left, right, total, row_bytes2, offset, rect;
    uint8_t *image, head[26];
    size_t image_len;

    if ((why = strike_open(&s, in, len)) != NULL || (why = strike_digit(&s, &d)) != NULL)
        return why;
    if (s.first > kEfEuro)
        return "the strike starts above 0xDB";
    /* the digit's box, one pixel wider to the left for the bars when there is room, never past the advance */
    left = d.left > 0 ? d.left - 1 : d.left;
    right = d.right;
    if (right - left + 1 < 5)
        right = left + 4;
    if (right > d.advance - 1 && d.advance >= 5) {
        right = d.advance - 1;
        if (right - left + 1 < 5)
            left = right - 4;
    }
    strike_room(&s, d.advance, &left, &right);
    w = right - left + 1;
    h = d.bottom - d.top + 1;
    offset = left - s.kern_max;
    if (w < 3 || w >= kEfCols || d.advance > 254 || offset < 0 || offset > 254)
        return "no euro of this width fits the strike";
    strike_draw(cell, w, h, d.stem, d.cap);

    new_last = s.last < kEfEuro ? kEfEuro : s.last;
    n2 = new_last - s.first + 3;
    /* every entry of the new location table comes from the old one, apart from the euro's */
#define OLD_INDEX(i) ((s.first + (i)) <= s.last ? (i) : (s.first + (i)) <= new_last ? -1 : (i) - (new_last - s.last))
#define EURO_INDEX (kEfEuro - s.first)
    total = 0;
    for (i = 0; i + 1 < n2; i++) {
        int k = OLD_INDEX(i);
        total += i == EURO_INDEX ? w : k < 0 ? 0 : ch_rd16(s.loc + 2 * k + 2) - ch_rd16(s.loc + 2 * k);
    }
    if (total > 0xFFF0)
        return "the strike's picture grows too wide";
    row_bytes2 = 2 * ((total + 15) / 16);
    if (row_bytes2 < s.row_bytes)
        row_bytes2 = s.row_bytes;
    image_len = (size_t)row_bytes2 * (size_t)s.height;
    if ((26 + image_len + 2 * (size_t)n2 - 16) / 2 > 0xFFFF)
        return "the strike grows too large";

    memcpy(head, in, 26);
    ch_wr16(head + 4, (uint16_t)new_last);
    if (d.advance > sr16(head + 6))
        ch_wr16(head + 6, (uint16_t)d.advance);
    rect = offset + w;
    if (rect > sr16(head + 12))
        ch_wr16(head + 12, (uint16_t)rect);
    ch_wr16(head + 16, (uint16_t)((26 + image_len + 2 * (size_t)n2 - 16) / 2));
    ch_wr16(head + 24, (uint16_t)(row_bytes2 / 2));
    ch_buf_put(out, head, 26);

    image = ch_xmalloc(image_len);
    memset(image, 0, image_len);
    total = 0;
    for (i = 0; i + 1 < n2; i++) {
        int k = OLD_INDEX(i), width;
        if (i == EURO_INDEX) {
            for (y = 0; y < h; y++)
                for (x = 0; x < w; x++)
                    if (cell[y][x])
                        bit_set(image, row_bytes2, d.top + y, total + x);
            width = w;
        } else if (k < 0) {
            width = 0;
        } else {
            int from = ch_rd16(s.loc + 2 * k);
            width = ch_rd16(s.loc + 2 * k + 2) - from;
            for (y = 0; y < s.height; y++)
                for (x = 0; x < width; x++)
                    if (bit_get(s.image, s.row_bytes, y, from + x))
                        bit_set(image, row_bytes2, y, total + x);
        }
        total += width;
    }
    ch_buf_put(out, image, image_len);
    free(image);
    { /* locations */
        int at = 0;
        uint8_t v[2];
        for (i = 0; i < n2; i++) {
            int k = OLD_INDEX(i);
            ch_wr16(v, (uint16_t)at);
            ch_buf_put(out, v, 2);
            if (i + 1 < n2)
                at += i == EURO_INDEX ? w : k < 0 ? 0 : ch_rd16(s.loc + 2 * k + 2) - ch_rd16(s.loc + 2 * k);
        }
    }
    { /* offsets and widths, then heights */
        int n_ow2 = n2 - (s.n - s.n_ow), table;
        uint8_t v[2];
        for (table = 0; table < (s.tall ? 2 : 1); table++)
            for (i = 0; i < n_ow2; i++) {
                int k = OLD_INDEX(i);
                if (i == EURO_INDEX)
                    ch_wr16(v, (uint16_t)(table ? (d.top << 8) | h : (offset << 8) | d.advance));
                else if (k < 0)
                    ch_wr16(v, table ? 0 : 0xFFFF);
                else
                    memcpy(v, (table ? s.tall : s.ow) + 2 * k, 2);
                ch_buf_put(out, v, 2);
            }
    }
#undef OLD_INDEX
#undef EURO_INDEX
    return NULL;
}

/* ---- 'FOND' -------------------------------------------------------------------------------------------- */

const char *ef_fond_euro(uint8_t *fond, size_t len)
{
    int first, last, per_style, styles, i;
    uint32_t widths, kerns;
    if (len < 52)
        return "the 'FOND' is too short";
    first = sr16(fond + 4);
    last = sr16(fond + 6);
    widths = ch_rd32(fond + 16);
    kerns = ch_rd32(fond + 20);
    if (first < 0 || first > '0' || last < kEfEuro || last > 255)
        return "the family does not reach 0xDB";
    per_style = 2 + 2 * (last - first + 3); /* the style, then a width per character and two more */
    if (widths) {
        /* the offsets are 32 bits of the file: compared by subtraction from len, which cannot wrap */
        if (widths > len || len - widths < 2)
            return "bad width table";
        styles = ch_rd16(fond + widths) + 1;
        if ((size_t)styles > (len - widths - 2) / (size_t)per_style)
            return "bad width table";
    }
    if (kerns) {
        size_t at;
        if (kerns > len || len - kerns < 2)
            return "bad kerning table";
        at = (size_t)kerns + 2;
        styles = ch_rd16(fond + kerns) + 1;
        for (i = 0; i < styles; i++) {
            unsigned pairs, k;
            if (len - at < 4 || (pairs = ch_rd16(fond + at + 2)) > (len - at - 4) / 4)
                return "bad kerning table";
            for (k = 0, at += 4; k < pairs; k++, at += 4)
                if (fond[at] == kEfEuro || fond[at + 1] == kEfEuro)
                    ch_wr16(fond + at + 2, 0);
        }
    }
    if (widths) {
        styles = ch_rd16(fond + widths) + 1;
        for (i = 0; i < styles; i++) {
            uint8_t *w = fond + widths + 2 + (size_t)i * (size_t)per_style + 2;
            memcpy(w + 2 * (kEfEuro - first), w + 2 * ('0' - first), 2);
        }
    }
    return NULL;
}

/* ---- the resource fork ---------------------------------------------------------------------------------- */

typedef struct {
    size_t entry; /* of the reference in the map */
    uint32_t off, size;
    const ef_change *change;
} ef_ref;

static int ref_by_offset(const void *a, const void *b)
{
    const ef_ref *x = a, *y = b;
    if (x->off != y->off)
        return x->off < y->off ? -1 : 1;
    return x->entry < y->entry ? -1 : x->entry > y->entry;
}

const char *ef_fork_replace(const uint8_t *fork, size_t len, const ef_change *changes, size_t n, ch_buf *out)
{
    uint32_t doff, moff, dlen, mlen, types, i, j;
    const uint8_t *map;
    uint8_t *map2 = NULL, head[16];
    ef_ref *refs = NULL;
    size_t n_refs = 0, found = 0, k, list, start = out->len;
    ch_buf data;
    const char *why = "bad resource fork";

    if (len < 16)
        return why;
    doff = ch_rd32(fork);
    moff = ch_rd32(fork + 4);
    dlen = ch_rd32(fork + 8);
    mlen = ch_rd32(fork + 12);
    if (doff < 16 || (uint64_t)doff + dlen > moff || (uint64_t)moff + mlen > len || mlen < 30)
        return why;
    map = fork + moff;
    list = ch_rd16(map + 24);
    if (list + 2 > mlen)
        return why;
    types = (uint32_t)(ch_rd16(map + list) + 1) & 0xFFFFu;
    for (i = 0; i < types; i++) {
        size_t te = list + 2 + 8u * i, refs_at;
        uint32_t count;
        if (te + 8 > mlen)
            goto done;
        count = ch_rd16(map + te + 4) + 1u;
        refs_at = list + ch_rd16(map + te + 6);
        for (j = 0; j < count; j++) {
            size_t e = refs_at + 12u * j;
            ef_ref *r;
            if (e + 12 > mlen)
                goto done;
            refs = ch_xrealloc(refs, (n_refs + 1) * sizeof *refs);
            r = &refs[n_refs++];
            r->entry = e;
            r->off = ch_rd32(map + e + 4) & 0xFFFFFFu;
            r->change = NULL;
            if ((uint64_t)r->off + 4 > dlen || (uint64_t)r->off + 4 + (r->size = ch_rd32(fork + doff + r->off)) > dlen)
                goto done;
            for (k = 0; k < n; k++)
                if (memcmp(changes[k].type, map + te, 4) == 0 && changes[k].id == sr16(map + e)) {
                    r->change = &changes[k];
                    found++;
                }
        }
    }
    if (found != n) {
        why = "a resource to replace is not in the fork";
        goto done;
    }
    qsort(refs, n_refs, sizeof *refs, ref_by_offset);
    map2 = ch_xmalloc(mlen);
    memcpy(map2, map, mlen);
    ch_buf_init(&data);
    for (k = 0; k < n_refs; k++) {
        const uint8_t *p = refs[k].change ? refs[k].change->data : fork + doff + refs[k].off + 4;
        size_t size = refs[k].change ? refs[k].change->len : refs[k].size;
        uint32_t at = (uint32_t)data.len, attr = ch_rd32(map + refs[k].entry + 4) & 0xFF000000u;
        uint8_t v[4];
        ch_wr32(v, (uint32_t)size);
        ch_buf_put(&data, v, 4);
        ch_buf_put(&data, p, size);
        ch_wr32(map2 + refs[k].entry + 4, attr | at);
    }
    memcpy(head, fork, 16);
    ch_wr32(head + 4, doff + (uint32_t)data.len);
    ch_wr32(head + 8, (uint32_t)data.len);
    if (memcmp(map, fork, 16) == 0)
        memcpy(map2, head, 16);
    ch_buf_put(out, head, 16);
    ch_buf_put(out, fork + 16, doff - 16);
    ch_buf_put(out, data.p, data.len);
    ch_buf_put(out, map2, mlen);
    if (out->len - start < len)
        ch_buf_zero(out, len - (out->len - start));
    ch_buf_free(&data);
    why = NULL;
done:
    free(map2);
    free(refs);
    return why;
}
