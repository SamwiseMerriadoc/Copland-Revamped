/* ---------------------------------------------------------------------------------------------------
 * map_panel_logic.h: what "Map" decides and draws, apart from the Toolbox: the location as the system
 * keeps it, the world map and its pixels, the fields under it, when "Set" is enabled, the greyed city
 * list and the window.
 *
 * Plain C99, no Toolbox types (small_panel_rules.h). With SP_DRAW_RULES defined, after the primitives,
 * the drawing rules are compiled as well; the includer also defines
 *   map_paint(ink)              colour = one of kMapSeaInk, kMapLineInk, kMapMarkInk, kMapEdgeInk
 *   map_fill(top, left, bottom, right)   a rectangle in that colour
 *   map_line(h0, v0, h1, v1)    a line one pixel wide in that colour, both ends included
 *
 * A latitude or longitude is a Fract (2.30 fixed) of 90 degrees: degrees = fract * 90 / 2^30.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_MAP_PANEL_LOGIC_H
#define COPLAND_MAP_PANEL_LOGIC_H

#include <stdint.h>

#include "small_panel_rules.h"

/* 1: "Set" writes the location. 0: "Set" is always greyed (should the system not keep what is written). */
enum { kMapCanSet = 1 };

enum {
    kMapHeight = 424,
    kMapBandLines = 3,
    /* the map: 1 pixel a degree, inside a one-pixel frame */
    kMapLeft = 36,
    kMapTop = 55,
    kMapWide = 360,
    kMapHigh = 180,
    kMapArm = 3, /* the marker's cross reaches this far */
    kMapValueLeft = 130,
    kMapLatBase = 265,
    kMapLongBase = 283,
    kMapZoneBase = 301,
    kMapSetTop = 264,
    kMapSetLeft = 316,
    kMapSetBottom = 284,
    kMapSetRight = 396,
    kMapCityTop = 332
};

enum { kMapSeaInk, kMapLineInk, kMapMarkInk, kMapEdgeInk };

/* The disclaimer, word for word, and the lines it is drawn in. */
#define MAP_DISCLAIMER_LINE1 "The greyed part of this control panel is a nonfunctional"
#define MAP_DISCLAIMER_LINE2 "placeholder prototype: City list. The system services it"
#define MAP_DISCLAIMER_LINE3 "needs are not built yet."

#define MAP_NO_VALUE "\xD1" /* MacRoman em dash */

/* MachineLocation: the third word is dlsDelta (high byte) and gmtDelta (low 24 bits, seconds). */
typedef struct {
    int32_t latitude, longitude;
    uint32_t delta;
} MapLocation;

typedef struct {
    MapLocation stored;
    int32_t latitude, longitude; /* the marker */
    int chosen;                  /* the marker was put there by a click and is not yet set */
} MapState;

/* Whole degrees, held to -180..180. +180 does not fit a Fract: it becomes the largest one. */
static inline int32_t map_fract(int degrees)
{
    uint32_t mag = (uint32_t)(degrees < 0 ? -degrees : degrees);
    if (mag > 180u)
        mag = 180u;
    uint32_t v = mag * (1073741824u / 90u) + (mag * (1073741824u % 90u) + 45u) / 90u;
    if (degrees < 0)
        return v >= 0x80000000u ? INT32_MIN : -(int32_t)v;
    return v > (uint32_t)INT32_MAX ? INT32_MAX : (int32_t)v;
}

/* The nearest whole minute of arc (no 64-bit division: the program has no library for it). */
static inline int32_t map_minutes(int32_t fract)
{
    uint32_t mag = fract < 0 ? 0u - (uint32_t)fract : (uint32_t)fract;
    int32_t m = (int32_t)(((uint64_t)mag * 5400u + (1u << 29)) >> 30);
    return fract < 0 ? -m : m;
}

/* ---- the time zone ---- */
static inline int32_t map_gmt_seconds(uint32_t delta)
{
    int32_t v = (int32_t)(delta & 0x00FFFFFFu);
    return v >= 0x800000 ? v - 0x1000000 : v;
}

/* The third word with a new gmtDelta; dlsDelta stays. */
static inline uint32_t map_delta(uint32_t old, int32_t seconds)
{
    return (old & 0xFF000000u) | ((uint32_t)seconds & 0x00FFFFFFu);
}

/* The hours of a longitude's zone: minutes / 900 (15 degrees), halves away from zero. */
static inline int map_zone_hours(int32_t longitude)
{
    int32_t m = map_minutes(longitude);
    return (int)((m < 0 ? m - 450 : m + 450) / 900);
}

/* ---- the text of the fields ---- */
static inline void map_format_angle(char out[16], int32_t fract, int is_latitude)
{
    int32_t m = map_minutes(fract);
    uint32_t mag = (uint32_t)(m < 0 ? -m : m);
    int at = sm_put_dec(out, 0, mag / 60u);
    out[at++] = '\xA1'; /* MacRoman degree sign */
    out[at++] = ' ';
    out[at++] = (char)('0' + mag % 60u / 10u);
    out[at++] = (char)('0' + mag % 60u % 10u);
    out[at++] = '\'';
    out[at++] = ' ';
    out[at++] = is_latitude ? (m < 0 ? 'S' : 'N') : (m < 0 ? 'W' : 'E');
    out[at] = 0;
}

static inline void map_format_zone(char out[16], int32_t seconds)
{
    uint32_t minutes = (uint32_t)(seconds < 0 ? -seconds : seconds) / 60u;
    int at = 0;
    out[at++] = seconds < 0 && minutes ? '-' : '+';
    at = sm_put_dec(out, at, minutes / 60u);
    out[at++] = ':';
    out[at++] = (char)('0' + minutes % 60u / 10u);
    out[at++] = (char)('0' + minutes % 60u % 10u);
    out[at] = 0;
}

/* ---- pixels: column 0 is 180 W, row 0 is 90 N ---- */
static inline int map_column(int32_t longitude)
{
    int x = (int)((map_minutes(longitude) + 180 * 60) / 60);
    return x < 0 ? 0 : x >= kMapWide ? kMapWide - 1 : x;
}

static inline int map_row(int32_t latitude)
{
    int y = (int)((90 * 60 - map_minutes(latitude)) / 60);
    return y < 0 ? 0 : y >= kMapHigh ? kMapHigh - 1 : y;
}

/* ---- the state ---- */
/* A place is stored. The third word alone is no place: "Date & Time" writes only that one. */
static inline int map_is_stored(const MapLocation *l)
{
    return l->latitude != 0 || l->longitude != 0;
}

/* What was read from the system; 1 if it differs from what was held. An unchosen marker goes with it. */
static inline int map_loaded(MapState *s, const MapLocation *l)
{
    int changed = l->latitude != s->stored.latitude || l->longitude != s->stored.longitude ||
                  l->delta != s->stored.delta;
    s->stored = *l;
    if (!s->chosen) {
        s->latitude = l->latitude;
        s->longitude = l->longitude;
    }
    return changed;
}

/* A click at (h, v): inside the map it puts the marker there and returns 1. */
static inline int map_choose(MapState *s, int h, int v)
{
    int x = h - kMapLeft, y = v - kMapTop;
    if (x < 0 || x >= kMapWide || y < 0 || y >= kMapHigh)
        return 0;
    s->longitude = map_fract(x - 180);
    s->latitude = map_fract(90 - y);
    s->chosen = 1;
    return 1;
}

static inline int map_has_value(const MapState *s)
{
    return s->chosen || map_is_stored(&s->stored);
}

static inline int map_has_zone(const MapState *s)
{
    return map_has_value(s) || s->stored.delta != 0;
}

static inline int32_t map_zone_seconds(const MapState *s)
{
    return s->chosen ? (int32_t)map_zone_hours(s->longitude) * 3600 : map_gmt_seconds(s->stored.delta);
}

static inline int map_can_set(const MapState *s)
{
    return kMapCanSet && s->chosen &&
           (s->latitude != s->stored.latitude || s->longitude != s->stored.longitude);
}

/* What "Set" writes. */
static inline MapLocation map_to_write(const MapState *s)
{
    MapLocation l;
    l.latitude = s->latitude;
    l.longitude = s->longitude;
    l.delta = map_delta(s->stored.delta, map_zone_seconds(s));
    return l;
}

/* After the writing and the reading back; 1 if the system holds what was written. */
static inline int map_written(MapState *s, const MapLocation *wrote, const MapLocation *read)
{
    s->chosen = 0;
    (void)map_loaded(s, read);
    return read->latitude == wrote->latitude && read->longitude == wrote->longitude && read->delta == wrote->delta;
}

static inline int map_on_set(int h, int v)
{
    return h >= kMapSetLeft && h < kMapSetRight && v >= kMapSetTop && v < kMapSetBottom;
}

#endif /* COPLAND_MAP_PANEL_LOGIC_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_MAP_PANEL_DRAW_H)
#define COPLAND_MAP_PANEL_DRAW_H
#include "map_coast_data.h"

/* our own globe, 4-bit indexes into kPalette, 0 = transparent */
static const uint8_t kMapArt[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x1A, 0xA9, 0xAA, 0xA1, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x11, 0xA9, 0xAA, 0xA9, 0xAA, 0xAA, 0x9A, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x1A, 0xBA, 0xAA, 0xA9, 0xAA, 0xAA, 0xA9, 0xA1, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x1B, 0xBB, 0xBB, 0xBB, 0xA9, 0xAA, 0xAA, 0xAA, 0x9A, 0xA1, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0xBB, 0xBB, 0xBB, 0xBB, 0xB9, 0xAA, 0xAA, 0xAB, 0x99, 0xAA, 0x10, 0x00, 0x00,
    0x00, 0x00, 0x11, 0xBB, 0xBB, 0xBB, 0xBB, 0xB9, 0x9B, 0xBB, 0xBB, 0xBB, 0xBB, 0x11, 0x00, 0x00,
    0x00, 0x00, 0x1B, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xB1, 0x00, 0x00,
    0x00, 0x01, 0xAA, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0x10, 0x00,
    0x00, 0x01, 0xAA, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBA, 0x10, 0x00,
    0x00, 0x11, 0xAA, 0xAB, 0xBB, 0xBB, 0xBB, 0xBB, 0xAB, 0xBB, 0xBB, 0xBB, 0xBB, 0xAA, 0x11, 0x00,
    0x00, 0x1A, 0xAA, 0xA9, 0xAA, 0xBB, 0xBB, 0xBB, 0xBA, 0xAA, 0xAB, 0xBB, 0xBB, 0xAA, 0xA1, 0x00,
    0x00, 0x1A, 0xAA, 0xA9, 0xAA, 0xAB, 0xBB, 0xBB, 0xAA, 0xAA, 0xBB, 0xBB, 0xBB, 0xBA, 0xA1, 0x00,
    0x00, 0x19, 0x99, 0x99, 0x99, 0x9B, 0xBB, 0xBB, 0x99, 0x99, 0xBB, 0xBB, 0xBB, 0xB9, 0x91, 0x00,
    0x00, 0x1A, 0xAA, 0x99, 0xAA, 0xAB, 0xBB, 0xA9, 0xAA, 0xAA, 0xBB, 0xBB, 0xBB, 0xBA, 0xA1, 0x00,
    0x00, 0x1A, 0xAA, 0xA9, 0xAA, 0xBB, 0xBB, 0xB9, 0xAA, 0xAB, 0xBB, 0xBB, 0xBB, 0xBB, 0xA1, 0x00,
    0x00, 0x1A, 0xAA, 0xA9, 0xAA, 0xBB, 0xBB, 0xB9, 0xAA, 0xAA, 0xBB, 0xBB, 0xBB, 0xBA, 0xA1, 0x00,
    0x00, 0x11, 0xAA, 0xA9, 0xAA, 0xBB, 0xBB, 0xB9, 0xAA, 0xAA, 0xBB, 0xBB, 0xBB, 0xBA, 0x11, 0x00,
    0x00, 0x01, 0xAA, 0xA9, 0x9B, 0xBB, 0xBB, 0xBB, 0xAA, 0xAA, 0xBB, 0xBB, 0xBB, 0xBA, 0x10, 0x00,
    0x00, 0x01, 0xAA, 0xA9, 0x9A, 0xBB, 0xBB, 0xB9, 0xAA, 0xAA, 0xAB, 0xBB, 0xBB, 0xBA, 0x10, 0x00,
    0x00, 0x00, 0x1A, 0xAA, 0x9A, 0xBB, 0xBB, 0xB9, 0xAA, 0xAA, 0xAA, 0xAB, 0xAB, 0xB1, 0x00, 0x00,
    0x00, 0x00, 0x11, 0x99, 0x99, 0xBB, 0xBB, 0xB9, 0x99, 0x99, 0x99, 0x99, 0xBB, 0x11, 0x00, 0x00,
    0x00, 0x00, 0x01, 0xAA, 0x99, 0xAB, 0xBB, 0xA9, 0xAA, 0xAA, 0xAA, 0x99, 0xAB, 0x10, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x1A, 0xA9, 0xAA, 0xBA, 0xA9, 0xAA, 0xAA, 0xAA, 0x9A, 0xA1, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x1A, 0x9A, 0xAA, 0xA9, 0xAA, 0xAA, 0xA9, 0xA1, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x11, 0xA9, 0xAA, 0xA9, 0xAA, 0xAA, 0x9A, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x1A, 0xA9, 0xAA, 0xA1, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static int map_coast_x(int i)
{
    int x = (kMapCoast[2 * i] + 1800) / 10;
    return kMapLeft + (x >= kMapWide ? kMapWide - 1 : x);
}

static int map_coast_y(int i)
{
    int y = (900 - kMapCoast[2 * i + 1]) / 10;
    return kMapTop + (y >= kMapHigh ? kMapHigh - 1 : y);
}

static void map_draw_coast(void)
{
    map_paint(kMapLineInk);
    for (int part = 0; part < kMapCoastParts; part++) {
        int i = kMapCoastStart[part], h = map_coast_x(i), v = map_coast_y(i), drawn = 0;
        for (i++; i < kMapCoastStart[part + 1]; i++) {
            int x = map_coast_x(i), y = map_coast_y(i);
            if (x != h || y != v) {
                map_line(h, v, x, y);
                h = x;
                v = y;
                drawn = 1;
            }
        }
        if (!drawn) /* a part inside one pixel */
            map_line(h, v, h, v);
    }
}

/* A box in the map's colour, cut to the map. */
static void map_cut_box(int top, int left, int bottom, int right)
{
    top = top < kMapTop ? kMapTop : top;
    left = left < kMapLeft ? kMapLeft : left;
    bottom = bottom > kMapTop + kMapHigh ? kMapTop + kMapHigh : bottom;
    right = right > kMapLeft + kMapWide ? kMapLeft + kMapWide : right;
    if (top < bottom && left < right)
        map_fill(top, left, bottom, right);
}

/* The sea, the coastlines and, if the marker stands for something, its cross with a light edge. */
static void map_draw_map(const MapState *s)
{
    sp_set(0);
    sp_frame(kMapTop - 1, kMapLeft - 1, kMapTop + kMapHigh + 1, kMapLeft + kMapWide + 1);
    map_paint(kMapSeaInk);
    map_fill(kMapTop, kMapLeft, kMapTop + kMapHigh, kMapLeft + kMapWide);
    map_draw_coast();
    if (!map_has_value(s))
        return; /* no location known: 0, 0 is not a place to mark */
    int h = kMapLeft + map_column(s->longitude), v = kMapTop + map_row(s->latitude);
    map_paint(kMapEdgeInk);
    map_cut_box(v - 1, h - kMapArm - 1, v + 2, h + kMapArm + 2);
    map_cut_box(v - kMapArm - 1, h - 1, v + kMapArm + 2, h + 2);
    map_paint(kMapMarkInk);
    map_cut_box(v, h - kMapArm, v + 1, h + kMapArm + 1);
    map_cut_box(v - kMapArm, h, v + kMapArm + 1, h + 1);
}

static void map_draw_set(int enabled, int pressed)
{
    sp_face_box(kMapSetTop, kMapSetLeft, kMapSetBottom, kMapSetRight);
    if (!enabled) {
        sp_button_off(kMapSetTop, kMapSetLeft, kMapSetBottom, kMapSetRight, "Set");
        return;
    }
    sp_set(pressed ? 0x44 : 0xFF);
    sp_box(kMapSetTop + 1, kMapSetLeft + 1, kMapSetBottom - 1, kMapSetRight - 1);
    sp_set(0);
    sp_round(kMapSetTop, kMapSetLeft, kMapSetBottom, kMapSetRight);
    sp_set(pressed ? 0xFF : 0);
    sp_text((kMapSetLeft + kMapSetRight) / 2, (kMapSetTop + kMapSetBottom) / 2 + 4, "Set", 1);
}

/* The three values and "Set"; drawn again by itself after a click. */
static void map_draw_fields(const MapState *s)
{
    char words[16];
    int known = map_has_value(s);
    sp_face_box(kMapLatBase - 12, kMapValueLeft, kMapZoneBase + 4, kMapValueLeft + 100);
    sp_face_ink();
    map_format_angle(words, s->latitude, 1);
    sp_text(kMapValueLeft, kMapLatBase, known ? words : MAP_NO_VALUE, 0);
    map_format_angle(words, s->longitude, 0);
    sp_text(kMapValueLeft, kMapLongBase, known ? words : MAP_NO_VALUE, 0);
    map_format_zone(words, map_zone_seconds(s));
    sp_text(kMapValueLeft, kMapZoneBase, map_has_zone(s) ? words : MAP_NO_VALUE, 0);
    map_draw_set(map_can_set(s), 0);
}

static void map_draw_window(const MapState *s)
{
    static const char *const lines[kMapBandLines] = {MAP_DISCLAIMER_LINE1, MAP_DISCLAIMER_LINE2,
                                                     MAP_DISCLAIMER_LINE3};
    sp_small(0);
    sp_header(kMapArt, "Map");
    map_draw_map(s);
    sp_group_box(247, 312, "Location");
    sp_face_ink();
    sp_text(22, kMapLatBase, "Latitude", 0);
    sp_text(22, kMapLongBase, "Longitude", 0);
    sp_text(22, kMapZoneBase, "Time Zone", 0);
    map_draw_fields(s);
    sp_group_box(324, 356, "City");
    sp_set(0xEE);
    sp_box(kMapCityTop, 22, kMapCityTop + 18, 150);
    sp_ink();
    sp_frame(kMapCityTop, 22, kMapCityTop + 18, 150);
    sp_button_off(kMapCityTop, 158, kMapCityTop + 20, 208, "Find");
    sp_button_off(kMapCityTop, 216, kMapCityTop + 20, 300, "Add City\xC9" /* MacRoman ellipsis */);
    sp_button_off(kMapCityTop, 308, kMapCityTop + 20, 410, "Remove City");
    sp_band(lines, kMapBandLines, kMapHeight);
}
#endif /* SP_DRAW_RULES */
