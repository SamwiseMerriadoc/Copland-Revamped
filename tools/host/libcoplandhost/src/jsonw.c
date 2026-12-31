/* jsonw.c — libcoplandhost: see include/coplandhost/jsonw.h. */
#include <coplandhost/jsonw.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 0x80..0xFF of Mac OS Roman, as Python's mac_roman codec maps them. */
static const uint16_t MACROMAN[128] = {
    0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1,
    0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5, 0x00E7, 0x00E9, 0x00E8,
    0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3,
    0x00F2, 0x00F4, 0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC,
    0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6, 0x00DF,
    0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8,
    0x221E, 0x00B1, 0x2264, 0x2265, 0x00A5, 0x00B5, 0x2202, 0x2211,
    0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8,
    0x00BF, 0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB,
    0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5, 0x0152, 0x0153,
    0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA,
    0x00FF, 0x0178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02,
    0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1,
    0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4,
    0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9, 0x0131, 0x02C6, 0x02DC,
    0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7,
};

static void put(ch_jsonw *w, const char *s)
{
    ch_buf_put(w->out, s, strlen(s));
}

static void newline(ch_jsonw *w)
{
    int i;
    put(w, "\n");
    for (i = 0; i < w->depth; i++)
        put(w, "  ");
}

/* Before a value or a key: the comma and the indentation. */
static void item(ch_jsonw *w)
{
    if (w->after_key) {
        w->after_key = 0;
        return;
    }
    if (w->depth == 0)
        return;
    if (w->count[w->depth]++ != 0)
        put(w, ",");
    newline(w);
}

void ch_jw_init(ch_jsonw *w, ch_buf *out)
{
    memset(w, 0, sizeof *w);
    w->out = out;
}

static void open_container(ch_jsonw *w, const char *bracket)
{
    item(w);
    put(w, bracket);
    if (w->depth + 1 >= CH_JW_DEPTH)
        ch_die("JSON nesting is deeper than %d", CH_JW_DEPTH);
    w->count[++w->depth] = 0;
}

static void close_container(ch_jsonw *w, const char *bracket)
{
    size_t had = w->count[w->depth--];
    if (had)
        newline(w);
    put(w, bracket);
}

void ch_jw_obj(ch_jsonw *w) { open_container(w, "{"); }
void ch_jw_end_obj(ch_jsonw *w) { close_container(w, "}"); }
void ch_jw_arr(ch_jsonw *w) { open_container(w, "["); }
void ch_jw_end_arr(ch_jsonw *w) { close_container(w, "]"); }

static void unit(ch_jsonw *w, unsigned u)
{
    char t[8];
    snprintf(t, sizeof t, "\\u%04x", u & 0xFFFFu);
    put(w, t);
}

/* One code point, as json.dumps with ensure_ascii. */
static void code_point(ch_jsonw *w, unsigned long cp)
{
    switch (cp) {
    case '"': put(w, "\\\""); return;
    case '\\': put(w, "\\\\"); return;
    case '\n': put(w, "\\n"); return;
    case '\r': put(w, "\\r"); return;
    case '\t': put(w, "\\t"); return;
    case '\b': put(w, "\\b"); return;
    case '\f': put(w, "\\f"); return;
    default: break;
    }
    if (cp >= 0x20 && cp <= 0x7E) { /* DEL is escaped too */
        ch_buf_u8(w->out, (uint8_t)cp);
    } else if (cp < 0x10000UL) {
        unit(w, (unsigned)cp);
    } else {
        cp -= 0x10000UL;
        unit(w, (unsigned)(0xD800UL + (cp >> 10)));
        unit(w, (unsigned)(0xDC00UL + (cp & 0x3FFUL)));
    }
}

static void utf8_body(ch_jsonw *w, const unsigned char *s, size_t n)
{
    size_t i = 0;
    put(w, "\"");
    while (i < n) {
        unsigned long cp = s[i], min = 0;
        size_t more = 0, k;
        if (cp >= 0xC2 && cp <= 0xDF) {
            more = 1;
            cp &= 0x1F;
            min = 0x80;
        } else if (cp >= 0xE0 && cp <= 0xEF) {
            more = 2;
            cp &= 0x0F;
            min = 0x800;
        } else if (cp >= 0xF0 && cp <= 0xF4) {
            more = 3;
            cp &= 0x07;
            min = 0x10000UL;
        }
        for (k = 1; k <= more && i + k < n && (s[i + k] & 0xC0) == 0x80; k++)
            cp = (cp << 6) | (s[i + k] & 0x3F);
        if (s[i] >= 0x80 && (more == 0 || k != more + 1 || cp < min || cp > 0x10FFFFUL)) {
            unit(w, 0xDC00u + s[i]); /* surrogateescape */
            i++;
            continue;
        }
        code_point(w, cp);
        i += more + 1;
    }
    put(w, "\"");
}

void ch_jw_key(ch_jsonw *w, const char *utf8)
{
    item(w);
    utf8_body(w, (const unsigned char *)utf8, strlen(utf8));
    put(w, ": ");
    w->after_key = 1;
}

void ch_jw_str(ch_jsonw *w, const char *utf8)
{
    if (!utf8) {
        ch_jw_null(w);
        return;
    }
    item(w);
    utf8_body(w, (const unsigned char *)utf8, strlen(utf8));
}

void ch_jw_latin1(ch_jsonw *w, const void *s, size_t n)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t i;
    item(w);
    put(w, "\"");
    for (i = 0; i < n; i++)
        code_point(w, p[i]);
    put(w, "\"");
}

void ch_jw_macroman(ch_jsonw *w, const void *s, size_t n)
{
    const unsigned char *p = (const unsigned char *)s;
    size_t i;
    item(w);
    put(w, "\"");
    for (i = 0; i < n; i++)
        code_point(w, p[i] < 0x80 ? (unsigned long)p[i] : (unsigned long)MACROMAN[p[i] - 0x80]);
    put(w, "\"");
}

int ch_utf8_to_macroman(const char *utf8, ch_buf *out)
{
    const unsigned char *p = (const unsigned char *)utf8;
    while (*p) {
        unsigned long c = *p++;
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0, i;
        if (c >= 0x80 && !more)
            return -1;
        if (more)
            c &= 0x3FUL >> more;
        for (i = 0; i < more; i++) {
            if ((*p & 0xC0) != 0x80)
                return -1;
            c = c << 6 | (*p++ & 0x3F);
        }
        if (c >= 0x80) {
            for (i = 0; i < 128 && MACROMAN[i] != c; i++) {
            }
            if (i == 128)
                return -1;
            c = 0x80 + (unsigned long)i;
        }
        ch_buf_u8(out, (uint8_t)c);
    }
    return 0;
}

void ch_jw_int(ch_jsonw *w, long long v)
{
    char t[32];
    item(w);
    snprintf(t, sizeof t, "%lld", v);
    put(w, t);
}

void ch_jw_double(ch_jsonw *w, double v)
{
    char t[400];
    int d;
    if (v != v || v - v != 0) { /* NaN or infinity: JSON has no such number */
        ch_jw_null(w);
        return;
    }
    item(w);
    /* the shortest decimals that read back as the same number, at least one */
    for (d = 1; d < 17; d++) {
        snprintf(t, sizeof t, "%.*f", d, v);
        if (strtod(t, NULL) == v)
            break;
    }
    if (d == 17)
        snprintf(t, sizeof t, "%.17g", v);
    put(w, t);
}

void ch_jw_bool(ch_jsonw *w, int v)
{
    item(w);
    put(w, v ? "true" : "false");
}

void ch_jw_null(ch_jsonw *w)
{
    item(w);
    put(w, "null");
}

void ch_jw_value(ch_jsonw *w, const cj_value *v)
{
    size_t i;
    if (!v) {
        ch_jw_null(w);
        return;
    }
    switch (v->type) {
    case CJ_NULL: ch_jw_null(w); break;
    case CJ_FALSE: ch_jw_bool(w, 0); break;
    case CJ_TRUE: ch_jw_bool(w, 1); break;
    case CJ_NUMBER:
        if (v->is_integer)
            ch_jw_int(w, (long long)v->number);
        else
            ch_jw_double(w, v->number);
        break;
    case CJ_STRING: ch_jw_str(w, v->string); break;
    case CJ_ARRAY:
        ch_jw_arr(w);
        for (i = 0; i < v->count; i++)
            ch_jw_value(w, &v->items[i]);
        ch_jw_end_arr(w);
        break;
    case CJ_OBJECT:
        ch_jw_obj(w);
        for (i = 0; i < v->count; i++) {
            ch_jw_key(w, v->keys[i]);
            ch_jw_value(w, &v->items[i]);
        }
        ch_jw_end_obj(w);
        break;
    }
}
