/* ---------------------------------------------------------------------------------------------------
 * appearance_panel_logic.h: what "Appearance" decides and draws, apart from the Toolbox: which files are
 * themes, their order, which one is marked, the list with its scroll bar, the line about a restart, the
 * greyed parts and the window; and whether the line about a restart is shown (the theme in use: appearance_theme.h).
 *
 * Plain C99, no Toolbox types (small_panel_rules.h). With SP_DRAW_RULES defined, after the primitives,
 * the drawing rules are compiled as well.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_APPEARANCE_PANEL_LOGIC_H
#define COPLAND_APPEARANCE_PANEL_LOGIC_H

#include <stdint.h>

#include "appearance_theme.h"

enum {
    kApMaxThemes = 16,
    kApHeight = 376,
    kApBandLines = 1,
    /* the list of themes: kApVisible rows inside a one-pixel frame */
    kApVisible = 4,
    kApRowHigh = 16,
    kApListLeft = 22,
    kApListTop = 68,
    kApListRight = 410,
    kApListBottom = kApListTop + kApVisible * kApRowHigh + 2,
    /* its scroll bar, there only when the themes do not all fit */
    kApBarWide = 16,
    kApBarLeft = kApListRight - kApBarWide,
    kApArrow = 16,
    kApThumb = 12,
    kApTrackTop = kApListTop + kApArrow,
    kApTrackBottom = kApListBottom - kApArrow,
    kApTravel = kApTrackBottom - kApTrackTop - kApThumb,
    kApPageRows = kApVisible - 1,
    /* the line under the list, and the bottom of the list's group */
    kApNoteBase = 147,
    kApThemeBottom = 152,
    /* the greyed pop-up buttons and the greyed push button */
    kApPopLeft = 180,
    kApPopRight = 340,
    kApPopHigh = 18,
    kApColorTop = 168,
    kApLargeTop = 210,
    kApSmallTop = 232,
    kApDesktopTop = 274,
    kApDesktopRight = 160,
    kApSoundTop = 316
};

/* The disclaimer, word for word. */
#define AP_DISCLAIMER "The greyed parts are nonfunctional placeholder prototypes."
/* Shown while the chosen theme is not the one in use. */
#define AP_RESTART "The new theme requires a restart."
/* In the same place, after a click on a theme that was not chosen. */
#define AP_DAMAGED "This theme is damaged and cannot be used."
#define AP_NO_MEMORY "There is not enough memory."
#define AP_UNREADABLE "The theme could not be read."
typedef struct {
    uint8_t names[kApMaxThemes][kSpNameBytes + 1]; /* Pascal strings */
    uint16_t order[kApMaxThemes];
    int count;
} ApList;

static inline void ap_clear(ApList *list)
{
    list->count = 0;
}

/* Takes a file of type 'thme' and nothing else; 1 if it was taken. */
static inline int ap_add(ApList *list, const uint8_t *name, int len, uint32_t type, int folder)
{
    if (folder || type != 0x74686D65u /* 'thme' */ || list->count >= kApMaxThemes)
        return 0;
    sp_name_copy(list->names[list->count], name, len);
    list->order[list->count] = (uint16_t)list->count;
    list->count++;
    return 1;
}

static inline void ap_sort(ApList *list)
{
    sp_name_sort(list->order, list->count, list->names[0], kSpNameBytes + 1);
}

/* The name in place i of the sorted list. */
static inline const uint8_t *ap_name(const ApList *list, int i)
{
    return list->names[list->order[i]];
}

/* The place of the theme of that name, or -1. */
static inline int ap_find(const ApList *list, const uint8_t *name)
{
    for (int i = 0; i < list->count; i++)
        if (sp_name_compare(ap_name(list, i), name) == 0)
            return i;
    return -1;
}

/* 1 if that is the default theme, for which nothing is written down. */
static inline int ap_is_default(const uint8_t *name)
{
    return sp_name_compare(name, (const uint8_t *)AP_DEFAULT_NAME) == 0;
}

/* 1 if the theme chosen for the next start is not the one in use. Only if both are known: the choice was
 * read, and in_use is not empty. */
static inline int ap_needs_restart(int chosen_read, const uint8_t *chosen, const uint8_t *in_use)
{
    return chosen_read && in_use[0] && sp_name_compare(chosen, in_use) != 0;
}

/* A number that changes when the list, its mark or the line under it does. */
static inline uint32_t ap_sum(const ApList *list, int current, int restart)
{
    uint32_t sum = (uint32_t)(current + 2) * 131u + (uint32_t)list->count * 2u + (uint32_t)(restart != 0);
    for (int i = 0; i < list->count; i++) {
        const uint8_t *name = ap_name(list, i);
        for (int k = 0; k <= name[0]; k++)
            sum = sum * 31u + name[k];
    }
    return sum;
}

/* ---- scrolling: `top` is the first row shown, n the number of themes ---- */
static inline int ap_max_top(int n)
{
    return n > kApVisible ? n - kApVisible : 0;
}

static inline int ap_clamp_top(int top, int n)
{
    return top < 0 ? 0 : top > ap_max_top(n) ? ap_max_top(n) : top;
}

static inline int ap_thumb_offset(int top, int n)
{
    int most = ap_max_top(n);
    return most ? (ap_clamp_top(top, n) * kApTravel + most / 2) / most : 0;
}

/* The top row for a thumb dragged to `offset`. */
static inline int ap_top_at(int offset, int n)
{
    if (offset < 0)
        offset = 0;
    if (offset > kApTravel)
        offset = kApTravel;
    return (offset * ap_max_top(n) + kApTravel / 2) / kApTravel;
}

enum { kApPartNone, kApPartUp, kApPartPageUp, kApPartThumb, kApPartPageDown, kApPartDown };

/* What of the scroll bar is at (h, v). */
static inline int ap_bar_part(int h, int v, int top, int n)
{
    if (!ap_max_top(n) || h < kApBarLeft || h >= kApListRight || v < kApListTop || v >= kApListBottom)
        return kApPartNone;
    if (v < kApTrackTop)
        return kApPartUp;
    if (v >= kApTrackBottom)
        return kApPartDown;
    int thumb = kApTrackTop + ap_thumb_offset(top, n);
    if (v < thumb)
        return kApPartPageUp;
    return v < thumb + kApThumb ? kApPartThumb : kApPartPageDown;
}

static inline int ap_scrolled(int part, int top, int n)
{
    int by = part == kApPartUp ? -1 : part == kApPartDown ? 1 : part == kApPartPageUp ? -kApPageRows
             : part == kApPartPageDown ? kApPageRows : 0;
    return ap_clamp_top(top + by, n);
}

/* The theme whose row is at (h, v), or -1: the only other part of the window that answers. */
static inline int ap_row_at(int h, int v, int top, int n)
{
    int right = ap_max_top(n) ? (int)kApBarLeft : (int)kApListRight - 1;
    if (h <= kApListLeft || h >= right || v <= kApListTop || v >= kApListBottom - 1)
        return -1;
    int i = top + (v - kApListTop - 1) / kApRowHigh;
    return i < n ? i : -1;
}

#endif /* COPLAND_APPEARANCE_PANEL_LOGIC_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_APPEARANCE_PANEL_DRAW_H)
#define COPLAND_APPEARANCE_PANEL_DRAW_H
#include "small_panel_names.h"

/* our own window with a paint brush, 4-bit indexes into kPalette, 0 = transparent */
static const uint8_t kAppearanceArt[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x16, 0x71,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x67, 0x10,
    0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x16, 0x71, 0x00,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x31, 0x67, 0x10, 0x00,
    0x01, 0x33, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x16, 0x71, 0x00, 0x00,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x31, 0x67, 0x10, 0x00, 0x00,
    0x01, 0x33, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x16, 0x71, 0x10, 0x00, 0x00,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x31, 0x67, 0x13, 0x10, 0x00, 0x00,
    0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x16, 0x71, 0x11, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x21, 0x67, 0x12, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x16, 0x71, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x13, 0x45, 0x12, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x21, 0x34, 0x51, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x13, 0x45, 0x12, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x22, 0x22, 0x21, 0x34, 0x51, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x22, 0x21, 0x88, 0x88, 0x81, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x21, 0x88, 0x88, 0x88, 0x12, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x18, 0x88, 0x88, 0x81, 0x22, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x2A, 0x18, 0x88, 0x81, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x29, 0x99, 0x18, 0x81, 0x99, 0x99, 0x92, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x29, 0x99, 0x11, 0x19, 0x99, 0x99, 0x92, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x29, 0x99, 0x99, 0x99, 0x99, 0x99, 0x92, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x99, 0x99, 0x99, 0x99, 0x92, 0x22, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00,
    0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

/* The row of theme i, which is shown: the marked one has a tick. */
static void ap_draw_row(const ApList *list, int i, int top, int current, int pressed)
{
    int upper = kApListTop + 1 + (i - top) * kApRowHigh, mid = upper + kApRowHigh / 2;
    int right = ap_max_top(list->count) ? (int)kApBarLeft : (int)kApListRight - 1;
    char words[kSpNameBytes + 1];
    sp_set(pressed ? 0xCC : 0xFF);
    sp_box(upper, kApListLeft + 1, upper + kApRowHigh, right);
    sp_set(0);
    if (i == current) {
        for (int k = 0; k < 3; k++)
            sp_box(mid - 1 + k, kApListLeft + 9 + k, mid + 2 + k, kApListLeft + 10 + k);
        for (int k = 0; k < 6; k++)
            sp_box(mid + 1 - k, kApListLeft + 12 + k, mid + 4 - k, kApListLeft + 13 + k);
    }
    sp_fit(words, ap_name(list, i), right - kApListLeft - 34);
    sp_text(kApListLeft + 28, mid + 4, words, 0);
}

static void ap_draw_arrow(int top, int down)
{
    sp_set(0xDD);
    sp_box(top, kApBarLeft, top + kApArrow, kApListRight);
    sp_set(0);
    sp_frame(top, kApBarLeft, top + kApArrow, kApListRight);
    for (int i = 0; i < 5; i++) {
        int v = top + (down ? 10 - i : 5 + i);
        sp_box(v, kApBarLeft + 7 - i, v + 1, kApBarLeft + 9 + i);
    }
}

/* The box with the themes and, when there are more than fit, the scroll bar. list: NULL is empty. */
static void ap_draw_list(const ApList *list, int top, int current)
{
    int n = list ? list->count : 0;
    sp_set(0xFF);
    sp_box(kApListTop, kApListLeft, kApListBottom, kApListRight);
    sp_set(0);
    sp_frame(kApListTop, kApListLeft, kApListBottom, kApListRight);
    for (int i = top; i < n && i < top + kApVisible; i++)
        ap_draw_row(list, i, top, current, 0);
    if (!ap_max_top(n))
        return;
    sp_set(0xBB);
    sp_box(kApListTop, kApBarLeft, kApListBottom, kApListRight);
    sp_set(0);
    sp_frame(kApListTop, kApBarLeft, kApListBottom, kApListRight);
    ap_draw_arrow(kApListTop, 0);
    ap_draw_arrow(kApListBottom - kApArrow, 1);
    int thumb = kApTrackTop + ap_thumb_offset(top, n);
    sp_set(0xEE);
    sp_box(thumb, kApBarLeft, thumb + kApThumb, kApListRight);
    sp_set(0);
    sp_frame(thumb, kApBarLeft, thumb + kApThumb, kApListRight);
    for (int i = 3; i <= 7; i += 2)
        sp_box(thumb + i, kApBarLeft + 4, thumb + i + 1, kApBarLeft + 12);
}

/* A greyed line: its title, and a pop-up button with its choice and a small triangle. */
static void ap_popup_off(int top, const char *title, const char *choice)
{
    int bottom = top + kApPopHigh, mid = top + kApPopHigh / 2;
    sp_ink();
    sp_text(kApListLeft, mid + 4, title, 0);
    sp_set(0xEE);
    sp_box(top + 1, kApPopLeft + 1, bottom - 1, kApPopRight - 1);
    sp_ink();
    sp_round(top, kApPopLeft, bottom, kApPopRight);
    sp_text(kApPopLeft + 8, mid + 4, choice, 0);
    sp_box(top + 3, kApPopRight - 20, bottom - 3, kApPopRight - 19);
    for (int i = 0; i < 4; i++)
        sp_box(mid - 2 + i, kApPopRight - 13 + i, mid - 1 + i, kApPopRight - 6 - i);
}

static void ap_draw_window(const ApList *list, int top, int current, int restart)
{
    static const char *const lines[kApBandLines] = {AP_DISCLAIMER};
    sp_small(0);
    sp_header(kAppearanceArt, "Appearance");
    sp_group_box(58, kApThemeBottom, "Theme");
    ap_draw_list(list, top, current);
    if (restart) {
        sp_face_ink();
        sp_text(kApListLeft, kApNoteBase, AP_RESTART, 0);
    }
    sp_group_box(162, 192, "Colors");
    ap_popup_off(kApColorTop, "Highlight Color", "Blue");
    sp_group_box(204, 256, "Fonts");
    ap_popup_off(kApLargeTop, "Large System Font", "Charcoal");
    ap_popup_off(kApSmallTop, "Small System Font", "Geneva");
    sp_group_box(268, 298, "Desktop");
    sp_button_off(kApDesktopTop, kApListLeft, kApDesktopTop + kApPopHigh, kApDesktopRight,
                  "Set Desktop\xC9" /* MacRoman ellipsis */);
    sp_group_box(310, 340, "Sound");
    ap_popup_off(kApSoundTop, "Sound track", "None");
    sp_band(lines, kApBandLines, kApHeight);
}
#endif /* SP_DRAW_RULES */
