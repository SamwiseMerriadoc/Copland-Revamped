/* ---------------------------------------------------------------------------------------------------
 * viewer_gif.h: "Viewer"'s own GIF reader (D11E4 has none). The first picture of a GIF87a or GIF89a, made
 * smaller to the asked size while it is decoded (nearest dot), so no full-size picture is held. Every
 * length and code is checked. Plain C, host-tested. Needs viewer_formats.h.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_VIEWER_GIF_H
#define COPLAND_VIEWER_GIF_H

#include "viewer_formats.h"

enum { kVwGifCodes = 4096 };

typedef struct {
    int width, height;   /* the canvas */
    int left, top, w, h; /* the first picture on it */
    int interlaced;
    int clear;           /* -1, or the transparent index */
    int pictures;        /* 1, or 2 for "more than one" */
    int colors;
    size_t table;        /* where the color table is */
    size_t data;         /* where the code size byte is */
} VwGif;

/* The decoder's tables: about 24 KB, the caller's. */
typedef struct {
    uint16_t prefix[kVwGifCodes];
    uint8_t suffix[kVwGifCodes];
    uint8_t stack[kVwGifCodes + 1];
    uint8_t row[kVwMaxSide];
} VwGifWork;

/* Steps over data sub-blocks; 0 if they run past the end. */
static inline int vw_gif_blocks(const uint8_t *d, size_t n, size_t *at)
{
    size_t i = *at;
    for (;;) {
        uint32_t len;
        if (i >= n)
            return 0;
        len = d[i++];
        if (!len)
            break;
        if (len > n - i)
            return 0;
        i += len;
    }
    *at = i;
    return 1;
}

static inline int vw_gif_open(const uint8_t *d, size_t n, VwGif *g)
{
    size_t at = 13, global = 0;
    int global_colors = 0, clear = -1, found = 0;

    if (n < 13 || d[0] != 'G' || d[1] != 'I' || d[2] != 'F' || d[3] != '8' || (d[4] != '7' && d[4] != '9') ||
        d[5] != 'a')
        return kVwDamaged;
    g->width = (int)vw_le16(d + 6);
    g->height = (int)vw_le16(d + 8);
    g->pictures = 0;
    if (d[10] & 0x80u) {
        global_colors = 2 << (d[10] & 7u);
        global = at;
        if ((size_t)global_colors * 3u > n - at)
            return kVwDamaged;
        at += (size_t)global_colors * 3u;
    }
    while (at < n && g->pictures < 2) {
        uint32_t kind = d[at++];
        if (kind == 0x3Bu)
            break;
        if (kind == 0x21u) { /* an extension */
            if (at >= n)
                break;
            if (d[at] == 0xF9u && n - at >= 6 && d[at + 1] == 4 && !found)
                clear = (d[at + 2] & 1u) ? d[at + 5] : -1;
            at++;
            if (!vw_gif_blocks(d, n, &at))
                break;
        } else if (kind == 0x2Cu) {
            uint32_t flags;
            size_t table = global;
            int colors = global_colors;
            if (n - at < 9)
                break;
            flags = d[at + 8];
            if (!found) {
                g->left = (int)vw_le16(d + at);
                g->top = (int)vw_le16(d + at + 2);
                g->w = (int)vw_le16(d + at + 4);
                g->h = (int)vw_le16(d + at + 6);
            }
            at += 9;
            if (flags & 0x80u) {
                colors = 2 << (flags & 7u);
                table = at;
                if ((size_t)colors * 3u > n - at)
                    break;
                at += (size_t)colors * 3u;
            }
            if (at >= n)
                break;
            if (!found) {
                if (!colors)
                    return kVwDamaged;
                g->table = table;
                g->colors = colors;
                g->data = at;
                g->interlaced = (flags & 0x40u) != 0;
                g->clear = clear;
                found = 1;
            }
            g->pictures++;
            at++; /* the code size */
            if (!vw_gif_blocks(d, n, &at))
                break;
        } else {
            break;
        }
    }
    if (!found || g->w == 0 || g->h == 0)
        return kVwDamaged;
    if (!g->width || !g->height) { /* some writers leave the canvas empty */
        g->width = g->w;
        g->height = g->h;
        g->left = g->top = 0;
    }
    if (g->width > kVwMaxSide || g->height > kVwMaxSide || g->w > kVwMaxSide || g->h > kVwMaxSide ||
        (int32_t)g->width * g->height > kVwMaxDots || (int32_t)g->w * g->h > kVwMaxDots)
        return kVwTooLarge;
    return kVwOk;
}

/* The smallest target row or column that shows source dot s of `from`, shown as `to` (to <= from). */
static inline int vw_first_of(int s, int from, int to)
{
    return (int)(((int32_t)s * to + from - 1) / from);
}

/* One decoded row of the picture, row y of it, into out (dw x dh). */
static inline void vw_gif_row(const VwGif *g, const uint8_t *row, int y, int dw, int dh, uint8_t *out)
{
    int cy = g->top + y, dy, dx;
    if (cy >= g->height)
        return;
    dy = vw_first_of(cy, g->height, dh);
    if (dy >= dh || (int)((int32_t)dy * g->height / dh) != cy)
        return;
    for (dx = vw_first_of(g->left, g->width, dw); dx < dw; dx++) {
        int sx = (int)((int32_t)dx * g->width / dw) - g->left;
        if (sx >= g->w)
            break;
        if (sx >= 0)
            out[(size_t)dy * (size_t)dw + (size_t)dx] = row[sx];
    }
}

/* out: dw x dh bytes, 1 <= dw <= g->width, 1 <= dh <= g->height. pal: the 256 colors of the bytes; the
 * transparent one and the canvas around the picture are white. */
static inline int vw_gif_decode(const uint8_t *d, size_t n, const VwGif *g, int dw, int dh, uint8_t *out,
                                uint8_t pal[256][3], VwGifWork *k)
{
    static const int kStart[4] = {0, 4, 2, 1}, kStep[4] = {8, 8, 4, 2};
    size_t at = g->data, i;
    uint32_t bits = 0, have = 0, block = 0;
    int min, clear_code, end_code, next, size, prev = -1, first = 0, x = 0, y = 0, pass = 0, rows = 0, white;

    if (dw < 1 || dh < 1 || dw > g->width || dh > g->height || at >= n)
        return kVwDamaged;
    for (i = 0; i < 256; i++) {
        pal[i][0] = pal[i][1] = pal[i][2] = 0;
        if (i < (size_t)g->colors) {
            pal[i][0] = d[g->table + i * 3];
            pal[i][1] = d[g->table + i * 3 + 1];
            pal[i][2] = d[g->table + i * 3 + 2];
        }
    }
    /* the index for white: the transparent one, else one past the table, else the lightest */
    if (g->clear >= 0)
        white = g->clear;
    else if (g->colors < 256)
        white = g->colors;
    else {
        int best = 0, sum = -1;
        for (i = 0; i < 256; i++)
            if (pal[i][0] + pal[i][1] + pal[i][2] > sum) {
                sum = pal[i][0] + pal[i][1] + pal[i][2];
                best = (int)i;
            }
        white = best;
    }
    if (g->clear >= 0 || g->colors < 256)
        pal[white][0] = pal[white][1] = pal[white][2] = 255;
    for (i = 0; i < (size_t)dw * (size_t)dh; i++)
        out[i] = (uint8_t)white;

    min = d[at++];
    if (min < 2 || min > 8)
        return kVwDamaged;
    clear_code = 1 << min;
    end_code = clear_code + 1;
    next = end_code + 1;
    size = min + 1;
    while (rows < g->h) {
        int code, c, depth = 0;
        while (have < (uint32_t)size) {
            if (!block) {
                if (at >= n || !(block = d[at++]))
                    return kVwDamaged; /* the dots end too early */
            }
            if (at >= n)
                return kVwDamaged;
            bits |= (uint32_t)d[at++] << have;
            have += 8;
            block--;
        }
        code = (int)(bits & ((1u << size) - 1u));
        bits >>= size;
        have -= (uint32_t)size;
        if (code == clear_code) {
            next = end_code + 1;
            size = min + 1;
            prev = -1;
            continue;
        }
        if (code == end_code)
            return kVwDamaged;
        if (prev < 0) {
            if (code >= clear_code)
                return kVwDamaged;
            first = code;
            k->stack[depth++] = (uint8_t)code;
        } else {
            if (code > next || (code == next && next >= kVwGifCodes))
                return kVwDamaged;
            c = code;
            if (code == next) { /* the string before, and its first dot again */
                k->stack[depth++] = (uint8_t)first;
                c = prev;
            }
            while (c >= clear_code) { /* a prefix is always a lower code, so this ends */
                if (depth >= kVwGifCodes)
                    return kVwDamaged;
                k->stack[depth++] = k->suffix[c];
                c = k->prefix[c];
            }
            first = c;
            k->stack[depth++] = (uint8_t)c;
            if (next < kVwGifCodes) {
                k->prefix[next] = (uint16_t)prev;
                k->suffix[next] = (uint8_t)first;
                next++;
                if (next == (1 << size) && size < 12)
                    size++;
            }
        }
        prev = code;
        while (depth > 0 && rows < g->h) {
            k->row[x++] = k->stack[--depth];
            if (x < g->w)
                continue;
            vw_gif_row(g, k->row, g->interlaced ? y : rows, dw, dh, out);
            x = 0;
            rows++;
            if (g->interlaced) {
                y += kStep[pass];
                while (y >= g->h && pass < 3)
                    y = kStart[++pass];
            }
        }
    }
    return kVwOk;
}

#endif /* COPLAND_VIEWER_GIF_H */
