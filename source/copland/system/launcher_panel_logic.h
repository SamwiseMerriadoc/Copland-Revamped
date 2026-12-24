/* ---------------------------------------------------------------------------------------------------
 * launcher_panel_logic.h: what "Launcher" decides and draws, apart from the Toolbox: the sorted items, the
 * grid of buttons, the scroll bar's arithmetic and the window.
 *
 * Plain C99, no Toolbox types (small_panel_rules.h). With SP_DRAW_RULES defined, after the primitives,
 * the drawing rules are compiled as well.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_LAUNCHER_PANEL_LOGIC_H
#define COPLAND_LAUNCHER_PANEL_LOGIC_H

#include <stdint.h>

#include "small_panel_names.h"

enum {
    kLpMaxItems = 512,
    kLpColumns = 4,
    kLpVisible = 3, /* rows shown */
    kLpPageRows = kLpVisible - 1,
    kLpCellWidth = 98,
    kLpCellHeight = 62,
    kLpListLeft = 10,
    kLpListTop = 54,
    kLpListRight = 422,
    kLpListBottom = kLpListTop + kLpVisible * kLpCellHeight + 2,
    kLpBarLeft = kLpListRight - 16,
    kLpArrow = 16,
    kLpThumb = 16,
    kLpTrackTop = kLpListTop + kLpArrow,
    kLpTrackBottom = kLpListBottom - kLpArrow,
    kLpTravel = kLpTrackBottom - kLpTrackTop - kLpThumb,
    kLpHeight = kLpListBottom + 10
};

typedef struct {
    uint8_t name[kSpNameBytes + 1]; /* a Pascal string */
    uint8_t program;                /* 1: an application, launched; 0: the Finder opens it */
} LpItem;

typedef struct {
    LpItem items[kLpMaxItems];
    uint16_t order[kLpMaxItems];
    int count;
} LpList;

static inline void lp_clear(LpList *list)
{
    list->count = 0;
}

/* One more item. A full list keeps the first by name: the new one takes the place of the last, or is left
 * out (0). An alias is never launched. */
static inline int lp_add(LpList *list, const uint8_t *name, int len, uint32_t type, int folder, int alias)
{
    uint8_t cut[kSpNameBytes + 1];
    int at = list->count;
    sp_name_copy(cut, name, len);
    if (at >= kLpMaxItems) {
        at = sp_name_last(list->items[0].name, list->count, (int)sizeof list->items[0]);
        if (sp_name_compare(cut, list->items[at].name) >= 0)
            return 0;
    } else {
        list->order[at] = (uint16_t)at;
        list->count++;
    }
    LpItem *it = &list->items[at];
    sp_name_copy(it->name, name, len);
    it->program = (uint8_t)(!folder && !alias && type == 0x4150504Cu /* 'APPL' */);
    return 1;
}

static inline void lp_sort(LpList *list)
{
    sp_name_sort(list->order, list->count, list->items[0].name, (int)sizeof list->items[0]);
}

static inline const LpItem *lp_item(const LpList *list, int i)
{
    return &list->items[list->order[i]];
}

/* A number that differs when the shown items differ. */
static inline uint32_t lp_sum(const LpList *list)
{
    uint32_t sum = (uint32_t)list->count;
    for (int i = 0; i < list->count; i++) {
        const LpItem *it = lp_item(list, i);
        for (int k = 0; k <= it->name[0]; k++)
            sum = sum * 65599u + it->name[k];
        sum = sum * 65599u + it->program;
    }
    return sum;
}

/* The letter on an item's button: the first of its name, a to z as capitals. */
static inline void lp_letter(char *out, const uint8_t *name)
{
    char c = name[0] ? (char)name[1] : ' ';
    if (c >= 'a' && c <= 'z')
        c = (char)(c - ('a' - 'A'));
    out[0] = c;
    out[1] = 0;
}

/* ---- scrolling by rows: `top` is the first row shown, n the number of items ---- */
static inline int lp_rows(int n)
{
    return (n + kLpColumns - 1) / kLpColumns;
}

static inline int lp_max_top(int n)
{
    return lp_rows(n) > kLpVisible ? lp_rows(n) - kLpVisible : 0;
}

static inline int lp_clamp_top(int top, int n)
{
    return top < 0 ? 0 : top > lp_max_top(n) ? lp_max_top(n) : top;
}

static inline int lp_thumb_offset(int top, int n)
{
    int most = lp_max_top(n);
    return most ? (lp_clamp_top(top, n) * kLpTravel + most / 2) / most : 0;
}

/* The top row for a thumb dragged to `offset`. */
static inline int lp_top_at(int offset, int n)
{
    if (offset < 0)
        offset = 0;
    if (offset > kLpTravel)
        offset = kLpTravel;
    return (offset * lp_max_top(n) + kLpTravel / 2) / kLpTravel;
}

enum { kLpPartNone, kLpPartUp, kLpPartPageUp, kLpPartThumb, kLpPartPageDown, kLpPartDown };

/* What of the scroll bar is at height v (the caller has checked that h is in it). */
static inline int lp_bar_part(int v, int top, int n)
{
    if (!lp_max_top(n) || v < kLpListTop || v >= kLpListBottom)
        return kLpPartNone;
    if (v < kLpTrackTop)
        return kLpPartUp;
    if (v >= kLpTrackBottom)
        return kLpPartDown;
    int thumb = kLpTrackTop + lp_thumb_offset(top, n);
    if (v < thumb)
        return kLpPartPageUp;
    return v < thumb + kLpThumb ? kLpPartThumb : kLpPartPageDown;
}

static inline int lp_scrolled(int part, int top, int n)
{
    int by = part == kLpPartUp ? -1 : part == kLpPartDown ? 1 : part == kLpPartPageUp ? -kLpPageRows
             : part == kLpPartPageDown ? kLpPageRows : 0;
    return lp_clamp_top(top + by, n);
}

/* ---- the grid ---- */
/* The top left corner of the button in column `col` of the shown row `row`. */
static inline int lp_left(int col)
{
    return kLpListLeft + 2 + col * kLpCellWidth;
}

static inline int lp_top(int row)
{
    return kLpListTop + 1 + row * kLpCellHeight;
}

/* The item whose button is at (h, v), or -1. A button is its cell less 2 pixels all round. */
static inline int lp_cell_at(int h, int v, int top, int n)
{
    for (int row = 0; row < kLpVisible; row++)
        for (int col = 0; col < kLpColumns; col++)
            if (h >= lp_left(col) + 2 && h < lp_left(col) + kLpCellWidth - 2 && v >= lp_top(row) + 2 &&
                v < lp_top(row) + kLpCellHeight - 2) {
                int i = (top + row) * kLpColumns + col;
                return i < n ? i : -1;
            }
    return -1;
}

#endif /* COPLAND_LAUNCHER_PANEL_LOGIC_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_LAUNCHER_PANEL_DRAW_H)
#define COPLAND_LAUNCHER_PANEL_DRAW_H
#include "small_panel_names.h"

/* our own four keys, 4-bit indexes into kPalette, 0 = transparent */
static const uint8_t kLauncherArt[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x35, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x53, 0x10,
    0x01, 0x35, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x53, 0x10,
    0x01, 0x35, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x53, 0x10,
    0x01, 0x35, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x53, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x32, 0x22, 0x22, 0x22, 0x22, 0x33, 0x33, 0x22, 0x22, 0x22, 0x22, 0x23, 0x33, 0x10,
    0x01, 0x33, 0x32, 0x88, 0x88, 0x88, 0x88, 0x13, 0x33, 0x29, 0x99, 0x99, 0x99, 0x91, 0x33, 0x10,
    0x01, 0x33, 0x32, 0x88, 0x88, 0x88, 0x88, 0x13, 0x33, 0x29, 0x99, 0x99, 0x99, 0x91, 0x33, 0x10,
    0x01, 0x33, 0x32, 0x88, 0x88, 0x88, 0x88, 0x13, 0x33, 0x29, 0x99, 0x99, 0x99, 0x91, 0x33, 0x10,
    0x01, 0x33, 0x32, 0x88, 0x88, 0x88, 0x88, 0x13, 0x33, 0x29, 0x99, 0x99, 0x99, 0x91, 0x33, 0x10,
    0x01, 0x33, 0x32, 0x88, 0x88, 0x88, 0x88, 0x13, 0x33, 0x29, 0x99, 0x99, 0x99, 0x91, 0x33, 0x10,
    0x01, 0x33, 0x32, 0x88, 0x88, 0x88, 0x88, 0x13, 0x33, 0x29, 0x99, 0x99, 0x99, 0x91, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x11, 0x11, 0x11, 0x11, 0x13, 0x33, 0x31, 0x11, 0x11, 0x11, 0x11, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x32, 0x22, 0x22, 0x22, 0x22, 0x33, 0x33, 0x22, 0x22, 0x22, 0x22, 0x23, 0x33, 0x10,
    0x01, 0x33, 0x32, 0xBB, 0xBB, 0xBB, 0xBB, 0x13, 0x33, 0x26, 0x66, 0x66, 0x66, 0x61, 0x33, 0x10,
    0x01, 0x33, 0x32, 0xBB, 0xBB, 0xBB, 0xBB, 0x13, 0x33, 0x26, 0x66, 0x66, 0x66, 0x61, 0x33, 0x10,
    0x01, 0x33, 0x32, 0xBB, 0xBB, 0xBB, 0xBB, 0x13, 0x33, 0x26, 0x66, 0x66, 0x66, 0x61, 0x33, 0x10,
    0x01, 0x33, 0x32, 0xBB, 0xBB, 0xBB, 0xBB, 0x13, 0x33, 0x26, 0x66, 0x66, 0x66, 0x61, 0x33, 0x10,
    0x01, 0x33, 0x32, 0xBB, 0xBB, 0xBB, 0xBB, 0x13, 0x33, 0x26, 0x66, 0x66, 0x66, 0x61, 0x33, 0x10,
    0x01, 0x33, 0x32, 0xBB, 0xBB, 0xBB, 0xBB, 0x13, 0x33, 0x26, 0x66, 0x66, 0x66, 0x61, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x11, 0x11, 0x11, 0x11, 0x13, 0x33, 0x31, 0x11, 0x11, 0x11, 0x11, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

/* The button of item i, shown in place `at` of the grid. */
static void lp_draw_cell(const LpList *list, int i, int at, int pressed)
{
    int left = lp_left(at % kLpColumns) + 2, top = lp_top(at / kLpColumns) + 2;
    int right = left + kLpCellWidth - 4, bottom = top + kLpCellHeight - 4;
    int frame_left = (left + right) / 2 - 16;
    const LpItem *it = lp_item(list, i);
    char words[kSpNameBytes + 1];
    sp_set(pressed ? 0x99 : 0xDD);
    sp_box(top + 1, left + 1, bottom - 1, right - 1);
    sp_set(0);
    sp_round(top, left, bottom, right);
    sp_set(0xFF);
    sp_box(top + 4, frame_left, top + 36, frame_left + 32);
    sp_set(0);
    sp_frame(top + 4, frame_left, top + 36, frame_left + 32);
    lp_letter(words, it->name);
    sp_text(frame_left + 16, top + 24, words, 1);
    sp_small(1);
    sp_fit(words, it->name, kLpCellWidth - 10);
    sp_text((left + right) / 2, top + 51, words, 1);
    sp_small(0);
}

static void lp_draw_arrow(int top, int down)
{
    sp_set(0xDD);
    sp_box(top, kLpBarLeft, top + kLpArrow, kLpListRight);
    sp_set(0);
    sp_frame(top, kLpBarLeft, top + kLpArrow, kLpListRight);
    for (int i = 0; i < 5; i++) {
        int v = top + (down ? 10 - i : 5 + i);
        sp_box(v, kLpBarLeft + 7 - i, v + 1, kLpBarLeft + 9 + i);
    }
}

/* The box with the buttons and, when there are more rows than fit, the scroll bar. list: NULL is empty. */
static void lp_draw_list(const LpList *list, int top)
{
    int n = list ? list->count : 0;
    sp_set(0xEE);
    sp_box(kLpListTop, kLpListLeft, kLpListBottom, kLpListRight);
    sp_set(0);
    sp_frame(kLpListTop, kLpListLeft, kLpListBottom, kLpListRight);
    for (int at = 0; at < kLpVisible * kLpColumns && top * kLpColumns + at < n; at++)
        lp_draw_cell(list, top * kLpColumns + at, at, 0);
    if (!lp_max_top(n))
        return;
    sp_set(0xBB);
    sp_box(kLpListTop, kLpBarLeft, kLpListBottom, kLpListRight);
    sp_set(0);
    sp_frame(kLpListTop, kLpBarLeft, kLpListBottom, kLpListRight);
    lp_draw_arrow(kLpListTop, 0);
    lp_draw_arrow(kLpListBottom - kLpArrow, 1);
    int thumb = kLpTrackTop + lp_thumb_offset(top, n);
    sp_set(0xEE);
    sp_box(thumb, kLpBarLeft, thumb + kLpThumb, kLpListRight);
    sp_set(0);
    sp_frame(thumb, kLpBarLeft, thumb + kLpThumb, kLpListRight);
    for (int i = 5; i <= 9; i += 2)
        sp_box(thumb + i, kLpBarLeft + 4, thumb + i + 1, kLpBarLeft + 12);
}

static void lp_draw_window(const LpList *list, int top)
{
    sp_small(0);
    sp_header(kLauncherArt, "Launcher");
    lp_draw_list(list, top);
}
#endif /* SP_DRAW_RULES */
