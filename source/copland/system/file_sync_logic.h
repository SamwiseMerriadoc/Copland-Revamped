/* ---------------------------------------------------------------------------------------------------
 * file_sync_logic.h: what "File Synchronization" decides and draws, apart from the Toolbox: folder paths,
 * the preferences text, the date line, the list of pairs, the rows of "Choose Folder" and the two windows.
 * The walk that synchronizes is file_sync_engine.h.
 *
 * Plain C99, no Toolbox types (small_panel_rules.h). With SP_DRAW_RULES defined, after the primitives,
 * the drawing rules are compiled as well.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_FILE_SYNC_LOGIC_H
#define COPLAND_FILE_SYNC_LOGIC_H

#include <stdint.h>

#include "file_sync_engine.h"
#include "small_panel_names.h"

enum {
    kFsMaxPairs = 8,
    kFsPathBytes = 255,    /* a full path is what FSMakeFSSpec takes: a Pascal string */
    kFsPrefsMost = 4096,   /* the preferences file */
    kFsMaxRows = 256       /* volumes or folders in "Choose Folder" */
};

typedef struct {
    char left[kFsPathBytes + 1], right[kFsPathBytes + 1]; /* "Volume:folder:folder", or "Volume:" */
    uint32_t last;    /* seconds since 1904 of the last run without errors, or 0 */
    uint8_t missing;  /* a path does not resolve now */
} FsPair;

typedef struct {
    FsPair pair[kFsMaxPairs];
    int count;
} FsPairs;

/* ---- paths, built from the folder up to its volume ---- */
typedef struct {
    char text[kFsPathBytes + 1];
    int at; /* the path so far is text + at */
} FsPath;

static inline int fs_length(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

static inline void fs_path_start(FsPath *p)
{
    p->at = kFsPathBytes;
    p->text[kFsPathBytes] = 0;
}

/* The next name upwards (a Pascal string). -1: the path gets too long, or the name cannot be stored. */
static inline int fs_path_prepend(FsPath *p, const uint8_t *name)
{
    int n = name[0], colon = p->at < kFsPathBytes;
    if (!n || n > kFsNameBytes || n + colon > p->at)
        return -1;
    for (int i = 1; i <= n; i++)
        if (name[i] == 0 || name[i] == '\t' || name[i] == '\r' || name[i] == '\n' || name[i] == ':')
            return -1;
    if (colon)
        p->text[--p->at] = ':';
    p->at -= n;
    for (int i = 0; i < n; i++)
        p->text[p->at + i] = (char)name[1 + i];
    return 0;
}

/* The finished path; a volume's name alone gets its colon. */
static inline int fs_path_finish(const FsPath *p, char out[kFsPathBytes + 1])
{
    int n = 0, colon = 0;
    for (const char *s = p->text + p->at; *s; s++) {
        colon |= *s == ':';
        out[n++] = *s;
    }
    if (!n || (!colon && n >= kFsPathBytes))
        return -1;
    if (!colon)
        out[n++] = ':';
    out[n] = 0;
    return 0;
}

/* The last name of a path, as a Pascal string. */
static inline void fs_path_leaf(uint8_t out[kFsNameBytes + 1], const char *path)
{
    int end = fs_length(path), start;
    if (end && path[end - 1] == ':')
        end--;
    start = end;
    while (start && path[start - 1] != ':')
        start--;
    sp_name_copy(out, (const uint8_t *)path + start, end - start);
}

/* 1 if the two paths are one folder, or one is inside the other; A to Z without regard to case. */
static inline int fs_nested(const char *a, const char *b)
{
    int na = fs_length(a), nb = fs_length(b);
    if (na && a[na - 1] == ':')
        na--;
    if (nb && b[nb - 1] == ':')
        nb--;
    int n = na < nb ? na : nb;
    for (int i = 0; i < n; i++) {
        int x = (uint8_t)a[i], y = (uint8_t)b[i];
        if (x >= 'A' && x <= 'Z')
            x += 'a' - 'A';
        if (y >= 'A' && y <= 'Z')
            y += 'a' - 'A';
        if (x != y)
            return 0;
    }
    return na == nb || (na < nb ? b[n] : a[n]) == ':';
}

/* ---- preferences: "pair=<path>\t<path>\t<seconds>\n" ---- */
/* A path of a preferences line, from buf[at] to the next tab; the index of the tab, or -1. */
static inline int fs_prefs_path(const char *buf, int n, int at, char out[kFsPathBytes + 1])
{
    int len = 0, colon = 0;
    for (; at < n && buf[at] != '\t'; at++) {
        if (len >= kFsPathBytes || buf[at] == 0 || buf[at] == '\r' || buf[at] == '\n')
            return -1;
        colon |= buf[at] == ':';
        out[len++] = buf[at];
    }
    out[len] = 0;
    return at < n && colon && out[0] != ':' ? at : -1;
}

/* The good lines among the first kFsPrefsMost bytes; at most kFsMaxPairs pairs. */
static inline void fs_prefs_parse(const char *buf, int n, FsPairs *pairs)
{
    static const char key[] = "pair=";
    int cut = n >= kFsPrefsMost, at = 0;
    if (n > kFsPrefsMost)
        n = kFsPrefsMost;
    pairs->count = 0;
    while (at < n && pairs->count < kFsMaxPairs) {
        int end = at, i = at, k = 0;
        while (end < n && buf[end] != '\n' && buf[end] != '\r')
            end++;
        while (key[k] && i < end && buf[i] == key[k])
            i++, k++;
        if (!key[k] && (end < n || !cut)) {
            FsPair *p = &pairs->pair[pairs->count];
            int tab = fs_prefs_path(buf, end, i, p->left);
            int second = tab < 0 ? -1 : fs_prefs_path(buf, end, tab + 1, p->right);
            if (second >= 0 && second + 1 < end) {
                uint32_t value = 0;
                for (i = second + 1; i < end && buf[i] >= '0' && buf[i] <= '9'; i++) {
                    uint32_t digit = (uint32_t)(buf[i] - '0');
                    if (value > (0xFFFFFFFFu - digit) / 10u)
                        break;
                    value = value * 10u + digit;
                }
                if (i == end) {
                    p->last = value;
                    p->missing = 0;
                    pairs->count++;
                }
            }
        }
        at = end + 1;
    }
}

/* The file's text in out[kFsPrefsMost]; its length, or -1 if the pairs do not fit. */
static inline int fs_prefs_write(char *out, const FsPairs *pairs)
{
    int at = 0;
    for (int i = 0; i < pairs->count; i++) {
        const FsPair *p = &pairs->pair[i];
        /* "pair=", two tabs, ten digits and the line end */
        if (at + fs_length(p->left) + fs_length(p->right) + 18 > kFsPrefsMost)
            return -1;
        at = sm_put(out, at, "pair=");
        at = sm_put(out, at, p->left);
        out[at++] = '\t';
        at = sm_put(out, at, p->right);
        out[at++] = '\t';
        at = sm_put_dec(out, at, p->last);
        out[at++] = '\n';
    }
    return at;
}

/* ---- the two text lines ---- */
/* "M/D/YYYY  H:MM" of the clock's seconds since 1904, or an em dash (MacRoman) for 0. */
static inline void fs_date_text(char out[32], uint32_t seconds)
{
    static const uint8_t days_in[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    uint32_t days = seconds / 86400u, rest = seconds % 86400u;
    int year = 1904, month = 0, at = 0;
    if (!seconds) {
        out[0] = (char)0xD1;
        out[1] = 0;
        return;
    }
    for (;;) { /* 1904 to 2040: every fourth year leaps */
        uint32_t length = year % 4 ? 365u : 366u;
        if (days < length)
            break;
        days -= length;
        year++;
    }
    for (;;) {
        uint32_t length = days_in[month] + (month == 1 && year % 4 == 0 ? 1u : 0u);
        if (days < length)
            break;
        days -= length;
        month++;
    }
    at = sm_put_dec(out, at, (uint32_t)month + 1u);
    out[at++] = '/';
    at = sm_put_dec(out, at, days + 1u);
    out[at++] = '/';
    at = sm_put_dec(out, at, (uint32_t)year);
    at = sm_put(out, at, "  ");
    at = sm_put_dec(out, at, rest / 3600u);
    out[at++] = ':';
    out[at++] = (char)('0' + rest / 600u % 6u);
    out[at++] = (char)('0' + rest / 60u % 10u);
    out[at] = 0;
}

static inline int fs_put_count(char *out, int at, const char *label, int32_t value)
{
    at = sm_put(out, at, label);
    return sm_put_dec(out, at, value > 99999 ? 99999u : (uint32_t)value);
}

static inline void fs_counts_text(char out[64], const FsCounts *c)
{
    int at = fs_put_count(out, 0, "Copied: ", c->left_to_right + c->right_to_left);
    at = fs_put_count(out, at, "  Folders: ", c->folders);
    at = fs_put_count(out, at, "  Conflicts: ", c->conflicts);
    at = fs_put_count(out, at, "  Errors: ", c->errors);
    out[at] = 0;
}

/* ---- a list with a scroll bar: `top` is the first row shown, n the number of rows ---- */
typedef struct {
    int16_t left, top, right, bottom, row_height, visible;
} FsList;

static const FsList kFsPairList = {19, 70, 412, 152, 20, 4};
static const FsList kFsRowList = {10, 40, 422, 204, 18, 9};

enum { kFsBarWide = 16, kFsArrow = 16, kFsThumb = 16 };
enum { kFsPartNone, kFsPartUp, kFsPartPageUp, kFsPartThumb, kFsPartPageDown, kFsPartDown };

static inline int fs_max_top(const FsList *l, int n)
{
    return n > l->visible ? n - l->visible : 0;
}

static inline int fs_clamp_top(const FsList *l, int top, int n)
{
    int most = fs_max_top(l, n);
    return top < 0 ? 0 : top > most ? most : top;
}

static inline int fs_travel(const FsList *l)
{
    return l->bottom - l->top - 2 * kFsArrow - kFsThumb;
}

static inline int fs_thumb_top(const FsList *l, int top, int n)
{
    int most = fs_max_top(l, n);
    return l->top + kFsArrow + (most ? (fs_clamp_top(l, top, n) * fs_travel(l) + most / 2) / most : 0);
}

/* The top row for a thumb dragged `offset` below the upper arrow. */
static inline int fs_top_at(const FsList *l, int offset, int n)
{
    int travel = fs_travel(l);
    offset = offset < 0 ? 0 : offset > travel ? travel : offset;
    return (offset * fs_max_top(l, n) + travel / 2) / travel;
}

static inline int fs_bar_part(const FsList *l, int h, int v, int top, int n)
{
    if (!fs_max_top(l, n) || h < l->right - kFsBarWide || h >= l->right || v < l->top || v >= l->bottom)
        return kFsPartNone;
    if (v < l->top + kFsArrow)
        return kFsPartUp;
    if (v >= l->bottom - kFsArrow)
        return kFsPartDown;
    int thumb = fs_thumb_top(l, top, n);
    return v < thumb ? kFsPartPageUp : v < thumb + kFsThumb ? kFsPartThumb : kFsPartPageDown;
}

static inline int fs_scrolled(const FsList *l, int part, int top, int n)
{
    int page = l->visible - 1;
    int by = part == kFsPartUp ? -1 : part == kFsPartDown ? 1 : part == kFsPartPageUp ? -page
             : part == kFsPartPageDown ? page : 0;
    return fs_clamp_top(l, top + by, n);
}

/* The row (an index into all n) at (h, v), or -1. */
static inline int fs_row_at(const FsList *l, int h, int v, int top, int n)
{
    int right = fs_max_top(l, n) ? l->right - kFsBarWide : l->right - 1;
    if (h <= l->left || h >= right || v <= l->top || v >= l->top + 1 + l->visible * l->row_height)
        return -1;
    int i = top + (v - l->top - 1) / l->row_height;
    return i < n ? i : -1;
}

/* The smallest top that shows row i. */
static inline int fs_showing(const FsList *l, int i, int top, int n)
{
    if (i < top)
        top = i;
    if (i >= top + l->visible)
        top = i - l->visible + 1;
    return fs_clamp_top(l, top, n);
}

/* ---- push buttons ---- */
typedef struct {
    int16_t left, top, right, bottom;
} FsButton;

enum { kFsAdd, kFsRemove, kFsSync, kFsMainButtons };
enum { kFsUp, kFsCancel, kFsChoose, kFsChooseButtons };
static const FsButton kFsMain[kFsMainButtons] = {{19, 162, 89, 184}, {99, 162, 179, 184}, {262, 162, 412, 184}};
static const FsButton kFsPick[kFsChooseButtons] = {{10, 9, 70, 31}, {250, 214, 330, 236}, {342, 214, 422, 236}};

enum {
    kFsHeight = 250,
    kFsChooseHeight = 246,
    kFsLastMid = 212, /* the baseline of "Last synchronized:" */
    kFsStatusMid = 236,
    kFsNameLeft = 25,
    kFsNameWidth = 164,
    kFsArrowMid = 208,
    kFsOtherLeft = 228,
    kFsOtherWidth = 164
};

/* The button at (h, v), or -1. */
static inline int fs_button_at(const FsButton *b, int n, int h, int v)
{
    for (int i = 0; i < n; i++)
        if (h >= b[i].left && h < b[i].right && v >= b[i].top && v < b[i].bottom)
            return i;
    return -1;
}

/* Remove and Synchronize Now need a selected row, Add a free place. */
static inline int fs_main_active(int button, int count, int selected)
{
    return button == kFsAdd ? count < kFsMaxPairs : selected >= 0 && selected < count;
}

/* ---- the rows of "Choose Folder" ---- */
typedef struct {
    uint8_t name[kFsNameBytes + 1];
    int16_t vref;
    int32_t dir;
} FsRow;

typedef struct {
    FsRow row[kFsMaxRows];
    uint16_t order[kFsMaxRows];
    int count;
} FsRows;

static inline int fs_rows_add(FsRows *rows, const uint8_t *name, int16_t vref, int32_t dir)
{
    if (rows->count >= kFsMaxRows)
        return 0;
    FsRow *r = &rows->row[rows->count];
    sp_name_copy(r->name, name + 1, name[0]);
    r->vref = vref;
    r->dir = dir;
    rows->order[rows->count] = (uint16_t)rows->count;
    rows->count++;
    return 1;
}

static inline void fs_rows_sort(FsRows *rows)
{
    sp_name_sort(rows->order, rows->count, rows->row[0].name, (int)sizeof rows->row[0]);
}

static inline const FsRow *fs_row(const FsRows *rows, int i)
{
    return &rows->row[rows->order[i]];
}

enum { kFsIdle, kFsBusy, kFsDone };

#endif /* COPLAND_FILE_SYNC_LOGIC_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_FILE_SYNC_DRAW_H)
#define COPLAND_FILE_SYNC_DRAW_H
#include "small_panel_names.h"

/* our own two folders and arrows, 4-bit indexes into kPalette, 0 = transparent */
static const uint8_t kFileSyncArt[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0xAA, 0xAA, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0x10, 0x01, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00,
    0x01, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0x10, 0x01, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00,
    0x01, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0x10, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x01, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0x10, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x01, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0x10, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x01, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0x10, 0x00, 0x00, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00,
    0x01, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0x10, 0x00, 0x00, 0x01, 0x11, 0x10, 0x00, 0x00, 0x00,
    0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x11, 0x10, 0x00, 0x00, 0x01, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x00, 0x00, 0x01, 0x66, 0x66, 0x10, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x01, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x01, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x01, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x10, 0x01, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x10, 0x01, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static inline void fs_button(const FsButton *b, const char *title, int active, int pressed)
{
    if (!active) {
        sp_set(0xDD);
        sp_box(b->top, b->left, b->bottom, b->right);
        sp_button_off(b->top, b->left, b->bottom, b->right, title);
        return;
    }
    sp_set(0xDD);
    sp_box(b->top, b->left, b->bottom, b->right);
    sp_set(pressed ? 0x55 : 0xFF);
    sp_box(b->top + 1, b->left + 1, b->bottom - 1, b->right - 1);
    sp_set(0);
    sp_round(b->top, b->left, b->bottom, b->right);
    sp_set(pressed ? 0xFF : 0);
    sp_text((b->left + b->right) / 2, (b->top + b->bottom) / 2 + 4, title, 1);
}

static inline void fs_draw_arrow_box(const FsList *l, int top, int down)
{
    int left = l->right - kFsBarWide;
    sp_set(0xDD);
    sp_box(top, left, top + kFsArrow, l->right);
    sp_set(0);
    sp_frame(top, left, top + kFsArrow, l->right);
    for (int i = 0; i < 5; i++) {
        int v = top + (down ? 10 - i : 5 + i);
        sp_box(v, left + 7 - i, v + 1, left + 9 + i);
    }
}

/* The white box of a list and, when there are more rows than fit, its scroll bar. */
static inline void fs_draw_frame(const FsList *l, int top, int n)
{
    int left = l->right - kFsBarWide;
    sp_set(0xFF);
    sp_box(l->top, l->left, l->bottom, l->right);
    sp_set(0);
    sp_frame(l->top, l->left, l->bottom, l->right);
    if (!fs_max_top(l, n))
        return;
    sp_set(0xBB);
    sp_box(l->top, left, l->bottom, l->right);
    sp_set(0);
    sp_frame(l->top, left, l->bottom, l->right);
    fs_draw_arrow_box(l, l->top, 0);
    fs_draw_arrow_box(l, l->bottom - kFsArrow, 1);
    int thumb = fs_thumb_top(l, top, n);
    sp_set(0xEE);
    sp_box(thumb, left, thumb + kFsThumb, l->right);
    sp_set(0);
    sp_frame(thumb, left, thumb + kFsThumb, l->right);
}

/* The arrow with two heads, its middle at (h, v). */
static inline void fs_draw_both_ways(int h, int v)
{
    sp_box(v - 1, h - 9, v + 1, h + 9);
    for (int i = 0; i < 6; i++) {
        sp_box(v - 1 - i, h - 12 + i, v + 1 + i, h - 11 + i);
        sp_box(v - 1 - i, h + 11 - i, v + 1 + i, h + 12 - i);
    }
}

static void fs_draw_list(const FsPairs *pairs, int selected, int top)
{
    const FsList *l = &kFsPairList;
    int n = pairs->count, right = fs_max_top(l, n) ? l->right - kFsBarWide : l->right - 1;
    fs_draw_frame(l, top, n);
    for (int at = 0; at < l->visible && top + at < n; at++) {
        const FsPair *p = &pairs->pair[top + at];
        int y = l->top + 1 + at * l->row_height, on = top + at == selected;
        uint8_t name[kFsNameBytes + 1];
        char words[kFsNameBytes + 1];
        if (on) {
            sp_set(0x55);
            sp_box(y, l->left + 1, y + l->row_height, right);
        }
        if (p->missing) {
            if (on)
                sp_set(0xBB);
            else
                sp_ink();
        } else {
            sp_set(on ? 0xFF : 0);
        }
        fs_path_leaf(name, p->left);
        sp_fit(words, name, kFsNameWidth);
        sp_text(kFsNameLeft, y + 14, words, 0);
        fs_path_leaf(name, p->right);
        sp_fit(words, name, kFsOtherWidth);
        sp_text(kFsOtherLeft, y + 14, words, 0);
        sp_set(on ? 0xFF : 0);
        fs_draw_both_ways(kFsArrowMid, y + l->row_height / 2);
    }
}

static inline void fs_draw_buttons(const FsPairs *pairs, int selected)
{
    static const char *const titles[kFsMainButtons] = {"Add\xC9", "Remove", "Synchronize Now"};
    for (int i = 0; i < kFsMainButtons; i++) /* Synchronize Now without a row only beeps: it looks the same */
        fs_button(&kFsMain[i], titles[i], i == kFsSync || fs_main_active(i, pairs->count, selected), 0);
}

/* "Last synchronized:" and the line below it. */
static void fs_draw_lines(const FsPairs *pairs, int selected, int status, const FsCounts *counts)
{
    char words[64];
    sp_set(0xDD);
    sp_box(kFsLastMid - 14, 0, kFsHeight, kSpWidth);
    sp_set(0);
    sp_text(19, kFsLastMid, "Last synchronized:", 0);
    fs_date_text(words, selected >= 0 && selected < pairs->count ? pairs->pair[selected].last : 0);
    sp_text(172, kFsLastMid, words, 0);
    sp_small(1);
    if (status == kFsBusy) {
        sp_text(19, kFsStatusMid, "Synchronizing\xC9", 0);
    } else if (status == kFsDone) {
        fs_counts_text(words, counts);
        sp_text(19, kFsStatusMid, words, 0);
    }
    sp_small(0);
}

static void fs_draw_window(const FsPairs *pairs, int selected, int top, int status, const FsCounts *counts)
{
    sp_small(0);
    sp_header(kFileSyncArt, "File Synchronization");
    sp_group_box(58, 196, "Pairs");
    fs_draw_list(pairs, selected, top);
    fs_draw_buttons(pairs, selected);
    fs_draw_lines(pairs, selected, status, counts);
}

static void fs_draw_rows(const FsRows *rows, int selected, int top)
{
    const FsList *l = &kFsRowList;
    int n = rows ? rows->count : 0, right = fs_max_top(l, n) ? l->right - kFsBarWide : l->right - 1;
    fs_draw_frame(l, top, n);
    for (int at = 0; at < l->visible && top + at < n; at++) {
        const FsRow *r = fs_row(rows, top + at);
        int y = l->top + 1 + at * l->row_height, on = top + at == selected;
        char words[kFsNameBytes + 1];
        if (on) {
            sp_set(0x55);
            sp_box(y, l->left + 1, y + l->row_height, right);
        }
        /* a small folder */
        sp_set(0);
        sp_box(y + 3, 16, y + 6, 22);
        sp_box(y + 5, 16, y + 15, 31);
        sp_set(0xBB);
        sp_box(y + 6, 17, y + 14, 30);
        sp_set(on ? 0xFF : 0);
        sp_fit(words, r->name, 340);
        sp_text(38, y + 13, words, 0);
    }
}

/* where: the open folder's name, NULL at the list of volumes, where Up and Choose are inactive. */
static void fs_draw_choose(const FsRows *rows, int selected, int top, const uint8_t *where)
{
    char words[kFsNameBytes + 1];
    sp_small(0);
    fs_button(&kFsPick[kFsUp], "Up", where != 0, 0);
    sp_set(0);
    if (where)
        sp_fit(words, where, 330);
    sp_text(84, 25, where ? words : "Volumes", 0);
    fs_draw_rows(rows, selected, top);
    fs_button(&kFsPick[kFsCancel], "Cancel", 1, 0);
    fs_button(&kFsPick[kFsChoose], "Choose", where != 0, 0);
}
#endif /* SP_DRAW_RULES */
