/* ---------------------------------------------------------------------------------------------------
 * small_panel_rules.h: what "Mouse" and "General Controls" share: their fixed controls and hit testing,
 * the preferences lines, and the drawing rules of the header strip, the radio buttons, the check boxes,
 * the slider and the disclaimer band.
 *
 * Plain C99, no Toolbox types: the PowerPC programs and the host tests compile the same text. With
 * SP_DRAW_RULES defined, the drawing rules are compiled as well, from primitives that the includer
 * defines before (see "drawing rules"), so that the window and the preview cannot drift apart.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_SMALL_PANEL_RULES_H
#define COPLAND_SMALL_PANEL_RULES_H

#include <stdint.h>

#ifndef PK_FN
#define PK_FN static inline
#endif
#include "panel_kit.h"

enum {
    kSpWidth = 432,
    kSpGroupLeft = 9,
    kSpGroupRight = 422,
    kSpMark = 12,       /* a radio button or check box */
    kSpHitHalf = 8,     /* a control is this high above and below its middle */
    kSpArrowWide = 16,  /* an arrow button */
    kSpArrowHigh = 11,
    kSpPrefsBytes = 128, /* no more of a preferences file is looked at */
    kSpBandLine = 16    /* a line of the disclaimer */
};

/* A radio button or check box: its mark's left edge and middle line, how far to the right it answers,
 * and its title. */
typedef struct {
    int16_t left, mid, width;
    const char *title;
} SpControl;

/* The index of `value` in values[0..n), or -1: then no radio button is on. */
static inline int sp_index(const int32_t *values, int n, int32_t value)
{
    for (int i = 0; i < n; i++)
        if (values[i] == value)
            return i;
    return -1;
}

/* The control at (h, v), or -1. */
static inline int sp_hit(const SpControl *c, int n, int h, int v)
{
    for (int i = 0; i < n; i++)
        if (h >= c[i].left && h < c[i].left + c[i].width && v >= c[i].mid - kSpHitHalf &&
            v < c[i].mid + kSpHitHalf)
            return i;
    return -1;
}

/* The number of the last complete line "key=N" in buf[0..n), or -1. N is 1 to 4 digits and ends the line
 * (LF, CR or the end of the text). Only kSpPrefsBytes are looked at. A text that long may have been cut by
 * its reader, so a last line without a line end does not count in it. */
static inline int sp_prefs_value(const char *buf, int n, const char *key)
{
    int cut = n >= kSpPrefsBytes, found = -1, at = 0;
    if (n > kSpPrefsBytes)
        n = kSpPrefsBytes;
    while (at < n) {
        int i = at, k = 0, value = 0, digits = 0;
        while (key[k] && i < n && buf[i] == key[k])
            i++, k++;
        if (!key[k] && i < n && buf[i] == '=') {
            for (i++; i < n && buf[i] >= '0' && buf[i] <= '9' && digits < 5; i++, digits++)
                value = value * 10 + (buf[i] - '0');
            if (digits >= 1 && digits <= 4 && (i < n ? buf[i] == '\n' || buf[i] == '\r' : !cut))
                found = value;
        }
        while (at < n && buf[at] != '\n' && buf[at] != '\r')
            at++;
        at++;
    }
    return found;
}

/* Appends "key=value\n" at out[at]; the new length. */
static inline int sp_prefs_line(char *out, int at, const char *key, int32_t value)
{
    at = sm_put(out, at, key);
    out[at++] = '=';
    at = sm_put_dec(out, at, (uint32_t)value);
    out[at++] = '\n';
    return at;
}

static inline int sp_band_height(int lines)
{
    return 12 + lines * kSpBandLine;
}

/* Return, Enter and Escape press a button: held down they act once, not again with every autoKey. */
static inline int sp_key_repeats(uint8_t c)
{
    return c != 13 && c != 3 && c != 27;
}

#endif /* COPLAND_SMALL_PANEL_RULES_H */

/* ---------------------------------------------------------------------------------------------------
 * drawing rules
 * The includer defines, before including this with SP_DRAW_RULES:
 *   sp_set(level)   colour = grey level 0..255 (black or white only on a black-and-white screen)
 *   sp_ink()        colour = that of an inactive control: grey, black on a black-and-white screen
 *   sp_face_ink()   colour = that of words written straight on the window's face (the theme's)
 *   sp_face_box(top, left, bottom, right): the window's face shown again there
 *   sp_box(top, left, bottom, right), sp_frame(the same), sp_oval(the same), sp_dot(the same, filled)
 *   sp_text(h, v, string, centre), sp_group(left, top, right, bottom, title)
 *   sp_round(top, left, bottom, right): a rounded frame (greyed push buttons)
 *   sp_art(512 bytes of 4-bit palette indexes, left, top)
 * The system font is set, and the window erased with its face: the theme's pattern, in black and white and
 * without one grey 0xDD. Rectangles are QuickDraw's.
 * --------------------------------------------------------------------------------------------------- */
#if defined(SP_DRAW_RULES) && !defined(COPLAND_SMALL_PANEL_DRAW_H)
#define COPLAND_SMALL_PANEL_DRAW_H

static inline void sp_header(const uint8_t *art, const char *name)
{
    sp_art(art, 12, 6);
    sp_face_ink();
    sp_text(52, 27, name, 0);
    sp_ink();
    sp_box(43, 0, 44, kSpWidth);
    sp_set(0xFF);
    sp_box(44, 0, 45, kSpWidth);
}

static inline void sp_group_box(int top, int bottom, const char *title)
{
    sp_group(kSpGroupLeft, top, kSpGroupRight, bottom, title);
}

static inline void sp_title(const SpControl *c, int greyed)
{
    if (greyed)
        sp_ink();
    else
        sp_face_ink();
    sp_text(c->left + 18, c->mid + 4, c->title, 0);
}

/* It paints all of its circle, so it can be drawn again over itself. */
static inline void sp_radio(const SpControl *c, int on, int greyed, int pressed)
{
    int top = c->mid - kSpMark / 2, left = c->left;
    sp_set(greyed ? 0xEE : 0xFF);
    sp_dot(top, left, top + kSpMark, left + kSpMark);
    if (greyed)
        sp_ink();
    else
        sp_set(0);
    sp_oval(top, left, top + kSpMark, left + kSpMark);
    if (pressed)
        sp_oval(top + 1, left + 1, top + kSpMark - 1, left + kSpMark - 1);
    if (on)
        sp_dot(top + 3, left + 3, top + kSpMark - 3, left + kSpMark - 3);
    sp_title(c, greyed);
}

/* An empty check box; only greyed ones exist. */
static inline void sp_check_off(const SpControl *c)
{
    int top = c->mid - kSpMark / 2, left = c->left;
    sp_set(0xEE);
    sp_box(top, left, top + kSpMark, left + kSpMark);
    sp_ink();
    sp_frame(top, left, top + kSpMark, left + kSpMark);
    sp_title(c, 1);
}

/* A greyed slider: the track, and a pointed thumb centred on `at`. */
static inline void sp_slider_off_at(int left, int right, int mid, int at)
{
    int x = at - 6;
    sp_ink();
    sp_frame(mid - 2, left, mid + 2, right);
    sp_box(mid - 8, x, mid + 3, x + 11);
    for (int i = 0; i < 5; i++)
        sp_box(mid + 3 + i, x + 1 + i, mid + 4 + i, x + 10 - i);
    sp_set(0xEE);
    sp_box(mid - 7, x + 1, mid + 3, x + 10);
    for (int i = 0; i < 4; i++)
        sp_box(mid + 3 + i, x + 2 + i, mid + 4 + i, x + 9 - i);
}

/* The same with the thumb in the middle. */
static inline void sp_slider_off(int left, int right, int mid)
{
    sp_slider_off_at(left, right, mid, (left + right) / 2);
}

/* A greyed push button: a rounded box and its title in its middle. */
static inline void sp_button_off(int top, int left, int bottom, int right, const char *title)
{
    sp_set(0xEE);
    sp_box(top + 1, left + 1, bottom - 1, right - 1);
    sp_ink();
    sp_round(top, left, bottom, right);
    sp_text((left + right) / 2, (top + bottom) / 2 + 4, title, 1);
}

/* A pair of small arrow buttons, one above the other, 16 wide and 2 * kSpArrowHigh high around `mid`.
 * pressed: 1 the upper one, -1 the lower one, 0 none. */
static inline void sp_arrows(int left, int mid, int greyed, int pressed)
{
    for (int up = 1; up >= 0; up--) {
        int top = up ? mid - kSpArrowHigh : mid, down = pressed == (up ? 1 : -1);
        sp_set(greyed ? 0xEE : down ? 0x66 : 0xFF);
        sp_box(top, left, top + kSpArrowHigh, left + kSpArrowWide);
        if (greyed)
            sp_ink();
        else
            sp_set(0);
        sp_frame(top, left, top + kSpArrowHigh, left + kSpArrowWide);
        if (down)
            sp_set(0xFF);
        for (int i = 0; i < 4; i++) {
            int row = top + 3 + (up ? i : 3 - i);
            sp_box(row, left + 7 - i, row + 1, left + 9 + i);
        }
    }
}

/* The band at the bottom of the window: a grey and a white line, then the disclaimer, centred. */
static inline void sp_band(const char *const *lines, int n, int height)
{
    int band = height - sp_band_height(n);
    sp_ink();
    sp_box(band, 0, band + 1, kSpWidth);
    sp_set(0xFF);
    sp_box(band + 1, 0, band + 2, kSpWidth);
    sp_face_ink();
    for (int i = 0; i < n; i++)
        sp_text(kSpWidth / 2, band + 18 + i * kSpBandLine, lines[i], 1);
}
#endif /* SP_DRAW_RULES */
