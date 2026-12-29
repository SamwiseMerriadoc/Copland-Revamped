/* ---------------------------------------------------------------------------------------------------
 * viewer_text.h: what "Viewer" does with a text before it is drawn: which encoding it is in, its
 * conversion to Mac Roman with Mac line ends (in place, in memory only), and where the lines break.
 * Plain C, host-tested (tests/unit/test_viewer_host.c). Every byte of the input is untrusted.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_VIEWER_TEXT_H
#define COPLAND_VIEWER_TEXT_H

#include <stddef.h>
#include <stdint.h>

enum { kVwMacRoman = 0, kVwUtf8 = 1, kVwCp1252 = 2, kVwUtf16LE = 3, kVwUtf16BE = 4 };

/* Unicode of the Mac Roman bytes 0x80..0xFF (0xDB is the currency sign, as before Mac OS 8.5). */
static const uint16_t kVwMacHigh[128] = {
    0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1, 0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5,
    0x00E7, 0x00E9, 0x00E8, 0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3, 0x00F2, 0x00F4,
    0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC, 0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6,
    0x00DF, 0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8, 0x221E, 0x00B1, 0x2264, 0x2265,
    0x00A5, 0x00B5, 0x2202, 0x2211, 0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8, 0x00BF,
    0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB, 0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5,
    0x0152, 0x0153, 0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA, 0x00FF, 0x0178, 0x2044,
    0x00A4, 0x2039, 0x203A, 0xFB01, 0xFB02, 0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1,
    0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4, 0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9,
    0x0131, 0x02C6, 0x02DC, 0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7};

/* Unicode of the Windows-1252 bytes 0x80..0x9F; 0 = no character. */
static const uint16_t kVw1252[32] = {0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
                                     0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017D, 0,
                                     0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
                                     0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

/* The Mac Roman byte for a character: itself, a plain look-alike, or '?'. */
static inline uint8_t vw_mac_of(uint32_t u)
{
    static const uint16_t kLike[][2] = {
        {0x20AC, 'E'}, {0x0160, 'S'}, {0x0161, 's'}, {0x017D, 'Z'}, {0x017E, 'z'}, {0x00D0, 'D'},
        {0x00F0, 'd'}, {0x00DD, 'Y'}, {0x00FD, 'y'}, {0x00DE, 'T'}, {0x00FE, 't'}, {0x0141, 'L'},
        {0x0142, 'l'}, {0x0107, 'c'}, {0x010D, 'c'}, {0x015B, 's'}, {0x017A, 'z'}, {0x017C, 'z'},
        {0x0105, 'a'}, {0x0119, 'e'}, {0x0144, 'n'}, {0x2010, '-'}, {0x2011, '-'}, {0x2012, '-'},
        {0x2015, '-'}, {0x2212, '-'}, {0x00AD, '-'}, {0x00D7, 'x'}, {0x00A6, '|'}, {0x2002, ' '},
        {0x2003, ' '}, {0x2009, ' '}, {0x200A, ' '}, {0x3000, ' '}, {0x2032, '\''}, {0x2033, '"'}};
    size_t i;
    if (u < 0x80u)
        return (uint8_t)u;
    for (i = 0; i < 128; i++)
        if (kVwMacHigh[i] == u)
            return (uint8_t)(0x80u + i);
    for (i = 0; i < sizeof kLike / sizeof kLike[0]; i++)
        if (kLike[i][0] == u)
            return (uint8_t)kLike[i][1];
    return (uint8_t)'?';
}

/* The character at s (n bytes left): its length, or 0 if it is not valid UTF-8 or (with *partial set) only
 * cut off by the end. */
static inline size_t vw_utf8_at(const uint8_t *s, size_t n, uint32_t *u, int *partial)
{
    static const uint32_t kLow[5] = {0, 0, 0x80u, 0x800u, 0x10000u};
    uint32_t c = s[0], v;
    size_t len, i;

    *partial = 0;
    if (c < 0x80u) {
        *u = c;
        return 1;
    }
    if (c >= 0xC2u && c <= 0xDFu)
        len = 2, v = c & 0x1Fu;
    else if (c >= 0xE0u && c <= 0xEFu)
        len = 3, v = c & 0x0Fu;
    else if (c >= 0xF0u && c <= 0xF4u)
        len = 4, v = c & 0x07u;
    else
        return 0;
    for (i = 1; i < len; i++) {
        if (i >= n) {
            *partial = 1;
            return 0;
        }
        if ((s[i] & 0xC0u) != 0x80u)
            return 0;
        v = (v << 6) | (s[i] & 0x3Fu);
    }
    if (v < kLow[len] || v > 0x10FFFFu || (v >= 0xD800u && v <= 0xDFFFu))
        return 0;
    *u = v;
    return len;
}

/* cut: the text was cut off, so its last character may be incomplete. */
static inline int vw_detect(const uint8_t *s, size_t n, int cut)
{
    size_t i = 0;
    int high = 0, feeds = 0, bad = 0;

    if (n >= 3 && s[0] == 0xEFu && s[1] == 0xBBu && s[2] == 0xBFu)
        return kVwUtf8;
    if (n >= 2 && s[0] == 0xFFu && s[1] == 0xFEu)
        return kVwUtf16LE;
    if (n >= 2 && s[0] == 0xFEu && s[1] == 0xFFu)
        return kVwUtf16BE;
    while (i < n) {
        uint32_t u = 0;
        int partial = 0;
        size_t len = vw_utf8_at(s + i, n - i, &u, &partial);
        if (s[i] == '\n')
            feeds = 1;
        if (s[i] >= 0x80u)
            high = 1;
        if (!len) {
            if (partial && cut)
                break;
            bad = 1;
            len = 1;
        }
        i += len;
    }
    if (high && !bad)
        return kVwUtf8;
    return feeds ? kVwCp1252 : kVwMacRoman;
}

/* To Mac Roman with CR line ends, in place (the result is never longer). Control characters other than tab and
 * line ends become spaces. Returns the new length. */
static inline size_t vw_convert(uint8_t *buf, size_t n, int enc)
{
    size_t in = 0, out = 0;
    int after_cr = 0;

    if (enc == kVwUtf8 && n >= 3 && buf[0] == 0xEFu && buf[1] == 0xBBu && buf[2] == 0xBFu)
        in = 3;
    if ((enc == kVwUtf16LE || enc == kVwUtf16BE) && n >= 2)
        in = 2;
    while (in < n) {
        uint32_t u;
        uint8_t c;
        if (enc == kVwUtf16LE || enc == kVwUtf16BE) {
            int little = enc == kVwUtf16LE;
            if (n - in < 2)
                break;
            u = little ? (uint32_t)(buf[in] | (buf[in + 1] << 8)) : (uint32_t)((buf[in] << 8) | buf[in + 1]);
            in += 2;
            if (u >= 0xD800u && u <= 0xDFFFu) { /* a surrogate pair is one character, not in Mac Roman */
                if (u < 0xDC00u && n - in >= 2)
                    in += 2;
                u = 0xFFFDu;
            }
        } else if (enc == kVwUtf8) {
            int partial = 0;
            size_t len;
            u = 0;
            len = vw_utf8_at(buf + in, n - in, &u, &partial);
            if (!len) {
                if (partial)
                    break;
                len = 1;
                u = 0xFFFDu;
            }
            in += len;
        } else {
            u = buf[in++];
            if (enc == kVwCp1252 && u >= 0x80u && u < 0xA0u)
                u = kVw1252[u - 0x80u] ? kVw1252[u - 0x80u] : 0xFFFDu;
            else if (enc == kVwMacRoman && u >= 0x80u)
                u = kVwMacHigh[u - 0x80u];
        }
        if (u == '\n' && after_cr) {
            after_cr = 0;
            continue;
        }
        after_cr = u == '\r';
        if (u == '\n' || u == '\r' || u == 0x2028u || u == 0x2029u)
            c = '\r';
        else if (u == '\t')
            c = '\t';
        else if (u < 0x20u || u == 0x7Fu)
            c = ' ';
        else
            c = vw_mac_of(u);
        buf[out++] = c;
    }
    return out;
}

/* Where x is after the character c. widths: the font's, per Mac Roman byte; tab: the distance of the stops. */
static inline int vw_advance(int x, uint8_t c, const uint8_t widths[256], int tab)
{
    if (c == '\t')
        return tab > 0 ? x + tab - x % tab : x;
    return x + widths[c];
}

/* The start of the line after the one that begins at `at` (< len), wrapped to `width` pixels: after its CR, else
 * after the last space or tab that fits (further spaces go along), else where the word no longer fits; always
 * at least one character. */
static inline size_t vw_next_line(const uint8_t *text, size_t len, size_t at, const uint8_t widths[256], int width,
                                  int tab)
{
    size_t i = at, brk = 0;
    int x = 0;

    while (i < len) {
        uint8_t c = text[i];
        if (c == '\r')
            return i + 1;
        x = vw_advance(x, c, widths, tab);
        if (x > width && i > at) {
            if (c == ' ') {
                while (i < len && text[i] == ' ')
                    i++;
                return i < len && text[i] == '\r' ? i + 1 : i;
            }
            return brk ? brk : i;
        }
        i++;
        if (c == ' ' || c == '\t')
            brk = i;
    }
    return len;
}

/* The starts of up to max lines into starts (NULL: only counted). Returns their number; *more is 1 if the text
 * goes on after them. */
static inline size_t vw_layout(const uint8_t *text, size_t len, const uint8_t widths[256], int width, int tab,
                               uint32_t *starts, size_t max, int *more)
{
    size_t at = 0, n = 0;

    while (at < len && n < max) {
        if (starts)
            starts[n] = (uint32_t)at;
        n++;
        at = vw_next_line(text, len, at, widths, width, tab);
    }
    if (more)
        *more = at < len;
    return n;
}

#endif /* COPLAND_VIEWER_TEXT_H */
