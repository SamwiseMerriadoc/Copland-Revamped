/* ---------------------------------------------------------------------------------------------------
 * easy_access_panel_logic.h: what "Easy Access" decides and draws, apart from the Toolbox: the live
 * switches and sliders over the input settings (input_settings.h), the two greyed check boxes for the
 * sounds that are not built, and the window. The places of the items are those of the placeholder panel
 * that this one replaces.
 *
 * Plain C99, no Toolbox types (small_panel_rules.h). With SP_DRAW_RULES defined, after the primitives,
 * the drawing rules are compiled as well.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_EASY_ACCESS_PANEL_LOGIC_H
#define COPLAND_EASY_ACCESS_PANEL_LOGIC_H

#include <stdint.h>

#include "input_prefs.h"

enum { kEaHeight = 392, kEaBandLines = 4, kEaSliderLeft = 180, kEaSliderRight = 406, kEaThumbHalf = 7 };

/* The disclaimer and the lines it is drawn in. */
#define EA_DISCLAIMER_LINE1 "The greyed parts of this control panel are nonfunctional"
#define EA_DISCLAIMER_LINE2 "placeholder prototypes: Use key click sound, Beep when"
#define EA_DISCLAIMER_LINE3 "modifier key is set. The system services they need are"
#define EA_DISCLAIMER_LINE4 "not built yet."

/* The things that answer a click: three On / Off pairs, three sliders, one check box. */
enum {
    kEaMkOn, kEaMkOff, kEaSlowOn, kEaSlowOff, kEaStickyOn, kEaStickyOff, kEaRadios,
    kEaShortcut = kEaRadios,
    kEaMkDelaySlider, kEaMkSpeedSlider, kEaSlowSlider, kEaControls
};
enum { kEaSliders = 3 };

static const SpControl kEaButtons[kEaRadios + 1] = {
    {24, 72, 80, "On"}, {114, 72, 80, "Off"}, {24, 182, 80, "On"}, {114, 182, 80, "Off"},
    {24, 270, 80, "On"}, {114, 270, 80, "Off"}, {24, 138, 185, "Use Mouse Keys shortcut"}};
static const int16_t kEaSliderMid[kEaSliders] = {95, 117, 205};

/* The control at (h, v), or -1. */
static inline int ea_hit(int h, int v)
{
    int i = sp_hit(kEaButtons, kEaRadios + 1, h, v);
    if (i >= 0)
        return i;
    for (i = 0; i < kEaSliders; i++)
        if (h >= kEaSliderLeft - 2 && h < kEaSliderRight + 2 && v >= kEaSliderMid[i] - 10 &&
            v < kEaSliderMid[i] + 10)
            return kEaMkDelaySlider + i;
    return -1;
}

/* The middle of the thumb for a stop, and the stop nearest to a place. */
static inline int ea_thumb(int stop)
{
    return kEaSliderLeft + kEaThumbHalf + stop * (kEaSliderRight - kEaSliderLeft - 2 * kEaThumbHalf) / (kIpStops - 1);
}

static inline int ea_stop_at(int h)
{
    int span = kEaSliderRight - kEaSliderLeft - 2 * kEaThumbHalf;
    int x = h - kEaSliderLeft - kEaThumbHalf;
    x = x < 0 ? 0 : x > span ? span : x;
    return (x * (kIpStops - 1) + span / 2) / span;
}

static inline const uint16_t *ea_stops(int slider)
{
    return slider == 0 ? kIpMkDelay : slider == 1 ? kIpMkSpeed : kIpSlowDelay;
}

static inline uint16_t *ea_value(InputSettings *s, int slider)
{
    return slider == 0 ? &s->mouseKeysDelay : slider == 1 ? &s->mouseKeysSpeed : &s->slowDelay;
}

static inline int ea_slider_stop(const InputSettings *s, int slider)
{
    return ip_nearest(ea_stops(slider), slider == 0 ? s->mouseKeysDelay
                                        : slider == 1 ? s->mouseKeysSpeed : s->slowDelay);
}

/* What a click on a radio button or the check box does: 1 if a setting changed. */
static inline int ea_click(InputSettings *s, int control)
{
    uint16_t *value, to;
    switch (control) {
    case kEaMkOn: case kEaMkOff: value = &s->mouseKeysOn; to = (uint16_t)(control == kEaMkOn); break;
    case kEaSlowOn: case kEaSlowOff: value = &s->slowOn; to = (uint16_t)(control == kEaSlowOn); break;
    case kEaStickyOn: case kEaStickyOff: value = &s->stickyOn; to = (uint16_t)(control == kEaStickyOn); break;
    case kEaShortcut: value = &s->mouseKeysShortcut; to = (uint16_t)!s->mouseKeysShortcut; break;
    default: return 0;
    }
    if (*value == to)
        return 0;
    *value = to;
    return 1;
}

static inline int ea_radio_on(const InputSettings *s, int i)
{
    int on = i < kEaSlowOn ? s->mouseKeysOn : i < kEaStickyOn ? s->slowOn : s->stickyOn;
    return (i & 1) ? !on : on != 0;
}

#endif /* COPLAND_EASY_ACCESS_PANEL_LOGIC_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_EASY_ACCESS_PANEL_DRAW_H)
#define COPLAND_EASY_ACCESS_PANEL_DRAW_H

/* our own art, run-length: (length - 1) << 4 | palette index; runs do not cross rows */
static const uint8_t kEaArtRuns[] = {
    0xF0, 0xF0,
    0xF0, 0xF0,
    0xF0, 0xF0,
    0xA0, 0x91, 0xA0,
    0xA0, 0x01, 0x76, 0x01, 0xA0,
    0xA0, 0x01, 0x06, 0x12, 0x11, 0x12, 0x06, 0x01, 0xA0,
    0xA0, 0x01, 0x06, 0x12, 0x11, 0x12, 0x06, 0x01, 0xA0,
    0xA0, 0x01, 0x06, 0x12, 0x11, 0x12, 0x06, 0x01, 0xA0,
    0xA0, 0x01, 0x06, 0x12, 0x11, 0x12, 0x06, 0x01, 0xA0,
    0xA0, 0x01, 0x06, 0x12, 0x11, 0x12, 0x06, 0x01, 0xA0,
    0xA0, 0x01, 0x06, 0x52, 0x06, 0x01, 0xA0,
    0xA0, 0x01, 0x76, 0x01, 0xA0,
    0xA0, 0x01, 0x76, 0x01, 0xA0,
    0xA0, 0x01, 0x76, 0x01, 0xA0,
    0xA0, 0x91, 0xA0,
    0xF0, 0xF0,
    0x10, 0xF1, 0xB1, 0x10,
    0x10, 0x01, 0x73, 0x01, 0x73, 0x01, 0x73, 0x01, 0x10,
    0x10, 0x01, 0x03, 0x52, 0x03, 0x01, 0x03, 0x52, 0x03, 0x01, 0x03, 0x52, 0x03, 0x01, 0x10,
    0x10, 0x01, 0x03, 0x52, 0x03, 0x01, 0x03, 0x52, 0x03, 0x01, 0x03, 0x52, 0x03, 0x01, 0x10,
    0x10, 0x01, 0x03, 0x02, 0x21, 0x12, 0x03, 0x01, 0x03, 0x12, 0x11, 0x12, 0x03, 0x01, 0x03, 0x02, 0x21, 0x12, 0x03, 0x01, 0x10,
    0x10, 0x01, 0x03, 0x02, 0x21, 0x12, 0x03, 0x01, 0x03, 0x12, 0x11, 0x12, 0x03, 0x01, 0x03, 0x02, 0x21, 0x12, 0x03, 0x01, 0x10,
    0x10, 0x01, 0x03, 0x52, 0x03, 0x01, 0x03, 0x12, 0x11, 0x12, 0x03, 0x01, 0x03, 0x52, 0x03, 0x01, 0x10,
    0x10, 0x01, 0x03, 0x52, 0x03, 0x01, 0x03, 0x52, 0x03, 0x01, 0x03, 0x52, 0x03, 0x01, 0x10,
    0x10, 0x01, 0x73, 0x01, 0x73, 0x01, 0x73, 0x01, 0x10,
    0x10, 0x01, 0x73, 0x01, 0x73, 0x01, 0x73, 0x01, 0x10,
    0x10, 0x01, 0x73, 0x01, 0x73, 0x01, 0x73, 0x01, 0x10,
    0x10, 0xF1, 0xB1, 0x10,
    0xF0, 0xF0,
    0xF0, 0xF0,
    0xF0, 0xF0,
    0xF0, 0xF0,
};

static void ea_draw_header(void)
{
    uint8_t art[32 * 16];
    const uint8_t *run = kEaArtRuns;
    for (int i = 0; i < 32 * 32;) {
        int index = *run & 15, n = (*run >> 4) + 1;
        run++;
        for (; n > 0 && i < 32 * 32; n--, i++)
            art[i / 2] = (uint8_t)((i & 1) ? art[i / 2] | index : index << 4);
    }
    sp_header(art, "Easy Access");
}

static void ea_check(const SpControl *c, int on, int greyed)
{
    int top = c->mid - kSpMark / 2, left = c->left;
    sp_set(greyed ? 0xEE : 0xFF);
    sp_box(top, left, top + kSpMark, left + kSpMark);
    if (greyed)
        sp_ink();
    else
        sp_set(0);
    sp_frame(top, left, top + kSpMark, left + kSpMark);
    if (on)
        for (int i = 2; i < kSpMark - 2; i++) {
            sp_box(top + i, left + i, top + i + 1, left + i + 1);
            sp_box(top + i, left + kSpMark - 1 - i, top + i + 1, left + kSpMark - i);
        }
    sp_title(c, greyed);
}

/* The track and a pointed thumb; it paints over its own place, so it can be drawn again. */
static void ea_slider(int mid, int stop)
{
    int x = ea_thumb(stop) - 5;
    sp_face_box(mid - 9, kEaSliderLeft, mid + 9, kEaSliderRight);
    sp_set(0);
    sp_frame(mid - 2, kEaSliderLeft, mid + 2, kEaSliderRight);
    sp_box(mid - 8, x, mid + 3, x + 11);
    for (int i = 0; i < 5; i++)
        sp_box(mid + 3 + i, x + 1 + i, mid + 4 + i, x + 10 - i);
    sp_set(0xFF);
    sp_box(mid - 7, x + 1, mid + 3, x + 10);
    for (int i = 0; i < 4; i++)
        sp_box(mid + 3 + i, x + 2 + i, mid + 4 + i, x + 9 - i);
}

/* What the settings decide; also used to draw again after a change. */
static void ea_draw_values(const InputSettings *s)
{
    for (int i = 0; i < kEaRadios; i++)
        sp_radio(&kEaButtons[i], ea_radio_on(s, i), 0, 0);
    ea_check(&kEaButtons[kEaShortcut], s->mouseKeysShortcut, 0);
    for (int i = 0; i < kEaSliders; i++)
        ea_slider(kEaSliderMid[i], ea_slider_stop(s, i));
}

static void ea_draw_window(const InputSettings *s)
{
    static const char *const lines[kEaBandLines] = {EA_DISCLAIMER_LINE1, EA_DISCLAIMER_LINE2, EA_DISCLAIMER_LINE3,
                                                    EA_DISCLAIMER_LINE4};
    static const SpControl click_sound = {24, 226, 157, "Use key click sound"};
    static const SpControl beep = {24, 292, 227, "Beep when modifier key is set"};
    ea_draw_header();
    sp_group_box(58, 154, "Mouse Keys");
    sp_group_box(168, 242, "Slow Keys");
    sp_group_box(256, 308, "Sticky Keys");
    sp_face_ink();
    sp_text(24, 99, "Initial Delay:", 0);
    sp_text(24, 121, "Maximum Speed:", 0);
    sp_text(24, 209, "Acceptance Delay:", 0);
    ea_draw_values(s);
    ea_check(&click_sound, 0, 1);
    ea_check(&beep, 0, 1);
    sp_band(lines, kEaBandLines, kEaHeight);
}
#endif /* SP_DRAW_RULES */
