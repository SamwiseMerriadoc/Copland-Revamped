/* ---------------------------------------------------------------------------------------------------
 * theming_studio_logic.h: what "Theming Studio" decides apart from the Toolbox: the colors and strengths it
 * offers, the name field, the layout and hit testing, and the order of the file operations when a theme is
 * made, with the reason shown when one of them fails.
 *
 * Plain C99, no Toolbox types. The includer defines the ts_io_* functions declared below (the program on
 * the File Manager, the host test on a fake).
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_THEMING_STUDIO_LOGIC_H
#define COPLAND_THEMING_STUDIO_LOGIC_H

#include <stdint.h>

#include "theme_recolor.h"

enum {
    kTsWidth = 432,
    kTsHeight = 406,
    kTsNameMax = 31,
    kTsForkMax = 0x40000,   /* the largest theme resource fork taken (256 KB; Apple's are about 110 KB) */
    kTsSpare = 0x8000,      /* room asked for besides the fork */
    /* the list of themes */
    kTsListLeft = 108,
    kTsListTop = 10,
    kTsListRight = 380,
    kTsRowHigh = 16,
    kTsRows = 3,
    kTsListBottom = kTsListTop + kTsRows * kTsRowHigh + 2,
    kTsArrowLeft = 390,
    kTsArrowMid = kTsListTop + 25,
    /* what a color applies to: a row of radio buttons */
    kTsApplies = 4,
    kTsAppliesMid = 88,
    /* the swatches */
    kTsSwatches = 8,
    kTsOther = kTsSwatches, /* the color chosen with "Other..." */
    kTsOriginal = -1,       /* the theme's own color */
    kTsSwatchLeft = 24,
    kTsSwatchStep = 49,
    kTsSwatchTop = 102,
    kTsSwatchWide = 32,
    kTsSwatchHigh = 20,
    /* "Other..." and "Original" */
    kTsOtherLeft = 24,
    kTsOtherTop = 148,
    kTsOtherRight = 104,
    kTsOtherBottom = 166,
    kTsOriginalLeft = 116,
    kTsOriginalRight = 196,
    /* strength */
    kTsStrengths = 3,
    kTsStrengthMid = 190,
    /* the preview's "256 Colors" check box */
    kTsScreenLeft = 300,
    kTsScreenMid = 306,
    kTsScreenWide = 104,
    /* the name field */
    kTsNameLeft = 108,
    kTsNameTop = 342,
    kTsNameRight = 420,
    kTsNameBottom = 362,
    /* "Make Theme" */
    kTsMakeLeft = 304,
    kTsMakeTop = 374,
    kTsMakeRight = 416,
    kTsMakeBottom = 394
};

enum { kTsBoth = 0, kTsWindows, kTsHighlights, kTsText };

static const char *const kTsAppliesName[kTsApplies] = {"Windows & Highlights", "Windows", "Highlights", "Text"};
static const int16_t kTsAppliesLeft[kTsApplies] = {20, 186, 270, 362};
static const int16_t kTsAppliesWide[kTsApplies] = {162, 80, 88, 46};

/* The names are Mac OS 8's accent colors; the values are ours. 0xRRGGBB. */
static const char *const kTsColorName[kTsSwatches + 1] = {"Copper",   "Crimson", "Gold",      "Lavender", "Magenta",
                                                          "Sapphire", "Silver",  "Turquoise", "Custom"};
static const uint32_t kTsColorValue[kTsSwatches] = {0xCC7733u, 0xCC1144u, 0xDDAA11u, 0x9988DDu,
                                                    0xCC22AAu, 0x2255CCu, 0xB0B0B0u, 0x11AAAAu};
static const char *const kTsStrengthName[kTsStrengths] = {"Light", "Medium", "Strong"};
static const int kTsStrength[kTsStrengths] = {30, 55, 80};
static const int16_t kTsStrengthLeft[kTsStrengths] = {108, 192, 288};

static inline TrColor ts_color(uint32_t rgb)
{
    TrColor c;
    c.r = (uint16_t)(((rgb >> 16) & 0xFFu) * 257u);
    c.g = (uint16_t)(((rgb >> 8) & 0xFFu) * 257u);
    c.b = (uint16_t)((rgb & 0xFFu) * 257u);
    return c;
}

/* ---- the colors chosen ---- */
/* For windows, highlights and text: a swatch, kTsOther or kTsOriginal. */
typedef struct {
    int color[3];
    TrColor other[3]; /* the color where color is kTsOther */
} TsColors;

static inline void ts_colors_start(TsColors *c)
{
    for (int i = 0; i < 3; i++) {
        c->color[i] = kTsOriginal;
        c->other[i].r = c->other[i].g = c->other[i].b = 0;
    }
}

/* The parts that `applies` names: first .. last. */
static inline void ts_parts(int applies, int *first, int *last)
{
    *first = applies == kTsBoth ? 0 : applies - 1;
    *last = applies == kTsBoth ? 1 : applies - 1;
}

/* Gives the parts of `applies` a swatch, kTsOriginal, or kTsOther with that color. */
static inline void ts_set_color(TsColors *c, int applies, int color, TrColor other)
{
    int first, last;
    ts_parts(applies, &first, &last);
    for (int i = first; i <= last; i++) {
        c->color[i] = color;
        if (color == kTsOther)
            c->other[i] = other;
    }
}

static inline TrColor ts_part_color(const TsColors *c, int part)
{
    int i = c->color[part];
    return i == kTsOther ? c->other[part] : ts_color(i >= 0 && i < kTsSwatches ? kTsColorValue[i] : 0);
}

/* What the swatches show for `applies`: kTsOriginal also if its two parts differ. */
static inline int ts_shown_color(const TsColors *c, int applies)
{
    int first, last;
    ts_parts(applies, &first, &last);
    if (c->color[first] != c->color[last])
        return kTsOriginal;
    if (c->color[first] == kTsOther && (c->other[first].r != c->other[last].r ||
                                        c->other[first].g != c->other[last].g || c->other[first].b != c->other[last].b))
        return kTsOriginal;
    return c->color[first];
}

/* The color that names the theme: the windows', else the highlights', else the text's. */
static inline int ts_name_color(const TsColors *c)
{
    for (int i = 0; i < 3; i++)
        if (c->color[i] != kTsOriginal)
            return c->color[i];
    return kTsOriginal;
}

static inline TrScheme ts_scheme(const TsColors *c, int strength)
{
    static const int part[3] = {kTrWindows, kTrHighlights, kTrText};
    TrScheme s;
    s.parts = 0;
    s.strength = strength;
    for (int i = 0; i < 3; i++)
        if (c->color[i] != kTsOriginal)
            s.parts |= part[i];
    s.windows = ts_part_color(c, 0);
    s.highlights = ts_part_color(c, 1);
    s.text = ts_part_color(c, 2);
    return s;
}

/* ---- the name field: up to 31 bytes (MacRoman), no ':' ---- */
typedef struct {
    char text[kTsNameMax + 1];
    int len, caret;
    int all;   /* all of it is selected: typing replaces it */
    int typed; /* the user has edited it: the color no longer names it */
} TsName;

/* "<Color> Theme" ("New Theme" with kTsOriginal), until the user types. */
static inline void ts_name_default(TsName *n, int color)
{
    static const char tail[] = " Theme";
    const char *s = color < 0 ? "New" : kTsColorName[color];
    if (n->typed)
        return;
    n->len = 0;
    while (*s && n->len < kTsNameMax)
        n->text[n->len++] = *s++;
    for (s = tail; *s && n->len < kTsNameMax;)
        n->text[n->len++] = *s++;
    n->text[n->len] = 0;
    n->caret = n->len;
    n->all = 0;
}

static inline void ts_name_select_all(TsName *n)
{
    n->all = n->len > 0;
    n->caret = n->len;
}

enum { kTsKeyBackspace = 8, kTsKeyLeft = 28, kTsKeyRight = 29, kTsKeyDelete = 127 };

/* A key in the field; 1 if what is shown changed. */
static inline int ts_name_key(TsName *n, uint8_t c)
{
    if (c == kTsKeyLeft || c == kTsKeyRight) {
        int to = n->all ? (c == kTsKeyLeft ? 0 : n->len) : n->caret + (c == kTsKeyLeft ? -1 : 1);
        if (to < 0 || to > n->len)
            return 0;
        int changed = to != n->caret || n->all;
        n->caret = to;
        n->all = 0;
        return changed;
    }
    int erase = c == kTsKeyBackspace || c == kTsKeyDelete;
    if (!erase && (c < 0x20 || c == ':'))
        return 0;
    if (n->all) {
        n->len = n->caret = 0;
        n->all = 0;
        n->typed = 1;
        n->text[0] = 0;
        if (erase)
            return 1;
    }
    if (erase) {
        int at = c == kTsKeyBackspace ? n->caret - 1 : n->caret;
        if (at < 0 || at >= n->len)
            return 0;
        for (int i = at; i < n->len; i++)
            n->text[i] = n->text[i + 1];
        n->len--;
        n->caret = at;
    } else {
        if (n->len >= kTsNameMax)
            return 0;
        for (int i = n->len; i >= n->caret; i--)
            n->text[i + 1] = n->text[i];
        n->text[n->caret++] = (char)c;
        n->len++;
    }
    n->typed = 1;
    return 1;
}

static inline int ts_name_valid(const char *name, int len)
{
    if (len < 1 || len > kTsNameMax)
        return 0;
    for (int i = 0; i < len; i++)
        if (name[i] == ':' || (uint8_t)name[i] < 0x20)
            return 0;
    return 1;
}

/* ---- hit testing ---- */
static inline int ts_inside(int h, int v, int left, int top, int right, int bottom)
{
    return h >= left && h < right && v >= top && v < bottom;
}

static inline int ts_swatch_at(int h, int v)
{
    for (int i = 0; i < kTsSwatches; i++) {
        int left = kTsSwatchLeft + i * kTsSwatchStep;
        if (ts_inside(h, v, left - 3, kTsSwatchTop - 3, left + kTsSwatchWide + 3, kTsSwatchTop + kTsSwatchHigh + 3))
            return i;
    }
    return -1;
}

static inline int ts_applies_at(int h, int v)
{
    for (int i = 0; i < kTsApplies; i++)
        if (ts_inside(h, v, kTsAppliesLeft[i], kTsAppliesMid - 8, kTsAppliesLeft[i] + kTsAppliesWide[i],
                      kTsAppliesMid + 8))
            return i;
    return -1;
}

static inline int ts_strength_at(int h, int v)
{
    for (int i = 0; i < kTsStrengths; i++)
        if (ts_inside(h, v, kTsStrengthLeft[i], kTsStrengthMid - 8, kTsStrengthLeft[i] + 76, kTsStrengthMid + 8))
            return i;
    return -1;
}

/* The place in the list at (h, v) with `top` the first row shown, or -1. */
static inline int ts_row_at(int h, int v, int top, int count)
{
    if (!ts_inside(h, v, kTsListLeft + 1, kTsListTop + 1, kTsListRight - 1, kTsListBottom - 1))
        return -1;
    int i = top + (v - kTsListTop - 1) / kTsRowHigh;
    return i < count ? i : -1;
}

/* The first row shown such that `current` is visible. */
static inline int ts_scroll(int top, int current, int count)
{
    int most = count > kTsRows ? count - kTsRows : 0;
    if (current >= 0 && current < top)
        top = current;
    if (current >= top + kTsRows)
        top = current - kTsRows + 1;
    return top < 0 ? 0 : top > most ? most : top;
}

/* ---- making a theme ---- */
enum {
    kTsDone = 0,
    kTsBadName,
    kTsExists,
    kTsNoBase,     /* there is no theme to start with */
    kTsReadFailed,
    kTsNotRecolored,
    kTsNoSpace,
    kTsWriteFailed,
    kTsNoMemory,
    kTsNoTextColor,
    kTsReasons
};

static inline const char *ts_message(int reason)
{
    static const char *const text[kTsReasons] = {
        "Saved: ",
        "This name cannot be used.",
        "A file with this name already exists.",
        "There is no theme to start with.",
        "The theme could not be read.",
        "The theme could not be recolored.",
        "There is not enough space on the disk.",
        "The new theme could not be written.",
        "There is not enough memory.",
        "This theme cannot take a text color.",
    };
    return reason >= 0 && reason < kTsReasons ? text[reason] : "";
}

/* 1: a file of that name is in the folder; 0: none; -1: it cannot be told. */
static int ts_io_exists(const char *name, int len);
/* The resource fork of the chosen theme, read only: its length, or -1 (unreadable or over max). */
static long ts_io_read_base(uint8_t *buf, long max);
static uint32_t ts_io_free_space(void);
/* A new file under a temporary name, one Appearance cannot list; 0 or -1. */
static int ts_io_create_temp(void);
static int ts_io_write_temp(const uint8_t *buf, long len);
static long ts_io_read_temp(uint8_t *buf, long max);
/* Type 'thme' and the base's creator; 0 or -1. */
static int ts_io_set_info(void);
/* 0; 1 if the name is taken; -1. */
static int ts_io_rename(const char *name, int len);
static void ts_io_remove_temp(void);

/* The new file, once created: written, read back and compared, typed, renamed. */
static inline int ts_fill_temp(const char *name, int len, const uint8_t *fork, long n, uint8_t *back)
{
    if (ts_io_write_temp(fork, n) != 0)
        return kTsWriteFailed;
    if (ts_io_read_temp(back, n) != n)
        return kTsWriteFailed;
    for (long i = 0; i < n; i++)
        if (back[i] != fork[i])
            return kTsWriteFailed;
    if (ts_io_set_info() != 0)
        return kTsWriteFailed;
    int renamed = ts_io_rename(name, len);
    return renamed == 0 ? kTsDone : renamed == 1 ? kTsExists : kTsWriteFailed;
}

/* Makes theme `name` from the chosen one. fork and back hold `max` bytes each. kTsDone or the reason; after
 * a failure no new file is left. */
static inline int ts_make(const char *name, int len, const TrScheme *scheme, uint8_t *fork, uint8_t *back,
                          long max)
{
    if (!ts_name_valid(name, len))
        return kTsBadName;
    int there = ts_io_exists(name, len);
    if (there)
        return there > 0 ? kTsExists : kTsWriteFailed;
    long n = ts_io_read_base(fork, max);
    if (n <= 0 || n > max)
        return kTsReadFailed;
    int refused = tr_recolor(fork, (uint32_t)n, scheme, (const uint8_t *)name, len, 0);
    if (refused != kTrOk)
        return refused == kTrNoTextEntry ? kTsNoTextColor : kTsNotRecolored;
    if (ts_io_free_space() < (uint32_t)n + kTsSpare)
        return kTsNoSpace;
    if (ts_io_create_temp() != 0)
        return kTsWriteFailed;
    int reason = ts_fill_temp(name, len, fork, n, back);
    if (reason != kTsDone)
        ts_io_remove_temp();
    return reason;
}

#endif /* COPLAND_THEMING_STUDIO_LOGIC_H */
