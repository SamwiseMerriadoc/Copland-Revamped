/* ---------------------------------------------------------------------------------------------------
 * numbers_logic.h: what "Numbers" and "Control Panels Startup" know about number formats, apart from
 * the Toolbox: the format, the region presets, the preferences file, the bytes of 'itl0' and 'itl4'
 * that hold a format, the sample line and the window.
 *
 * Where D11E4 keeps the formats: 'itl0' 0 and 'itl4' 0 of "Mac OS Folder:Locales:International
 * Resources", which the system opens read only as a system resource file; programs read them with
 * GetIntlResource (numbers_intl.h says how they are written). The System file has none. Only the decimal and thousands separators, the currency
 * symbol and its place are changed here; the date and time bytes of 'itl0' belong to "Date & Time" and
 * are never written.
 *
 * The presets' values are written by the project: D11E4 carries data for U.S. English and Japanese
 * only. "U.S." equals D11E4's own 'itl0' 0. French, German, Italian and Spanish write the euro, Mac Roman
 * 0xDB, after the number and a space; goldenpatch euro_fonts_install makes the fonts draw a euro there.
 *
 * Plain C99, no Toolbox types (small_panel_rules.h). With SP_DRAW_RULES defined, after the primitives,
 * the drawing rules are compiled as well.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_NUMBERS_LOGIC_H
#define COPLAND_NUMBERS_LOGIC_H

#include <stdint.h>

#include "small_panel_rules.h"

#define NF_PREFS_NAME "\x13" "Numbers Preferences"

enum {
    kNfSymbolMost = 3,
    /* Intl0Rec (IntlResources.h) */
    kNfItl0Bytes = 32,
    kNfDecimalAt = 0,
    kNfThousandsAt = 1,
    kNfSymbolAt = 3,
    kNfFlagsAt = 6,
    kNfSymbolLeads = 16, /* currSymLead */
    /* NItl4Rec: the offset of the default number parts table, then NumberParts: version 1 and
     * WideChar data[31], indexed by token - 1 */
    kNfItl4PartsOffsetAt = 36,
    kNfTokThousands = 10,
    kNfTokDecPoint = 14,
    kNfPartsBytes = 2 + 2 * 31
};

/* The fields that take keys, and what else answers. */
enum { kNfDecimal, kNfThousands, kNfSymbol, kNfFields, kNfRegion = kNfFields, kNfBefore, kNfAfter };

typedef struct {
    uint8_t decimal;                /* MacRoman */
    uint8_t thousands;              /* 0: none */
    uint8_t symbol[kNfSymbolMost];  /* filled from the start, the rest 0 */
    uint8_t after;                  /* 1: the symbol follows the number */
} NfFormat;

enum { kNfPresets = 8 };
static const char *const kNfPresetNames[kNfPresets] = {"U.S.",    "British", "French", "German",
                                                       "Italian", "Spanish", "Swiss",  "Japanese"};
static const NfFormat kNfPresetFormats[kNfPresets] = {
    {'.', ',', {'$', 0, 0}, 0},       {'.', ',', {0xA3, 0, 0}, 0},    {',', ' ', {' ', 0xDB, 0}, 1},
    {',', '.', {' ', 0xDB, 0}, 1},    {',', '.', {' ', 0xDB, 0}, 1}, {',', '.', {' ', 0xDB, 0}, 1},
    {'.', '\'', {'F', 'r', '.'}, 0},  {'.', ',', {0xB4, 0, 0}, 0},
};

/* A character that can separate or name: visible, a space or a non-breaking space, and not a digit. */
static inline int nf_char_ok(int c)
{
    return c >= 0x20 && c <= 0xFF && c != 0x7F && !(c >= '0' && c <= '9');
}

static inline int nf_symbol_length(const NfFormat *f)
{
    int n = 0;
    while (n < kNfSymbolMost && f->symbol[n])
        n++;
    return n;
}

static inline int nf_valid(const NfFormat *f)
{
    int n = nf_symbol_length(f);
    if (!nf_char_ok(f->decimal) || (f->thousands && !nf_char_ok(f->thousands)) || f->decimal == f->thousands)
        return 0;
    for (int i = 0; i < kNfSymbolMost; i++)
        if (i < n ? !nf_char_ok(f->symbol[i]) : f->symbol[i] != 0)
            return 0;
    return f->after <= 1;
}

static inline int nf_same(const NfFormat *a, const NfFormat *b)
{
    return a->decimal == b->decimal && a->thousands == b->thousands && a->symbol[0] == b->symbol[0] &&
           a->symbol[1] == b->symbol[1] && a->symbol[2] == b->symbol[2] && a->after == b->after;
}

/* A loop, not a struct assignment: gcc may make that a memcpy. */
static inline void nf_copy(NfFormat *to, const NfFormat *from)
{
    volatile uint8_t *t = (volatile uint8_t *)to;
    const uint8_t *s = (const uint8_t *)from;
    for (int i = 0; i < (int)sizeof *to; i++)
        t[i] = s[i];
}

/* The preset that the format is, or -1 ("Custom"). */
static inline int nf_preset(const NfFormat *f)
{
    for (int i = 0; i < kNfPresets; i++)
        if (nf_same(f, &kNfPresetFormats[i]))
            return i;
    return -1;
}

/* The preset to name: the chosen one while the format is its, else the first that matches, or -1. German,
 * Italian and Spanish write numbers alike: only the choice tells them apart. */
static inline int nf_choice(const NfFormat *f, int chosen)
{
    if (chosen >= 0 && chosen < kNfPresets && nf_same(f, &kNfPresetFormats[chosen]))
        return chosen;
    return nf_preset(f);
}

/* The preferences file: six lines "key=N". 1 and *f only when all six are there and make a format;
 * a missing, damaged or cut file gives 0 and leaves *f alone. */
static inline int nf_prefs_parse(const char *buf, int n, NfFormat *f)
{
    static const char *const keys[6] = {"decimal", "thousands", "symbol1", "symbol2", "symbol3", "after"};
    int32_t v[6];
    NfFormat g;
    for (int i = 0; i < 6; i++) {
        v[i] = sp_prefs_value(buf, n, keys[i]);
        if (v[i] < 0 || v[i] > (i == 5 ? 1 : 255))
            return 0;
    }
    g.decimal = (uint8_t)v[0];
    g.thousands = (uint8_t)v[1];
    g.symbol[0] = (uint8_t)v[2];
    g.symbol[1] = (uint8_t)v[3];
    g.symbol[2] = (uint8_t)v[4];
    g.after = (uint8_t)v[5];
    if (!nf_valid(&g))
        return 0;
    nf_copy(f, &g);
    return 1;
}

/* Writes the file's text into out (at least kSpPrefsBytes); its length. */
static inline int nf_prefs(char *out, const NfFormat *f)
{
    int at = sp_prefs_line(out, 0, "decimal", f->decimal);
    at = sp_prefs_line(out, at, "thousands", f->thousands);
    at = sp_prefs_line(out, at, "symbol1", f->symbol[0]);
    at = sp_prefs_line(out, at, "symbol2", f->symbol[1]);
    at = sp_prefs_line(out, at, "symbol3", f->symbol[2]);
    return sp_prefs_line(out, at, "after", f->after);
}

/* The format of an 'itl0' of `size` bytes; 0 if it is too short or holds no usable format. */
static inline int nf_read_itl0(const uint8_t *itl0, int32_t size, NfFormat *f)
{
    NfFormat g;
    int ended = 0;
    if (size < kNfItl0Bytes)
        return 0;
    g.decimal = itl0[kNfDecimalAt];
    g.thousands = itl0[kNfThousandsAt];
    for (int i = 0; i < kNfSymbolMost; i++) {
        ended |= itl0[kNfSymbolAt + i] == 0;
        g.symbol[i] = ended ? 0 : itl0[kNfSymbolAt + i];
    }
    g.after = !(itl0[kNfFlagsAt] & kNfSymbolLeads);
    if (!nf_valid(&g))
        return 0;
    nf_copy(f, &g);
    return 1;
}

/* Puts the format into an 'itl0'; every other byte and bit stays. 0: too short, nothing written. */
static inline int nf_write_itl0(uint8_t *itl0, int32_t size, const NfFormat *f)
{
    if (size < kNfItl0Bytes || !nf_valid(f))
        return 0;
    itl0[kNfDecimalAt] = f->decimal;
    itl0[kNfThousandsAt] = f->thousands;
    for (int i = 0; i < kNfSymbolMost; i++)
        itl0[kNfSymbolAt + i] = f->symbol[i];
    itl0[kNfFlagsAt] = (uint8_t)((itl0[kNfFlagsAt] & ~kNfSymbolLeads) | (f->after ? 0 : kNfSymbolLeads));
    return 1;
}

/* Puts the two separators into the number parts table of an 'itl4', which FormatRecToString's callers
 * pass on. With no thousands separator the table keeps its own, unless that is the new decimal
 * separator: the two must differ. 0: not a table this code knows, nothing written. */
static inline int nf_write_itl4(uint8_t *itl4, int32_t size, const NfFormat *f)
{
    uint32_t at;
    uint8_t *parts, *dec, *thou;
    if (size < kNfItl4PartsOffsetAt + 4 || !nf_valid(f))
        return 0;
    at = ((uint32_t)itl4[kNfItl4PartsOffsetAt] << 24) | ((uint32_t)itl4[kNfItl4PartsOffsetAt + 1] << 16) |
         ((uint32_t)itl4[kNfItl4PartsOffsetAt + 2] << 8) | itl4[kNfItl4PartsOffsetAt + 3];
    if (at < kNfItl4PartsOffsetAt + 4 || at > (uint32_t)size || (uint32_t)size - at < kNfPartsBytes)
        return 0;
    parts = itl4 + at;
    dec = parts + 2 + 2 * (kNfTokDecPoint - 1);
    thou = parts + 2 + 2 * (kNfTokThousands - 1);
    if (parts[0] != 0 || parts[1] != 1 || dec[0] != 0 || thou[0] != 0 || !dec[1] || !thou[1])
        return 0;
    dec[1] = f->decimal;
    if (f->thousands)
        thou[1] = f->thousands;
    else if (thou[1] == f->decimal)
        thou[1] = f->decimal == ',' ? '.' : ',';
    return 1;
}

/* A key typed into the field: 1 if the format changed, 0 if the key does nothing there, -1 if it cannot
 * be taken. A separator that the other one already has changes places with it. *fresh: the symbol was
 * just selected, so the first character replaces it. Delete removes the last character of the symbol,
 * or the thousands separator. */
static inline int nf_key(NfFormat *f, int field, int c, int *fresh)
{
    NfFormat g;
    nf_copy(&g, f);
    if (c == 8) {
        if (field == kNfThousands) {
            g.thousands = 0;
        } else if (field == kNfSymbol) {
            int n = *fresh ? 0 : nf_symbol_length(&g) - 1;
            for (int i = n < 0 ? 0 : n; i < kNfSymbolMost; i++)
                g.symbol[i] = 0;
        } else {
            return 0;
        }
    } else if (c < 0x20 || c == 0x7F) {
        return 0;
    } else if (!nf_char_ok(c)) {
        return -1;
    } else if (field == kNfDecimal) {
        if (g.thousands == c)
            g.thousands = g.decimal;
        g.decimal = (uint8_t)c;
    } else if (field == kNfThousands) {
        if (g.decimal == c) {
            if (!g.thousands)
                return -1;
            g.decimal = g.thousands;
        }
        g.thousands = (uint8_t)c;
    } else {
        int n = *fresh ? 0 : nf_symbol_length(&g);
        if (n >= kNfSymbolMost)
            return -1;
        g.symbol[n] = (uint8_t)c;
        for (int i = n + 1; i < kNfSymbolMost; i++)
            g.symbol[i] = 0;
    }
    if (field == kNfSymbol)
        *fresh = 0;
    if (nf_same(f, &g))
        return 0;
    nf_copy(f, &g);
    return 1;
}

/* The sample: 1234.56 as the format writes it. out: 16 bytes, MacRoman. */
static inline void nf_sample(char out[16], const NfFormat *f)
{
    int at = 0, n = nf_symbol_length(f);
    if (!f->after)
        for (int i = 0; i < n; i++)
            out[at++] = (char)f->symbol[i];
    out[at++] = '1';
    if (f->thousands)
        out[at++] = (char)f->thousands;
    at = sm_put(out, at, "234");
    out[at++] = (char)f->decimal;
    at = sm_put(out, at, "56");
    if (f->after)
        for (int i = 0; i < n; i++)
            out[at++] = (char)f->symbol[i];
    out[at] = 0;
}

/* ---- the window ---- */
enum {
    kNfHeight = 288,
    kNfPopTop = 58,
    kNfPopLeft = 170,
    kNfPopBottom = 77,
    kNfPopRight = 370,
    kNfFieldLeft = 170,
    kNfFieldRight = 210,
    kNfFieldHigh = 17
};
static const int16_t kNfFieldTop[kNfFields] = {92, 112, 156};
static const SpControl kNfBeforeRadio = {24, 184, 120, "Before number"};
static const SpControl kNfAfterRadio = {170, 184, 120, "After number"};

/* What is at (h, v): a field, the region pop-up, a radio button, or -1. */
static inline int nf_hit(int h, int v)
{
    if (h >= kNfPopLeft && h < kNfPopRight && v >= kNfPopTop && v < kNfPopBottom)
        return kNfRegion;
    for (int i = 0; i < kNfFields; i++)
        if (h >= kNfFieldLeft && h < kNfFieldRight && v >= kNfFieldTop[i] && v < kNfFieldTop[i] + kNfFieldHigh)
            return i;
    if (sp_hit(&kNfBeforeRadio, 1, h, v) == 0)
        return kNfBefore;
    if (sp_hit(&kNfAfterRadio, 1, h, v) == 0)
        return kNfAfter;
    return -1;
}

#endif /* COPLAND_NUMBERS_LOGIC_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_NUMBERS_DRAW_H)
#define COPLAND_NUMBERS_DRAW_H

static int nf_chosen = -1; /* the preset last chosen in the pop-up, -1: none */

/* The region pop-up button; `choice` is a preset's name or "Custom". */
static void nf_draw_popup(const char *choice, int greyed, int pressed)
{
    int top = kNfPopTop, left = kNfPopLeft, bottom = kNfPopBottom, right = kNfPopRight;
    int mid = (top + bottom) / 2;
    sp_set(pressed ? 0x99 : greyed ? 0xDD : 0xFF);
    sp_box(top + 1, left + 1, bottom - 1, right - 1);
    if (greyed)
        sp_ink();
    else
        sp_set(0);
    sp_round(top, left, bottom, right);
    sp_text(left + 8, mid + 4, choice, 0);
    sp_box(top + 3, right - 20, bottom - 3, right - 19);
    for (int i = 0; i < 4; i++)
        sp_box(mid - 2 + i, right - 13 + i, mid - 1 + i, right - 6 - i);
}

static void nf_draw_field(int field, const NfFormat *f, int selected, int greyed)
{
    char words[kNfSymbolMost + 1];
    int top = kNfFieldTop[field], bottom = top + kNfFieldHigh, n = 0;
    if (f) {
        if (field == kNfSymbol)
            for (; n < nf_symbol_length(f); n++)
                words[n] = (char)f->symbol[n];
        else if (field == kNfDecimal)
            words[n++] = (char)f->decimal;
        else if (f->thousands)
            words[n++] = (char)f->thousands;
    }
    words[n] = 0;
    sp_set(greyed ? 0xEE : selected ? 0 : 0xFF);
    sp_box(top, kNfFieldLeft, bottom, kNfFieldRight);
    if (greyed)
        sp_ink();
    else
        sp_set(0);
    sp_frame(top, kNfFieldLeft, bottom, kNfFieldRight);
    sp_set(selected && !greyed ? 0xFF : 0);
    sp_text((kNfFieldLeft + kNfFieldRight) / 2, top + 13, words, 1);
}

/* The sample line, painted over its own ground so that it can be drawn again. */
static void nf_draw_sample(const NfFormat *f)
{
    char words[16];
    sp_set(0xDD);
    sp_box(218, 20, 238, 400);
    if (!f)
        return;
    nf_sample(words, f);
    sp_set(0);
    sp_text(24, 233, words, 0);
}

/* Everything that shows the format. f: NULL when the system's 'itl0' cannot be read; then all of it is
 * greyed. */
static void nf_draw_values(const NfFormat *f, int selected)
{
    int preset = f ? nf_choice(f, nf_chosen) : -1;
    nf_draw_popup(preset >= 0 ? kNfPresetNames[preset] : "Custom", !f, 0);
    for (int i = 0; i < kNfFields; i++)
        nf_draw_field(i, f, i == selected, !f);
    sp_radio(&kNfBeforeRadio, f && !f->after, !f, 0);
    sp_radio(&kNfAfterRadio, f && f->after, !f, 0);
    nf_draw_sample(f);
}

/* our own picture (the one of the former placeholder panel), 4-bit indexes into kPalette, 0 = transparent */
static const uint8_t kNumbersArt[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00,
    0x00, 0x12, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x21, 0x12, 0x22, 0x99, 0x99, 0x99, 0x22, 0x28, 0x88, 0x88, 0x82, 0x21, 0x00,
    0x00, 0x12, 0x21, 0x11, 0x12, 0x22, 0x99, 0x99, 0x99, 0x22, 0x28, 0x88, 0x88, 0x82, 0x21, 0x00,
    0x00, 0x12, 0x21, 0x11, 0x12, 0x22, 0x22, 0x22, 0x99, 0x22, 0x22, 0x22, 0x28, 0x82, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x21, 0x12, 0x22, 0x22, 0x22, 0x99, 0x22, 0x22, 0x22, 0x28, 0x82, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x21, 0x12, 0x22, 0x22, 0x22, 0x99, 0x22, 0x22, 0x22, 0x28, 0x82, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x21, 0x12, 0x22, 0x99, 0x99, 0x99, 0x22, 0x28, 0x88, 0x88, 0x82, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x21, 0x12, 0x22, 0x99, 0x99, 0x99, 0x22, 0x28, 0x88, 0x88, 0x82, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x21, 0x12, 0x22, 0x99, 0x22, 0x22, 0x22, 0x22, 0x22, 0x28, 0x82, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x21, 0x12, 0x22, 0x99, 0x22, 0x22, 0x22, 0x22, 0x22, 0x28, 0x82, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x21, 0x12, 0x22, 0x99, 0x22, 0x22, 0x22, 0x22, 0x22, 0x28, 0x82, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x21, 0x12, 0x22, 0x99, 0x99, 0x99, 0x22, 0x28, 0x88, 0x88, 0x82, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x21, 0x12, 0x22, 0x99, 0x99, 0x99, 0x22, 0x28, 0x88, 0x88, 0x82, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x21, 0x00,
    0x00, 0x12, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x21, 0x00,
    0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

/* The two lines under the sample: what the user should know. */
enum { kNfNoteNewPrograms, kNfNoteKept, kNfNoteInPart, kNfNoteNoFile, kNfNoteNotExpected, kNfNotes };
static const char *const kNfNoteLines[kNfNotes][2] = {
    {"A new format is used by programs you open from now on.", ""},
    {"The change could not be saved. The formats are as before.", ""},
    {"The change was saved only in part. Choose the format again.", ""},
    {"The file \"International Resources\" cannot be opened for writing.", "Nothing can be changed."},
    {"The file \"International Resources\" is not in the expected form.", "Nothing can be changed."},
};

static void nf_draw_note(int note)
{
    sp_set(0xDD);
    sp_box(250, 8, kNfHeight - 4, 424);
    sp_set(0);
    sp_text(16, 263, kNfNoteLines[note][0], 0);
    sp_text(16, 277, kNfNoteLines[note][1], 0);
}

static void nf_draw_window(const NfFormat *f, int selected, int note)
{
    sp_small(0);
    sp_header(kNumbersArt, "Numbers");
    sp_set(0);
    sp_text(24, 72, "Number Format:", 0);
    sp_group_box(86, 136, "Separators");
    sp_set(0);
    sp_text(24, 105, "Decimal:", 0);
    sp_text(24, 125, "Thousands:", 0);
    sp_group_box(150, 200, "Currency");
    sp_set(0);
    sp_text(24, 169, "Symbol:", 0);
    sp_group_box(214, 244, "Sample");
    nf_draw_values(f, selected);
    nf_draw_note(note);
}
#endif /* SP_DRAW_RULES */
