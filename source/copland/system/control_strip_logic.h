/* ---------------------------------------------------------------------------------------------------
 * control_strip_logic.h: what the Control Strip library, the resident helper (menu bar clock and strip) and
 * the "Control Strip" panel decide, apart from the Toolbox: the two preferences files, the clock's text,
 * the positions on the screen and which files of "Control Strip Modules" are modules.
 *
 * Plain C99, no Toolbox types: the PowerPC programs and the host test compile the same text.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_CONTROL_STRIP_LOGIC_H
#define COPLAND_CONTROL_STRIP_LOGIC_H

#include <stdint.h>

/* The names, as Pascal strings: the length is written apart, so that no letter can join a hex escape. */
#define CS_PREFS_NAME "\x19" "Control Strip Preferences"
#define CS_CLOCK_PREFS_NAME "\x17" "Date & Time Preferences"
#define CS_MODULES_FOLDER "\x15" "Control Strip Modules"
#define CS_MODULE_EXPORT "\x12" "ControlStripModule"

enum {
    kCsPrefsBytes = 256,
    kCsDefaultFont = 3, /* Geneva */
    kCsDefaultSize = 9,
    kCsMaxModules = 12,
    kCsStripHigh = 22,
    kCsTabWide = 16,
    kCsMaxModuleWide = 160,
    /* the menu bar's right part, from the screen's right edge to the clock: the keyboard flag and "Help"
     * start 70 pixels from the edge on the 640 x 480 screen (run 20261224_141243_cmp_start1), and a gap */
    kCsClockPad = 4
};

typedef struct {
    int visible;   /* the strip: hidden unless set */
    int collapsed; /* only the tab */
    int font, size;
    int hotmod, hotcode, hotkeyon; /* stored for programs that set them; nothing acts on them */
    int load68k;                   /* 68K 'sdev' modules; off until the probe has passed */
} CsPrefs;

typedef struct {
    int clock, seconds, weekday, h24, flash;
} CsClockPrefs;

typedef struct {
    int16_t top, left, bottom, right;
} CsRect;

static inline void cs_prefs_default(CsPrefs *p)
{
    p->visible = 0;
    p->collapsed = 0;
    p->font = kCsDefaultFont;
    p->size = kCsDefaultSize;
    p->hotmod = p->hotcode = p->hotkeyon = 0;
    p->load68k = 0;
}

static inline void cs_clock_default(CsClockPrefs *p)
{
    p->clock = 1;
    p->seconds = p->weekday = p->h24 = p->flash = 0;
}

/* The number of the last line "key=N" of buf[0..n), or -1. N is 1 to 5 digits and ends the line. */
static inline int32_t cs_value(const char *buf, int n, const char *key)
{
    int32_t found = -1;
    int at = 0;
    if (n > kCsPrefsBytes)
        n = kCsPrefsBytes;
    while (at < n) {
        int i = at, k = 0, digits = 0;
        int32_t value = 0;
        while (key[k] && i < n && buf[i] == key[k])
            i++, k++;
        if (!key[k] && i < n && buf[i] == '=') {
            for (i++; i < n && buf[i] >= '0' && buf[i] <= '9' && digits < 6; i++, digits++)
                value = value * 10 + (buf[i] - '0');
            if (digits >= 1 && digits <= 5 && i < n && (buf[i] == '\n' || buf[i] == '\r'))
                found = value;
        }
        while (at < n && buf[at] != '\n' && buf[at] != '\r')
            at++;
        at++;
    }
    return found;
}

static inline void cs_take(const char *buf, int n, const char *key, int low, int high, int *out)
{
    int32_t v = cs_value(buf, n, key);
    if (v >= low && v <= high)
        *out = (int)v;
}

/* Missing and impossible values keep their defaults. */
static inline void cs_prefs_parse(const char *buf, int n, CsPrefs *p)
{
    cs_prefs_default(p);
    cs_take(buf, n, "visible", 0, 1, &p->visible);
    cs_take(buf, n, "collapsed", 0, 1, &p->collapsed);
    cs_take(buf, n, "font", 0, 32767, &p->font);
    cs_take(buf, n, "size", 6, 24, &p->size);
    cs_take(buf, n, "hotmod", 0, 32767, &p->hotmod);
    cs_take(buf, n, "hotcode", 0, 127, &p->hotcode);
    cs_take(buf, n, "hotkeyon", 0, 1, &p->hotkeyon);
    cs_take(buf, n, "load68k", 0, 1, &p->load68k);
}

static inline int cs_line(char *out, int at, const char *key, int32_t value)
{
    char digits[11];
    int n = 0;
    uint32_t v = value < 0 ? 0u : (uint32_t)value;
    while (*key)
        out[at++] = *key++;
    out[at++] = '=';
    do {
        digits[n++] = (char)('0' + (int)(v % 10u));
        v /= 10u;
    } while (v);
    while (n)
        out[at++] = digits[--n];
    out[at++] = '\n';
    return at;
}

/* The whole file; out has kCsPrefsBytes. Returns the length. */
static inline int cs_prefs_format(const CsPrefs *p, char *out)
{
    int at = 0;
    at = cs_line(out, at, "visible", p->visible);
    at = cs_line(out, at, "collapsed", p->collapsed);
    at = cs_line(out, at, "font", p->font);
    at = cs_line(out, at, "size", p->size);
    at = cs_line(out, at, "hotmod", p->hotmod);
    at = cs_line(out, at, "hotcode", p->hotcode);
    at = cs_line(out, at, "hotkeyon", p->hotkeyon);
    at = cs_line(out, at, "load68k", p->load68k);
    return at;
}

/* The keys of "Date & Time Preferences" that the clock reads. */
static inline void cs_clock_parse(const char *buf, int n, CsClockPrefs *p)
{
    cs_clock_default(p);
    cs_take(buf, n, "clock", 0, 1, &p->clock);
    cs_take(buf, n, "seconds", 0, 1, &p->seconds);
    cs_take(buf, n, "weekday", 0, 1, &p->weekday);
    cs_take(buf, n, "h24", 0, 1, &p->h24);
    cs_take(buf, n, "flash", 0, 1, &p->flash);
}

/* The clock's text for the seconds since 1904-01-01 00:00 (a Friday), as a Pascal string of at most 20
 * characters. colon 0 puts a space where the separators are (the flashing). */
static inline void cs_clock_text(uint32_t seconds, const CsClockPrefs *p, int colon, uint8_t out[24])
{
    static const char days[7][4] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    uint32_t rest = seconds % 86400u;
    int hour = (int)(rest / 3600u), minute = (int)(rest / 60u % 60u), second = (int)(rest % 60u);
    int n = 0, shown = hour;
    char sep = colon ? ':' : ' ';
    if (p->weekday) {
        const char *d = days[(seconds / 86400u + 5u) % 7u];
        while (*d)
            out[1 + n++] = (uint8_t)*d++;
        out[1 + n++] = ' ';
    }
    if (!p->h24)
        shown = hour % 12 ? hour % 12 : 12;
    if (shown >= 10 || p->h24)
        out[1 + n++] = (uint8_t)('0' + shown / 10);
    out[1 + n++] = (uint8_t)('0' + shown % 10);
    out[1 + n++] = (uint8_t)sep;
    out[1 + n++] = (uint8_t)('0' + minute / 10);
    out[1 + n++] = (uint8_t)('0' + minute % 10);
    if (p->seconds) {
        out[1 + n++] = (uint8_t)sep;
        out[1 + n++] = (uint8_t)('0' + second / 10);
        out[1 + n++] = (uint8_t)('0' + second % 10);
    }
    if (!p->h24) {
        out[1 + n++] = ' ';
        out[1 + n++] = (uint8_t)(hour < 12 ? 'A' : 'P');
        out[1 + n++] = 'M';
    }
    out[0] = (uint8_t)n;
}

/* The clock's window in the menu bar: below the bar's top line, above its two bottom lines, its right edge
 * at right (where cs_bar_room found room). 0 when the bar is hidden or too low, or the screen too narrow. */
static inline int cs_clock_rect(const CsRect *screen, int mbar, int text_width, int right, CsRect *r)
{
    int left = right - text_width - 2 * kCsClockPad;
    if (mbar < 16 || text_width <= 0 || left < screen->left + 120)
        return 0;
    r->top = (int16_t)(screen->top + 1);
    r->bottom = (int16_t)(screen->top + mbar - 2);
    r->left = (int16_t)left;
    r->right = (int16_t)right;
    return 1;
}

/* A module's width as the strip takes it: 0 (not shown) to kCsMaxModuleWide. */
static inline int cs_module_width(long asked)
{
    return asked < 0 ? 0 : asked > kCsMaxModuleWide ? kCsMaxModuleWide : (int)asked;
}

/* 1 if the point (v, h) lies in r. */
static inline int cs_in_rect(const CsRect *r, int v, int h)
{
    return v >= r->top && v < r->bottom && h >= r->left && h < r->right;
}

/* The strip's window at the bottom left of the screen. Collapsed or without modules: the tab alone. */
static inline void cs_strip_rect(const CsRect *screen, const int *width, int n, int collapsed, CsRect *r)
{
    int wide = kCsTabWide;
    if (!collapsed)
        for (int i = 0; i < n; i++)
            wide += width[i] ? width[i] + 1 : 0; /* a separating line */
    if (wide > screen->right - screen->left - 2)
        wide = screen->right - screen->left - 2;
    r->left = (int16_t)(screen->left + 1);
    r->right = (int16_t)(r->left + wide);
    r->bottom = (int16_t)(screen->bottom - 1);
    r->top = (int16_t)(r->bottom - kCsStripHigh);
}

/* Module i's rectangle inside the window (local coordinates). */
static inline void cs_module_rect(const int *width, int i, CsRect *r)
{
    int left = 0;
    for (int k = 0; k < i; k++)
        left += width[k] ? width[k] + 1 : 0;
    r->left = (int16_t)left;
    r->right = (int16_t)(left + width[i]);
    r->top = 0;
    r->bottom = kCsStripHigh;
}

/* What is at h (local): the module's index, n for the tab at the right end, or -1. wide: the window's. */
static inline int cs_strip_hit(const int *width, int n, int wide, int h)
{
    if (h >= wide - kCsTabWide && h < wide)
        return n;
    for (int i = 0; i < n; i++) {
        CsRect r;
        cs_module_rect(width, i, &r);
        if (width[i] && h >= r.left && h < r.right && h < wide - kCsTabWide)
            return i;
    }
    return -1;
}

/* 1 if the name a comes before b: ASCII letters without their case, the rest by value. */
static inline int cs_name_before(const uint8_t *a, const uint8_t *b)
{
    int n = a[0] < b[0] ? a[0] : b[0];
    for (int i = 1; i <= n; i++) {
        int x = a[i], y = b[i];
        if (x >= 'a' && x <= 'z')
            x -= 32;
        if (y >= 'a' && y <= 'z')
            y -= 32;
        if (x != y)
            return x < y;
    }
    return a[0] < b[0];
}

/* How a module file is run: 1 native (its data fork is a PEF), 2 the 68K 'sdev' resource (only with
 * load68k), 0 not at all. */
static inline int cs_module_kind(const uint8_t *head, int n, int load68k)
{
    if (n >= 8 && head[0] == 'J' && head[1] == 'o' && head[2] == 'y' && head[3] == '!' && head[4] == 'p' &&
        head[5] == 'e' && head[6] == 'f' && head[7] == 'f')
        return 1;
    return n == 0 && load68k ? 2 : 0;
}

/* The 'STR#' list p[0..size): item `which` (from 1) into out as a Pascal string; empty when there is none. */
static inline void cs_list_string(const uint8_t *p, int32_t size, int which, uint8_t out[256])
{
    int32_t at = 2;
    int count;
    out[0] = 0;
    if (size < 2)
        return;
    count = p[0] << 8 | p[1];
    if (which < 1 || which > count)
        return;
    for (int i = 1; at < size; i++) {
        int len = p[at];
        if (at + 1 + len > size)
            return;
        if (i == which) {
            for (int k = 0; k <= len; k++)
                out[k] = p[at + k];
            return;
        }
        at += 1 + len;
    }
}

/* Bar graphs: bars 2 pixels wide with 1 between. */
static inline int cs_bar_width(int bars)
{
    return bars > 0 ? 3 * bars - 1 : 0;
}

/* ---- the pop-up menu (our own: D11E4's Menus sets up no menu list and no menu windows for a program that
 * is background only, and the strip's modules run in one) ---- */
enum {
    kCsPopupItemHigh = 16,
    kCsPopupMaxItems = 64,
    kCsPopupTicks = 1800 /* 30 s: an untouched or stuck menu goes away by itself */
};

/* The height of one item, so that all of them fit on the screen. */
static inline int cs_popup_item_high(const CsRect *screen, int count)
{
    int high = count > 0 ? (screen->bottom - screen->top - 4) / count : kCsPopupItemHigh;
    return high > kCsPopupItemHigh ? kCsPopupItemHigh : high < 1 ? 1 : high;
}

/* The menu's window for a module whose top left corner is at (top, left): above it, pushed back onto the
 * screen where it does not fit. A frame of one pixel is inside. */
static inline void cs_popup_rect(const CsRect *screen, int top, int left, int wide, int count, int item_high,
                                 CsRect *r)
{
    int high = count * item_high + 2, bottom = top > screen->bottom - 1 ? screen->bottom - 1 : top;
    if (bottom - high < screen->top + 1)
        bottom = screen->top + 1 + high;
    if (left + wide > screen->right - 1)
        left = screen->right - 1 - wide;
    if (left < screen->left + 1)
        left = screen->left + 1;
    r->bottom = (int16_t)bottom;
    r->top = (int16_t)(bottom - high);
    r->left = (int16_t)left;
    r->right = (int16_t)(left + wide);
}

/* The item (from 1) at (v, h) in the window's own coordinates, or 0. */
static inline int cs_popup_item(int wide, int count, int item_high, int v, int h)
{
    if (h < 0 || h >= wide || v < 1 || v >= 1 + count * item_high)
        return 0;
    return (v - 1) / item_high + 1;
}

/* One menu that is open. The click that opened it may still be held (opening): a release over an item
 * chooses it, a release anywhere else leaves the menu open for a second click. */
typedef struct {
    int phase, seen_down; /* phase 0 opening, 1 open, 2 pressed */
    int was_down, still;  /* for cs_track_poll; set was_down and stamp when the menu opens */
    uint32_t stamp;
} CsTrack;

/* down: the mouse button; item: the item under the pointer or 0. -1 to go on, else the choice (0: none). */
static inline int cs_track_step(CsTrack *t, int down, int item)
{
    if (t->phase == 0) {
        if (down) {
            t->seen_down = 1;
            return -1;
        }
        if (t->seen_down && item > 0)
            return item;
        t->phase = 1;
    } else if (t->phase == 1) {
        if (down)
            t->phase = 2;
    } else if (!down) {
        return item;
    }
    return -1;
}

/* cs_track_step for a button that is only looked at: a click that was over between two looks (the program in
 * front kept the processor while the button was down) shows only in the time of the last button event, the
 * stamp. It counts when it was beside every item, and only once the stamp has been seen to stand still. */
static inline int cs_track_poll(CsTrack *t, int down, uint32_t stamp, int item)
{
    int idle = !down && !t->was_down, moved = stamp != t->stamp, missed = idle && moved && t->still;
    t->still = idle && !moved;
    t->was_down = down;
    t->stamp = stamp;
    if (missed && item == 0) {
        int choice = cs_track_step(t, 1, 0);
        return choice >= 0 ? choice : cs_track_step(t, 0, 0);
    }
    return cs_track_step(t, down, item);
}

#endif /* COPLAND_CONTROL_STRIP_LOGIC_H */
