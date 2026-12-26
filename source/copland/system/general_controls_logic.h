/* ---------------------------------------------------------------------------------------------------
 * general_controls_logic.h: what "General Controls" decides and draws, apart from the Toolbox: the
 * caret times of its radio buttons, the preferences text and the window.
 *
 * Plain C99, no Toolbox types (small_panel_rules.h). With SP_DRAW_RULES defined, after the primitives,
 * the drawing rules are compiled as well.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_GENERAL_CONTROLS_LOGIC_H
#define COPLAND_GENERAL_CONTROLS_LOGIC_H

#include <stdint.h>

#include "small_panel_rules.h"

#define GC_PREFS_NAME "\x1C" "General Controls Preferences"

enum {
    kGcCarets = 3,
    kGcFlashes = 4,
    kGcFlashDefault = 3, /* the greyed choice: Copland's own count */
    kGcChecks = 3,
    kGcDocs = 3,
    kGcWarn = 0,       /* the check box that works */
    kGcDocsOwn = 0,    /* "Folder set by the application": the setting off */
    kGcDocsFolder = 2, /* "Documents folder": the setting on */
    kGcBandLines = 4,
    kGcHeight = 420
};

/* The disclaimer, word for word, and the lines it is drawn in. */
#define GC_DISCLAIMER_LINE1 "The greyed parts of this control panel are nonfunctional"
#define GC_DISCLAIMER_LINE2 "placeholder prototypes: Menu Blinking, Folder"
#define GC_DISCLAIMER_LINE3 "Protection, Last folder used in the application. The"
#define GC_DISCLAIMER_LINE4 "system services they need are not built yet."
/* where the file system protects folders: "Folder Protection" is not named (folder_protection.h) */
#define GC_PROTECTING_LINE2 "placeholder prototypes: Menu Blinking, Last folder"
#define GC_PROTECTING_LINE3 "used in the application. The system services they"
#define GC_PROTECTING_LINE4 "need are not built yet."

/* CaretTime in ticks: Slow, Medium, Fast. */
static const int32_t kGcCaretTicks[kGcCarets] = {60, 32, 16};
/* The live controls */
static const SpControl kGcCaretRadios[kGcCarets] = {
    {50, 74, 90, "Slow"}, {180, 74, 90, "Medium"}, {310, 74, 90, "Fast"}};
/* Of the rest, "Warn me ..." (shutdown_state.h) and two of the Documents choices (documents_folder.h) work.
 * The others are greyed: they are drawn and answer to nothing. Menu Blinking is among them: a menu blink
 * count set by one program does not reach the others. */
static const SpControl kGcFlashRadios[kGcFlashes] = {
    {50, 120, 60, "Off"}, {145, 120, 60, "1"}, {240, 120, 60, "2"}, {335, 120, 60, "3"}};
static const SpControl kGcCheckBoxes[kGcChecks] = {{22, 166, 390, "Warn me if computer was shut down improperly"},
                                                   {22, 214, 390, "Protect System Folder"},
                                                   {22, 234, 390, "Protect Applications folder"}};
static const SpControl kGcDocRadios[kGcDocs] = {{22, 280, 390, "Folder set by the application"},
                                                {22, 300, 390, "Last folder used in the application"},
                                                {22, 320, 390, "Documents folder"}};

/* The live check box at (h, v): 0, or -1. */
static inline int gc_hit_warn(int h, int v)
{
    return sp_hit(&kGcCheckBoxes[kGcWarn], 1, h, v);
}

/* The Folder Protection check box at (h, v): 0 (System Folder) or 1 (Applications folder), or -1. states:
 * -1 greyed, which answers to nothing, else off or on. */
static inline int gc_hit_protect(const int states[2], int h, int v)
{
    int i = sp_hit(&kGcCheckBoxes[kGcWarn + 1], 2, h, v);
    return i >= 0 && states[i] >= 0 ? i : -1;
}

/* The live Documents choice at (h, v): kGcDocsOwn or kGcDocsFolder, or -1. */
static inline int gc_hit_docs(int h, int v)
{
    int i = sp_hit(kGcDocRadios, kGcDocs, h, v);
    return i == kGcDocsOwn || i == kGcDocsFolder ? i : -1;
}

/* The caret time of the preferences text, or -1. Other lines, a "menuflash=" line of an older file among
 * them, are passed over. */
static inline int32_t gc_prefs_parse(const char *buf, int n)
{
    int value = sp_prefs_value(buf, n, "caret");
    return sp_index(kGcCaretTicks, kGcCarets, value) >= 0 ? value : -1;
}

/* out: at least 32 bytes. The length; 0 for a time that is not one of the three. */
static inline int gc_prefs_format(char *out, int32_t ticks)
{
    return sp_index(kGcCaretTicks, kGcCarets, ticks) >= 0 ? sp_prefs_line(out, 0, "caret", ticks) : 0;
}

#endif /* COPLAND_GENERAL_CONTROLS_LOGIC_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_GENERAL_CONTROLS_DRAW_H)
#define COPLAND_GENERAL_CONTROLS_DRAW_H

/* our own switches and slider, 4-bit indexes into kPalette, 0 = transparent */
static const uint8_t kGeneralArt[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x3A, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xA3, 0x10,
    0x01, 0x3A, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xA3, 0x10,
    0x01, 0x3A, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xA3, 0x10,
    0x01, 0x3A, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xA3, 0x10,
    0x01, 0x35, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x53, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x31, 0x11, 0x11, 0x11, 0x13, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x31, 0x22, 0x22, 0x2B, 0x13, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x31, 0x22, 0x22, 0xB2, 0x13, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x31, 0x2B, 0x22, 0xB2, 0x13, 0x35, 0x55, 0x55, 0x55, 0x55, 0x55, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x31, 0x22, 0xBB, 0x22, 0x13, 0x32, 0x22, 0x22, 0x22, 0x22, 0x22, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x31, 0x22, 0x2B, 0x22, 0x13, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x31, 0x22, 0x22, 0x22, 0x13, 0x33, 0x31, 0x11, 0x11, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x31, 0x11, 0x11, 0x11, 0x13, 0x33, 0x1A, 0xAA, 0xAA, 0x13, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x1A, 0xAA, 0xAA, 0x13, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x1A, 0xAA, 0xAA, 0x13, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x55, 0x55, 0x55, 0x55, 0x55, 0x1A, 0xAA, 0xAA, 0x15, 0x55, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x22, 0x22, 0x22, 0x22, 0x22, 0x1A, 0xAA, 0xAA, 0x12, 0x22, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x1A, 0xAA, 0xAA, 0x13, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x1A, 0xAA, 0xAA, 0x13, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x31, 0xAA, 0xA1, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x11, 0x13, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static void gc_draw_radios(int32_t caret)
{
    int on = sp_index(kGcCaretTicks, kGcCarets, caret);
    for (int i = 0; i < kGcCarets; i++)
        sp_radio(&kGcCaretRadios[i], i == on, 0, 0);
}

/* A live check box: an empty box, or one with a cross. */
static void gc_draw_check(const SpControl *c, int on, int pressed)
{
    int top = c->mid - kSpMark / 2, left = c->left;
    sp_set(pressed ? 0x88 : 0xFF);
    sp_box(top, left, top + kSpMark, left + kSpMark);
    sp_set(0);
    sp_frame(top, left, top + kSpMark, left + kSpMark);
    if (on)
        for (int i = 2; i < kSpMark - 2; i++) {
            sp_box(top + i, left + i, top + i + 1, left + i + 1);
            sp_box(top + i, left + kSpMark - 1 - i, top + i + 1, left + kSpMark - i);
        }
    sp_title(c, 0);
}

static void gc_draw_warn(int on, int pressed)
{
    gc_draw_check(&kGcCheckBoxes[kGcWarn], on, pressed);
}

/* One Folder Protection box: greyed for -1, else off or on. */
static void gc_draw_protect(int which, int state, int pressed)
{
    const SpControl *c = &kGcCheckBoxes[kGcWarn + 1 + which];
    if (state < 0)
        sp_check_off(c);
    else
        gc_draw_check(c, state, pressed);
}

/* The Documents choices. docs: whether dialogs start in the Documents folder. */
static void gc_draw_docs(int docs)
{
    for (int i = 0; i < kGcDocs; i++)
        sp_radio(&kGcDocRadios[i], i == (docs ? kGcDocsFolder : kGcDocsOwn), i != kGcDocsOwn && i != kGcDocsFolder,
                 0);
}

/* protecting: the file system has the folder rule; protect: the two boxes' states. */
static void gc_draw_window(int32_t caret, int warn, int docs, int protecting, const int protect[2])
{
    static const char *const lines[2][kGcBandLines] = {
        {GC_DISCLAIMER_LINE1, GC_DISCLAIMER_LINE2, GC_DISCLAIMER_LINE3, GC_DISCLAIMER_LINE4},
        {GC_DISCLAIMER_LINE1, GC_PROTECTING_LINE2, GC_PROTECTING_LINE3, GC_PROTECTING_LINE4}};
    sp_header(kGeneralArt, "General Controls");
    sp_group_box(58, 90, "Insertion Point Blinking");
    sp_group_box(104, 136, "Menu Blinking");
    gc_draw_radios(caret);
    for (int i = 0; i < kGcFlashes; i++)
        sp_radio(&kGcFlashRadios[i], i == kGcFlashDefault, 1, 0);
    sp_group_box(150, 182, "Shut Down Warning");
    sp_group_box(196, 248, "Folder Protection");
    gc_draw_warn(warn, 0);
    for (int i = 0; i < 2; i++)
        gc_draw_protect(i, protect[i], 0);
    sp_group_box(262, 334, "Documents");
    gc_draw_docs(docs);
    sp_band(lines[protecting != 0], kGcBandLines, kGcHeight);
}
#endif /* SP_DRAW_RULES */
