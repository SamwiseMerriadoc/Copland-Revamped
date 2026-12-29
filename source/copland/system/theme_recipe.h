/* ---------------------------------------------------------------------------------------------------
 * theme_recipe.h: the file two users of "Theming Studio" can share. It holds only the choices, never a
 * picture or a table of a theme: plain text in the data fork, lines ended by CR, at most 1 KB.
 *
 *   Theming Studio Theme 1
 *   name=<MacRoman>
 *   base=<name of the theme to start with>
 *   basesum=<8 hex digits, CRC-32 of the base's resource fork>
 *   windows=RRRRGGGGBBBB | original          (the same for highlights= and text=)
 *   strength=<0..100>
 *
 * The sum only tells whether the base is the same: a sound base of another sum is used with a notice.
 *
 * The first line decides what the file is, not its type or creator. Every key once, none other, no empty
 * line; CR, LF and CRLF are read. A name is 1..31 bytes without ':' and control characters.
 *
 * Plain C99, no Toolbox and no allocation.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_THEME_RECIPE_H
#define COPLAND_THEME_RECIPE_H

#include <stdint.h>

#include "theme_recolor.h"

enum { kTpMax = 1024, kTpNameMax = 31, kTpParts = 3 }; /* parts: windows, highlights, text */

#define TP_FIRST_LINE "Theming Studio Theme 1"

typedef struct {
    char name[kTpNameMax + 1], base[kTpNameMax + 1]; /* C strings */
    int name_len, base_len;
    uint32_t basesum;
    int set[kTpParts]; /* 0: the theme's own color */
    TrColor color[kTpParts];
    int strength;
} TpRecipe;

/* The CRC-32 of zlib: polynomial 0xEDB88320, reflected. */
static inline uint32_t tp_crc32(const uint8_t *p, uint32_t n)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static inline int tp_name_ok(const char *s, int n)
{
    if (n < 1 || n > kTpNameMax)
        return 0;
    for (int i = 0; i < n; i++)
        if ((uint8_t)s[i] < 0x20 || s[i] == 0x7F || s[i] == ':')
            return 0;
    return 1;
}

static inline const char *tp_key(int i)
{
    static const char *const keys[7] = {"name", "base", "basesum", "windows", "highlights", "text", "strength"};
    return keys[i];
}

/* The n hexadecimal digits at p, or -1 if one is none. */
static inline int64_t tp_hex(const char *p, int n)
{
    int64_t v = 0;
    for (int i = 0; i < n; i++) {
        char c = p[i];
        int d = c >= '0' && c <= '9'   ? c - '0'
                : c >= 'A' && c <= 'F' ? c - 'A' + 10
                : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                       : -1;
        if (d < 0)
            return -1;
        v = v * 16 + d;
    }
    return v;
}

/* The value of key `i`: 1 if it was taken. */
static inline int tp_value(TpRecipe *r, int i, const char *v, int n)
{
    if (i < 2) {
        if (!tp_name_ok(v, n))
            return 0;
        char *to = i == 0 ? r->name : r->base;
        for (int k = 0; k < n; k++)
            to[k] = v[k];
        to[n] = 0;
        *(i == 0 ? &r->name_len : &r->base_len) = n;
        return 1;
    }
    if (i == 2) {
        int64_t sum = n == 8 ? tp_hex(v, 8) : -1;
        if (sum < 0)
            return 0;
        r->basesum = (uint32_t)sum;
        return 1;
    }
    if (i < 6) {
        static const char original[8] = {'o', 'r', 'i', 'g', 'i', 'n', 'a', 'l'};
        int part = i - 3, same = n == 8;
        for (int k = 0; same && k < 8; k++)
            same = v[k] == original[k];
        r->set[part] = !same;
        r->color[part].r = r->color[part].g = r->color[part].b = 0;
        if (same)
            return 1;
        int64_t c = n == 12 ? tp_hex(v, 12) : -1;
        if (c < 0)
            return 0;
        r->color[part].r = (uint16_t)(c >> 32);
        r->color[part].g = (uint16_t)(c >> 16);
        r->color[part].b = (uint16_t)c;
        return 1;
    }
    int s = 0;
    if (n < 1 || n > 3)
        return 0;
    for (int k = 0; k < n; k++) {
        if (v[k] < '0' || v[k] > '9')
            return 0;
        s = s * 10 + (v[k] - '0');
    }
    r->strength = s;
    return s <= 100;
}

/* The n bytes of a file into r: 1, or 0 if it is not a shared theme. */
static inline int tp_parse(const char *p, long n, TpRecipe *r)
{
    static const char first[] = TP_FIRST_LINE;
    unsigned seen = 0;
    long at = 0;
    if (n < (long)sizeof first - 1 || n > kTpMax)
        return 0;
    for (int line = 0; at < n; line++) {
        long end = at;
        while (end < n && p[end] != '\r' && p[end] != '\n')
            end++;
        const char *s = p + at;
        int len = (int)(end - at);
        at = end;
        if (at < n && p[at] == '\r')
            at++;
        if (at < n && p[at] == '\n' && (at == end || p[at - 1] == '\r'))
            at++;
        if (line == 0) {
            if (len != (int)sizeof first - 1)
                return 0;
            for (int k = 0; k < len; k++)
                if (s[k] != first[k])
                    return 0;
            continue;
        }
        int eq = 0;
        while (eq < len && s[eq] != '=')
            eq++;
        if (eq == len)
            return 0;
        int key = -1;
        for (int i = 0; i < 7 && key < 0; i++) {
            const char *k = tp_key(i);
            int j = 0;
            while (j < eq && k[j] && k[j] == s[j])
                j++;
            if (j == eq && !k[j])
                key = i;
        }
        if (key < 0 || (seen & (1u << key)) || !tp_value(r, key, s + eq + 1, len - eq - 1))
            return 0;
        seen |= 1u << key;
    }
    return seen == 0x7Fu;
}

static inline void tp_put(char *out, int *n, const char *s, int len)
{
    for (int i = 0; i < len && *n < kTpMax; i++)
        out[(*n)++] = s[i];
}

static inline void tp_puts(char *out, int *n, const char *s)
{
    while (*s)
        tp_put(out, n, s++, 1);
}

static inline void tp_put_hex(char *out, int *n, uint32_t v, int digits)
{
    for (int i = digits - 1; i >= 0; i--)
        tp_put(out, n, &"0123456789ABCDEF"[(v >> (4 * i)) & 15u], 1);
}

/* The file of r into out (kTpMax bytes): its length, or -1 if r holds what a file may not. */
static inline int tp_write(const TpRecipe *r, char *out)
{
    int n = 0;
    if (!tp_name_ok(r->name, r->name_len) || !tp_name_ok(r->base, r->base_len) || r->strength < 0 ||
        r->strength > 100)
        return -1;
    tp_puts(out, &n, TP_FIRST_LINE "\rname=");
    tp_put(out, &n, r->name, r->name_len);
    tp_puts(out, &n, "\rbase=");
    tp_put(out, &n, r->base, r->base_len);
    tp_puts(out, &n, "\rbasesum=");
    tp_put_hex(out, &n, r->basesum, 8);
    for (int part = 0; part < kTpParts; part++) {
        tp_puts(out, &n, "\r");
        tp_puts(out, &n, tp_key(3 + part));
        tp_puts(out, &n, "=");
        if (r->set[part]) {
            tp_put_hex(out, &n, r->color[part].r, 4);
            tp_put_hex(out, &n, r->color[part].g, 4);
            tp_put_hex(out, &n, r->color[part].b, 4);
        } else {
            tp_puts(out, &n, "original");
        }
    }
    tp_puts(out, &n, "\rstrength=");
    char digits[3];
    int count = 0, s = r->strength;
    do {
        digits[count++] = (char)('0' + s % 10);
        s /= 10;
    } while (s);
    while (count--)
        tp_put(out, &n, &digits[count], 1);
    tp_puts(out, &n, "\r");
    return n;
}

/* What tr_recolor is to do for r. */
static inline TrScheme tp_scheme(const TpRecipe *r)
{
    static const int part[kTpParts] = {kTrWindows, kTrHighlights, kTrText};
    TrScheme s;
    s.parts = 0;
    for (int i = 0; i < kTpParts; i++)
        if (r->set[i])
            s.parts |= part[i];
    s.strength = r->strength;
    s.windows = r->color[0];
    s.highlights = r->color[1];
    s.text = r->color[2];
    return s;
}

#endif /* COPLAND_THEME_RECIPE_H */
