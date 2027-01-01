/*
 * Host test of what "Map" decides and draws (source/copland/system/map_panel_logic.h): degrees and Fract,
 * the time zone and its word, the fields' text, the map's pixels and clicks, when "Set" is enabled, the
 * coastline data, the disclaimer and the window.
 *
 * Not run by ctest:
 *   test_map_panel_host --mvg FONT_TTF OUT.mvg  an ImageMagick drawing of the window, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"

static int gLines, gLinesOutside, gMarker; /* fills in the two marker inks */

/* the drawing rules are compiled by the include (small_panel_preview.h asks for them) */
static void map_paint(int ink);
static void map_fill(int top, int left, int bottom, int right);
static void map_line(int h0, int v0, int h1, int v1);

#include "../../source/copland/system/map_panel_logic.h"

static const char *gInk = "#000000";

static void map_paint(int ink)
{
    static const char *const colours[] = {"#CCDDEE", "#223355", "#CC0000", "#FFFFFF"};
    gInk = colours[ink];
}

static void map_fill(int top, int left, int bottom, int right)
{
    inside(top, left, bottom, right);
    if (strcmp(gInk, "#CC0000") == 0 || strcmp(gInk, "#FFFFFF") == 0)
        gMarker++;
    if (gOut)
        fprintf(gOut, "stroke none fill %s rectangle %.2f,%.2f %.2f,%.2f\n", gInk, left - 0.45, top - 0.45,
                right - 0.55, bottom - 0.55);
}

static void map_line(int h0, int v0, int h1, int v1)
{
    gLines++;
    if (h0 < kMapLeft || h1 < kMapLeft || h0 >= kMapLeft + kMapWide || h1 >= kMapLeft + kMapWide ||
        v0 < kMapTop || v1 < kMapTop || v0 >= kMapTop + kMapHigh || v1 >= kMapTop + kMapHigh)
        gLinesOutside++;
    if (!gOut)
        return;
    if (h0 == h1 && v0 == v1)
        map_fill(v0, h0, v0 + 1, h0 + 1);
    else
        fprintf(gOut, "fill none stroke %s stroke-width 1 line %d,%d %d,%d\n", gInk, h0, v0, h1, v1);
}

static void test_fract(void)
{
    CHECK(map_fract(0) == 0 && map_fract(90) == 0x40000000 && map_fract(-90) == -0x40000000);
    CHECK(map_fract(45) == 0x20000000 && map_fract(-45) == -0x20000000);
    CHECK(map_fract(180) == INT32_MAX && map_fract(-180) == INT32_MIN);
    CHECK(map_fract(200) == INT32_MAX && map_fract(-200) == INT32_MIN);
    for (int d = -180; d <= 180; d++)
        CHECK(map_minutes(map_fract(d)) == d * 60);
    CHECK(map_minutes(INT32_MAX) == 10800 && map_minutes(INT32_MIN) == -10800);
    CHECK(map_minutes(1) == 0 && map_minutes(-1) == 0);
    /* one minute is 2^30 / 5400 = 198841.1 */
    CHECK(map_minutes(198841) == 1 && map_minutes(-198841) == -1);
}

static void test_zone(void)
{
    CHECK(map_gmt_seconds(0) == 0 && map_gmt_seconds(32400) == 32400);
    CHECK(map_gmt_seconds(0x00FFFFFFu) == -1 && map_gmt_seconds(0x80FFB9B0u) == -18000);
    CHECK(map_gmt_seconds(0x007FFFFFu) == 0x7FFFFF && map_gmt_seconds(0x00800000u) == -0x800000);
    CHECK(map_delta(0x80000000u, -18000) == 0x80FFB9B0u && map_delta(0x00FFFFFFu, 32400) == 32400u);
    CHECK(map_delta(0x80123456u, 0) == 0x80000000u);
    for (int h = -12; h <= 12; h++)
        CHECK(map_gmt_seconds(map_delta(0x80000000u, h * 3600)) == h * 3600);
    CHECK(map_zone_hours(map_fract(0)) == 0 && map_zone_hours(map_fract(7)) == 0);
    CHECK(map_zone_hours(map_fract(8)) == 1 && map_zone_hours(map_fract(-8)) == -1);
    CHECK(map_zone_hours(map_fract(-7)) == 0 && map_zone_hours(map_fract(139)) == 9);
    CHECK(map_zone_hours(map_fract(-122)) == -8);
    CHECK(map_zone_hours(map_fract(180)) == 12 && map_zone_hours(map_fract(-180)) == -12);
    CHECK(map_zone_hours(450 * 198841 + 100) == 1); /* 7.5 degrees: away from zero */
}

static int angle(int32_t fract, int lat, const char *want)
{
    char words[16];
    map_format_angle(words, fract, lat);
    return strcmp(words, want) == 0;
}

static int zone(int32_t seconds, const char *want)
{
    char words[16];
    map_format_zone(words, seconds);
    return strcmp(words, want) == 0;
}

static void test_text(void)
{
    CHECK(angle(map_fract(35) + 41 * 198841, 1, "35\xA1 41' N"));
    CHECK(angle(map_fract(139) + 46 * 198841, 0, "139\xA1 46' E"));
    CHECK(angle(map_fract(-33) - 52 * 198841, 1, "33\xA1 52' S"));
    CHECK(angle(map_fract(-122) - 5 * 198841, 0, "122\xA1 05' W"));
    CHECK(angle(0, 1, "0\xA1 00' N") && angle(0, 0, "0\xA1 00' E"));
    CHECK(angle(-30 * 198841, 1, "0\xA1 30' S"));
    CHECK(angle(INT32_MIN, 0, "180\xA1 00' W") && angle(INT32_MAX, 0, "180\xA1 00' E"));
    CHECK(angle(map_fract(-90), 1, "90\xA1 00' S"));
    CHECK(zone(0, "+0:00") && zone(32400, "+9:00") && zone(-18000, "-5:00"));
    CHECK(zone(19800, "+5:30") && zone(-12600, "-3:30") && zone(45900, "+12:45") && zone(-30, "+0:00"));
}

static void test_pixels(void)
{
    MapState s;
    memset(&s, 0, sizeof s);
    CHECK(map_column(INT32_MIN) == 0 && map_column(INT32_MAX) == 359 && map_column(0) == 180);
    CHECK(map_row(map_fract(90)) == 0 && map_row(map_fract(-90)) == 179 && map_row(0) == 90);
    CHECK(map_choose(&s, kMapLeft, kMapTop) == 1 && s.longitude == INT32_MIN && s.latitude == map_fract(90));
    CHECK(map_choose(&s, kMapLeft + 359, kMapTop + 179) == 1 && s.longitude == map_fract(179) &&
          s.latitude == map_fract(-89));
    CHECK(map_choose(&s, kMapLeft + 180, kMapTop + 90) == 1 && s.longitude == 0 && s.latitude == 0);
    for (int x = 0; x < kMapWide; x++)
        CHECK(map_choose(&s, kMapLeft + x, kMapTop) && map_column(s.longitude) == x);
    for (int y = 0; y < kMapHigh; y++)
        CHECK(map_choose(&s, kMapLeft, kMapTop + y) && map_row(s.latitude) == y);
    memset(&s, 0, sizeof s);
    CHECK(!map_choose(&s, kMapLeft - 1, kMapTop) && !map_choose(&s, kMapLeft, kMapTop - 1));
    CHECK(!map_choose(&s, kMapLeft + kMapWide, kMapTop) && !map_choose(&s, kMapLeft, kMapTop + kMapHigh));
    CHECK(!s.chosen && s.latitude == 0 && s.longitude == 0);
}

static void test_set(void)
{
    MapState s;
    MapLocation none = {0, 0, 0}, tokyo, wrote, other;
    memset(&s, 0, sizeof s);
    CHECK(!map_loaded(&s, &none) && !map_has_value(&s) && !map_can_set(&s));
    CHECK(map_choose(&s, kMapLeft + 180, kMapTop + 90)); /* 0, 0 on a machine without a location */
    CHECK(map_has_value(&s) && !map_can_set(&s));
    memset(&s, 0, sizeof s);
    tokyo.latitude = map_fract(35) + 41 * 198841;
    tokyo.longitude = map_fract(139) + 46 * 198841;
    tokyo.delta = 0x80007E90u; /* +9:00, daylight saving */
    CHECK(map_loaded(&s, &tokyo) && map_has_value(&s) && !map_can_set(&s));
    CHECK(s.latitude == tokyo.latitude && s.longitude == tokyo.longitude && map_zone_seconds(&s) == 32400);
    CHECK(!map_loaded(&s, &tokyo));
    CHECK(map_choose(&s, kMapLeft + 180 - 75, kMapTop + 90 - 40) && map_can_set(&s));
    CHECK(map_zone_seconds(&s) == -18000);
    CHECK(!map_loaded(&s, &tokyo) && s.longitude == map_fract(-75)); /* a refresh keeps the choice */
    wrote = map_to_write(&s);
    CHECK(wrote.latitude == map_fract(40) && wrote.longitude == map_fract(-75) && wrote.delta == 0x80FFB9B0u);
    CHECK(map_written(&s, &wrote, &wrote) && !s.chosen && !map_can_set(&s) && map_zone_seconds(&s) == -18000);
    CHECK(map_choose(&s, kMapLeft, kMapTop));
    wrote = map_to_write(&s);
    other = s.stored; /* the system kept the old one */
    CHECK(!map_written(&s, &wrote, &other) && s.longitude == other.longitude && !map_can_set(&s));
    /* only a time zone set ("Date & Time"): no place, so no marker and no angles, but the zone */
    other.latitude = other.longitude = 0;
    other.delta = 0x00004D58u;
    memset(&s, 0, sizeof s);
    CHECK(map_loaded(&s, &other) && !map_has_value(&s) && map_has_zone(&s) && !map_can_set(&s));
    CHECK(map_zone_seconds(&s) == 19800);
    CHECK(map_on_set(kMapSetLeft, kMapSetTop) && map_on_set(kMapSetRight - 1, kMapSetBottom - 1));
    CHECK(!map_on_set(kMapSetRight, kMapSetTop) && !map_on_set(kMapSetLeft, kMapSetBottom));
}

static void test_coast(void)
{
    CHECK(kMapCoastParts > 0 && kMapCoastStart[0] == 0 && kMapCoastStart[kMapCoastParts] == kMapCoastPoints);
    for (int i = 0; i < kMapCoastParts; i++)
        CHECK(kMapCoastStart[i + 1] >= kMapCoastStart[i] + 2);
    int bad = 0;
    for (int i = 0; i < kMapCoastPoints; i++)
        bad += kMapCoast[2 * i] < -1800 || kMapCoast[2 * i] > 1800 || kMapCoast[2 * i + 1] < -900 ||
               kMapCoast[2 * i + 1] > 900;
    CHECK(bad == 0);
}

static void test_window(void)
{
    static const char *const lines[kMapBandLines] = {MAP_DISCLAIMER_LINE1, MAP_DISCLAIMER_LINE2,
                                                     MAP_DISCLAIMER_LINE3};
    MapState s;
    check_disclaimer(lines, kMapBandLines,
                     "The greyed part of this control panel is a nonfunctional placeholder prototype: City list. "
                     "The system services it needs are not built yet.");
    memset(&s, 0, sizeof s);
    reset_drawn(kMapHeight);
    gLines = gLinesOutside = gMarker = 0;
    map_draw_window(&s);
    CHECK(gOutside == 0 && gLines > 500 && gLinesOutside == 0);
    CHECK(gMarker == 0); /* no location is known: the marker's pixels are left alone */
    CHECK(strcmp(gWords, "Map\nLocation\nLatitude\nLongitude\nTime Zone\n\xD1\n\xD1\n\xD1\nSet\nCity\nFind\n"
                         "Add City\xC9\nRemove City\n" MAP_DISCLAIMER_LINE1 "\n" MAP_DISCLAIMER_LINE2 "\n"
                         MAP_DISCLAIMER_LINE3 "\n") == 0);
    CHECK(gFaceBoxes == 2 && gGreyBoxes == 0); /* the values and "Set" are cleared to the face */
    CHECK(strstr(gFaceWords, "Map\nLatitude\nLongitude\nTime Zone\n\xD1\n\xD1\n\xD1\n") == gFaceWords);
    s.stored.delta = 0x00004D58u; /* only a time zone */
    reset_drawn(kMapHeight);
    gMarker = 0;
    map_draw_window(&s);
    CHECK(gMarker == 0 && strstr(gWords, "Time Zone\n\xD1\n\xD1\n+5:30\nSet\n") != NULL);
    s.stored.delta = 0;
    CHECK(map_choose(&s, kMapLeft, kMapTop)); /* the marker in a corner stays in the map */
    reset_drawn(kMapHeight);
    map_draw_window(&s);
    CHECK(gMarker > 0);
    CHECK(gOutside == 0 && strstr(gWords, "90\xA1 00' N\n180\xA1 00' W\n-12:00\nSet\n") != NULL);
    CHECK(kMapHeight <= 430 && 42 + kMapHeight <= 480);
    CHECK(356 < kMapHeight - sp_band_height(kMapBandLines) && kMapTop + kMapHigh < 244);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0) {
        MapState s;
        MapLocation tokyo = {0, 0, 32400};
        if (!preview_open(argv[2], argv[3], kMapHeight))
            return 1;
        memset(&s, 0, sizeof s);
        tokyo.latitude = map_fract(35) + 41 * 198841;
        tokyo.longitude = map_fract(139) + 46 * 198841;
        (void)map_loaded(&s, &tokyo);
        (void)map_choose(&s, kMapLeft + 319, kMapTop + 54); /* a click near Tokyo: "Set" enabled */
        map_draw_window(&s);
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_fract();
    test_zone();
    test_text();
    test_pixels();
    test_set();
    test_coast();
    test_window();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
