/* ---------------------------------------------------------------------------------------------------
 * extensions_manager_logic.h: what "Extensions Manager" decides and draws, apart from the Toolbox: the
 * kind and size of an item, which items are required, the merged and sorted list of the two folders, the
 * scroll bar's arithmetic and the drawing rules.
 *
 * Plain C99, no Toolbox types: the PowerPC program and the host test compile the same text. With
 * EM_DRAW_RULES defined, the drawing rules are compiled as well, from primitives that the includer
 * defines before (see "drawing rules"), so that the window and the preview cannot drift apart. No library
 * calls and no structure copies: the program has no memcpy.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_EXTENSIONS_MANAGER_LOGIC_H
#define COPLAND_EXTENSIONS_MANAGER_LOGIC_H

#include <stdint.h>

#define EM_CODE(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

enum {
    kEmMaxItems = 256,
    kEmNameBytes = 31, /* an HFS name */
    kEmVisible = 14,   /* rows shown */
    kEmPageRows = kEmVisible - 1,
    kEmRowHeight = 16
};

/* The window */
enum {
    kEmWidth = 432,
    kEmHeight = 334,
    kEmListLeft = 10,
    kEmListTop = 68,
    kEmListRight = 422,
    kEmListBottom = kEmListTop + kEmVisible * kEmRowHeight + 2,
    kEmCheckLeft = 16,
    kEmCheckSize = 12,
    kEmNameLeft = 40,
    kEmSizeRight = 276,
    kEmKindLeft = 288,
    kEmBarLeft = kEmListRight - 16,
    kEmArrow = 16,
    kEmThumb = 16,
    kEmTrackTop = kEmListTop + kEmArrow,
    kEmTrackBottom = kEmListBottom - kEmArrow,
    kEmTravel = kEmTrackBottom - kEmTrackTop - kEmThumb,
    kEmButtonLeft = 342,
    kEmButtonTop = kEmListBottom + 10,
    kEmButtonRight = 422,
    kEmButtonBottom = kEmButtonTop + 20
};

typedef struct {
    uint8_t name[kEmNameBytes + 1]; /* a Pascal string */
    uint32_t type, creator;
    uint32_t data_len, rsrc_len;
    uint8_t enabled; /* 1: in Extensions, 0: in Extensions (Disabled) */
    uint8_t folder;
} EmItem;

/* The items as they were added, and `order`, the index of the item on each row. */
typedef struct {
    EmItem items[kEmMaxItems];
    uint16_t order[kEmMaxItems];
    int count;
} EmList;

/* ---- what an item is ---- */
static const char *em_kind(uint32_t type, int folder)
{
    if (folder)
        return "Folder";
    if (type == EM_CODE('a', 'p', 'p', 'e'))
        return "Background program";
    if (type == EM_CODE('A', 'P', 'P', 'L'))
        return "Program";
    if (type == EM_CODE('p', 'd', 'v', 'r'))
        return "Printer driver";
    if (type == EM_CODE('p', 'e', 'x', 't'))
        return "Printing extension";
    if (type == EM_CODE('d', 'i', 'c', 't'))
        return "Dictionary";
    if (type == EM_CODE('s', 'h', 'l', 'b'))
        return "Library";
    return "Document";
}

/* 1 if the system cannot do without it. */
static int em_required(const EmItem *it)
{
    return !it->folder && (it->type == EM_CODE('a', 'p', 'p', 'e') || it->creator == EM_CODE('d', 'a', 'm', 's'));
}

/* 1 if it may not be switched off now: required, and on. A required item that is off may be switched on. */
static int em_locked(const EmItem *it)
{
    return it->enabled && em_required(it);
}

/* Data and resource fork together in K, rounded up: "12K"; a folder has no size: "-". */
static void em_format_size(char *out, const EmItem *it)
{
    char digits[10];
    int n = 0, at = 0;
    if (it->folder) {
        out[0] = '-';
        out[1] = 0;
        return;
    }
    uint32_t k = it->data_len / 1024u + it->rsrc_len / 1024u +
                 (it->data_len % 1024u + it->rsrc_len % 1024u + 1023u) / 1024u;
    do {
        digits[n++] = (char)('0' + k % 10u);
        k /= 10u;
    } while (k);
    while (n)
        out[at++] = digits[--n];
    out[at++] = 'K';
    out[at] = 0;
}

/* ---- the list ---- */
static void em_clear(EmList *list)
{
    list->count = 0;
}

/* One more item; 0 if the list is full and it is left out. name: len bytes, cut at 31. */
static int em_add(EmList *list, const uint8_t *name, int len, uint32_t type, uint32_t creator, uint32_t data_len,
                  uint32_t rsrc_len, int enabled, int folder)
{
    if (list->count >= kEmMaxItems)
        return 0;
    EmItem *it = &list->items[list->count];
    if (len > kEmNameBytes)
        len = kEmNameBytes;
    it->name[0] = (uint8_t)len;
    for (int i = 0; i < len; i++)
        it->name[1 + i] = name[i];
    it->type = type;
    it->creator = creator;
    it->data_len = data_len;
    it->rsrc_len = rsrc_len;
    it->enabled = (uint8_t)(enabled != 0);
    it->folder = (uint8_t)(folder != 0);
    list->order[list->count] = (uint16_t)list->count;
    list->count++;
    return 1;
}

/* By name without regard to the case of A to Z; of two of one name the switched-on one comes first. */
static int em_compare(const EmItem *a, const EmItem *b)
{
    int n = a->name[0] < b->name[0] ? a->name[0] : b->name[0];
    for (int i = 1; i <= n; i++) {
        int x = a->name[i], y = b->name[i];
        if (x >= 'A' && x <= 'Z')
            x += 'a' - 'A';
        if (y >= 'A' && y <= 'Z')
            y += 'a' - 'A';
        if (x != y)
            return x - y;
    }
    if (a->name[0] != b->name[0])
        return a->name[0] - b->name[0];
    return (int)b->enabled - (int)a->enabled;
}

static void em_sort(EmList *list)
{
    for (int i = 1; i < list->count; i++) {
        uint16_t at = list->order[i];
        int k = i;
        while (k > 0 && em_compare(&list->items[list->order[k - 1]], &list->items[at]) > 0) {
            list->order[k] = list->order[k - 1];
            k--;
        }
        list->order[k] = at;
    }
}

static const EmItem *em_row(const EmList *list, int row)
{
    return &list->items[list->order[row]];
}

/* ---- scrolling: `top` is the first row shown, n the number of items ---- */
static int em_max_top(int n)
{
    return n > kEmVisible ? n - kEmVisible : 0;
}

static int em_clamp_top(int top, int n)
{
    return top < 0 ? 0 : top > em_max_top(n) ? em_max_top(n) : top;
}

/* How far down its travel the thumb stands. */
static int em_thumb_offset(int top, int n, int travel)
{
    int most = em_max_top(n);
    return most ? (em_clamp_top(top, n) * travel + most / 2) / most : 0;
}

/* The top row for a thumb dragged to `offset`. */
static int em_top_at(int offset, int n, int travel)
{
    if (offset < 0)
        offset = 0;
    if (offset > travel)
        offset = travel;
    return travel > 0 ? (offset * em_max_top(n) + travel / 2) / travel : 0;
}

enum { kEmPartNone, kEmPartUp, kEmPartPageUp, kEmPartThumb, kEmPartPageDown, kEmPartDown };

/* What of the scroll bar is at height v (the caller has checked that h is in it). */
static int em_bar_part(int v, int top, int n)
{
    if (!em_max_top(n) || v < kEmListTop || v >= kEmListBottom)
        return kEmPartNone;
    if (v < kEmTrackTop)
        return kEmPartUp;
    if (v >= kEmTrackBottom)
        return kEmPartDown;
    int thumb = kEmTrackTop + em_thumb_offset(top, n, kEmTravel);
    if (v < thumb)
        return kEmPartPageUp;
    return v < thumb + kEmThumb ? kEmPartThumb : kEmPartPageDown;
}

/* The top row after one click in that part. */
static int em_scrolled(int part, int top, int n)
{
    int by = part == kEmPartUp ? -1 : part == kEmPartDown ? 1 : part == kEmPartPageUp ? -kEmPageRows
             : part == kEmPartPageDown ? kEmPageRows : 0;
    return em_clamp_top(top + by, n);
}

/* The row whose check box is at (h, v), or -1. */
static int em_check_at(int h, int v, int top, int n)
{
    if (h < kEmListLeft + 1 || h >= kEmNameLeft - 4 || v < kEmListTop + 1 || v >= kEmListBottom - 1)
        return -1;
    int row = top + (v - kEmListTop - 1) / kEmRowHeight;
    return row < n ? row : -1;
}

#endif /* COPLAND_EXTENSIONS_MANAGER_LOGIC_H */

/* ---------------------------------------------------------------------------------------------------
 * restart rules
 * The includer defines, before including this with EM_RESTART_RULES:
 *   em_send_restart(event class)  asks the Finder to restart with that class; 0: sent
 *   em_launch_helper()            starts "Restart Helper"; 0: started
 * The Finder's 'aete' lists its restart event as 'fndr' / 'rest'; 'FNDR' is tried if that cannot be sent.
 * --------------------------------------------------------------------------------------------------- */
#if defined(EM_RESTART_RULES) && !defined(COPLAND_EXTENSIONS_MANAGER_RESTART_H)
#define COPLAND_EXTENSIONS_MANAGER_RESTART_H

static int em_restart(void)
{
    if (!em_send_restart(EM_CODE('f', 'n', 'd', 'r')))
        return 0;
    if (!em_send_restart(EM_CODE('F', 'N', 'D', 'R')))
        return 0;
    return em_launch_helper();
}
#endif /* EM_RESTART_RULES */

/* ---------------------------------------------------------------------------------------------------
 * drawing rules
 * The includer defines, before including this with EM_DRAW_RULES:
 *   em_set(level)   colour = grey level 0..255 (black or white only on a black-and-white screen)
 *   em_mono()       1 on a black-and-white screen
 *   em_face_ink()   colour = that of words written straight on the window's face (the theme's)
 *   em_box(top, left, bottom, right), em_frame(the same), em_round(the same)
 *   em_small(flag)  the small font (Geneva 9), else the system font
 *   em_text(h, v, c_or_mac_roman_string, align, width): align 0 left, 1 centred, 2 right; a string wider
 *                   than `width` (0: any) is cut and ends in an ellipsis
 *   em_art(512 bytes of 4-bit palette indexes, left, top)
 * The window is erased with its face (the theme's pattern, else grey 0xDD) before em_draw_window. Rectangles
 * are QuickDraw's.
 * --------------------------------------------------------------------------------------------------- */
#if defined(EM_DRAW_RULES) && !defined(COPLAND_EXTENSIONS_MANAGER_DRAW_H)
#define COPLAND_EXTENSIONS_MANAGER_DRAW_H

/* our own puzzle piece, 4-bit indexes into kPalette, 0 = transparent */
static const uint8_t kEmArt[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xAA, 0xAA, 0xA1, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x1A, 0x99, 0x99, 0x9A, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x1A, 0x99, 0x99, 0x99, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x1A, 0x99, 0x99, 0x99, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x1A, 0x99, 0x99, 0x99, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x1A, 0x99, 0x99, 0x99, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x11, 0x11, 0x11, 0xA9, 0x99, 0x99, 0x99, 0xA1, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x1A, 0xAA, 0xAA, 0x99, 0x99, 0x99, 0x99, 0x9A, 0xAA, 0xAA, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x1A, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x1A, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x1A, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x11, 0x1A, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0xA9, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0xA1, 0x11, 0x10, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x1A, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x9A, 0xAA, 0xA1, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xA9, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xA9, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x9A, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xA9, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xA9, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x01, 0xA9, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x1A, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x00,
    0x00, 0x00, 0x00, 0x01, 0xA9, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x11, 0x10, 0x00,
    0x00, 0x00, 0x11, 0x1A, 0x99, 0x99, 0x11, 0x11, 0x1A, 0x99, 0x99, 0x99, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x1A, 0xA9, 0x99, 0x91, 0x00, 0x00, 0x01, 0xA9, 0x99, 0x99, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x1A, 0x99, 0x99, 0x10, 0x00, 0x00, 0x00, 0x1A, 0x99, 0x99, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x1A, 0x99, 0x91, 0x00, 0x00, 0x00, 0x00, 0x01, 0xA9, 0x99, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x1A, 0x99, 0x91, 0x00, 0x00, 0x00, 0x00, 0x01, 0xA9, 0x99, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static void em_draw_check(int left, int top, int checked, int greyed)
{
    int right = left + kEmCheckSize, bottom = top + kEmCheckSize;
    em_set(0xFF);
    em_box(top, left, bottom, right);
    em_set(greyed ? 0x88 : 0);
    if (greyed && em_mono()) { /* no grey: a dotted box and cross */
        for (int i = 0; i < kEmCheckSize; i += 2) {
            em_box(top, left + i, top + 1, left + i + 1);
            em_box(bottom - 1, left + i + 1, bottom, left + i + 2);
            em_box(top + i + 1, left, top + i + 2, left + 1);
            em_box(top + i, right - 1, top + i + 1, right);
        }
    } else {
        em_frame(top, left, bottom, right);
    }
    if (checked)
        for (int i = 2; i < kEmCheckSize - 2; i += greyed && em_mono() ? 2 : 1) {
            em_box(top + i, left + i, top + i + 1, left + i + 1);
            em_box(top + i, right - 1 - i, top + i + 1, right - i);
        }
}

static void em_draw_arrow(int top, int down)
{
    em_set(0xDD);
    em_box(top, kEmBarLeft, top + kEmArrow, kEmListRight);
    em_set(0);
    em_frame(top, kEmBarLeft, top + kEmArrow, kEmListRight);
    for (int i = 0; i < 5; i++) {
        int v = top + (down ? 10 - i : 5 + i);
        em_box(v, kEmBarLeft + 7 - i, v + 1, kEmBarLeft + 9 + i);
    }
}

/* The list box with its rows and, when there are more than fit, the scroll bar. list: NULL draws it empty. */
static void em_draw_list(const EmList *list, int top)
{
    int n = list ? list->count : 0, bar = em_max_top(n) > 0;
    int right = bar ? kEmBarLeft : kEmListRight - 1;
    em_set(0xFF);
    em_box(kEmListTop, kEmListLeft, kEmListBottom, kEmListRight);
    em_set(0);
    em_frame(kEmListTop, kEmListLeft, kEmListBottom, kEmListRight);
    em_small(1);
    for (int i = 0; i < kEmVisible && top + i < n; i++) {
        const EmItem *it = em_row(list, top + i);
        int y = kEmListTop + 1 + i * kEmRowHeight;
        char name[kEmNameBytes + 1], size[16];
        int len = it->name[0];
        for (int k = 0; k < len; k++)
            name[k] = (char)it->name[1 + k];
        name[len] = 0;
        em_format_size(size, it);
        em_draw_check(kEmCheckLeft, y + 2, it->enabled, em_locked(it));
        em_set(0);
        em_text(kEmNameLeft, y + 12, name, 0, kEmSizeRight - 52 - kEmNameLeft);
        em_text(kEmSizeRight, y + 12, size, 2, 0);
        em_text(kEmKindLeft, y + 12, em_kind(it->type, it->folder), 0, right - kEmKindLeft - 2);
    }
    em_small(0);
    if (!bar)
        return;
    em_set(0xBB);
    em_box(kEmListTop, kEmBarLeft, kEmListBottom, kEmListRight);
    em_set(0);
    em_frame(kEmListTop, kEmBarLeft, kEmListBottom, kEmListRight);
    em_draw_arrow(kEmListTop, 0);
    em_draw_arrow(kEmListBottom - kEmArrow, 1);
    int thumb = kEmTrackTop + em_thumb_offset(top, n, kEmTravel);
    em_set(0xEE);
    em_box(thumb, kEmBarLeft, thumb + kEmThumb, kEmListRight);
    em_set(0);
    em_frame(thumb, kEmBarLeft, thumb + kEmThumb, kEmListRight);
    for (int i = 5; i <= 9; i += 2)
        em_box(thumb + i, kEmBarLeft + 4, thumb + i + 1, kEmBarLeft + 12);
}

static void em_draw_button(int pressed)
{
    int l = kEmButtonLeft, t = kEmButtonTop, r = kEmButtonRight, b = kEmButtonBottom;
    em_set(pressed ? 0 : 0xDD);
    em_box(t + 2, l + 2, b - 2, r - 2);
    em_set(0);
    em_round(t, l, b, r);
    em_set(pressed ? 0xFF : 0);
    em_text((l + r) / 2, t + 14, "Restart", 1, 0);
}

static void em_draw_window(const EmList *list, int top)
{
    em_small(0);
    em_art(kEmArt, 12, 6);
    em_face_ink();
    em_text(52, 27, "Extensions Manager", 0, 0);
    em_set(em_mono() ? 0 : 0x88);
    em_box(43, 0, 44, kEmWidth);
    em_set(0xFF);
    em_box(44, 0, 45, kEmWidth);
    em_face_ink();
    em_small(1);
    em_text(kEmListLeft + 4, kEmListTop - 5, "On", 0, 0);
    em_text(kEmNameLeft, kEmListTop - 5, "Name", 0, 0);
    em_text(kEmSizeRight, kEmListTop - 5, "Size", 2, 0);
    em_text(kEmKindLeft, kEmListTop - 5, "Kind", 0, 0);
    em_draw_list(list, top);
    em_small(0);
    em_draw_button(0);
}
#endif /* EM_DRAW_RULES */
