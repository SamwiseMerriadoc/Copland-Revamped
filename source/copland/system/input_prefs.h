/* ---------------------------------------------------------------------------------------------------
 * input_prefs.h: the slider stops of "Mouse", "Keyboard" and "Easy Access" and the preferences text
 * that keeps them over a restart. The panels write the files; "Control Panels Startup" reads them and
 * sets the input settings again (input_settings.h). A file holds stop numbers, not values:
 *   "Mouse Preferences":       tracking=0..5   (beside doubletime=, mouse_panel_logic.h)
 *   "Keyboard Preferences":    keyrate=0..4, keydelay=0..4  (0: Off)
 *   "Easy Access Preferences": mousekeys= mkshortcut= slowkeys= slowclick= sticky= stickybeep= (0, 1),
 *                              mkdelay= mkspeed= slowdelay= (0..4)
 * A key that is not there, or has another value, leaves the setting as it is.
 * Plain C99, no Toolbox types.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_INPUT_PREFS_H
#define COPLAND_INPUT_PREFS_H

#include <stdint.h>

#include "input_settings.h"
#include "small_panel_rules.h"

#define IP_KEYBOARD_PREFS_NAME "\x14" "Keyboard Preferences"
#define IP_EASY_PREFS_NAME "\x17" "Easy Access Preferences"

enum { kIpTrackStops = 6, kIpStops = 5, kIpTrackDefault = 3, kIpKeyDefault = 3, kIpEasyDefault = 2,
       kIpSlowDefault = 1, kIpEasyPrefsBytes = 128 };

/* Mouse tracking, slow to fast: base gain, largest gain, threshold in pixels (all Fixed). */
static const int32_t kIpBase[kIpTrackStops] = {0x8000, 0xC000, 0x10000, 0x10000, 0x14000, 0x18000};
static const int32_t kIpMax[kIpTrackStops] = {0x10000, 0x14000, 0x18000, 0x20000, 0x28000, 0x30000};
static const int32_t kIpThreshold[kIpTrackStops] = {0x40000, 0x40000, 0x40000, 0x40000, 0x30000, 0x20000};

/* Ticks. Stop 0 is Off; delay: Long to Short; rate: Slow to Fast. */
static const uint16_t kIpKeyDelay[kIpStops] = {0, 60, 45, 30, 20};
static const uint16_t kIpKeyRate[kIpStops] = {0, 12, 8, 4, 2};

static const uint16_t kIpMkDelay[kIpStops] = {5, 10, 15, 30, 60};       /* ticks */
static const uint16_t kIpMkSpeed[kIpStops] = {100, 200, 300, 500, 800}; /* pixels a second */
static const uint16_t kIpSlowDelay[kIpStops] = {15, 30, 45, 60, 120};   /* ticks */

/* The stop whose value is nearest (values need not rise). */
static inline int ip_nearest(const uint16_t *stops, int value)
{
    int i, best = 0, far = 0x10000;
    for (i = 0; i < kIpStops; i++) {
        int d = value > stops[i] ? value - stops[i] : stops[i] - value;
        if (d < far) {
            far = d;
            best = i;
        }
    }
    return best;
}

/* The same for the delay and rate of key repeat: 0 is Off and nothing else is. */
static inline int ip_key_stop(const uint16_t *stops, int value)
{
    int i, best = 1, far = 0x10000;
    if (value == 0)
        return 0;
    for (i = 1; i < kIpStops; i++) {
        int d = value > stops[i] ? value - stops[i] : stops[i] - value;
        if (d < far) {
            far = d;
            best = i;
        }
    }
    return best;
}

static inline int ip_track_stop(const InputSettings *s)
{
    int i, best = kIpTrackDefault;
    int32_t far = 0x7FFFFFFF;
    for (i = 0; i < kIpTrackStops; i++) {
        int32_t a = s->maxGain - kIpMax[i], b = s->baseGain - kIpBase[i];
        int32_t d = (a < 0 ? -a : a) + (b < 0 ? -b : b);
        if (d < far) {
            far = d;
            best = i;
        }
    }
    return best;
}

static inline void ip_set_track(InputSettings *s, int stop)
{
    s->baseGain = kIpBase[stop];
    s->maxGain = kIpMax[stop];
    s->threshold = kIpThreshold[stop];
}

static inline int ip_stop(const char *buf, int n, const char *key, int stops)
{
    int v = sp_prefs_value(buf, n, key);
    return v >= 0 && v < stops ? v : -1;
}

/* Each of these: 1 if the text holds something to set. */
static inline int ip_apply_mouse(const char *buf, int n, InputSettings *s)
{
    int v = ip_stop(buf, n, "tracking", kIpTrackStops);
    if (v >= 0)
        ip_set_track(s, v);
    return v >= 0;
}

static inline int ip_apply_keyboard(const char *buf, int n, InputSettings *s)
{
    int rate = ip_stop(buf, n, "keyrate", kIpStops), delay = ip_stop(buf, n, "keydelay", kIpStops);
    if (rate >= 0)
        s->repeatRate = kIpKeyRate[rate];
    if (delay >= 0)
        s->repeatDelay = kIpKeyDelay[delay];
    return rate >= 0 || delay >= 0;
}

static inline int ip_apply_switch(const char *buf, int n, const char *key, uint16_t *value)
{
    int v = ip_stop(buf, n, key, 2);
    if (v >= 0)
        *value = (uint16_t)v;
    return v >= 0;
}

static inline int ip_apply_value(const char *buf, int n, const char *key, const uint16_t *stops, uint16_t *value)
{
    int v = ip_stop(buf, n, key, kIpStops);
    if (v >= 0)
        *value = stops[v];
    return v >= 0;
}

static inline int ip_apply_easy(const char *buf, int n, InputSettings *s)
{
    int any = 0;
    any |= ip_apply_switch(buf, n, "mousekeys", &s->mouseKeysOn);
    any |= ip_apply_switch(buf, n, "mkshortcut", &s->mouseKeysShortcut);
    any |= ip_apply_switch(buf, n, "slowkeys", &s->slowOn);
    any |= ip_apply_switch(buf, n, "slowclick", &s->slowClick);
    any |= ip_apply_switch(buf, n, "sticky", &s->stickyOn);
    any |= ip_apply_switch(buf, n, "stickybeep", &s->stickyBeep);
    any |= ip_apply_value(buf, n, "mkdelay", kIpMkDelay, &s->mouseKeysDelay);
    any |= ip_apply_value(buf, n, "mkspeed", kIpMkSpeed, &s->mouseKeysSpeed);
    any |= ip_apply_value(buf, n, "slowdelay", kIpSlowDelay, &s->slowDelay);
    return any;
}

/* What "Control Panels Startup" does with *s after the files (any: one of them held something): hand it to the
 * library again, and say the delay and rate in KeyThresh and KeyRepThresh for programs that read them. With no
 * file they are the library's current ones. With repeat off (0) the two values are left as they are. */
enum { kIpSetLibrary = 1, kIpSetKeys = 2 };
static inline int ip_startup_plan(int any, const InputSettings *s)
{
    return (any ? kIpSetLibrary : 0) | (s->repeatDelay && s->repeatRate ? kIpSetKeys : 0);
}

/* out: at least 64 bytes; the length. "Keyboard Preferences" for these two stops. */
static inline int ip_format_keyboard(char *out, int rate_stop, int delay_stop)
{
    int at = sp_prefs_line(out, 0, "keyrate", rate_stop);
    return sp_prefs_line(out, at, "keydelay", delay_stop);
}

/* out: at least kIpEasyPrefsBytes; the length (under it, so that a reader sees all of it). */
static inline int ip_format_easy(char *out, const InputSettings *s)
{
    int at = 0;
    at = sp_prefs_line(out, at, "mousekeys", s->mouseKeysOn);
    at = sp_prefs_line(out, at, "mkdelay", ip_nearest(kIpMkDelay, s->mouseKeysDelay));
    at = sp_prefs_line(out, at, "mkspeed", ip_nearest(kIpMkSpeed, s->mouseKeysSpeed));
    at = sp_prefs_line(out, at, "mkshortcut", s->mouseKeysShortcut);
    at = sp_prefs_line(out, at, "slowkeys", s->slowOn);
    at = sp_prefs_line(out, at, "slowdelay", ip_nearest(kIpSlowDelay, s->slowDelay));
    at = sp_prefs_line(out, at, "slowclick", s->slowClick);
    at = sp_prefs_line(out, at, "sticky", s->stickyOn);
    at = sp_prefs_line(out, at, "stickybeep", s->stickyBeep);
    return at;
}

#endif /* COPLAND_INPUT_PREFS_H */
