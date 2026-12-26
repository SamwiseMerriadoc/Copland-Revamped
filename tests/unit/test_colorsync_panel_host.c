/*
 * Host test of what "ColorSync" decides and draws (source/copland/system/colorsync_panel_logic.h): which
 * files are profiles, their order, the disclaimer, hit testing and the window.
 *
 * Not run by ctest:
 *   test_colorsync_panel_host --mvg FONT_TTF OUT.mvg  an ImageMagick drawing of the window, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"
#include "../../source/copland/system/colorsync_panel_logic.h"

#define TYPE(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

static CsList gList;
static const uint8_t kShown[] = "\x0D" "Sample RGB II";

static int add(const char *name, uint32_t type, int folder)
{
    return cs_add(&gList, (const uint8_t *)name, (int)strlen(name), type, folder);
}

static int place_is(int i, const char *name)
{
    const uint8_t *p = cs_name(&gList, i);
    return p[0] == strlen(name) && memcmp(p + 1, name, p[0]) == 0;
}

static void test_filter_and_order(void)
{
    static const uint32_t others[] = {TYPE('T', 'E', 'X', 'T'), TYPE('J', 'P', 'E', 'G'), TYPE('P', 'R', 'O', 'F'),
                                      TYPE('p', 'r', 'o', ' '), TYPE('?', '?', '?', '?'), 0};
    cs_clear(&gList);
    for (size_t i = 0; i < sizeof others / sizeof others[0]; i++)
        CHECK(add("not one", others[i], 0) == 0);
    CHECK(add("a folder", TYPE('p', 'r', 'o', 'f'), 1) == 0 && gList.count == 0);
    CHECK(add("wide", TYPE('p', 'r', 'o', 'f'), 0) == 1);
    CHECK(add("text", TYPE('T', 'E', 'X', 'T'), 0) == 0);
    CHECK(add("Basic", TYPE('p', 'r', 'o', 'f'), 0) == 1);
    CHECK(add("apple", TYPE('p', 'r', 'o', 'f'), 0) == 1);
    cs_sort(&gList);
    CHECK(gList.count == 3 && place_is(0, "apple") && place_is(1, "Basic") && place_is(2, "wide"));
    CHECK(cs_find(&gList, (const uint8_t *)"\x05" "Basic") == 1);
    CHECK(cs_find(&gList, (const uint8_t *)"\x04" "none") == -1 && cs_find(&gList, (const uint8_t *)"") == -1);
    for (int i = gList.count; i < kCsMaxProfiles; i++)
        CHECK(add("x", TYPE('p', 'r', 'o', 'f'), 0) == 1);
    CHECK(add("zzz", TYPE('p', 'r', 'o', 'f'), 0) == 0); /* after all of them by name */
    CHECK(add("aaa", TYPE('p', 'r', 'o', 'f'), 0) == 1 && gList.count == kCsMaxProfiles);
    cs_sort(&gList);
    CHECK(place_is(0, "aaa") && place_is(1, "apple"));
}

static void test_hits(void)
{
    CHECK(cs_on_popup(kCsPopLeft, kCsPopTop) && cs_on_popup(kCsPopRight - 1, kCsPopBottom - 1));
    CHECK(!cs_on_popup(kCsPopLeft - 1, kCsPopTop) && !cs_on_popup(kCsPopRight, kCsPopTop));
    CHECK(!cs_on_popup(kCsPopLeft, kCsPopTop - 1) && !cs_on_popup(kCsPopLeft, kCsPopBottom));
    int answered = 0; /* the greyed CMM button and all below the first group */
    for (int v = 104; v < kCsHeight; v++)
        for (int h = 0; h < kSpWidth; h++)
            answered += cs_on_popup(h, v);
    CHECK(answered == 0);
}

static void test_text_and_window(void)
{
    static const char *const lines[kCsBandLines] = {CS_DISCLAIMER_LINE1, CS_DISCLAIMER_LINE2, CS_DISCLAIMER_LINE3};
    check_disclaimer(lines, kCsBandLines,
                     "The greyed part of this control panel is a nonfunctional placeholder prototype: CMM. The "
                     "system services it needs are not built yet.");
    reset_drawn(kCsHeight);
    cs_draw_window(kShown);
    CHECK(gOutside == 0);
    CHECK(strcmp(gWords, "ColorSync\nSystem Profile\nSample RGB II\nCMM\nAutomatic\n" CS_DISCLAIMER_LINE1
                         "\n" CS_DISCLAIMER_LINE2 "\n" CS_DISCLAIMER_LINE3 "\n") == 0);
    /* the greyed pop-up's own face is the one fixed grey */
    CHECK(strcmp(gFaceWords, "ColorSync\n" CS_DISCLAIMER_LINE1 "\n" CS_DISCLAIMER_LINE2 "\n" CS_DISCLAIMER_LINE3
                             "\n") == 0 && gGreyBoxes == 1);
    CHECK(kCsCmmBottom < kCsHeight - sp_band_height(kCsBandLines));
    reset_drawn(kCsHeight);
    cs_draw_window((const uint8_t *)""); /* the system profile could not be read */
    CHECK(gOutside == 0);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0) {
        if (!preview_open(argv[2], argv[3], kCsHeight))
            return 1;
        cs_draw_window(kShown);
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_filter_and_order();
    test_hits();
    test_text_and_window();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
