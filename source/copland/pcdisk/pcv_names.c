/* pcv_names.c: source names to Mac Roman, code pages, dates, type and creator. */
#include "hfs_name_order.h"
#include "pcv_charsets.h"
#include "pcv_internal.h"
#include "pcv_types.h"

enum { PCV_EXT_MAX = 8 }; /* the longest extension, with its dot, that shortening keeps */

uint16_t pcv_from_code_page(uint32_t code_page, uint8_t c)
{
    if (c < 0x80)
        return c;
    return code_page == 1252u ? pcv_cp1252_high[c - 0x80] : pcv_cp437_high[c - 0x80];
}

/* The Mac Roman byte of a Unicode unit, or 0. */
static uint8_t to_mac(uint32_t u)
{
    uint32_t i;

    if (u < 0x80u)
        return (uint8_t)u;
    for (i = 0; i < 128u; i++)
        if (pcv_macroman_high[i] == u)
            return (uint8_t)(0x80u + i);
    return 0;
}

static uint8_t compose(uint32_t base, uint32_t mark)
{
    uint32_t i;

    for (i = 0; i < sizeof pcv_compose / sizeof pcv_compose[0]; i++)
        if (pcv_compose[i][0] == base && pcv_compose[i][1] == mark)
            return (uint8_t)pcv_compose[i][2];
    return 0;
}

/* Where the extension of a name begins (the dot), or len when there is none worth keeping. */
static uint32_t ext_at(const uint8_t *name, uint32_t len)
{
    uint32_t i;

    for (i = len; i > 1u && len - i < PCV_EXT_MAX; i--)
        if (name[i - 1u] == '.')
            return len - (i - 1u) >= 2u && len - (i - 1u) <= PCV_EXT_MAX ? i - 1u : len;
    return len;
}

/* name (len bytes) with suffix and the number n in hex put before its extension, at most max bytes. */
uint32_t pcv_suffix_name(const uint8_t *name, uint32_t len, const char *suffix, uint32_t n, uint8_t *out, uint32_t max)
{
    uint8_t tail[16];
    uint32_t t = 0, i, dot = ext_at(name, len), ext = len - dot, base = dot, digits = 1;

    while (suffix[t] != '\0') {
        tail[t] = (uint8_t)suffix[t];
        t++;
    }
    while (digits < 8u && (n >> (4u * digits)) != 0u)
        digits++;
    for (i = 0; i < digits; i++)
        tail[t++] = (uint8_t)"0123456789ABCDEF"[(n >> (4u * (digits - 1u - i))) & 15u];
    if (base + t + ext > max)
        base = max - t - ext;
    for (i = 0; i < base; i++)
        out[i] = name[i];
    for (i = 0; i < t; i++)
        out[base + i] = tail[i];
    for (i = 0; i < ext; i++)
        out[base + t + i] = name[dot + i];
    return base + t + ext;
}

int pcv_is_word(const uint16_t *s, uint32_t n, const char *a)
{
    uint32_t i;

    for (i = 0; i < n; i++) {
        uint32_t u = s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32u : s[i];
        if (a[i] == '\0' || u != (uint8_t)a[i])
            return 0;
    }
    return a[n] == '\0';
}

/*
 * A source name (UTF-16) as a Mac name of 1..max bytes (max <= 31). ':' separates folders on the Mac and
 * becomes '-'; control characters become '_'. A name that had to lose something (a character Mac Roman does
 * not have, or length) gets '#' and four hex digits made from the whole source name, so that it stays the
 * same from mount to mount.
 */
uint32_t pcv_mac_name(const uint16_t *src, uint32_t n, uint8_t *out, uint32_t max)
{
    uint8_t full[PCV_NAME16];
    uint32_t i, len = 0, hash = 2166136261u;
    int lossy = 0;

    if (n > PCV_NAME16)
        n = PCV_NAME16;
    for (i = 0; i < n; i++) {
        hash = (hash ^ (uint32_t)(src[i] >> 8)) * 16777619u;
        hash = (hash ^ (uint32_t)(src[i] & 0xFF)) * 16777619u;
    }
    for (i = 0; i < n; i++) {
        uint32_t u = src[i];
        uint8_t c = 0;

        if (i + 1u < n && src[i + 1u] >= 0x300u && src[i + 1u] < 0x370u) {
            c = compose(u, src[i + 1u]);
            if (c != 0)
                i++;
        }
        if (c == 0) {
            if (u == ':')
                c = '-';
            else if (u < 0x20u || u == 0x7Fu)
                c = '_';
            else
                c = to_mac(u);
        }
        if (c == 0) {
            c = '_';
            lossy = 1;
            if (u >= 0xD800u && u < 0xDC00u && i + 1u < n && src[i + 1u] >= 0xDC00u && src[i + 1u] < 0xE000u)
                i++; /* one character, one '_' */
        }
        full[len++] = c;
    }
    if (len == 0u)
        full[len++] = '_';
    if (lossy || len > max)
        return pcv_suffix_name(full, len, "#", (hash ^ (hash >> 16)) & 0xFFFFu, out, max);
    for (i = 0; i < len; i++)
        out[i] = full[i];
    return len;
}

/* Seconds since 1904-01-01, local time; before 1904 is 0, after 2040-02-06 06:28:15 is the largest number. */
uint32_t pcv_mac_date(uint32_t y, uint32_t mo, uint32_t d, uint32_t h, uint32_t mi, uint32_t s)
{
    static const uint16_t before[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    static const uint8_t length[12] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    uint32_t days, secs, year;

    if (mo < 1u || mo > 12u || d < 1u || d > 31u || h > 23u || mi > 59u || s > 59u)
        return 0;
    if (y < 1904u || d > length[mo - 1u] || (mo == 2u && d == 29u && ((y % 4u) != 0u || y == 2100u)))
        return 0;
    if (y > 2040u)
        return 0xFFFFFFFFu;
    year = y - 1904u;
    days = year * 365u + (year + 3u) / 4u + before[mo - 1u] + d - 1u;
    if (mo > 2u && (y % 4u) == 0u && y != 2100u)
        days++;
    secs = h * 3600u + mi * 60u + s;
    if (days > 49710u || (days == 49710u && secs > 23295u))
        return 0xFFFFFFFFu;
    return days * 86400u + secs;
}

void pcv_type_creator(const uint8_t *name, uint32_t len, uint8_t *type4, uint8_t *creator4)
{
    uint32_t dot = ext_at(name, len), n = len - dot, r, i;

    for (i = 0; i < 4u; i++)
        type4[i] = creator4[i] = '?';
    if (n < 2u || n > 5u)
        return;
    for (r = 0; r < sizeof pcv_type_table / sizeof pcv_type_table[0]; r++) {
        const pcv_type_row *t = &pcv_type_table[r];
        for (i = 0; i < n - 1u; i++)
            if (t->ext[i] == '\0' || hfs_name_weight[(uint8_t)t->ext[i]] != hfs_name_weight[name[dot + 1u + i]])
                break;
        if (i == n - 1u && t->ext[i] == '\0') {
            for (i = 0; i < 4u; i++) {
                type4[i] = (uint8_t)t->type[i];
                creator4[i] = (uint8_t)t->creator[i];
            }
            return;
        }
    }
}
