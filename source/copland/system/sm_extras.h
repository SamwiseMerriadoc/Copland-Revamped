/* ---------------------------------------------------------------------------------------------------
 * sm_extras.h: the decisions behind the later parts of "Sounds & Monitors", without any Toolbox call: the
 * row of page buttons, the monitors' numbers, the start-up screen, gamma tables, the recording level.
 * Plain C99, shared with the host test (tests/unit/test_sm_extras_host.c).
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_SM_EXTRAS_H
#define COPLAND_SM_EXTRAS_H

#include <stdint.h>

#ifndef SX_FN
#define SX_FN static inline
#endif

enum { kSxTabFirst = 78, kSxTabStep = 48, kSxTabWidth = 36, kSxTabTop = 9, kSxTabBottom = 45 };
enum { kSxMeterSegments = 15, kSxMeterFull = 255, kSxPeakHold = 30 /* ticks: half a second */ };

/* The buttons, left to right. Page numbers: 0 Monitor, 1 Sound, 2 Alerts, 3 Arrange. With one monitor there
 * is no Arrange button and every button is where it always was. */
SX_FN int sx_tabs(int monitors)
{
    return monitors > 1 ? 4 : 3;
}

SX_FN int sx_tab_page(int slot, int monitors)
{
    if (monitors <= 1)
        return slot;
    return slot == 0 ? 0 : slot == 1 ? 3 : slot - 1;
}

SX_FN int sx_tab_hit(int h, int v, int monitors)
{
    int i;
    if (v < kSxTabTop || v >= kSxTabBottom)
        return -1;
    for (i = 0; i < sx_tabs(monitors); i++)
        if (h >= kSxTabFirst + kSxTabStep * i && h < kSxTabFirst + kSxTabStep * i + kSxTabWidth)
            return i;
    return -1;
}

/* Monitors are numbered by their display id, smallest first, so that a number stays with its monitor when the
 * menu bar moves. order[k] = which entry of ids has number k + 1. */
SX_FN void sx_number(const uint32_t *ids, int n, int *order)
{
    int i, j;
    for (i = 0; i < n; i++) {
        for (j = i; j > 0 && ids[order[j - 1]] > ids[i]; j--)
            order[j] = order[j - 1];
        order[j] = i;
    }
}

/* The start-up screen can be chosen only if every monitor's card says a different slot and resource. A key is
 * (slot << 8) | resource; 0 = unknown. */
SX_FN int sx_startup_possible(const uint16_t *key, int n)
{
    int i, j;
    for (i = 0; i < n; i++) {
        if (!(key[i] >> 8))
            return 0;
        for (j = 0; j < i; j++)
            if (key[i] == key[j])
                return 0;
    }
    return n > 1;
}

/* Which monitor the stored start-up key names, or -1. */
SX_FN int sx_startup_index(const uint16_t *key, int n, uint16_t stored)
{
    int i;
    for (i = 0; i < n; i++)
        if (key[i] == stored)
            return i;
    return -1;
}

/* The bytes of a gamma table: 12 of header (six words: version, type, formula size, channels, entries, bits
 * of an entry), the formula data, the entries. 0 if the header makes no sense. */
SX_FN int32_t sx_gamma_size(const uint8_t *t)
{
    int formula = (t[4] << 8) | t[5], channels = (t[6] << 8) | t[7], count = (t[8] << 8) | t[9];
    int width = (t[10] << 8) | t[11];
    if ((channels != 1 && channels != 3) || count < 1 || count > 1024 || width < 1 || width > 16 || formula > 256)
        return 0;
    return 12 + formula + channels * count * ((width + 7) / 8);
}

/* 1 if the `size` bytes at t hold a whole table: a header that makes sense and everything it names. */
SX_FN int sx_gamma_usable(const uint8_t *t, int32_t size)
{
    int32_t n;
    if (size < 12)
        return 0;
    n = sx_gamma_size(t);
    return n > 0 && n <= size;
}

/* 1 if two tables say the same (size: how much of b is there). */
SX_FN int sx_gamma_same(const uint8_t *a, const uint8_t *b, int32_t size)
{
    int32_t n = sx_gamma_size(a), i;
    if (!n || n > size || sx_gamma_size(b) != n)
        return 0;
    for (i = 0; i < n; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

SX_FN int sx_pstr_same(const uint8_t *a, const uint8_t *b)
{
    int i;
    for (i = 0; i <= a[0]; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

/* A recording level 0..255 -> lit segments of the meter; anything heard lights at least one. */
SX_FN int sx_meter(int level)
{
    int n;
    if (level <= 0)
        return 0;
    if (level > kSxMeterFull)
        level = kSxMeterFull;
    n = (level * kSxMeterSegments + kSxMeterFull / 2) / kSxMeterFull;
    return n < 1 ? 1 : n;
}

/* The meter a person reads: a higher reading shows at once; a lower one only after the peak has stood for
 * kSxPeakHold. reading < 0: there is none this time, which changes nothing. */
typedef struct {
    int lit;
    uint32_t at; /* when the shown level was last reached */
} SxPeak;

SX_FN int sx_peak(SxPeak *p, int reading, uint32_t now)
{
    if (reading >= 0 && (reading >= p->lit || now - p->at >= kSxPeakHold)) {
        p->lit = reading;
        p->at = now;
    }
    return p->lit;
}

/* Item `n` (from 1) of a string list (a count word, then Pascal strings) of `size` bytes: its offset, or -1. */
SX_FN int sx_list_item(const uint8_t *list, int32_t size, int n)
{
    int count, i;
    int32_t at = 2;
    if (size < 2)
        return -1;
    count = (list[0] << 8) | list[1];
    for (i = 1; i <= count && at < size && at + 1 + list[at] <= size; i++) {
        if (i == n)
            return (int)at;
        at += 1 + list[at];
    }
    return -1;
}

/* ---- a card maker's options: its dialog items below ours ---- */
typedef struct {
    int right, bottom; /* the furthest the added items reach */
    int added;         /* how many were added */
} SxDitl;

static int sx_rd16(const uint8_t *p)
{
    int v = (p[0] << 8) | p[1];
    return v >= 0x8000 ? v - 0x10000 : v;
}

/* Where the item at `at` of an item list of `size` bytes ends (4 bytes of placeholder, a rectangle, a type, a
 * length and that many bytes, padded to even), or -1. */
SX_FN int32_t sx_ditl_next(const uint8_t *list, int32_t size, int32_t at)
{
    int32_t end;
    if (at < 2 || at + 14 > size)
        return -1;
    end = at + 14 + list[at + 13];
    if (end > size)
        return -1;
    end += end & 1;
    return end > size ? size : end;
}

/* `own` followed by `ext` with the latter's rectangles moved down by dv: the new list's size, or -1 if either
 * list is not well formed or `out` is too small. */
SX_FN int32_t sx_ditl_append(const uint8_t *own, int32_t own_size, const uint8_t *ext, int32_t ext_size, int dv,
                             uint8_t *out, int32_t cap, SxDitl *used)
{
    int32_t at, next, to;
    int i, mine, theirs;
    if (own_size < 2 || ext_size < 2 || own_size > cap || (own_size & 1))
        return -1;
    mine = sx_rd16(own) + 1;
    theirs = sx_rd16(ext) + 1;
    if (mine < 0 || theirs < 1 || theirs > 100 || mine > 100)
        return -1;
    for (volatile int32_t k = 0; k < own_size; k++)
        out[k] = own[k];
    to = own_size;
    at = 2;
    used->right = used->bottom = 0;
    for (i = 0; i < theirs; i++, at = next) {
        int top, bottom, right;
        next = sx_ditl_next(ext, ext_size, at);
        if (next < 0 || to + (next - at) + 1 > cap)
            return -1;
        for (volatile int32_t k = 0; k < next - at; k++)
            out[to + k] = ext[at + k];
        top = sx_rd16(ext + at + 4) + dv;
        bottom = sx_rd16(ext + at + 8) + dv;
        right = sx_rd16(ext + at + 10);
        if (top < -32768 || bottom > 32767)
            return -1;
        out[to + 4] = (uint8_t)((uint32_t)top >> 8), out[to + 5] = (uint8_t)top;
        out[to + 8] = (uint8_t)((uint32_t)bottom >> 8), out[to + 9] = (uint8_t)bottom;
        if (right > used->right)
            used->right = right;
        if (bottom > used->bottom)
            used->bottom = bottom;
        to += next - at;
        if ((to & 1) != 0)
            out[to++] = 0;
    }
    used->added = theirs;
    out[0] = (uint8_t)((uint32_t)(mine + theirs - 1) >> 8), out[1] = (uint8_t)(mine + theirs - 1);
    return to;
}

/* A card maker's code answers 1 to 255 when it has failed; anything else is its value to keep. */
SX_FN int sx_card_failed(int32_t value)
{
    return value >= 1 && value <= 255;
}

#endif
