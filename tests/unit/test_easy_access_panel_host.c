/*
 * Host test of what "Easy Access" decides and draws
 * (source/copland/system/easy_access_panel_logic.h): the live controls, the sliders' stops, the
 * disclaimer of the two greyed check boxes and the window.
 *
 * Not run by ctest:
 *   test_easy_access_panel_host --mvg FONT_TTF OUT.mvg  an ImageMagick drawing of the window, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"
#include "../../source/copland/system/easy_access_panel_logic.h"

static void test_text_and_window(void)
{
    static const char *const lines[kEaBandLines] = {EA_DISCLAIMER_LINE1, EA_DISCLAIMER_LINE2, EA_DISCLAIMER_LINE3,
                                                    EA_DISCLAIMER_LINE4};
    InputSettings s;
    check_disclaimer(lines, kEaBandLines,
                     "The greyed parts of this control panel are nonfunctional placeholder prototypes: Use key "
                     "click sound, Beep when modifier key is set. The system services they need are not built yet.");
    is_defaults(&s);
    reset_drawn(kEaHeight);
    ea_draw_window(&s);
    CHECK(gOutside == 0 && gDots == 3); /* three pairs of radio buttons, each with one on */
    CHECK(strstr(gWords, "Easy Access\nMouse Keys\nSlow Keys\nSticky Keys\nInitial Delay:\n") == gWords);
    /* the words on the window's face follow the theme, and no piece of the face is painted a fixed grey */
    CHECK(strstr(gFaceWords, "Easy Access\nInitial Delay:\nMaximum Speed:\nAcceptance Delay:\n") == gFaceWords);
    CHECK(gGreyBoxes == 0 && gFaceBoxes == kEaSliders);
    CHECK(kEaHeight < 480 && 308 < kEaHeight - sp_band_height(kEaBandLines));
}

static void test_controls(void)
{
    InputSettings s;
    int i, k, hits[kEaControls] = {0};
    is_defaults(&s);
    for (int v = 0; v < kEaHeight; v++)
        for (int h = 0; h < kSpWidth; h++) {
            int c = ea_hit(h, v);
            if (c >= 0)
                hits[c]++;
        }
    for (i = 0; i < kEaControls; i++)
        CHECK(hits[i] > 0);
    CHECK(ea_hit(30, 72) == kEaMkOn && ea_hit(120, 270) == kEaStickyOff && ea_hit(30, 138) == kEaShortcut);
    CHECK(ea_hit(200, 95) == kEaMkDelaySlider && ea_hit(200, 205) == kEaSlowSlider);
    CHECK(ea_hit(30, 226) == -1 && ea_hit(30, 292) == -1); /* the greyed ones */
    for (k = 0; k < kIpStops; k++)
        CHECK(ea_stop_at(ea_thumb(k)) == k);
    CHECK(ea_stop_at(0) == 0 && ea_stop_at(1000) == kIpStops - 1);
    CHECK(!ea_click(&s, kEaMkOff) && ea_click(&s, kEaMkOn) && s.mouseKeysOn == 1 && ea_radio_on(&s, kEaMkOn) &&
          !ea_radio_on(&s, kEaMkOff));
    CHECK(ea_click(&s, kEaSlowOn) && s.slowOn == 1 && ea_click(&s, kEaStickyOn) && s.stickyOn == 1);
    CHECK(ea_click(&s, kEaShortcut) && s.mouseKeysShortcut == 1 && ea_click(&s, kEaShortcut) &&
          s.mouseKeysShortcut == 0);
    CHECK(!ea_click(&s, kEaControls));
    CHECK(ea_slider_stop(&s, 0) == 2 && ea_slider_stop(&s, 1) == 2 && ea_slider_stop(&s, 2) == 1);
    *ea_value(&s, 1) = ea_stops(1)[4];
    CHECK(s.mouseKeysSpeed == 800);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0) {
        InputSettings s;
        is_defaults(&s);
        if (!preview_open(argv[2], argv[3], kEaHeight))
            return 1;
        ea_draw_window(&s);
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_text_and_window();
    test_controls();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
