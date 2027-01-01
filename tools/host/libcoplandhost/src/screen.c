/* screen.c — libcoplandhost: see include/coplandhost/screen.h. */
#include <coplandhost/screen.h>

#include <coplandhost/sha256.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const ch_fb_metric_names[CH_FB_METRICS] = {
    "top_bright", "top_midgray", "border_midgray", "picasso_blue", "black_ratio", "white_ratio",
};

typedef struct {
    long bright, midgray, blue, black, white, n;
} tally;

/* Counts the pixels of the grid [x0,x1) step sx by [y0,y1) step sy that lie on the picture. */
static void count(const ch_image *img, int x0, int x1, int sx, int y0, int y1, int sy, tally *t)
{
    int x, y;
    memset(t, 0, sizeof *t);
    for (y = y0; y < y1 && y < img->h; y += sy)
        for (x = x0; x < x1 && x < img->w; x += sx) {
            const uint8_t *p = img->rgb + ((size_t)y * (size_t)img->w + (size_t)x) * 3;
            int r = p[0], g = p[1], b = p[2];
            t->n++;
            t->bright += r > 200 && g > 200 && b > 200;
            t->midgray += r >= 125 && r <= 170 && abs(r - g) < 8 && abs(g - b) < 8;
            t->blue += b > 180 && b - r > 40;
            t->black += r < 15 && g < 15 && b < 15;
            t->white += r > 245 && g > 245 && b > 245;
        }
}

static double share(long hits, long n)
{
    return (double)hits / (double)(n > 1 ? n : 1);
}

static double round3(double v)
{
    char s[64];
    snprintf(s, sizeof s, "%.3f", v);
    return strtod(s, NULL);
}

static int at_least(int a, int b)
{
    return a > b ? a : b;
}

void ch_fb_analyze(const ch_image *img, ch_fb *out)
{
    int w = img->w, h = img->h, i;
    tally top, center, border, all;
    double m[CH_FB_METRICS];
    char hex[65];

    ch_sha256_hex(img->rgb, (size_t)w * (size_t)h * 3, hex);
    memcpy(out->sha16, hex, 16);
    out->sha16[16] = 0;

    count(img, 10, at_least(11, w - 10), 8, 2, h < 16 ? h : 16, 2, &top);
    count(img, (int)(w * 0.367), (int)(w * 0.633), 4, (int)(h * 0.354), (int)(h * 0.646), 4, &center);
    count(img, 4, w < 30 ? w : 30, 6, 50, at_least(51, h - 50), 8, &border);
    count(img, 0, w, 16, 0, h, 16, &all);
    m[0] = share(top.bright, top.n);
    m[1] = share(top.midgray, top.n);
    m[2] = share(border.midgray, border.n);
    m[3] = share(center.blue, center.n);
    m[4] = share(all.black, all.n);
    m[5] = share(all.white, all.n);

    if (m[1] >= 0.85 && m[2] >= 0.85 && m[3] >= 0.35 && m[0] <= 0.05)
        out->status = "SAD_MAC_HALT";
    else if (m[4] >= 0.95)
        out->status = "BLACK_SCREEN_HALT";
    else if (m[5] >= 0.95)
        out->status = "WHITE_SCREEN_HALT";
    else if (m[0] < 0.50)
        out->status = "NO_MENU_BAR_STALL";
    else
        out->status = "DESKTOP_OK";
    for (i = 0; i < CH_FB_METRICS; i++)
        out->metric[i] = round3(m[i]);
}

/* Pillow's "L": ITU-R 601-2 luma in 16.16 fixed point */
static int luma(const uint8_t *p)
{
    return (int)((p[0] * 19595u + p[1] * 38470u + p[2] * 7471u + 0x8000u) >> 16);
}

int ch_screen_find(const ch_image *frame, const ch_image *tmpl, int *x, int *y)
{
    size_t fw = (size_t)frame->w, tn = (size_t)tmpl->w * (size_t)tmpl->h, i, k = 0, ndark;
    uint8_t *f;
    size_t *off;
    int fx, fy, found = 0;
    if (!tn || tmpl->w > frame->w || tmpl->h > frame->h)
        return 0;
    f = (uint8_t *)ch_xmalloc(fw * (size_t)frame->h);
    off = (size_t *)ch_xmalloc_array(tn, sizeof *off);
    for (i = 0; i < fw * (size_t)frame->h; i++)
        f[i] = luma(frame->rgb + 3 * i) < 128;
    /* the template's dark pixels first: they reject a wrong place soonest */
    for (i = 0; i < tn; i++)
        if (luma(tmpl->rgb + 3 * i) < 128)
            off[k++] = i / (size_t)tmpl->w * fw + i % (size_t)tmpl->w;
    ndark = k;
    for (i = 0; i < tn; i++)
        if (luma(tmpl->rgb + 3 * i) >= 128)
            off[k++] = i / (size_t)tmpl->w * fw + i % (size_t)tmpl->w;
    for (fy = 0; !found && fy + tmpl->h <= frame->h; fy++)
        for (fx = 0; !found && fx + tmpl->w <= frame->w; fx++) {
            const uint8_t *at = f + (size_t)fy * fw + (size_t)fx;
            for (i = 0; i < tn && at[off[i]] == (uint8_t)(i < ndark); i++) {
            }
            if (i == tn) {
                found = 1;
                *x = fx;
                *y = fy;
            }
        }
    free(off);
    free(f);
    return found;
}

/* did the pixel change by more than 40 (difference per channel, then luma)? */
static int changed(const ch_image *p, const ch_image *q, size_t i)
{
    uint8_t d[3];
    int k;
    for (k = 0; k < 3; k++)
        d[k] = (uint8_t)abs(p->rgb[3 * i + (size_t)k] - q->rgb[3 * i + (size_t)k]);
    return luma(d) > 40;
}

int ch_screen_cursor(const ch_image *a, const ch_image *b, const ch_image *c, int x0, int y0, int x1, int y1,
                     int *x, int *y)
{
    int px, py, left = -1, top = -1;
    if (a->w != b->w || a->h != b->h || a->w != c->w || a->h != c->h)
        return 0;
    for (py = y0 < 0 ? 0 : y0; py < y1 && py < a->h; py++)
        for (px = x0 < 0 ? 0 : x0; px < x1 && px < a->w; px++) {
            size_t i = (size_t)py * (size_t)a->w + (size_t)px;
            if (changed(a, b, i) && changed(b, c, i) && !changed(a, c, i)) {
                if (left < 0 || px < left)
                    left = px;
                if (top < 0)
                    top = py;
            }
        }
    if (left < 0)
        return 0;
    *x = left;
    *y = top;
    return 1;
}

size_t ch_screen_arrows(const ch_image *img, int **xy)
{
    size_t w = (size_t)img->w, tn = w * (size_t)img->h, i, n = 0, cap = 16;
    uint8_t *l = (uint8_t *)ch_xmalloc(tn ? tn : 1);
    int x, y, r, c;
    *xy = (int *)ch_xmalloc_array(cap, 2 * sizeof **xy);
    for (i = 0; i < tn; i++) {
        int v = luma(img->rgb + 3 * i);
        l[i] = v < 70 ? 1 : v > 150 ? 2 : 0; /* black, light, neither */
    }
    for (y = 1; y < img->h - 10; y++)
        for (x = 1; x < img->w - 10; x++) {
            const uint8_t *p = l + (size_t)y * w + (size_t)x;
            int score;
            for (r = 0; r < 8; r++) {
                for (c = 0; c <= r && p[(size_t)r * w + (size_t)c] == 1; c++) {
                }
                if (c <= r || p[(size_t)r * w + (size_t)r + 1] != 2)
                    break;
            }
            if (r < 8)
                continue;
            score = *(p - w) == 2;
            for (r = 0; r < 8; r++)
                score += *(p + (size_t)r * w - 1) == 2;
            if (score < 6)
                continue;
            if (n == cap) {
                cap *= 2;
                *xy = (int *)ch_xrealloc(*xy, cap * 2 * sizeof **xy);
            }
            (*xy)[2 * n] = x;
            (*xy)[2 * n + 1] = y;
            n++;
        }
    free(l);
    return n;
}
