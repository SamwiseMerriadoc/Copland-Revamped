/*
 * Host test of what "Keyboard" decides and draws (source/copland/system/keyboard_panel_logic.h):
 * what answers, the disclaimers and the window.
 *
 * Not run by ctest:
 *   test_keyboard_panel_host --mvg FONT_TTF OUT.mvg  an ImageMagick drawing of the window, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"
#include "../../source/copland/system/keyboard_panel_logic.h"

static void test_text_and_window(void)
{
    static const char *const lines[kKbBandLines] = {KB_DISCLAIMER_LINE1, KB_DISCLAIMER_LINE2, KB_DISCLAIMER_LINE3,
                                                    KB_DISCLAIMER_LINE4};
    check_disclaimer(lines, kKbBandLines,
                     "The greyed parts of this control panel are nonfunctional placeholder prototypes: Keyboard "
                     "Layout choice, Key Repeat Rate, Delay Until Repeat. The system services they need are not "
                     "built yet.");
    static const char *const live[3] = {KB_LIVE_LINE1, KB_LIVE_LINE2, KB_LIVE_LINE3};
    check_disclaimer(live, 3,
                     "The greyed part of this control panel is a nonfunctional placeholder prototype: Keyboard "
                     "Layout. The system services it needs are not built yet.");
    reset_drawn(kKbHeight);
    kb_draw_window(3, 3);
    CHECK(gOutside == 0 && strstr(gWords, KB_LIVE_LINE2 "\n") != NULL && strstr(gWords, "Key Repeat Rate, ") == NULL);
    reset_drawn(kKbHeight);
    kb_draw_window(-1, -1);
    CHECK(gOutside == 0 && gDots == 0);
    CHECK(strcmp(gWords, "Keyboard\nKeyboard Layout\nU.S.\nKey Repeat Rate\nOff\nSlow\nFast\n"
                         "Delay Until Repeat\nOff\nLong\nShort\n" KB_DISCLAIMER_LINE1 "\n" KB_DISCLAIMER_LINE2
                         "\n" KB_DISCLAIMER_LINE3 "\n" KB_DISCLAIMER_LINE4 "\n") == 0);
    CHECK(strcmp(gFaceWords, "Keyboard\n" KB_DISCLAIMER_LINE1 "\n" KB_DISCLAIMER_LINE2 "\n" KB_DISCLAIMER_LINE3
                             "\n" KB_DISCLAIMER_LINE4 "\n") == 0 && gGreyBoxes == 0);
    CHECK(kKbHeight < 480 && kKbDelayMid + 27 < kKbHeight - sp_band_height(kKbBandLines));
}

static void test_hits(void)
{
    int greyed = 0, rate = 0, delay = 0; /* every point of the window */
    for (int v = 0; v < kKbHeight; v++)
        for (int h = 0; h < kSpWidth; h++) {
            greyed += kb_hit(h, v, 0) >= 0;
            rate += kb_hit(h, v, 1) == 0;
            delay += kb_hit(h, v, 1) == 1;
        }
    CHECK(greyed == 0 && rate == 18 * (kKbSliderRight - kKbSliderLeft) && delay == rate);
    for (int i = 0; i < kKbStops; i++)
        CHECK(kb_stop_at(kb_thumb(i)) == i);
    CHECK(kb_stop_at(0) == 0 && kb_stop_at(kSpWidth) == kKbStops - 1);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0) {
        if (!preview_open(argv[2], argv[3], kKbHeight))
            return 1;
        kb_draw_window(-1, -1);
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_text_and_window();
    test_hits();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
