/* ---------------------------------------------------------------------------------------------------
 * control_strip_panel_logic.h: what the "Control Strip" panel decides and draws, apart from the Toolbox:
 * the two radio buttons, the font and size pop-ups, and the greyed hot key. The layout is the one approved
 * for the placeholder panel.
 *
 * Plain C99, no Toolbox types (small_panel_rules.h). With SP_DRAW_RULES defined, after the primitives,
 * the drawing rules are compiled as well.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_CONTROL_STRIP_PANEL_LOGIC_H
#define COPLAND_CONTROL_STRIP_PANEL_LOGIC_H

#include <stdint.h>

#include "small_panel_rules.h"

enum {
    kCpsHeight = 291,
    kCpsShow = 0,
    kCpsHide,
    kCpsFont,
    kCpsSize,
    kCpsHits,
    kCpsFontLeft = 100,
    kCpsFontTop = 193,
    kCpsFontRight = 260,
    kCpsFontBottom = 212,
    kCpsSizeTop = 217,
    kCpsSizeRight = 170,
    kCpsSizeBottom = 236,
    kCpsSizes = 3
};

static const int16_t kCpsSizeValues[kCpsSizes] = {9, 10, 12};

#define CPS_DISCLAIMER_LINE1 "The greyed parts of this control panel are nonfunctional"
#define CPS_DISCLAIMER_LINE2 "placeholder prototypes: Hot key to show/hide, Hot Key."

static const SpControl kCpsShowRadio = {24, 72, 160, "Show Control Strip"};
static const SpControl kCpsHideRadio = {24, 92, 160, "Hide Control Strip"};
static const SpControl kCpsHotRadio = {24, 112, 168, "Hot key to show/hide"};

/* The radio button or pop-up at (h, v), or -1. */
static inline int cps_hit(int h, int v)
{
    if (sp_hit(&kCpsShowRadio, 1, h, v) == 0)
        return kCpsShow;
    if (sp_hit(&kCpsHideRadio, 1, h, v) == 0)
        return kCpsHide;
    if (h >= kCpsFontLeft && h < kCpsFontRight && v >= kCpsFontTop && v < kCpsFontBottom)
        return kCpsFont;
    if (h >= kCpsFontLeft && h < kCpsSizeRight && v >= kCpsSizeTop && v < kCpsSizeBottom)
        return kCpsSize;
    return -1;
}

#endif /* COPLAND_CONTROL_STRIP_PANEL_LOGIC_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_CONTROL_STRIP_PANEL_DRAW_H)
#define COPLAND_CONTROL_STRIP_PANEL_DRAW_H

/* A pop-up button with its title and a downward triangle. */
static inline void cps_popup(int top, int right, int bottom, const char *title)
{
    int mid = (top + bottom) / 2;
    sp_set(0xFF);
    sp_box(top + 1, kCpsFontLeft + 1, bottom - 1, right - 1);
    sp_set(0);
    sp_frame(top, kCpsFontLeft, bottom, right);
    sp_box(top + 1, right - 22, bottom - 1, right - 21);
    for (int i = 0; i < 4; i++)
        sp_box(mid - 2 + i, right - 15 + i, mid - 1 + i, right - 8 - i);
    sp_text(kCpsFontLeft + 10, mid + 4, title, 0);
}

/* font: the font's name; size: its size in digits; visible: which radio button is on. */
static inline void cps_draw_window(const uint8_t *art, int visible, const char *font, const char *size)
{
    static const char *const lines[2] = {CPS_DISCLAIMER_LINE1, CPS_DISCLAIMER_LINE2};
    sp_header(art, "Control Strip");
    sp_group_box(58, 128, "Show/Hide");
    sp_radio(&kCpsShowRadio, visible, 0, 0);
    sp_radio(&kCpsHideRadio, !visible, 0, 0);
    sp_radio(&kCpsHotRadio, 0, 1, 0);
    sp_group_box(142, 173, "Hot Key");
    sp_button_off(148, 24, 166, 164, "Define Hot Key\xC9");
    sp_group_box(187, 245, "Appearance");
    sp_face_ink();
    sp_text(24, 207, "Font:", 0);
    sp_text(24, 231, "Size:", 0);
    cps_popup(kCpsFontTop, kCpsFontRight, kCpsFontBottom, font);
    cps_popup(kCpsSizeTop, kCpsSizeRight, kCpsSizeBottom, size);
    sp_band(lines, 2, kCpsHeight);
}
#endif /* SP_DRAW_RULES */
