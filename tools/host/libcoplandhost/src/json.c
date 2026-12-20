/* json.c — libcoplandhost strict JSON reader (ADR-0009).
 *
 * Port note (code review RV-09; checked by Claude 2026-12-19): numbers with a leading zero ("015",
 * "-01", "[015]") are rejected, as Python's json rejects them. One accepted divergence remains: a lone
 * surrogate escape (\uD800-\uDFFF without its pair) is accepted, as Python accepts it, but is stored as
 * its raw 3-byte encoding (not valid UTF-8) where Python keeps a lone code point. Manifests are
 * project-written and never contain one. */
#include "coplandhost/json.h"
#include "coplandhost/buf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *s;
    size_t n, i;
    char *err;
    size_t errlen;
    int failed;
} parser;

static void fail(parser *p, const char *what)
{
    if (!p->failed) {
        snprintf(p->err, p->errlen, "JSON error at byte %lu: %s", (unsigned long)p->i, what);
        p->failed = 1;
    }
}

static void ws(parser *p)
{
    while (p->i < p->n && (p->s[p->i] == ' ' || p->s[p->i] == '\t' || p->s[p->i] == '\n' || p->s[p->i] == '\r'))
        p->i++;
}

static int lit(parser *p, const char *word)
{
    size_t k = strlen(word);
    if (p->n - p->i >= k && memcmp(p->s + p->i, word, k) == 0) {
        p->i += k;
        return 1;
    }
    return 0;
}

static int hex4(parser *p, unsigned *out)
{
    unsigned v = 0;
    for (int k = 0; k < 4; k++) {
        if (p->i >= p->n)
            return 0;
        char c = p->s[p->i++];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *out = v;
    return 1;
}

static void put_utf8(ch_buf *b, unsigned cp)
{
    if (cp < 0x80) {
        ch_buf_u8(b, (uint8_t)cp);
    } else if (cp < 0x800) {
        ch_buf_u8(b, (uint8_t)(0xC0 | (cp >> 6)));
        ch_buf_u8(b, (uint8_t)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        ch_buf_u8(b, (uint8_t)(0xE0 | (cp >> 12)));
        ch_buf_u8(b, (uint8_t)(0x80 | ((cp >> 6) & 0x3F)));
        ch_buf_u8(b, (uint8_t)(0x80 | (cp & 0x3F)));
    } else {
        ch_buf_u8(b, (uint8_t)(0xF0 | (cp >> 18)));
        ch_buf_u8(b, (uint8_t)(0x80 | ((cp >> 12) & 0x3F)));
        ch_buf_u8(b, (uint8_t)(0x80 | ((cp >> 6) & 0x3F)));
        ch_buf_u8(b, (uint8_t)(0x80 | (cp & 0x3F)));
    }
}

static char *str(parser *p)
{
    ch_buf b;
    ch_buf_init(&b);
    p->i++; /* opening quote */
    for (;;) {
        if (p->i >= p->n) {
            fail(p, "unterminated string");
            break;
        }
        unsigned char c = (unsigned char)p->s[p->i++];
        if (c == '"')
            break;
        if (c < 0x20) {
            fail(p, "control character in string");
            break;
        }
        if (c != '\\') {
            ch_buf_u8(&b, c);
            continue;
        }
        if (p->i >= p->n) {
            fail(p, "bad escape");
            break;
        }
        char e = p->s[p->i++];
        switch (e) {
        case '"': ch_buf_u8(&b, '"'); break;
        case '\\': ch_buf_u8(&b, '\\'); break;
        case '/': ch_buf_u8(&b, '/'); break;
        case 'b': ch_buf_u8(&b, '\b'); break;
        case 'f': ch_buf_u8(&b, '\f'); break;
        case 'n': ch_buf_u8(&b, '\n'); break;
        case 'r': ch_buf_u8(&b, '\r'); break;
        case 't': ch_buf_u8(&b, '\t'); break;
        case 'u': {
            unsigned cp;
            if (!hex4(p, &cp)) {
                fail(p, "bad \\u escape");
                break;
            }
            if (cp >= 0xD800 && cp < 0xDC00 && p->n - p->i >= 6 && p->s[p->i] == '\\' && p->s[p->i + 1] == 'u') {
                unsigned lo;
                size_t save = p->i;
                p->i += 2;
                if (hex4(p, &lo) && lo >= 0xDC00 && lo < 0xE000)
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                else
                    p->i = save;
            }
            put_utf8(&b, cp);
            break;
        }
        default: fail(p, "bad escape"); break;
        }
        if (p->failed)
            break;
    }
    ch_buf_u8(&b, 0);
    return (char *)b.p;
}

static void value(parser *p, cj_value *v, int depth);

static void number(parser *p, cj_value *v)
{
    size_t st = p->i;
    int integer = 1;
    if (p->s[p->i] == '-')
        p->i++;
    if (p->i >= p->n || p->s[p->i] < '0' || p->s[p->i] > '9') {
        fail(p, "bad number");
        return;
    }
    if (p->s[p->i] == '0') {
        p->i++;
    } else {
        while (p->i < p->n && p->s[p->i] >= '0' && p->s[p->i] <= '9')
            p->i++;
    }
    if (p->i < p->n && p->s[p->i] == '.') {
        integer = 0;
        p->i++;
        if (p->i >= p->n || p->s[p->i] < '0' || p->s[p->i] > '9') {
            fail(p, "bad number");
            return;
        }
        while (p->i < p->n && p->s[p->i] >= '0' && p->s[p->i] <= '9')
            p->i++;
    }
    if (p->i < p->n && (p->s[p->i] == 'e' || p->s[p->i] == 'E')) {
        integer = 0;
        p->i++;
        if (p->i < p->n && (p->s[p->i] == '+' || p->s[p->i] == '-'))
            p->i++;
        if (p->i >= p->n || p->s[p->i] < '0' || p->s[p->i] > '9') {
            fail(p, "bad number");
            return;
        }
        while (p->i < p->n && p->s[p->i] >= '0' && p->s[p->i] <= '9')
            p->i++;
    }
    char tmp[64];
    size_t k = p->i - st;
    if (k >= sizeof tmp) {
        fail(p, "number too long");
        return;
    }
    memcpy(tmp, p->s + st, k);
    tmp[k] = '\0';
    v->type = CJ_NUMBER;
    v->number = strtod(tmp, NULL);
    v->is_integer = integer;
}

static void container(parser *p, cj_value *v, int depth, int is_obj)
{
    char close = is_obj ? '}' : ']';
    v->type = is_obj ? CJ_OBJECT : CJ_ARRAY;
    size_t cap = 0;
    p->i++;
    ws(p);
    if (p->i < p->n && p->s[p->i] == close) {
        p->i++;
        return;
    }
    for (;;) {
        if (v->count == cap) {
            cap = cap ? cap * 2 : 8;
            v->items = (cj_value *)ch_xrealloc(v->items, cap * sizeof *v->items);
            if (is_obj)
                v->keys = (char **)ch_xrealloc(v->keys, cap * sizeof *v->keys);
        }
        cj_value *item = &v->items[v->count];
        memset(item, 0, sizeof *item);
        if (is_obj) {
            ws(p);
            if (p->i >= p->n || p->s[p->i] != '"') {
                fail(p, "expected object key");
                return;
            }
            v->keys[v->count] = str(p);
            v->count++;
            if (p->failed)
                return;
            ws(p);
            if (p->i >= p->n || p->s[p->i] != ':') {
                fail(p, "expected ':'");
                return;
            }
            p->i++;
        } else {
            v->count++;
        }
        value(p, item, depth + 1);
        if (p->failed)
            return;
        ws(p);
        if (p->i < p->n && p->s[p->i] == ',') {
            p->i++;
            continue;
        }
        if (p->i < p->n && p->s[p->i] == close) {
            p->i++;
            return;
        }
        fail(p, is_obj ? "expected ',' or '}'" : "expected ',' or ']'");
        return;
    }
}

static void value(parser *p, cj_value *v, int depth)
{
    memset(v, 0, sizeof *v);
    if (depth > 64) {
        fail(p, "nesting too deep");
        return;
    }
    ws(p);
    if (p->i >= p->n) {
        fail(p, "unexpected end of input");
        return;
    }
    char c = p->s[p->i];
    if (c == '{')
        container(p, v, depth, 1);
    else if (c == '[')
        container(p, v, depth, 0);
    else if (c == '"') {
        v->type = CJ_STRING;
        v->string = str(p);
    } else if (lit(p, "true"))
        v->type = CJ_TRUE;
    else if (lit(p, "false"))
        v->type = CJ_FALSE;
    else if (lit(p, "null"))
        v->type = CJ_NULL;
    else if (c == '-' || (c >= '0' && c <= '9'))
        number(p, v);
    else
        fail(p, "unexpected character");
}

static void release(cj_value *v)
{
    free(v->string);
    for (size_t k = 0; k < v->count; k++) {
        release(&v->items[k]);
        if (v->keys)
            free(v->keys[k]);
    }
    free(v->items);
    free(v->keys);
}

cj_value *cj_parse(const char *text, size_t len, char *err, size_t errlen)
{
    parser p = {text, len, 0, err, errlen, 0};
    cj_value *v = (cj_value *)ch_xmalloc(sizeof *v);
    if (len >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF)
        p.i = 3; /* UTF-8 BOM (Python's read_text(encoding="utf-8") keeps it and json rejects it; accept) */
    value(&p, v, 0);
    ws(&p);
    if (!p.failed && p.i != p.n)
        fail(&p, "extra data after the value");
    if (p.failed) {
        release(v);
        free(v);
        return NULL;
    }
    return v;
}

void cj_free(cj_value *v)
{
    if (v) {
        release(v);
        free(v);
    }
}

const cj_value *cj_get(const cj_value *obj, const char *key)
{
    if (!obj || obj->type != CJ_OBJECT)
        return NULL;
    for (size_t k = obj->count; k-- > 0;)
        if (strcmp(obj->keys[k], key) == 0)
            return &obj->items[k];
    return NULL;
}

const char *cj_str(const cj_value *v) { return v && v->type == CJ_STRING ? v->string : NULL; }
